// WingmanQOL service state model and command handling.
// Commands update the model and are logged. Stock dispatch is pending
// hook evidence, so responses carry applied:false with a reason until
// the matching hook point is pinned and verified on the unit.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cmath>

namespace wingman {
namespace {
const char* kNoHookReason =
    "stock dispatch pending: hook point unpinned, no hardware evidence yet";
double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }
bool finiteNumber(const Json& cmd, const char* key, double& out) {
  const Json* v = cmd.find(key);
  if (!v || !v->isNumber() || !std::isfinite(v->number)) return false;
  out = v->number;
  return true;
}
}  // namespace

StateModel::StateModel() {
  tracks_.push_back({1, "Track 1", 0.8, 0, false, false});
  for (int i = 1; i <= 16; ++i)
    pads_.push_back({i, "Pad " + std::to_string(i), 0.8, ""});
  routing_.set("direction", Json::makeString("unit-to-computer"));
  routing_.set("channels", Json::makeNumber(2));
  routing_.set("buffer", Json::makeNumber(256));
  routing_.set("preset", Json::makeString("default"));
  routing_.set("loopbackGuard", Json::makeBool(true));
}

Json StateModel::toJson() const {
  std::lock_guard<std::mutex> lock(mutex_);
  Json unit = Json::makeObject();
  unit.set("firmware", Json::makeString(kTargetFirmware));
  unit.set("modVersion", Json::makeString(kModVersion));
  unit.set("connected", Json::makeBool(connected_));

  Json transport = Json::makeObject();
  transport.set("playing", Json::makeBool(playing_));
  transport.set("bpm", Json::makeNumber(bpm_));
  transport.set("sequence", Json::makeNumber(sequence_));

  Json tracks = Json::makeArray();
  for (auto& t : tracks_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(t.id));
    j.set("name", Json::makeString(t.name));
    j.set("volume", Json::makeNumber(t.volume));
    j.set("pan", Json::makeNumber(t.pan));
    j.set("mute", Json::makeBool(t.mute));
    j.set("solo", Json::makeBool(t.solo));
    tracks.arr.push_back(j);
  }
  Json pads = Json::makeArray();
  for (auto& p : pads_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(p.id));
    j.set("name", Json::makeString(p.name));
    j.set("volume", Json::makeNumber(p.volume));
    pads.arr.push_back(j);
  }
  Json metronome = Json::makeObject();
  metronome.set("on", Json::makeBool(metronomeOn_));
  metronome.set("volume", Json::makeNumber(metronomeVolume_));
  metronome.set("countInBars", Json::makeNumber(countInBars_));

  Json selection = Json::makeObject();
  selection.set("track", Json::makeNumber(selectedTrack_));
  selection.set("pad", Json::makeNumber(selectedPad_));

  Json mod = Json::makeObject();
  mod.set("badge", Json::makeBool(badge_));
  FeatureRegistry registry;
  for (auto& h : defaultHookTable()) registry.addHook(h);
  mod.set("features", registry.toJson());

  Json state = Json::makeObject();
  state.set("unit", unit);
  state.set("transport", transport);
  state.set("tracks", tracks);
  state.set("pads", pads);
  state.set("metronome", metronome);
  state.set("routing", routing_);
  state.set("knobFx", knobFx_);
  state.set("selection", selection);
  state.set("mod", mod);
  state.set("jobs", Json::makeArray());
  return state;
}

Json StateModel::applyCommand(const Json& cmd, Logger* logger) {
  std::string name = cmd.getString("command", cmd.getString("type", ""));
  bool ok = true;
  bool applied = false;
  bool modelUpdated = false;
  std::string reason = kNoHookReason;
  std::string error;

  auto needConfirm = [&]() {
    if (!cmd.getBool("confirm", false)) {
      ok = false;
      error = "destructive command requires confirm:true";
      return false;
    }
    return true;
  };
  double num = 0;
  int id = 0;

  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (name == "play") { playing_ = true; modelUpdated = true; }
    else if (name == "stop") { playing_ = false; modelUpdated = true; }
    else if (name == "trigger_pad") {
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16) { ok = false; error = "pad must be 1-16"; }
      else { selectedPad_ = static_cast<int>(num); modelUpdated = true; }
    } else if (name == "set_bpm") {
      if (!finiteNumber(cmd, "bpm", num) || num < 20 || num > 300) { ok = false; error = "bpm must be 20-300"; }
      else { bpm_ = num; modelUpdated = true; }
    } else if (name == "select_sequence") {
      if (!finiteNumber(cmd, "sequence", num) || num < 1 || num > 128) { ok = false; error = "sequence must be 1-128"; }
      else { sequence_ = static_cast<int>(num); modelUpdated = true; }
    } else if (name == "select_track") {
      if (!finiteNumber(cmd, "track", num) || num < 1 || num > 16) { ok = false; error = "track must be 1-16"; }
      else { selectedTrack_ = static_cast<int>(num); modelUpdated = true; }
    } else if (name == "select_pad") {
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16) { ok = false; error = "pad must be 1-16"; }
      else { selectedPad_ = static_cast<int>(num); modelUpdated = true; }
    } else if (name == "set_parameter") {
      std::string param = cmd.getString("name", "");
      const Json* value = cmd.find("value");
      if (param == "overlay.badge" && value && value->isBool()) {
        // The one harmless mod-side toggle: applied for real.
        badge_ = value->boolean;
        modelUpdated = true;
        applied = true;
        reason = "mod-side setting applied";
      } else if (param.empty() || !value) { ok = false; error = "set_parameter needs name and value"; }
      else modelUpdated = true;  // recorded in model only, see reason
    } else if (name == "set_track_volume" || name == "set_mute" || name == "set_solo") {
      if (!finiteNumber(cmd, "track", num)) { ok = false; error = "track required"; }
      else {
        id = static_cast<int>(num);
        TrackState* t = nullptr;
        for (auto& x : tracks_) if (x.id == id) t = &x;
        if (!t) { ok = false; error = "unknown track"; }
        else if (name == "set_track_volume") {
          if (!finiteNumber(cmd, "volume", num)) { ok = false; error = "volume required"; }
          else { t->volume = clamp01(num); modelUpdated = true; }
        } else if (name == "set_mute") { t->mute = cmd.getBool("mute", cmd.getBool("value", false)); modelUpdated = true; }
        else { t->solo = cmd.getBool("solo", cmd.getBool("value", false)); modelUpdated = true; }
      }
    } else if (name == "set_pad_volume") {
      double vol = 0;
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16 || !finiteNumber(cmd, "volume", vol)) {
        ok = false; error = "pad 1-16 and volume required";
      } else { pads_[static_cast<size_t>(num) - 1].volume = clamp01(vol); modelUpdated = true; }
    } else if (name == "set_knob_fx") {
      const Json* fx = cmd.find("fx");
      if (fx && fx->isObject()) knobFx_ = *fx;
      else if (cmd.has("name") && cmd.has("value")) knobFx_.set(cmd.getString("name"), *cmd.find("value"));
      else { ok = false; error = "set_knob_fx needs fx object or name/value"; }
      if (ok) modelUpdated = true;
    } else if (name == "set_metronome") {
      if (cmd.has("on")) metronomeOn_ = cmd.getBool("on", metronomeOn_);
      if (finiteNumber(cmd, "volume", num)) metronomeVolume_ = clamp01(num);
      if (finiteNumber(cmd, "countInBars", num)) {
        if (num < 0 || num > 2) { ok = false; error = "countInBars must be 0-2"; }
        else countInBars_ = static_cast<int>(num);
      }
      if (ok) modelUpdated = true;
    } else if (name == "assign_sample_to_pad") {
      if (needConfirm()) {
        double pad = 0;
        std::string sample = cmd.getString("sample", cmd.getString("path", ""));
        if (!finiteNumber(cmd, "pad", pad) || pad < 1 || pad > 16 || sample.empty()) {
          ok = false; error = "pad 1-16 and sample path required";
        } else {
          pads_[static_cast<size_t>(pad) - 1].sample = sample;
          modelUpdated = true;
        }
      }
    } else if (name == "load_project" || name == "save_project") {
      if (needConfirm()) {
        if (cmd.getString("path", "").empty() && name == "load_project") {
          ok = false; error = "path required";
        } else modelUpdated = true;
      }
    } else if (name == "set_routing") {
      const Json* r = cmd.find("routing");
      if (!r || !r->isObject()) { ok = false; error = "routing object required"; }
      else {
        // Loopback guard: never allow a routing that feeds the unit
        // output straight back into its own input.
        std::string dir = r->getString("direction", routing_.getString("direction"));
        bool guard = r->getBool("loopbackGuard", true);
        if (dir == "loopback" && guard) { ok = false; error = "loopback guard refused this routing"; }
        else { routing_ = *r; modelUpdated = true; }
      }
    } else {
      ok = false;
      error = "unknown command: " + name;
    }
  }

  if (logger)
    logger->info("command " + name + " ok=" + (ok ? "true" : "false") +
                 " applied=" + (applied ? "true" : "false") +
                 (error.empty() ? "" : " error=" + error));

  Json resp = Json::makeObject();
  resp.set("ok", Json::makeBool(ok));
  resp.set("command", Json::makeString(name));
  resp.set("applied", Json::makeBool(applied));
  resp.set("modelUpdated", Json::makeBool(modelUpdated));
  if (!ok) resp.set("error", Json::makeString(error));
  else resp.set("reason", Json::makeString(reason));
  resp.set("state", toJson());
  return resp;
}

}  // namespace wingman
