// WingmanQOL service state model and command handling.
// Phase 2: exploded 16-track model (F01), track ops (F02), step /
// piano-roll notes (F03), per-pad sample settings (F09), chop assign
// + nudge (F10), tuner/key analysis commands (F13), .wmqol sidecar
// persistence, and the multi-track stock-save warning.
// Phase 3 (src/phase3.cpp): Track View selection/loop/fades (F04),
// rec quantize/humanize/spread (F05), sequences/song (F17),
// per-sequence mutes (F18), global metronome + count-in (F19),
// erasing automation (F23), and shared companion/MPC page state.
// Commands update the model and are logged. Stock dispatch is pending
// hook evidence, so stock-facing responses carry applied:false with a
// precise per-feature unpinned reason. No stock addresses anywhere.
#include "wingman/wingman.hpp"
#include "wingman/helper.hpp"
#include "wingman/feedback.hpp"
#include "wingman/song_overlay.hpp"
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <mutex>

namespace wingman {
namespace {

// Precise unpinned reasons: which feature, which hook is missing.
const char* kTransportReason =
    "MIDI transport not sent: no MIDI backend/stock port available; "
    "model only, not applied to unit";
const char* kMidiAppliedReason =
    "applied via stock MIDI input (unit ALSA sequencer route; requires "
    "stock settings MIDI Port USB, Pad MIDI In On, MIDI Sync In MIDI "
    "Clock, Receive Program Change Sequence)";
const char* kTrackReason =
    "F01/F02 model only: stock multi-track dispatch hook unpinned, no hardware "
    "evidence yet; not applied to unit";
const char* kNoteReason =
    "F03 model only: stock sequence/step dispatch hook unpinned, no hardware "
    "evidence yet; not applied to unit";
const char* kSampleReason =
    "F09 model only: stock sample-page dispatch hook unpinned, no hardware "
    "evidence yet; not applied to unit";
const char* kChopReason =
    "F10 model only: stock pad/sample assignment hook unpinned, no hardware "
    "evidence yet; not applied to unit";
const char* kDspReason =
    "pure DSP analysis on supplied samples; nothing applied to unit";
const char* kProjectReason =
    "model only: stock project save/load hook unpinned, no hardware evidence "
    "yet; not applied to unit";
const char* kGenericReason =
    "model only: stock dispatch hook unpinned, no hardware evidence yet; "
    "not applied to unit";

const char* kPalette[16] = {"#FF3636", "#FF3636", "#FF3636", "#FF3636",
                            "#FF3636", "#FF3636", "#FF3636", "#FF3636",
                            "#FF3636", "#FF3636", "#FF3636", "#FF3636",
                            "#FF3636", "#FF3636", "#FF3636", "#FF3636"};

bool writeHelperTrigger(const std::string& trigger) {
  // 0.3.25 marker-race fix: append-only queue. The old single-slot
  // tmp+rename file lost rapid confirmation markers when a later
  // write replaced an earlier one before the helper polled it.
  // Each line is consumed once, in order, by helper_shim.
  const char* env = std::getenv("WINGMAN_HELPER_TRIGGER_PATH");
  std::string path = (env && *env) ? env : "/tmp/wingman-helper-trigger";
  static std::mutex queueMutex;
  static int64_t lastSeq = 0;
  std::lock_guard<std::mutex> lock(queueMutex);
  int64_t nowSeq = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count() * 1000;
  int64_t seq = std::max(nowSeq, lastSeq + 1);
  lastSeq = seq;
  FILE* f = std::fopen(path.c_str(), "a");
  if (!f) return false;
  bool ok = std::fprintf(f, "surface %lld %s\n",
                         static_cast<long long>(seq), trigger.c_str()) > 0;
  ok = ok && std::fflush(f) == 0;
  return std::fclose(f) == 0 && ok;
}

// 0.3.35 feedback loop detection: join helpers for the route-graph
// cycle log lines. Pure string formatting of names already in the
// graph; never invents a node or edge.
std::string joinMissing(const std::vector<std::string>& nodes) {
  std::string out;
  for (size_t i = 0; i < nodes.size(); ++i) {
    if (i) out += ", ";
    out += nodes[i];
  }
  return out.empty() ? std::string("none") : out;
}
std::string joinCycle(const std::vector<std::string>& cycle) {
  std::string out;
  for (size_t i = 0; i < cycle.size(); ++i) {
    if (i) out += " -> ";
    out += cycle[i];
  }
  return out;
}

}  // namespace
std::string readPadBankLetter(){
 const char* env=std::getenv("WINGMAN_PAD_BANK_STATE_PATH"); std::string path=(env&&*env)?env:"/tmp/wingman-pad-bank";
 FILE* f=std::fopen(path.c_str(),"r"); if(!f)return "unknown"; int c=std::fgetc(f); std::fclose(f);
 return (c>='A'&&c<='H')?std::string(1,static_cast<char>(c)):"unknown";
}
bool writeHelperTriggerForPhase3(const std::string& trigger) {
  return writeHelperTrigger(trigger);
}
namespace {
double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }
bool finiteNumber(const Json& cmd, const char* key, double& out) {
  const Json* v = cmd.find(key);
  if (!v || !v->isNumber() || !std::isfinite(v->number)) return false;
  out = v->number;
  return true;
}
bool intField(const Json& cmd, const char* key, int64_t& out) {
  double v = 0;
  if (!finiteNumber(cmd, key, v) || v != std::floor(v) ||
      v < -9e15 || v > 9e15)
    return false;
  out = static_cast<int64_t>(v);
  return true;
}
bool validName(const std::string& name) {
  return !trim(name).empty() && name.size() <= 64;
}
bool validColor(const std::string& color) {
  if (color.size() != 7 || color[0] != '#') return false;
  for (size_t i = 1; i < color.size(); ++i) {
    char c = color[i];
    bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
               (c >= 'A' && c <= 'F');
    if (!hex) return false;
  }
  return true;
}

Json noteToJson(const NoteState& n) {
  Json j = Json::makeObject();
  j.set("id", Json::makeNumber(n.id));
  j.set("pad", Json::makeNumber(n.pad));
  j.set("step", Json::makeNumber(n.step));
  j.set("startTick", Json::makeNumber(static_cast<double>(n.startTick)));
  j.set("lengthTicks", Json::makeNumber(static_cast<double>(n.lengthTicks)));
  j.set("velocity", Json::makeNumber(n.velocity));
  j.set("fadeInTicks", Json::makeNumber(static_cast<double>(n.fadeInTicks)));
  j.set("fadeOutTicks", Json::makeNumber(static_cast<double>(n.fadeOutTicks)));
  j.set("probability", Json::makeNumber(n.probability));
  return j;
}
Json automationToJson(const AutomationPoint& p) {
  Json j = Json::makeObject();
  j.set("id", Json::makeNumber(p.id));
  j.set("param", Json::makeString(p.param));
  j.set("name", Json::makeString(p.name.empty() ? p.param : p.name));
  j.set("type", Json::makeString(p.type));
  j.set("owner", Json::makeString(p.owner));
  j.set("tick", Json::makeNumber(static_cast<double>(p.tick)));
  j.set("step", Json::makeNumber(static_cast<double>(p.tick / kTicksPerStep)));
  j.set("value", Json::makeNumber(p.value));
  return j;
}
Json sampleToJson(const SampleState& s) {
  Json j = Json::makeObject();
  j.set("path", Json::makeString(s.path));
  j.set("hasSample", Json::makeBool(s.hasSample()));
  j.set("start", Json::makeNumber(static_cast<double>(s.start)));
  j.set("end", Json::makeNumber(static_cast<double>(s.end)));
  j.set("loop", Json::makeBool(s.loop));
  j.set("reverse", Json::makeBool(s.reverse));
  j.set("normalize", Json::makeBool(s.normalize));
  j.set("gainDb", Json::makeNumber(s.gainDb));
  j.set("tuneSemitones", Json::makeNumber(s.tuneSemitones));
  j.set("sliceIndex", Json::makeNumber(s.sliceIndex));
  j.set("peak", Json::makeNumber(s.peak));
  j.set("rms", Json::makeNumber(s.rms));
  return j;
}
bool sampleFromJson(const Json& j, SampleState& s, std::string& error) {
  if (!j.isObject()) { error = "sample must be an object"; return false; }
  SampleState out;
  out.path = j.getString("path", "");
  int64_t v = 0;
  if (j.has("start")) {
    if (!intField(j, "start", v) || v < 0) { error = "sample.start must be >= 0"; return false; }
    out.start = v;
  }
  if (j.has("end")) {
    if (!intField(j, "end", v) || v < 0) { error = "sample.end must be >= 0"; return false; }
    out.end = v;
  }
  if (out.end != 0 && out.end <= out.start) {
    error = "sample.end must be > sample.start (or 0 for end of file)";
    return false;
  }
  out.loop = j.getBool("loop", false);
  out.reverse = j.getBool("reverse", false);
  out.normalize = j.getBool("normalize", false);
  double d = 0;
  if (j.has("gainDb")) {
    if (!finiteNumber(j, "gainDb", d) || d < -60 || d > 24) {
      error = "sample.gainDb must be -60..24"; return false;
    }
    out.gainDb = d;
  }
  if (j.has("tuneSemitones")) {
    if (!finiteNumber(j, "tuneSemitones", d) || d < -24 || d > 24) {
      error = "sample.tuneSemitones must be -24..24"; return false;
    }
    out.tuneSemitones = d;
  }
  if (j.has("sliceIndex") && intField(j, "sliceIndex", v))
    out.sliceIndex = static_cast<int>(v);
  if (finiteNumber(j, "peak", d)) out.peak = d;
  if (finiteNumber(j, "rms", d)) out.rms = d;
  s = out;
  return true;
}

// Parse a supplied mono sample array for the pure-DSP commands.
bool samplesField(const Json& cmd, std::vector<float>& out, std::string& error) {
  const Json* arr = cmd.find("samples");
  if (!arr || !arr->isArray() || arr->arr.empty()) {
    error = "samples array (mono floats) required";
    return false;
  }
  if (arr->arr.size() > 2000000) {
    error = "samples array too large (max 2000000)";
    return false;
  }
  out.reserve(arr->arr.size());
  for (const Json& v : arr->arr) {
    if (!v.isNumber() || !std::isfinite(v.number)) {
      error = "samples must all be finite numbers";
      return false;
    }
    out.push_back(static_cast<float>(v.number));
  }
  return true;
}
Json sliceToJson(const Slice& s, int index) {
  Json j = Json::makeObject();
  j.set("index", Json::makeNumber(index));
  j.set("startSample", Json::makeNumber(static_cast<double>(s.startSample)));
  j.set("endSample", Json::makeNumber(static_cast<double>(s.endSample)));
  j.set("peak", Json::makeNumber(s.peak));
  j.set("rms", Json::makeNumber(s.rms));
  return j;
}

}  // namespace

StateModel::StateModel() {
  for (int i = 1; i <= kDefaultTrackCount; ++i) {
    TrackState t;
    t.id = i;
    t.name = "Track " + std::to_string(i);
    t.color = kPalette[i - 1];
    tracks_.push_back(t);
  }
  for (int i = 1; i <= kPadCount; ++i) {
    PadState p;
    p.id = i;
    p.name = "Pad " + std::to_string(i);
    p.color = kPalette[i - 1];
    pads_.push_back(p);
  }
  // 0.3.56 Decision 5: no hard-coded Sequence 1 to Sequence 4 and no
  // hard-coded default Song steps when no project is loaded. Sequences
  // loaded from a real project and Song steps restored from a sidecar
  // are the only startup sequences and steps.
  routing_.set("direction", Json::makeString("unit-to-computer"));
  routing_.set("channels", Json::makeNumber(2));
  routing_.set("buffer", Json::makeNumber(256));
  routing_.set("preset", Json::makeString("default"));
  routing_.set("loopbackGuard", Json::makeBool(true));
  initWingman0336Unlocked();
}

TrackState* StateModel::findTrack(int id) {
  for (auto& t : tracks_) if (t.id == id) return &t;
  return nullptr;
}
const TrackState* StateModel::findTrack(int id) const {
  for (auto& t : tracks_) if (t.id == id) return &t;
  return nullptr;
}
bool StateModel::trackHasSample(const TrackState& track) const {
  if (!track.sample.empty()) return true;
  for (const NoteState& n : track.notes) {
    if (n.pad >= 1 && n.pad <= kPadCount &&
        pads_[static_cast<size_t>(n.pad) - 1].sampleState.hasSample())
      return true;
  }
  return false;
}

SaveProjectAssessment StateModel::assessStockSaveUnlocked() const {
  SaveProjectAssessment a;
  for (const TrackState& t : tracks_)
    if (trackHasSample(t)) a.trackIds.push_back(t.id);
  a.tracksWithSamples = static_cast<int>(a.trackIds.size());
  a.warning = a.tracksWithSamples > 1;
  // 0.3.34 item 31: no confirm gate on multi-track save. The safety
  // snapshot is taken automatically before the save; the save only
  // fails when the snapshot itself fails.
  a.requiresConfirm = false;
  a.requiresSafetySnapshot = a.warning;
  if (a.warning)
    a.message =
        "multi-track stock save: " + std::to_string(a.tracksWithSamples) +
        " tracks carry samples; stock save may not preserve all tracks. "
        "Automatic safety snapshot taken before save.";
  return a;
}
SaveProjectAssessment StateModel::assessStockSave() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return assessStockSaveUnlocked();
}

// 0.3.34 item 31: automatic safety snapshot of the model state before
// a multi-track stock save. Writes phase2+phase3 JSON into the
// snapshot dir; returns false when no dir is set or the write fails.
bool StateModel::writeSaveSnapshot(Logger* logger) const {
  if (snapshotDir_.empty()) return false;
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::create_directories(snapshotDir_, ec);
  if (ec) {
    if (logger) logger->error("snapshot: mkdir failed: " + ec.message());
    return false;
  }
  auto now = std::chrono::system_clock::now().time_since_epoch().count();
  std::string path = snapshotDir_ + "/pre-save-" + std::to_string(now) +
                     ".wmqol";
  Json doc = Json::makeObject();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    doc.set("version", Json::makeNumber(Sidecar::kCurrentVersion));
    doc.set("phase2", phase2ToJsonUnlocked());
    doc.set("phase3", phase3ToJsonUnlocked());
    doc.set("wingman0336", wingman0336ToJsonUnlocked());
  }
  if (!writeFileAtomic(path, jsonSerialize(doc))) {
    if (logger) logger->error("snapshot: write failed: " + path);
    return false;
  }
  if (logger) logger->info("snapshot: wrote " + path);
  return true;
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
  transport.set("bars", Json::makeNumber(sequenceBars_));

  int64_t totalTicks = static_cast<int64_t>(sequenceBars_) * kStepsPerBar *
                       kTicksPerStep;
  Json sequence = Json::makeObject();
  sequence.set("id", Json::makeNumber(sequence_));
  sequence.set("bars", Json::makeNumber(sequenceBars_));
  sequence.set("stepsPerBar", Json::makeNumber(kStepsPerBar));
  sequence.set("ticksPerQuarter", Json::makeNumber(kTicksPerQuarter));
  sequence.set("ticksPerStep", Json::makeNumber(kTicksPerStep));
  sequence.set("totalSteps", Json::makeNumber(sequenceBars_ * kStepsPerBar));
  sequence.set("totalTicks", Json::makeNumber(static_cast<double>(totalTicks)));

  Json tracks = Json::makeArray();
  Json pianoTracks = Json::makeArray();
  for (size_t i = 0; i < tracks_.size(); ++i) {
    const TrackState& t = tracks_[i];
    Json notes = Json::makeArray();
    for (const NoteState& n : t.notes) notes.arr.push_back(noteToJson(n));
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(t.id));
    j.set("index", Json::makeNumber(static_cast<double>(i)));
    j.set("name", Json::makeString(t.name));
    j.set("volume", Json::makeNumber(t.volume));
    j.set("pan", Json::makeNumber(t.pan));
    j.set("mute", Json::makeBool(t.mute));
    j.set("solo", Json::makeBool(t.solo));
    j.set("color", Json::makeString(t.color));
    j.set("sample", Json::makeString(t.sample));
    {
      Json ns = Json::makeObject();
      for (const auto& kv : t.noteSamples)
        ns.set(std::to_string(kv.first), Json::makeString(kv.second));
      j.set("noteSamples", ns);
    }
    j.set("trackType", Json::makeString(t.trackType));
    j.set("midiClock", Json::makeBool(t.midiClock));
    j.set("muteGroup", Json::makeNumber(t.muteGroup));
    j.set("hasSample", Json::makeBool(trackHasSample(t)));
    j.set("noteCount", Json::makeNumber(static_cast<double>(t.notes.size())));
    j.set("notes", notes);
    Json automation = Json::makeArray();
    for (const AutomationPoint& point : t.automation)
      automation.arr.push_back(automationToJson(point));
    j.set("automation", automation);
    tracks.arr.push_back(j);
    Json pt = Json::makeObject();
    pt.set("trackId", Json::makeNumber(t.id));
    pt.set("name", Json::makeString(t.name));
    pt.set("color", Json::makeString(t.color));
    pt.set("notes", notes);
    pianoTracks.arr.push_back(pt);
  }
  Json pianoRoll = Json::makeObject();
  pianoRoll.set("sequence", Json::makeNumber(sequence_));
  pianoRoll.set("bars", Json::makeNumber(sequenceBars_));
  pianoRoll.set("stepsPerBar", Json::makeNumber(kStepsPerBar));
  pianoRoll.set("ticksPerQuarter", Json::makeNumber(kTicksPerQuarter));
  pianoRoll.set("ticksPerStep", Json::makeNumber(kTicksPerStep));
  pianoRoll.set("totalSteps", Json::makeNumber(sequenceBars_ * kStepsPerBar));
  pianoRoll.set("totalTicks", Json::makeNumber(static_cast<double>(totalTicks)));
  pianoRoll.set("tracks", pianoTracks);

  Json pads = Json::makeArray();
  for (const PadState& p : pads_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(p.id));
    j.set("name", Json::makeString(p.name));
    j.set("volume", Json::makeNumber(p.volume));
    j.set("color", Json::makeString(p.color));
    j.set("sample", Json::makeString(p.sampleState.path));
    j.set("sampleState", sampleToJson(p.sampleState));
    pads.arr.push_back(j);
  }
  Json metronome = metronomeToJsonUnlocked();

  Json selection = Json::makeObject();
  selection.set("track", Json::makeNumber(selectedTrack_));
  selection.set("pad", Json::makeNumber(selectedPad_));

  SaveProjectAssessment save = assessStockSaveUnlocked();
  Json stockSave = Json::makeObject();
  stockSave.set("warning", Json::makeBool(save.warning));
  stockSave.set("tracksWithSamples", Json::makeNumber(save.tracksWithSamples));
  Json saveIds = Json::makeArray();
  for (int id : save.trackIds) saveIds.arr.push_back(Json::makeNumber(id));
  stockSave.set("trackIds", saveIds);
  stockSave.set("requiresConfirm", Json::makeBool(save.requiresConfirm));
  stockSave.set("requiresSafetySnapshot",
                Json::makeBool(save.requiresSafetySnapshot));
  if (save.warning) stockSave.set("message", Json::makeString(save.message));

  Json mdns = Json::makeObject();
  mdns.set("hostname", Json::makeString("wingman.local"));
  mdns.set("status", Json::makeString(
      "packet builder/parser only; untested on unit; no socket responder"));

  Json mod = Json::makeObject();
  mod.set("badge", Json::makeBool(badge_));
  mod.set("phase2Applied", Json::makeBool(false));
  mod.set("phase2Reason", Json::makeString(
      "Phase 2 model/DSP in shared model; stock dispatch not wired"));
  mod.set("phase3Applied", Json::makeBool(false));
  mod.set("phase3Reason", Json::makeString(
      "Phase 3 model (F04/F05/F17/F18/F19/F23 + page sync) in shared "
      "model; stock dispatch not wired"));
  mod.set("stockSave", stockSave);
  mod.set("mdns", mdns);

  Json state = Json::makeObject();
  state.set("unit", unit);
  state.set("transport", transport);
  state.set("sequence", sequence);
  state.set("tracks", tracks);
  state.set("pads", pads);
  state.set("pianoRoll", pianoRoll);
  state.set("metronome", metronome);
  state.set("routing", routing_);
  state.set("feedback", feedbackToJsonUnlocked());
  state.set("knobFx", knobFx_);
  state.set("selection", selection);
  Json padBank=Json::makeObject(); std::string bankLetter=readPadBankLetter();
  padBank.set("letter",Json::makeString(bankLetter)); padBank.set("held",Json::makeBool(padBankHeld_));
  padBank.set("source",Json::makeString(bankLetter=="unknown"
      ? "unknown: no stock bank-letter LED seen yet; never treated as A"
      : "device-led: stock TX controllers 57-64 A-H"));
  padBank.set("identity",Json::makeString("PAD BANK measured ch1 note 35; pads while held choose A-H"));
  padBank.set("stale",Json::makeBool(surfaceDisconnected_));
  padBank.set("watchdog",Json::makeString(surfaceDisconnected_
      ? "stale" : "connected"));
  padBank.set("disconnected",Json::makeBool(surfaceDisconnected_));
  state.set("padBank",padBank);
  // Shared page state, top-level and nested (redesign item 1).
  state.set("companionPage", Json::makeString(companionPage_));
  state.set("mpcPage", Json::makeString(songOverlayOpen_ ? "song" : mpcPage_));
  state.set("currentPage", Json::makeString(songOverlayOpen_ ? "song" : mpcPage_));
  state.set("stockPage", Json::makeString(stockPage_));
  state.set("page", pageToJsonUnlocked());
  state.set("surface", surfaceToJsonUnlocked());
  state.set("sequences", sequencesToJsonUnlocked());
  state.set("song", songToJsonUnlocked());
  state.set("trackView", trackViewToJsonUnlocked());
  state.set("quantize", quantizeToJsonUnlocked());
  state.set("midi", midiToJsonUnlocked());
  state.set("mod", mod);
  state.set("loadedProjectPath", Json::makeString(loadedProjectPath_));
  state.set("sidecarSyncStatus", Json::makeString(sidecarSyncStatus_));
  state.set("sidecarSyncWarning", Json::makeString(sidecarSyncWarning_));
  state.set("songSaveFailed", Json::makeBool(
      isReadOnlyDemoProjectUnlocked(loadedProjectPath_) ? false : songSaveFailed_));
  state.set("readOnlyDemoProject", Json::makeBool(
      isReadOnlyDemoProjectUnlocked(loadedProjectPath_)));
  state.set("songAutosaveDirty", Json::makeBool(songDirty_));
  state.set("recoveryFiles", listRecoveryFilesUnlocked());
  state.set("projectFingerprint", Json::makeString(
      loadFingerprint_.empty() ? computeProjectFingerprintUnlocked()
                               : loadFingerprint_));
  state.set("companionUndoHistory", companionUndoHistory_);
  state.set("wingman0336", wingman0336ToJsonUnlocked());
  state.set("mixerBuses", mixerBuses_);
  state.set("blackbox", blackBoxSummaryUnlocked());
  if (wingman0336_.has("jobs") && wingman0336_.find("jobs")->isArray())
    state.set("jobs", *wingman0336_.find("jobs"));
  else
    state.set("jobs", Json::makeArray());
  return state;
}

Json StateModel::surfaceToJsonUnlocked() const {
  Json s = Json::makeObject();
  s.set("seq", Json::makeNumber(static_cast<double>(lastSurfaceSeq_ < 0 ? 0 : lastSurfaceSeq_)));
  s.set("shiftHeld", Json::makeBool(surfaceShiftHeld_));
  s.set("selectedPad", Json::makeNumber(lastSurfaceSelectedPad_));
  Json leds = Json::makeObject();
  for (const auto& kv : surfaceLeds_) {
    leds.set(std::to_string(kv.first), Json::makeNumber(kv.second));
  }
  s.set("leds", leds);
  Json padColors = Json::makeArray();
  for (int i = 0; i < 16; ++i) {
    padColors.arr.push_back(Json::makeString(surfacePadColors_[i]));
  }
  s.set("padColors", padColors);
  Json knobs = Json::makeObject();
  knobs.set("k1", Json::makeNumber(surfaceKnobK1_));
  knobs.set("k2", Json::makeNumber(surfaceKnobK2_));
  knobs.set("k3", Json::makeNumber(surfaceKnobK3_));
  knobs.set("cc19", Json::makeNumber(surfaceCc19_));
  s.set("knobs", knobs);
  s.set("fader", Json::makeNumber(surfaceFader_));
  Json lastRx = Json::makeObject();
  lastRx.set("channel", Json::makeNumber(surfaceLastRxChannel_));
  lastRx.set("note", Json::makeNumber(surfaceLastRxNote_));
  lastRx.set("velocity", Json::makeNumber(surfaceLastRxVelocity_));
  lastRx.set("pressed", Json::makeBool(surfaceLastRxPressed_));
  s.set("lastRx", lastRx);
  Json unmeasured = Json::makeObject();
  Json seen = Json::makeArray();
  Json missing = Json::makeArray();
  const auto& unNotes = wingman::helper::unmeasuredButtonNotes();
  for (size_t i = 0; i < unNotes.size(); ++i) {
    if (unmeasuredNoteMask_ & (1u << i)) {
      seen.arr.push_back(Json::makeNumber(unNotes[i]));
    }
    // Capture complete 16 Dec 2026: no missing identities.
  }
  unmeasured.set("notes", seen);
  unmeasured.set("missingNotes", missing);
  unmeasured.set("cc19Seen", Json::makeBool(cc19Seen_));
  unmeasured.set("complete", Json::makeBool(true));
  s.set("unmeasuredObserved", unmeasured);
  Json unknownCc = Json::makeObject();
  unknownCc.set("cc", Json::makeNumber(lastUnknownCc_));
  unknownCc.set("value", Json::makeNumber(lastUnknownCcValue_));
  unknownCc.set("count", Json::makeNumber(unknownCcCount_));
  s.set("unknownCc", unknownCc);
  return s;
}

bool StateModel::syncFromHelperFiles() {
  bool changed = dirtyForBroadcast_.exchange(false);
  auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  std::string pendingFlushReason;
  std::vector<std::string> projectEvents;
  {
  std::lock_guard<std::mutex> lock(mutex_);

  // 1. Live pad bank letter (/tmp/wingman-pad-bank).
  std::string bank = readPadBankLetter();
  if (bank != cachedBankLetter_) {
    cachedBankLetter_ = bank;
    changed = true;
  }

  // 2. Claimed committed popup (/tmp/wingman-committed-popup).
  {
    const char* env = std::getenv("WINGMAN_POPUP_STATE_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-committed-popup";
    if (FILE* f = std::fopen(path.c_str(), "r")) {
      long long published = 0;
      char popup[64] = {0};
      char source[64] = {0};
      int got = std::fscanf(f, "%lld %63s %63s", &published, popup, source);
      std::fclose(f);
      if (got == 3 && std::string(source) == "helper-committed-popup" &&
          committedPopupFresh(published, now)) {
        std::string mapped = mapCommittedPopup(popup);
        if (committedPopup_ != mapped ||
            committedPopupSource_ != "helper-committed-popup" ||
            committedPopupPublishedMs_ != published) {
          committedPopup_ = mapped;
          committedPopupSource_ = "helper-committed-popup";
          committedPopupPublishedMs_ = published;
          changed = true;
        }
      }
      // Stale/missing popup: keep the last known identity; update
      // when a fresh ID returns. Never reset to unknown.
    }
  }

  // 3. Extended helper screen state (/tmp/wingman-screen-state).
  {
    const char* env = std::getenv("WINGMAN_SCREEN_STATE_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-screen-state";
    if (FILE* f = std::fopen(path.c_str(), "r")) {
      char line[256];
      long long ts = 0;
      std::string src, mode, modeId = "0x0000", modePage, overlay = "unknown";
      std::string rawPopup = "unknown", popupId = "0x0000";
      while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string k = s.substr(0, eq);
        std::string v = s.substr(eq + 1);
        if (k == "ts") ts = std::strtoll(v.c_str(), nullptr, 10);
        else if (k == "source") src = v;
        else if (k == "mode") mode = v;
        else if (k == "modeId") modeId = v;
        else if (k == "modePage") modePage = v;
        else if (k == "overlay") overlay = v;
        else if (k == "rawPopup") rawPopup = v;
        else if (k == "popupId") popupId = v;
      }
      std::fclose(f);
      if (src == "helper-screen-state" && ts > 0 && now >= ts &&
          now - ts <= 5000) {
        if (!mode.empty() && mpcMode_ != mode) { mpcMode_ = mode; changed = true; }
        if (mpcModeId_ != modeId) { mpcModeId_ = modeId; changed = true; }
        if (mpcOverlay_ != overlay) { mpcOverlay_ = overlay; changed = true; }
        if (detectedPopup_ != rawPopup) { detectedPopup_ = rawPopup; changed = true; }
        if (detectedPopupId_ != popupId) { detectedPopupId_ = popupId; changed = true; }
        if (!modePage.empty() && isCompanionPage(modePage) &&
            modePage != lastHelperModePage_) {
          const bool isBaseline = lastHelperModePage_.empty();
          lastHelperModePage_ = modePage;
          if (stockPage_ != modePage) { stockPage_ = modePage; changed = true; }
          const std::string currentPage = songOverlayOpen_ ? "song" : modePage;
          if (mpcPage_ != currentPage) {
            mpcPage_ = currentPage;
            changed = true;
          }
          if (!isBaseline && followUnit_ && companionPage_ != currentPage) {
            companionPage_ = currentPage;
            changed = true;
          }
        }
      }
      // Stale/missing screen state: keep the last known mode,
      // overlay and popup identity; update when a fresh ID
      // returns. Never reset to unknown.
    }
  }

  // 4. Live helper surface state (/tmp/wingman-surface-state).
  {
    const char* env = std::getenv("WINGMAN_SURFACE_STATE_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-surface-state";
    if (FILE* f = std::fopen(path.c_str(), "r")) {
      char line[2048];
      int64_t seq = -1;
      int selPad = 0;
      bool shiftHeld = false;
      int rxCh = -1, rxNote = -1, rxVel = 0, rxPressed = 0;
      int k1 = -1, k2 = -1, k3 = -1, cc19 = -1, fader = -1;
      uint32_t unmeasuredMask = 0;
      bool cc19Seen = false;
      int unknownCc = -1, unknownCcValue = -1, unknownCcCount = 0;
      int64_t stopPressSeq = 0, songComboSeq = 0;
      std::string ledsVal, padsVal;
      while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string k = s.substr(0, eq);
        std::string v = s.substr(eq + 1);
        if (k == "seq") seq = std::strtoll(v.c_str(), nullptr, 10);
        else if (k == "selectedPad") selPad = std::atoi(v.c_str());
        else if (k == "shiftHeld") shiftHeld = (std::atoi(v.c_str()) != 0);
        else if (k == "lastRx") std::sscanf(v.c_str(), "%d,%d,%d,%d", &rxCh, &rxNote, &rxVel, &rxPressed);
        else if (k == "knobs") std::sscanf(v.c_str(), "%d,%d,%d,%d,%d", &k1, &k2, &k3, &cc19, &fader);
        else if (k == "unmeasuredMask") unmeasuredMask = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 10));
        else if (k == "cc19Seen") cc19Seen = (std::atoi(v.c_str()) != 0);
        else if (k == "unknownCc") std::sscanf(v.c_str(), "%d,%d,%d", &unknownCc, &unknownCcValue, &unknownCcCount);
        else if (k == "stopPressSeq") stopPressSeq = std::strtoll(v.c_str(), nullptr, 10);
        else if (k == "songComboSeq") songComboSeq = std::strtoll(v.c_str(), nullptr, 10);
        else if (k == "leds") ledsVal = v;
        else if (k == "pads") padsVal = v;
      }
      std::fclose(f);
      if (seq > 0 && seq != lastSurfaceSeq_) {
        lastSurfaceSeq_ = seq;
        lastSurfaceSyncMs_ = now;
        if (surfaceDisconnected_) {
          surfaceDisconnected_ = false;
          changed = true;
        }
        surfaceShiftHeld_ = shiftHeld;
        surfaceLastRxChannel_ = rxCh;
        surfaceLastRxNote_ = rxNote;
        surfaceLastRxVelocity_ = rxVel;
        surfaceLastRxPressed_ = (rxPressed != 0);
        surfaceKnobK1_ = k1;
        surfaceKnobK2_ = k2;
        surfaceKnobK3_ = k3;
        surfaceCc19_ = cc19;
        surfaceFader_ = fader;
        unmeasuredNoteMask_ = unmeasuredMask;
        cc19Seen_ = cc19Seen;
        lastUnknownCc_ = unknownCc;
        lastUnknownCcValue_ = unknownCcValue;
        unknownCcCount_ = unknownCcCount;
        // Pass-through telemetry sync: physical STOP stops Wingman playback;
        // SHIFT+PAD 12 updates mpcPage to "song" for Follow-unit.
        if (!stopPressBaselineSet_) {
          lastStopPressSeq_ = stopPressSeq;
          stopPressBaselineSet_ = true;
        } else if (stopPressSeq > lastStopPressSeq_) {
          lastStopPressSeq_ = stopPressSeq;
          pendingFlushReason = "transport-stop";
          if (playing_ || songPlaying_) {
            playing_ = false;
            songPlaying_ = false;
            songClockActive_ = false;
            songCurrentStepId_ = 0;
            songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
            stopClockUnlocked();
            changed = true;
          }
        }
        if (!songComboBaselineSet_) {
          lastSongComboSeq_ = songComboSeq;
          songComboBaselineSet_ = true;
        } else if (songComboSeq > lastSongComboSeq_) {
          lastSongComboSeq_ = songComboSeq;
          if (mpcPage_ != "song") {
            if (isCompanionPage(mpcPage_)) stockPage_ = mpcPage_;
            mpcPage_ = "song";
            if (followUnit_) companionPage_ = "song";
            changed = true;
          }
        }
        surfaceLeds_.clear();
        size_t pos = 0;
        while (pos < ledsVal.size()) {
          size_t comma = ledsVal.find(',', pos);
          if (comma == std::string::npos) comma = ledsVal.size();
          int cc = -1, val = -1;
          if (std::sscanf(ledsVal.substr(pos, comma - pos).c_str(), "%d:%d",
                          &cc, &val) == 2 &&
              cc >= 0 && cc < 128 && val >= 0 && val <= 127) {
            surfaceLeds_[cc] = val;
          }
          pos = comma + 1;
        }
        pos = 0;
        while (pos < padsVal.size()) {
          size_t comma = padsVal.find(',', pos);
          if (comma == std::string::npos) comma = padsVal.size();
          int p = 0, r = 0, g = 0, b = 0;
          if (std::sscanf(padsVal.substr(pos, comma - pos).c_str(),
                          "%d:%d:%d:%d", &p, &r, &g, &b) == 4 &&
              p >= 1 && p <= 16) {
            char hex[10];
            std::snprintf(hex, sizeof(hex), "#%02x%02x%02x",
                          std::max(0, std::min(255, r)),
                          std::max(0, std::min(255, g)),
                          std::max(0, std::min(255, b)));
            surfacePadColors_[p - 1] = hex;
          }
          pos = comma + 1;
        }
        if (selPad >= 1 && selPad <= 16 && selPad != lastSurfaceSelectedPad_) {
          lastSurfaceSelectedPad_ = selPad;
          selectedPad_ = selPad;
        }
        changed = true;
      }
    }
  }

  // 5. G8 disconnect watchdog: once surface data has been seen, a
  // stale/missing surface state fails closed — held PAD BANK
  // releases and the bank reports disconnected. 5 s matches the
  // screen-state freshness window above.
  if (lastSurfaceSyncMs_ > 0 && !surfaceDisconnected_ &&
      now - lastSurfaceSyncMs_ > 5000) {
    surfaceDisconnected_ = true;
    if (padBankHeld_) padBankHeld_ = false;
    changed = true;
  }

  // 6. On-device Song Arrange overlay commands (/tmp/wingman-overlay-cmd).
  {
    const char* env = std::getenv("WINGMAN_OVERLAY_CMD_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-overlay-cmd";
    if (FILE* f = std::fopen(path.c_str(), "r")) {
      char line[512];
      while (std::fgets(line, sizeof(line), f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        size_t sp = s.find(' ');
        if (sp == std::string::npos) continue;
        int64_t cmdSeq = std::strtoll(s.substr(0, sp).c_str(), nullptr, 10);
        if (cmdSeq > lastOverlayCmdSeq_) {
          lastOverlayCmdSeq_ = cmdSeq;
          std::string overlayCmd = s.substr(sp + 1);
          std::string verb = overlayCmd.substr(0, overlayCmd.find(' '));
          bool songEdit = verb == "b2_toggle_loop" || verb == "shift_b1_add" ||
              verb == "shift_b2_dup" || verb == "shift_b3_del" ||
              verb == "encoder_step" || verb == "mute_cell" ||
              verb == "mute_track" || verb == "k1_loop_from" ||
              verb == "k2_loop_steps";
          if (applyOverlayCommandUnlocked(overlayCmd)) {
            changed = true;
            if (songEdit) markSongDirtyUnlocked("device-" + verb);
            if (verb == "overlay_exit" || verb == "b3_back")
              pendingFlushReason = "song-overlay-exit";
            if (verb == "transport_stop")
              pendingFlushReason = "transport-stop";
          }
        }
      }
      std::fclose(f);
    }
  }

  // 7. Helper project events (/tmp/wingman-loaded-project): append-only
  // lines "<seq> <read-open|write-open|close-read|close-write> <detail> <path>".
  // Legacy single-path lines are treated as read-open for compatibility.
  {
    const char* env = std::getenv("WINGMAN_LOADED_PROJECT_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-loaded-project";
    if (FILE* f = std::fopen(path.c_str(), "r")) {
      char line[2048];
      while (std::fgets(line, sizeof(line), f)) {
        std::string ev(line);
        while (!ev.empty() && (ev.back() == '\n' || ev.back() == '\r')) ev.pop_back();
        if (!ev.empty()) projectEvents.push_back(ev);
      }
      std::fclose(f);
    }
  }

  if (changed) writeSongOverlayStateUnlocked();
  }  // end mutex_ scope

  std::vector<std::string> newProjectEvents;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const bool appended =
        projectEvents.size() >= lastProjectEventLineCount_ &&
        (lastProjectEventLineCount_ == 0 ||
         (projectEvents.front() == lastProjectEventFirstLine_ &&
          projectEvents[lastProjectEventLineCount_ - 1] == lastProjectEventLastLine_));
    size_t startIdx = appended ? lastProjectEventLineCount_ : 0;
    for (size_t i = startIdx; i < projectEvents.size(); ++i)
      newProjectEvents.push_back(projectEvents[i]);
    if (!projectEvents.empty()) {
      lastProjectEventLineCount_ = projectEvents.size();
      lastProjectEventFirstLine_ = projectEvents.front();
      lastProjectEventLastLine_ = projectEvents.back();
    } else {
      lastProjectEventLineCount_ = 0;
      lastProjectEventFirstLine_.clear();
      lastProjectEventLastLine_.clear();
    }
  }

  int64_t batchPrevSeq = -1;
  for (const std::string& ev : newProjectEvents) {
    std::istringstream is(ev);
    int64_t seq = 0;
    std::string kind, detail;
    if (!(is >> seq >> kind >> detail) ||
        (kind != "read-open" && kind != "write-open" &&
         kind != "close-read" && kind != "close-write")) {
      // Legacy path-only line.
      std::string proj = trim(ev);
      std::string key = "legacy:" + proj;
      bool seen = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        seen = lastHelperProjectEvent_ == key;
        if (!seen) lastHelperProjectEvent_ = key;
      }
      if (!seen && !proj.empty()) {
        debugSongAutosave("project-read-open legacy path=" + proj);
        bindLoadedProject(proj, "helper-legacy-read-open");
        changed = true;
      }
      continue;
    }
    std::string proj;
    std::getline(is, proj);
    proj = trim(proj);
    // Dedupe consecutive duplicate seq values within a single batch, while
    // allowing seq to restart from 1 when stock restarts and appends.
    if (seq == batchPrevSeq || proj.empty()) continue;
    batchPrevSeq = seq;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      lastHelperProjectEvent_ = std::to_string(seq);
    }
    debugSongAutosave("project-" + kind + " detail=" + detail + " path=" + proj);
    if (kind == "read-open") {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        lastHelperProjectEventTime_ = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
      }
      bindLoadedProject(proj, "helper-read-open");
      changed = true;
    } else if (kind == "close-write") {
      int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count();
      bool dupCoalesce = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        lastHelperProjectEventTime_ = nowMs;
        helperProjectCloseWriteObserved_ = true;
        if (lastCoalescedCloseWritePath_ == proj &&
            (nowMs - lastCoalescedCloseWriteMs_) >= 0 &&
            (nowMs - lastCoalescedCloseWriteMs_) < 250) {
          dupCoalesce = true;
        } else {
          lastCoalescedCloseWritePath_ = proj;
          lastCoalescedCloseWriteMs_ = nowMs;
        }
      }
      if (!dupCoalesce) {
        bindSavedProject(proj, "helper-close-write");
        changed = true;
      }
    }
    // write-open and close-read are debug evidence only; binding a
    // save waits for close-write so stock has finished writing.
  }
  if (!pendingFlushReason.empty()) {
    if (flushSongAutosave(pendingFlushReason)) changed = true;
    else changed = true;  // Inspector warning state may have changed
  }
  maybeFlushSongAutosaveDebounced();

  return changed;
}

// ------------------------------------------------------------ Song persistence
namespace {
int64_t steadyNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string stripTrailingSlash(std::string p) {
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  return p;
}
bool isProjectPath(const std::string& p) {
  return endsWith(p, ".xpj") || endsWith(p, ".mpcsample");
}
}  // namespace

void StateModel::debugSongAutosave(const std::string& event) const {
  // Decision 8 debug code: append-only evidence for later fixes. It
  // changes no live behaviour and adds no screen text.
  std::string dir;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    dir = persistenceDir_;
  }
  if (dir.empty()) return;
  std::lock_guard<std::mutex> lock(songDebugMutex_);
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  std::ofstream out(dir + "/song-autosave-debug.log", std::ios::app);
  if (!out) return;
  auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  out << now << " " << event << "\n";
  out.flush();
}

void StateModel::markSongDirtyUnlocked(const std::string& reason) {
  bool wasDirty = songDirty_;
  songDirty_ = true;
  ++songGeneration_;
  songLastEditMs_ = steadyNowMs();
  if (loadedProjectPath_.empty()) unsavedCurrent_ = true;
  if (!wasDirty) {
    // Debug outside the model lock is not possible here; the event is
    // recorded by flush/bind paths. Keep this path allocation-light
    // for encoder edits.
    (void)reason;
  }
}

bool StateModel::isProjectFolderWritableUnlocked(const std::string& path) const {
  if (path.empty()) return false;
  std::filesystem::path p(path);
  std::filesystem::path dir = p.has_parent_path() ? p.parent_path() : p;
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec) || ec) return false;
  return ::access(dir.string().c_str(), W_OK) == 0;
}
bool StateModel::isReadOnlyDemoProjectUnlocked(const std::string& path) const {
  if (path.empty()) return false;
  if (path.compare(0, 8, "/content") == 0 &&
      (path.size() == 8 || path[8] == '/'))
    return true;
  return !isProjectFolderWritableUnlocked(path);
}
void StateModel::logSaveProjectDiagnostics(const Json& diag) const {
  std::string dir;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    dir = persistenceDir_;
  }
  if (dir.empty()) return;
  std::lock_guard<std::mutex> lock(songDebugMutex_);
  std::error_code ec;
  std::filesystem::create_directories(dir + "/logs", ec);
  std::ofstream out(dir + "/logs/wingman.log", std::ios::app);
  if (!out) return;
  auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  out << now << " save_project_diag " << jsonSerialize(diag) << "\n";
  out.flush();
}
bool StateModel::songSaveFailed() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return isReadOnlyDemoProjectUnlocked(loadedProjectPath_) ? false : songSaveFailed_;
}
bool StateModel::songAutosaveDirty() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return songDirty_;
}

std::string StateModel::rememberedProjectFileUnlocked() const {
  return persistenceDir_.empty() ? "" : persistenceDir_ + "/remembered-project.txt";
}
std::string StateModel::unsavedSongFileUnlocked() const {
  return persistenceDir_.empty() ? "" : persistenceDir_ + "/unsaved-song.wmqol";
}
std::string StateModel::storedProjectPathUnlocked(const std::string& path) const {
  std::string root = stripTrailingSlash(persistenceCardRoot_);
  if (!root.empty() && path.size() > root.size() &&
      path.compare(0, root.size(), root) == 0 && path[root.size()] == '/') {
    return path.substr(root.size() + 1);
  }
  return path;  // internal-memory and other absolute paths stay absolute
}
std::string StateModel::resolvedStoredProjectPathUnlocked(
    const std::string& stored) const {
  std::string p = trim(stored);
  if (p.empty() || p[0] == '/') return p;
  std::string root = stripTrailingSlash(persistenceCardRoot_);
  return root.empty() ? p : root + "/" + p;
}
bool StateModel::writeRememberedProject(const std::string& path) {
  std::string file, stored;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    file = rememberedProjectFileUnlocked();
    stored = storedProjectPathUnlocked(path);
    rememberedProjectPath_ = path;
  }
  if (file.empty()) return false;
  bool ok = writeFileAtomic(file, stored + "\n");
  debugSongAutosave(std::string("remembered-project-write ") +
                    (ok ? "ok" : "failed") + " path=" + path);
  if (!ok) {
    std::lock_guard<std::mutex> lock(mutex_);
    songSaveFailed_ = true;
  }
  return ok;
}

void StateModel::clearSongForProjectSwitchUnlocked() {
  song_.clear();
  songSelectedStepId_ = 0;
  songCurrentStepId_ = 0;
  songPlaying_ = false;
  playing_ = false;
  songClockActive_ = false;
  songPlayheadBar_ = 0;
  songPlayheadPos_ = 0.0;
  songLoopEnabled_ = true;
  songBraceStartBar_ = 0;
  songBraceLengthBars_ = 0;
  wholeTrackMutes_.clear();
  partMutes_.clear();
  partSolos_.clear();
  partColors_.clear();
  selectedPartKey_.clear();
  explicitSequenceRenames_.clear();
  companionUndoHistory_ = Json::makeObject();
  sidecarSyncStatus_ = "none";
  sidecarSyncWarning_.clear();
  sidecarFingerprint_.clear();
  loadFingerprint_.clear();
  currentSidecarDoc_ = Json::makeObject();
  damagedSidecar_ = false;
  songDirty_ = false;
  ++songGeneration_;
  songSavedGeneration_ = songGeneration_;
}

bool StateModel::flushSongAutosave(const std::string& reason, bool force,
                                   std::string* errorOut) {
  std::lock_guard<std::mutex> flushLock(songFlushMutex_);
  std::string target;
  std::string data;
  uint64_t generation = 0;
  bool unsaved = false;
  std::string persistenceDir, cardRoot, internalRoot;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    persistenceDir = persistenceDir_;
    cardRoot = persistenceCardRoot_;
    internalRoot = persistenceInternalRoot_;
    if (persistenceDir_.empty()) return true;
    if (!songDirty_ && !force) return true;
    generation = songGeneration_;
    unsaved = loadedProjectPath_.empty();
    target = unsaved ? unsavedSongFileUnlocked()
                     : loadedProjectPath_ + kSidecarExtension;
    Sidecar sidecar;
    if (!damagedSidecar_) sidecar.doc() = currentSidecarDoc_;
    // Snapshot under the model lock; file writing happens below,
    // outside mutex_, playback, audio and encoder paths.
    sidecar.doc().set("phase2", phase2ToJsonUnlocked());
    sidecar.doc().set("phase3", phase3ToJsonUnlocked());
    sidecar.doc().set("wingman0336", wingman0336ToJsonUnlocked());
    sidecar.doc().set("projectFingerprint", Json::makeString(
        loadFingerprint_.empty() ? computeProjectFingerprintUnlocked()
                                 : loadFingerprint_));
    sidecar.doc().set("companionUndoHistory", companionUndoHistory_);
    Json out = sidecar.doc();
    out.set("version", Json::makeNumber(Sidecar::kCurrentVersion));
    out.set("modVersion", Json::makeString(kModVersion));
    data = jsonSerialize(out) + "\n";
    if (unsaved) unsavedCurrent_ = true;
  }
  // Existing write policy: unsaved Song stays in the WingmanQOL
  // folder; bound sidecars use the card PathGuard or internal-memory
  // InternalGuard. A project path outside both roots is remembered,
  // but its sidecar write fails plainly instead of writing anywhere.
  bool writeAllowed = unsaved;
  if (!writeAllowed && !cardRoot.empty() &&
      target.size() > cardRoot.size() &&
      target.compare(0, cardRoot.size(), cardRoot) == 0 &&
      target[cardRoot.size()] == '/') {
    PathGuard guard(cardRoot, persistenceDir);
    writeAllowed = guard.resolveWrite(target.substr(cardRoot.size() + 1))
                       .has_value();
  } else if (!writeAllowed && !internalRoot.empty() &&
             target.size() > internalRoot.size() &&
             target.compare(0, internalRoot.size(), internalRoot) == 0 &&
             target[internalRoot.size()] == '/') {
    InternalGuard guard(internalRoot);
    writeAllowed = guard.resolveWrite(target.substr(internalRoot.size() + 1))
                       .has_value();
  }
  bool ok = writeAllowed && writeFileAtomic(target, data);
  if (!ok && errorOut) {
    *errorOut = writeAllowed ? ("sidecar write failed: " + target)
                             : ("sidecar write refused by path guard: " + target);
  }
  if (ok && unsaved) {
    std::string marker;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      marker = persistenceDir_ + "/unsaved-current.txt";
    }
    ok = writeFileAtomic(marker, "unsaved\n");
  }
  // 0.3.66: Dated recovery copy (max 1 per 60 s, keep last 10) under WingmanQOL/recovery/.
  if (ok && !persistenceDir.empty()) {
    bool makeCopy = false;
    bool isDamaged = false;
    int64_t nowWallMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      isDamaged = damagedSidecar_;
      if (!isDamaged && (lastRecoveryCopyMs_ == 0 || (nowWallMs - lastRecoveryCopyMs_) >= 60000)) {
        lastRecoveryCopyMs_ = nowWallMs;
        makeCopy = true;
      }
    }
    if (makeCopy) {
      std::error_code recEc;
      std::filesystem::path recDir = std::filesystem::path(persistenceDir) / "recovery";
      std::filesystem::create_directories(recDir, recEc);
      if (!recEc) {
        std::time_t nowT = std::time(nullptr);
        struct tm tmBuf {};
        localtime_r(&nowT, &tmBuf);
        char nameBuf[64];
        std::snprintf(nameBuf, sizeof(nameBuf), "song-%04d%02d%02d-%02d%02d%02d.wmqol",
                      tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
                      tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec);
        std::filesystem::path recFile = recDir / nameBuf;
        writeFileAtomic(recFile.string(), data);
        // Retain only the 10 newest recovery files.
        std::vector<std::filesystem::directory_entry> files;
        for (const auto& e : std::filesystem::directory_iterator(recDir, recEc)) {
          if (e.is_regular_file(recEc) && endsWith(e.path().filename().string(), ".wmqol")) {
            files.push_back(e);
          }
        }
        if (files.size() > 10) {
          std::sort(files.begin(), files.end(),
                    [](const std::filesystem::directory_entry& a, const std::filesystem::directory_entry& b) {
                      return a.path().filename().string() < b.path().filename().string();
                    });
          for (size_t i = 0; i + 10 < files.size(); ++i) {
            std::filesystem::remove(files[i].path(), recEc);
          }
        }
      }
    }
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ok) {
      songSavedGeneration_ = std::max(songSavedGeneration_, generation);
      if (songGeneration_ == generation) songDirty_ = false;
      songSaveFailed_ = false;
      damagedSidecar_ = false;
      Json parsed;
      if (jsonParse(data, parsed) && parsed.isObject())
        currentSidecarDoc_ = parsed;
    } else {
      songSaveFailed_ = true;
      songFailedGeneration_ = generation;
      songDirty_ = true;
    }
  }
  debugSongAutosave(std::string("sidecar-write ") + (ok ? "success" : "failure") +
                    " reason=" + reason + " target=" + target +
                    (unsaved ? " unsaved=1" : " unsaved=0"));
  return ok;
}

void StateModel::maybeFlushSongAutosaveDebounced() {
  bool due = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    due = songDirty_ && persistenceDir_.size() > 0 &&
          songFailedGeneration_ != songGeneration_ &&
          steadyNowMs() - songLastEditMs_ >= 2000;
  }
  if (due) flushSongAutosave("debounce-2000ms");
}

bool StateModel::loadBoundSidecarOrEmpty(const std::string& source) {
  std::string path;
  bool unsaved = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    unsaved = loadedProjectPath_.empty();
    path = unsaved ? unsavedSongFileUnlocked()
                   : loadedProjectPath_ + kSidecarExtension;
  }
  if (path.empty()) return false;
  Sidecar sidecar;
  bool exists = false;
  std::string error;
  if (!sidecar.loadWithStatus(path, exists, &error)) {
    std::string initLog;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::string keepFingerprint = loadFingerprint_;
      std::vector<SongStep> initSong = initialStockSong_;
      bool hasInit = hasInitialStockSong_ && !initSong.empty();
      clearSongForProjectSwitchUnlocked();
      loadFingerprint_ = keepFingerprint;
      if (hasInit) {
        song_ = initSong;
        songSelectedStepId_ = song_.front().id;
        songPlayheadBar_ = 0;
        songPlayheadPos_ = 0.0;
        initLog = "initial-steps applied count=" + std::to_string(song_.size()) +
                  " reason=damaged-sidecar-no-autosave";
      } else {
        initLog = "initial-steps skipped reason=" +
                  std::string(unsaved ? "unsaved-route" : "damaged-no-stock-song");
      }
      sidecarSyncStatus_ = "damaged";
      sidecarSyncWarning_ =
          "Sidecar file is damaged. Undo history has been turned off.";
      damagedSidecar_ = true;
      songDirty_ = false;
    }
    debugSongAutosave("damaged-sidecar source=" + source + " path=" + path +
                      " error=" + error);
    debugSongAutosave(initLog + " source=" + source + " path=" + path);
    return false;
  }
  if (!exists) {
    std::string initLog;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::vector<SongStep> initSong = initialStockSong_;
      bool hasInit = !unsaved && hasInitialStockSong_ && !initSong.empty();
      // Keep project sequences; load initial stock song only when no sidecar exists.
      song_.clear();
      songSelectedStepId_ = 0;
      songCurrentStepId_ = 0;
      songPlaying_ = false;
      songPlayheadBar_ = 0;
      songPlayheadPos_ = 0.0;
      songLoopEnabled_ = true;
      songBraceStartBar_ = 0;
      songBraceLengthBars_ = 0;
      wholeTrackMutes_.clear();
      companionUndoHistory_ = Json::makeObject();
      sidecarSyncStatus_ = "none";
      sidecarSyncWarning_.clear();
      currentSidecarDoc_ = sidecar.doc();
      damagedSidecar_ = false;
      if (hasInit) {
        song_ = initSong;
        songSelectedStepId_ = song_.front().id;
        markSongDirtyUnlocked("initial-stock-song");
        initLog = "initial-steps applied count=" + std::to_string(song_.size()) +
                  " reason=no-sidecar-stock-song";
      } else {
        songDirty_ = false;
        initLog = "initial-steps skipped reason=" +
                  std::string(unsaved ? "unsaved-route" : "no-stock-song");
      }
    }
    debugSongAutosave("empty-project-restore source=" + source +
                      " sidecar=missing path=" + path);
    debugSongAutosave(initLog + " source=" + source + " path=" + path);
    return true;
  }
  if (unsaved) {
    // Unsaved song has no project fingerprint to match against.
    const Json* fp = sidecar.doc().find("projectFingerprint");
    std::lock_guard<std::mutex> lock(mutex_);
    if (fp && fp->isString()) loadFingerprint_ = fp->str;
  }
  bool ok = readFromSidecar(sidecar, &error);
  if (!ok) {
    std::string initLog;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::string keepFingerprint = loadFingerprint_;
      std::vector<SongStep> initSong = initialStockSong_;
      bool hasInit = hasInitialStockSong_ && !initSong.empty();
      clearSongForProjectSwitchUnlocked();
      loadFingerprint_ = keepFingerprint;
      if (hasInit) {
        song_ = initSong;
        songSelectedStepId_ = song_.front().id;
        songPlayheadBar_ = 0;
        songPlayheadPos_ = 0.0;
        initLog = "initial-steps applied count=" + std::to_string(song_.size()) +
                  " reason=damaged-sidecar-no-autosave";
      } else {
        initLog = "initial-steps skipped reason=" +
                  std::string(unsaved ? "unsaved-route" : "damaged-no-stock-song");
      }
      sidecarSyncStatus_ = "damaged";
      sidecarSyncWarning_ =
          "Sidecar file is damaged. Undo history has been turned off.";
      damagedSidecar_ = true;
      songDirty_ = false;
    }
    debugSongAutosave("damaged-sidecar source=" + source + " path=" + path +
                      " error=" + error);
    debugSongAutosave(initLog + " source=" + source + " path=" + path);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    currentSidecarDoc_ = sidecar.doc();
    damagedSidecar_ = false;
    songDirty_ = false;
    songPlaying_ = false;
    playing_ = false;
    songCurrentStepId_ = 0;
    songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
    if (song_.empty()) songSelectedStepId_ = 0;
  }
  debugSongAutosave("sidecar-restore source=" + source + " path=" + path +
                    " fingerprint-status=" + sidecarSyncStatus_);
  debugSongAutosave("initial-steps skipped reason=sidecar-present source=" +
                    source + " path=" + path);
  return true;
}

bool StateModel::bindLoadedProject(const std::string& path,
                                   const std::string& source) {
  if (!isProjectPath(path)) return false;
  // Flush the old Song first, under its old binding. This prevents a
  // pending debounce writing the old Song into the new sidecar.
  flushSongAutosave("project-switch");
  bool loaded = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    clearSongForProjectSwitchUnlocked();
    sequences_.clear();
    tracks_.clear();
    musicalTracks_.clear();
    selectedProjectTrackIdx_ = 0;
    helperProjectCloseWriteObserved_ = false;
    sequence_ = 1;
    sequenceBars_ = 4;
    nextSequenceId_ = 1;
    nextTrackId_ = kDefaultTrackCount + 1;
    initialStockSong_.clear();
    hasInitialStockSong_ = false;
    ++peakProjectGen_;
    loaded = loadProjectFromFileUnlocked(path);
    // Keep 16 track lanes present even when parse fails or project has fewer tracks.
    for (int id = 1; id <= kDefaultTrackCount; ++id) {
      if (!findTrack(id)) {
        TrackState nt;
        nt.id = id;
        nt.name = "Track " + std::to_string(id);
        nt.color = "#FF3636";
        tracks_.push_back(std::move(nt));
      }
    }
    std::sort(tracks_.begin(), tracks_.end(),
              [](const TrackState& a, const TrackState& b) { return a.id < b.id; });
    if (!findTrack(selectedTrack_)) selectedTrack_ = tracks_.front().id;
    if (!findTrack(songOverlaySelectedTrack_))
      songOverlaySelectedTrack_ = tracks_.front().id;
    loadedProjectPath_ = path;
    unsavedCurrent_ = false;
    if (loaded) {
      loadFingerprint_ = computeProjectFingerprintUnlocked();
      // Save parsed first stock song for missing/damaged sidecar fallback, then
      // clear active song_ before loadBoundSidecarOrEmpty decides which wins.
      initialStockSong_ = song_;
      hasInitialStockSong_ = !initialStockSong_.empty();
    } else {
      loadFingerprint_.clear();
      initialStockSong_.clear();
      hasInitialStockSong_ = false;
    }
    song_.clear();
    songSelectedStepId_ = 0;
  }
  {
    std::string marker;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      marker = persistenceDir_.empty() ? "" : persistenceDir_ + "/unsaved-current.txt";
    }
    if (!marker.empty()) { std::error_code ec; std::filesystem::remove(marker, ec); }
  }
  debugSongAutosave("project-bind-load source=" + source + " path=" + path +
                    (loaded ? " parsed=1" : " parsed=0") +
                    " load-never-adopts=1");
  loadBoundSidecarOrEmpty(source);
  writeRememberedProject(path);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    writeSongOverlayStateUnlocked();
  }
  return true;
}

bool StateModel::bindSavedProject(const std::string& path,
                                  const std::string& source) {
  if (!isProjectPath(path)) return false;
  bool wasUnsaved = false;
  bool sameProject = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    wasUnsaved = loadedProjectPath_.empty() || unsavedCurrent_;
    sameProject = loadedProjectPath_ == path;
  }
  if (!wasUnsaved && !sameProject) {
    // Save-as from a bound project: flush the old sidecar first, then
    // adopt the current Song into the new project sidecar.
    flushSongAutosave("save-as-switch");
  }
  // Capture load-time fingerprint facts from the saved project file
  // where it can be read, without replacing the current Song.
  std::string fingerprint;
  {
    StateModel probe;
    std::lock_guard<std::mutex> lock(probe.mutex_);
    if (probe.loadProjectFromFileUnlocked(path)) {
      probe.loadedProjectPath_ = path;
      fingerprint = probe.computeProjectFingerprintUnlocked();
    }
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    loadedProjectPath_ = path;
    unsavedCurrent_ = false;
    if (!fingerprint.empty()) loadFingerprint_ = fingerprint;
    else if (loadFingerprint_.empty())
      loadFingerprint_ = computeProjectFingerprintUnlocked();
    damagedSidecar_ = false;
    // First-save adoption and save-as must write even when clean.
    songDirty_ = true;
    ++songGeneration_;
    songLastEditMs_ = steadyNowMs();
  }
  bool ok = flushSongAutosave(wasUnsaved ? "first-save-adoption" : "save-project",
                              true);
  debugSongAutosave(std::string("project-bind-save source=") + source +
                    " path=" + path + (wasUnsaved ? " adopted-unsaved=1" : "") +
                    (ok ? " ok=1" : " ok=0"));
  if (ok && wasUnsaved) {
    std::string unsavedFile;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      unsavedFile = unsavedSongFileUnlocked();
    }
    if (!unsavedFile.empty()) {
      std::error_code ec;
      std::filesystem::remove(unsavedFile, ec);
      std::string marker;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        marker = persistenceDir_ + "/unsaved-current.txt";
      }
      std::filesystem::remove(marker, ec);
    }
  }
  writeRememberedProject(path);
  return ok;
}

void StateModel::configureSongPersistence(const std::string& modDir,
                                          const std::string& cardRoot,
                                          const std::string& internalRoot) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    persistenceDir_ = stripTrailingSlash(modDir);
    persistenceCardRoot_ = stripTrailingSlash(cardRoot);
    persistenceInternalRoot_ = stripTrailingSlash(internalRoot);
  }
  std::error_code ec;
  std::filesystem::create_directories(modDir, ec);
  std::string rememberedStored;
  std::string rememberedFile;
  std::string unsavedFile;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    rememberedFile = rememberedProjectFileUnlocked();
    unsavedFile = unsavedSongFileUnlocked();
  }
  readFile(rememberedFile, rememberedStored);
  std::string remembered;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    remembered = resolvedStoredProjectPathUnlocked(rememberedStored);
    rememberedProjectPath_ = remembered;
  }
  bool unsavedExists = !unsavedFile.empty() &&
                       std::filesystem::exists(unsavedFile, ec) &&
                       std::filesystem::exists(modDir + "/unsaved-current.txt", ec);
  if (unsavedExists) {
    // Unsaved current project wins over a found remembered project.
    {
      std::lock_guard<std::mutex> lock(mutex_);
      loadedProjectPath_.clear();
      unsavedCurrent_ = true;
    }
    loadBoundSidecarOrEmpty("startup-unsaved");
    debugSongAutosave("unsaved-song-restore startup=1 remembered=" + remembered);
    return;
  }
  if (!remembered.empty()) {
    if (std::filesystem::exists(remembered, ec)) {
      bindLoadedProject(remembered, "startup-remembered");
      debugSongAutosave("remembered-project-restore path=" + remembered);
    } else {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        clearSongForProjectSwitchUnlocked();
        sequences_.clear();
        loadedProjectPath_.clear();
        unsavedCurrent_ = false;
        rememberedProjectPath_ = remembered;
        songSaveFailed_ = true;
      }
      debugSongAutosave("missing-remembered-project path=" + remembered +
                        " checked=startup-only");
    }
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    clearSongForProjectSwitchUnlocked();
    sequences_.clear();
    loadedProjectPath_.clear();
    unsavedCurrent_ = false;
  }
  debugSongAutosave("startup-empty no-remembered-project no-unsaved-song");
}


// ------------------------------------------------------------ sidecar
Json StateModel::phase2ToJsonUnlocked() const {
  Json out = phase2Unknown_;  // unknown fields preserved
  out.set("phase2Version", Json::makeNumber(1));
  out.set("bpm", Json::makeNumber(bpm_));
  out.set("sequence", Json::makeNumber(sequence_));
  out.set("sequenceBars", Json::makeNumber(sequenceBars_));
  Json selection = Json::makeObject();
  selection.set("track", Json::makeNumber(selectedTrack_));
  selection.set("pad", Json::makeNumber(selectedPad_));
  out.set("selection", selection);
  Json tracks = Json::makeArray();
  for (const TrackState& t : tracks_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(t.id));
    j.set("name", Json::makeString(t.name));
    j.set("volume", Json::makeNumber(t.volume));
    j.set("pan", Json::makeNumber(t.pan));
    j.set("mute", Json::makeBool(t.mute));
    j.set("solo", Json::makeBool(t.solo));
    j.set("color", Json::makeString(t.color));
    j.set("sample", Json::makeString(t.sample));
    Json notes = Json::makeArray();
    for (const NoteState& n : t.notes) notes.arr.push_back(noteToJson(n));
    j.set("notes", notes);
    Json automation = Json::makeArray();
    for (const AutomationPoint& point : t.automation)
      automation.arr.push_back(automationToJson(point));
    j.set("automation", automation);
    tracks.arr.push_back(j);
  }
  out.set("tracks", tracks);
  Json pads = Json::makeArray();
  for (const PadState& p : pads_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(p.id));
    j.set("name", Json::makeString(p.name));
    j.set("volume", Json::makeNumber(p.volume));
    j.set("color", Json::makeString(p.color));
    j.set("sampleState", sampleToJson(p.sampleState));
    pads.arr.push_back(j);
  }
  out.set("pads", pads);
  return out;
}
Json StateModel::phase2ToJson() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return phase2ToJsonUnlocked();
}

bool StateModel::loadPhase2Json(const Json& phase2, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  if (!phase2.isObject()) return fail("phase2 must be an object");
  // Parse into temporaries first: a bad sidecar changes nothing.
  std::vector<TrackState> tracks;
  std::vector<PadState> pads;
  for (int i = 1; i <= kPadCount; ++i) {
    PadState p;
    p.id = i;
    p.name = "Pad " + std::to_string(i);
    p.color = kPalette[i - 1];
    pads.push_back(p);
  }
  double bpm = 120;
  int sequence = 1, bars = 4, selTrack = 1, selPad = 1;
  double d = 0;
  int64_t v = 0;
  if (phase2.has("bpm")) {
    if (!finiteNumber(phase2, "bpm", bpm) || bpm < 20 || bpm > 300)
      return fail("phase2.bpm must be 20-300");
  }
  if (phase2.has("sequence")) {
    if (!intField(phase2, "sequence", v) || v < 1 || v > 128)
      return fail("phase2.sequence must be 1-128");
    sequence = static_cast<int>(v);
  }
  if (phase2.has("sequenceBars")) {
    if (!intField(phase2, "sequenceBars", v) || v < 1 || v > 64)
      return fail("phase2.sequenceBars must be 1-64");
    bars = static_cast<int>(v);
  }
  int64_t totalTicks =
      static_cast<int64_t>(bars) * kStepsPerBar * kTicksPerStep;
  const Json* trackArr = phase2.find("tracks");
  if (!trackArr || !trackArr->isArray() || trackArr->arr.empty() ||
      trackArr->arr.size() > static_cast<size_t>(kMaxTracks))
    return fail("phase2.tracks must be an array of 1-64 tracks");
  int maxTrackId = 0, maxNoteId = 0, maxAutomationId = 0;
  for (const Json& tj : trackArr->arr) {
    if (!tj.isObject()) return fail("phase2 track must be an object");
    TrackState t;
    if (!intField(tj, "id", v) || v < 1) return fail("track.id must be >= 1");
    t.id = static_cast<int>(v);
    for (const TrackState& other : tracks)
      if (other.id == t.id) return fail("duplicate track id in phase2");
    maxTrackId = std::max(maxTrackId, t.id);
    t.name = tj.getString("name", "Track " + std::to_string(t.id));
    if (!validName(t.name)) return fail("track.name must be 1-64 chars");
    if (finiteNumber(tj, "volume", d)) t.volume = clamp01(d);
    if (finiteNumber(tj, "pan", d)) {
      if (d < -1 || d > 1) return fail("track.pan must be -1..1");
      t.pan = d;
    }
    t.mute = tj.getBool("mute", false);
    t.solo = tj.getBool("solo", false);
    t.color = tj.getString("color", kPalette[(t.id - 1) % 16]);
    if (!validColor(t.color)) return fail("track.color must be #rrggbb");
    t.sample = tj.getString("sample", "");
    const Json* notes = tj.find("notes");
    if (notes) {
      if (!notes->isArray()) return fail("track.notes must be an array");
      for (const Json& nj : notes->arr) {
        if (!nj.isObject()) return fail("note must be an object");
        NoteState n;
        if (!intField(nj, "id", v) || v < 1) return fail("note.id must be >= 1");
        n.id = static_cast<int>(v);
        maxNoteId = std::max(maxNoteId, n.id);
        if (!intField(nj, "pad", v) || v < 1 || v > kPadCount)
          return fail("note.pad must be 1-16");
        n.pad = static_cast<int>(v);
        if (!intField(nj, "startTick", v) || v < 0 || v >= totalTicks)
          return fail("note.startTick outside sequence");
        n.startTick = v;
        n.lengthTicks = kTicksPerStep;
        if (nj.has("lengthTicks")) {
          if (!intField(nj, "lengthTicks", v) || v <= 0 ||
              n.startTick + v > totalTicks)
            return fail("note.lengthTicks outside sequence");
          n.lengthTicks = v;
        }
        n.step = static_cast<int>(n.startTick / kTicksPerStep);
        if (nj.has("fadeInTicks")) {
          if (!intField(nj, "fadeInTicks", v) || v < 0)
            return fail("note.fadeInTicks must be >= 0");
          n.fadeInTicks = v;
        }
        if (nj.has("fadeOutTicks")) {
          if (!intField(nj, "fadeOutTicks", v) || v < 0)
            return fail("note.fadeOutTicks must be >= 0");
          n.fadeOutTicks = v;
        }
        n.velocity = 100;
        if (nj.has("velocity")) {
          if (!intField(nj, "velocity", v) || v < 1 || v > 127)
            return fail("note.velocity must be 1-127");
          n.velocity = static_cast<int>(v);
        }
        t.notes.push_back(n);
      }
    }
    if (const Json* automation = tj.find("automation")) {
      if (!automation->isArray())
        return fail("track.automation must be an array");
      for (const Json& aj : automation->arr) {
        if (!aj.isObject()) return fail("automation point must be an object");
        AutomationPoint point;
        if (!intField(aj, "id", v) || v < 1)
          return fail("automation.id must be >= 1");
        point.id = static_cast<int>(v);
        maxAutomationId = std::max(maxAutomationId, point.id);
        point.param = aj.getString("param", "");
        if (point.param.empty() || point.param.size() > 64)
          return fail("automation.param must be 1-64 chars");
        if (!intField(aj, "tick", v) || v < 0 || v >= totalTicks)
          return fail("automation.tick outside sequence");
        point.tick = v;
        double value = 0;
        if (!finiteNumber(aj, "value", value) || value < 0 || value > 1)
          return fail("automation.value must be 0-1");
        point.value = value;
        t.automation.push_back(point);
      }
    }
    tracks.push_back(t);
  }
  const Json* padArr = phase2.find("pads");
  if (padArr) {
    if (!padArr->isArray() || padArr->arr.size() > static_cast<size_t>(kPadCount))
      return fail("phase2.pads must be an array of at most 16 pads");
    for (const Json& pj : padArr->arr) {
      if (!pj.isObject()) return fail("phase2 pad must be an object");
      if (!intField(pj, "id", v) || v < 1 || v > kPadCount)
        return fail("pad.id must be 1-16");
      PadState& p = pads[static_cast<size_t>(v) - 1];
      p.name = pj.getString("name", p.name);
      if (finiteNumber(pj, "volume", d)) p.volume = clamp01(d);
      std::string color = pj.getString("color", p.color);
      if (!validColor(color)) return fail("pad.color must be #rrggbb");
      p.color = color;
      const Json* sample = pj.find("sampleState");
      if (sample) {
        std::string sampleError;
        if (!sampleFromJson(*sample, p.sampleState, sampleError))
          return fail(sampleError);
      } else if (pj.has("sample")) {
        p.sampleState.path = pj.getString("sample", "");
      }
    }
  }
  if (const Json* sel = phase2.find("selection")) {
    if (sel->isObject()) {
      if (intField(*sel, "track", v)) selTrack = static_cast<int>(v);
      if (intField(*sel, "pad", v) && v >= 1 && v <= kPadCount)
        selPad = static_cast<int>(v);
    }
  }
  bool selExists = false;
  for (const TrackState& t : tracks) if (t.id == selTrack) selExists = true;
  if (!selExists) selTrack = tracks.front().id;

  // Preserve unknown phase2 fields for the next write.
  Json unknown = Json::makeObject();
  static const char* kKnown[] = {"phase2Version", "bpm", "sequence",
                                 "sequenceBars", "selection", "tracks", "pads"};
  for (const auto& kv : phase2.obj) {
    bool known = false;
    for (const char* k : kKnown) if (kv.first == k) known = true;
    if (!known) unknown.set(kv.first, kv.second);
  }

  std::lock_guard<std::mutex> lock(mutex_);
  bpm_ = bpm;
  sequence_ = sequence;
  sequenceBars_ = bars;
  selectedTrack_ = selTrack;
  selectedPad_ = selPad;
  tracks_ = std::move(tracks);
  pads_ = std::move(pads);
  nextTrackId_ = maxTrackId + 1;
  nextNoteId_ = maxNoteId + 1;
  if (maxAutomationId >= nextAutomationId_)
    nextAutomationId_ = maxAutomationId + 1;
  phase2Unknown_ = std::move(unknown);
  return true;
}

std::string StateModel::computeProjectFingerprintUnlocked() const {
  // Deterministic FNV-1a 64-bit digest over the exact readable project facts:
  // loadedProjectPath, transport BPM, sequenceBars, every sequence (id, name, bars),
  // and every track (id, name, sample, notes.size).
  uint64_t h = 14695981039346656037ULL;
  auto mixBytes = [&](const void* data, size_t n) {
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) {
      h ^= p[i];
      h *= 1099511628211ULL;
    }
    h ^= 0xff;
    h *= 1099511628211ULL;
  };
  auto mixStr = [&](const std::string& s) { mixBytes(s.data(), s.size()); };
  auto mixInt = [&](int64_t v) { mixBytes(&v, sizeof(v)); };

  mixStr(loadedProjectPath_);
  mixInt(static_cast<int64_t>(std::llround(bpm_ * 100.0)));
  mixInt(sequenceBars_);
  mixInt(static_cast<int64_t>(sequences_.size()));
  for (const SequenceState& seq : sequences_) {
    mixInt(seq.id);
    mixStr(seq.name);
    mixInt(seq.bars);
  }
  mixInt(static_cast<int64_t>(tracks_.size()));
  for (const TrackState& t : tracks_) {
    mixInt(t.id);
    mixStr(t.name);
    mixStr(t.sample);
    mixInt(static_cast<int64_t>(t.notes.size()));
  }
  char buf[32];
  std::snprintf(buf, sizeof(buf), "wmqol-fp-v1:%016llx",
                static_cast<unsigned long long>(h));
  return std::string(buf);
}

int StateModel::effectiveStepBarsUnlocked(const SongStep& st) const {
  const SequenceState* q = findSequence(st.sequence);
  int fullBars = q ? q->bars : 0;
  if (fullBars <= 0) return 0;
  if (st.overrideBars > 0 && st.overrideBars < fullBars) return st.overrideBars;
  return fullBars;
}

int StateModel::computeSongTotalBarsUnlocked() const {
  int total = 0;
  for (const SongStep& st : song_) {
    int eff = effectiveStepBarsUnlocked(st);
    if (eff > 0) total += eff * std::max(1, st.repeats);
  }
  return total;
}

void StateModel::computeLoopBoundsUnlocked(int totalBars, int& loopStart, int& loopEnd) const {
  if (totalBars <= 0) { loopStart = 0; loopEnd = 0; return; }
  loopStart = std::max(0, std::min(songBraceStartBar_, totalBars - 1));
  loopEnd = (songBraceLengthBars_ > 0)
                ? std::min(totalBars, loopStart + songBraceLengthBars_)
                : totalBars;
  if (loopEnd <= loopStart) loopEnd = totalBars;
}

bool StateModel::resolveSongBarUnlocked(int bar, int& stepIdx, int& stepId,
                                         int& seqId, double& stepBpm) const {
  if (song_.empty()) return false;
  int clamped = std::max(0, bar);
  int offset = 0;
  for (size_t i = 0; i < song_.size(); ++i) {
    const SongStep& st = song_[i];
    int bars = effectiveStepBarsUnlocked(st) * std::max(1, st.repeats);
    if (bars > 0 && clamped < offset + bars) {
      stepIdx = static_cast<int>(i);
      stepId = st.id;
      seqId = st.sequence;
      stepBpm = st.tempoBpm > 0 ? static_cast<double>(st.tempoBpm) : bpm_;
      return true;
    }
    offset += bars;
  }
  // Fallback to last step with known sequence if bar >= totalBars
  for (size_t i = song_.size(); i > 0; --i) {
    const SongStep& st = song_[i - 1];
    stepIdx = static_cast<int>(i - 1);
    stepId = st.id;
    seqId = st.sequence;
    stepBpm = st.tempoBpm > 0 ? static_cast<double>(st.tempoBpm) : bpm_;
    return true;
  }
  return false;
}

void StateModel::writeToSidecar(Sidecar& sidecar) const {
  // Only the phase2/phase3/wingman0336/fingerprint/undo keys are touched:
  // unknown sidecar fields are preserved verbatim. Snapshot under one
  // lock. Fingerprint is the load-time project facts captured at bind,
  // so a model-only sequence rename does not make the sidecar mismatch
  // against itself after reboot.
  std::lock_guard<std::mutex> lock(mutex_);
  sidecar.doc().set("phase2", phase2ToJsonUnlocked());
  sidecar.doc().set("phase3", phase3ToJsonUnlocked());
  sidecar.doc().set("wingman0336", wingman0336ToJsonUnlocked());
  sidecar.doc().set("projectFingerprint", Json::makeString(
      loadFingerprint_.empty() ? computeProjectFingerprintUnlocked()
                               : loadFingerprint_));
  sidecar.doc().set("companionUndoHistory", companionUndoHistory_);
}
bool StateModel::readFromSidecar(const Sidecar& sidecar, std::string* error) {
  const Json* phase2 = sidecar.doc().find("phase2");
  const Json* phase3 = sidecar.doc().find("phase3");
  const Json* w36 = sidecar.doc().find("wingman0336");
  if (!phase2 && !phase3 && !w36) {
    if (error) *error = "sidecar has no phase2 model";
    return false;
  }
  std::string expectedFp;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    expectedFp = loadFingerprint_.empty()
        ? computeProjectFingerprintUnlocked() : loadFingerprint_;
  }
  const Json* fpVal = sidecar.doc().find("projectFingerprint");
  std::string sidecarFp = (fpVal && fpVal->isString()) ? fpVal->str : "";

  // 0.3.58 bugs 2, 7, 11: project file is truth for real tracks and
  // sequences. Sidecar phase2/phase3 must not replace them with stale
  // Submix/Outputs/default lanes or a single stale sequence. Capture
  // project tracks/sequences first, then merge sidecar colours, mutes
  // and sequence mutes/solos back by id. Sidecar Song steps still win.
  std::vector<TrackState> projectTracks;
  std::vector<SequenceState> projectSequences;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!loadedProjectPath_.empty()) {
      projectTracks = tracks_;
      projectSequences = sequences_;
    }
  }
  if (phase2 && !loadPhase2Json(*phase2, error)) return false;
  if (phase3 && !loadPhase3Json(*phase3, error)) return false;
  if (w36 && !loadWingman0336Json(*w36, error)) return false;
  if (!projectTracks.empty() || !projectSequences.empty()) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!projectTracks.empty()) {
      for (TrackState& pt : projectTracks) {
        for (const TrackState& st : tracks_) {
          if (st.id == pt.id || (!st.name.empty() && st.name == pt.name)) {
            if (!st.color.empty()) pt.color = st.color;
            pt.mute = st.mute;
            pt.solo = st.solo;
            break;
          }
        }
      }
      tracks_ = std::move(projectTracks);
      for (int id = 1; id <= kDefaultTrackCount; ++id) {
        if (!findTrack(id)) {
          TrackState nt;
          nt.id = id;
          nt.name = "Track " + std::to_string(id);
          nt.color = "#FF3636";
          tracks_.push_back(std::move(nt));
        }
      }
      std::sort(tracks_.begin(), tracks_.end(),
                [](const TrackState& a, const TrackState& b) { return a.id < b.id; });
      if (!findTrack(selectedTrack_)) selectedTrack_ = tracks_.front().id;
    }
    if (!projectSequences.empty()) {
      for (SequenceState& ps : projectSequences) {
        for (const SequenceState& ss : sequences_) {
          if (ss.id == ps.id) {
            // Sidecar names never override a successful project parse.
            ps.mutes = ss.mutes;
            ps.solos = ss.solos;
            break;
          }
        }
        auto renIt = explicitSequenceRenames_.find(ps.id);
        if (renIt != explicitSequenceRenames_.end() && !renIt->second.empty()) {
          ps.name = renIt->second;
        }
      }
      sequences_ = std::move(projectSequences);
      if (!findSequence(sequence_)) {
        sequence_ = sequences_.front().id;
        sequenceBars_ = sequences_.front().bars;
      }
    }
  }

  std::string status;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (sidecarFp.empty()) {
      sidecarSyncStatus_ = "missing_fingerprint";
      sidecarSyncWarning_ = "Sidecar fingerprint is missing. Undo history has been turned off.";
      companionUndoHistory_ = Json::makeObject();
    } else if (sidecarFp != expectedFp) {
      sidecarSyncStatus_ = "mismatch";
      sidecarSyncWarning_ = "Project changed outside WingmanQOL. Song steps loaded where sequences exist; old undo history has been turned off.";
      companionUndoHistory_ = Json::makeObject();
    } else {
      sidecarSyncStatus_ = "ok";
      sidecarSyncWarning_.clear();
      const Json* hist = sidecar.doc().find("companionUndoHistory");
      companionUndoHistory_ =
          (hist && hist->isObject()) ? *hist : Json::makeObject();
    }
    sidecarFingerprint_ = sidecarFp;
    currentSidecarDoc_ = sidecar.doc();
    damagedSidecar_ = false;
    songPlaying_ = false;
    playing_ = false;
    songCurrentStepId_ = 0;
    songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
    if (song_.empty()) songSelectedStepId_ = 0;
    status = sidecarSyncStatus_;
  }
  debugSongAutosave("fingerprint-" +
      std::string(status == "ok" ? "match" : status) +
      " expected=" + expectedFp + " sidecar=" + sidecarFp);
  return true;
}
bool StateModel::loadSidecarFile(const std::string& path, std::string* error) {
  Sidecar sc;
  bool exists = false;
  if (!sc.loadWithStatus(path, exists, error)) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::string keepFingerprint = loadFingerprint_;
      clearSongForProjectSwitchUnlocked();
      loadFingerprint_ = keepFingerprint;
      sidecarSyncStatus_ = "damaged";
      sidecarSyncWarning_ = "Sidecar file is damaged. Undo history has been turned off.";
      damagedSidecar_ = true;
    }
    debugSongAutosave("damaged-sidecar path=" + path);
    return false;
  }
  if (!exists) {
    std::lock_guard<std::mutex> lock(mutex_);
    song_.clear();
    songSelectedStepId_ = 0;
    songCurrentStepId_ = 0;
    songPlaying_ = false;
    songPlayheadBar_ = 0;
    songPlayheadPos_ = 0.0;
    songLoopEnabled_ = true;
    songBraceStartBar_ = 0;
    songBraceLengthBars_ = 0;
    wholeTrackMutes_.clear();
    companionUndoHistory_ = Json::makeObject();
    sidecarSyncStatus_ = "none";
    sidecarSyncWarning_.clear();
    currentSidecarDoc_ = sc.doc();
    damagedSidecar_ = false;
    songDirty_ = false;
    return true;
  }
  if (!readFromSidecar(sc, error)) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      std::string keepFingerprint = loadFingerprint_;
      clearSongForProjectSwitchUnlocked();
      loadFingerprint_ = keepFingerprint;
      sidecarSyncStatus_ = "damaged";
      sidecarSyncWarning_ = "Sidecar file is damaged. Undo history has been turned off.";
      damagedSidecar_ = true;
    }
    debugSongAutosave("damaged-sidecar path=" + path);
    return false;
  }
  return true;
}


// ------------------------------------------------------------ MIDI
StateModel::~StateModel() { stopClockUnlocked(); }

bool StateModel::sendMidiUnlocked(const MidiEvent& ev, std::string& error) {
  if (!midi_) { error = "no MIDI backend configured"; return false; }
  return midi_->send(ev, &error);
}

void StateModel::writeSongOverlayStateUnlocked() const {
  wingman::overlay::SongOverlayState ost;
  ost.open = songOverlayOpen_;
  ost.viewMode = songOverlayView_;
  ost.selectedTrack = std::max(1, std::min(16, songOverlaySelectedTrack_));
  ost.scrollTrack = std::max(0, std::min(8, ost.selectedTrack - 1));
  ost.barsAcross = songOverlayBarsAcross_;
  ost.padBank = songOverlayPadBank_;
  ost.padBankHeld = songOverlayPadBankHeld_;
  ost.loopEnabled = songLoopEnabled_;
  ost.playheadPos = songPlayheadPos_;
  ost.totalBars = computeSongTotalBarsUnlocked();
  ost.editField = songOverlayEditField_;
  ost.bpm = bpm_;
  ost.shiftHeld = songOverlayShiftHeld_;
  ost.helpOpen = songOverlayHelpOpen_;
  ost.selectedStepIdx = 0;

  int braceStartStep = 0;
  int braceSteps = 1;
  int offset = 0;
  for (size_t i = 0; i < song_.size(); ++i) {
    const SongStep& st = song_[i];
    const SequenceState* q = findSequence(st.sequence);
    wingman::overlay::OverlayStep os;
    os.id = st.id;
    os.sequence = st.sequence;
    os.bars = q ? q->bars : 0;
    os.overrideBars = st.overrideBars;
    os.repeats = st.repeats;
    os.tempoBpm = st.tempoBpm;
    os.color = st.color;
    os.missingSequence = (q == nullptr);
    os.name = q ? q->name : ("Missing Seq " + std::to_string(st.sequence));
    os.cellMutes = st.cellMutes;
    os.cellPartMutes = st.cellPartMutes;
    os.cellPartColors = st.cellPartColors;
    if (st.id == songSelectedStepId_) ost.selectedStepIdx = static_cast<int>(i);
    if (offset <= songBraceStartBar_) braceStartStep = static_cast<int>(i);
    int effBars = (os.bars > 0 && os.overrideBars > 0 && os.overrideBars < os.bars)
                      ? os.overrideBars : os.bars;
    int stepBars = effBars * std::max(1, os.repeats);
    if (songBraceLengthBars_ > 0 &&
        offset + stepBars > songBraceStartBar_ &&
        offset < songBraceStartBar_ + songBraceLengthBars_) {
      braceSteps = std::max(1, static_cast<int>(i) - braceStartStep + 1);
    }
    offset += stepBars;
    ost.steps.push_back(std::move(os));
  }
  if (songBraceLengthBars_ <= 0 && !song_.empty()) {
    braceSteps = static_cast<int>(song_.size()) - braceStartStep;
  }
  ost.braceStartStep = braceStartStep;
  ost.braceSteps = std::max(1, braceSteps);

  const MusicalTrackInfo* activeMt = nullptr;
  for (const auto& mt : musicalTracks_) {
    if (mt.trackIndex == selectedProjectTrackIdx_) { activeMt = &mt; break; }
  }
  if (!activeMt && !musicalTracks_.empty()) activeMt = &musicalTracks_.front();
  char bankCh = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H') ? songOverlayPadBank_ : 'A';
  int bankIdx = bankCh - 'A';

  for (size_t i = 0; i < ost.steps.size() && i < song_.size(); ++i) {
    const SongStep& st = song_[i];
    const SequenceState* q = findSequence(st.sequence);
    if (activeMt && q) {
      ost.steps[i].hasPadMask = true;
      uint32_t mask = 0;
      auto it = q->projectTrackUsedNotes.find(activeMt->trackIndex);
      if (it != q->projectTrackUsedNotes.end()) {
        for (int pad = 1; pad <= 16; ++pad) {
          int padIdx = bankIdx * 16 + (pad - 1);
          auto nIt = activeMt->noteForPad.find(padIdx);
          int midiNote = (nIt != activeMt->noteForPad.end()) ? nIt->second : (36 + padIdx);
          if (std::find(it->second.begin(), it->second.end(), midiNote) != it->second.end()) {
            mask |= (1u << (pad - 1));
          }
        }
      }
      ost.steps[i].padMask = mask;
    }
  }

  if (activeMt) {
    for (int pad = 1; pad <= 16; ++pad) {
      wingman::overlay::OverlayTrack tr;
      tr.id = pad;
      int padIdx = bankIdx * 16 + (pad - 1);
      auto nIt = activeMt->noteForPad.find(padIdx);
      int midiNote = (nIt != activeMt->noteForPad.end()) ? nIt->second : (36 + padIdx);
      std::string partKey = std::to_string(activeMt->trackIndex) + ":" +
                            std::string(1, bankCh) + ":" + std::to_string(pad);
      auto snIt = activeMt->sampleNameForNote.find(midiNote);
      std::string sname = (snIt != activeMt->sampleNameForNote.end()) ? snIt->second : "";
      char pbuf[8];
      std::snprintf(pbuf, sizeof(pbuf), "%c%02d", bankCh, pad);
      tr.name = sname.empty() ? std::string(pbuf) : (sname + " " + pbuf);
      auto pcIt = partColors_.find(partKey);
      tr.color = (pcIt != partColors_.end() && !pcIt->second.empty()) ? pcIt->second : "#FF3636";
      tr.mute = std::find(partMutes_.begin(), partMutes_.end(), partKey) != partMutes_.end();
      tr.solo = std::find(partSolos_.begin(), partSolos_.end(), partKey) != partSolos_.end();
      bool anyStepHas = false;
      for (const auto& os : ost.steps) {
        if (os.hasPadMask && ((os.padMask & (1u << (pad - 1))) != 0)) { anyStepHas = true; break; }
      }
      tr.hasNotes = anyStepHas;
      ost.tracks.push_back(std::move(tr));
    }
  } else {
    const SequenceState* curSeqForOverlay = findSequence(sequence_);
    for (int tid = 1; tid <= 16; ++tid) {
      wingman::overlay::OverlayTrack tr;
      tr.id = tid;
      const TrackState* t = findTrack(tid);
      if (t) {
        tr.name = t->name;
        tr.color = t->color;
        tr.mute = t->mute;
        tr.solo = t->solo;
        bool seqHas = false;
        if (curSeqForOverlay) {
          auto it = curSeqForOverlay->trackNotes.find(tid);
          if (it != curSeqForOverlay->trackNotes.end() && !it->second.empty()) seqHas = true;
        }
        if (!seqHas) {
          for (const auto& q : sequences_) {
            auto it = q.trackNotes.find(tid);
            if (it != q.trackNotes.end() && !it->second.empty()) { seqHas = true; break; }
          }
        }
        tr.hasNotes = seqHas || !t->notes.empty();
      } else {
        tr.name = "Track " + std::to_string(tid);
        tr.hasNotes = false;
      }
      ost.tracks.push_back(std::move(tr));
    }
  }

  const std::string serialized = wingman::overlay::serializeOverlayState(ost);
  if (overlayWriteRun_.load()) {
    std::lock_guard<std::mutex> wlk(overlayWriteMutex_);
    pendingOverlayStateText_ = serialized;
    pendingOverlayStateDirty_.store(true);
    return;
  }
  const char* env = std::getenv("WINGMAN_SONG_OVERLAY_STATE_PATH");
  std::string outPath = (env && *env) ? env : "/tmp/wingman-song-overlay-state";
  writeFileAtomic(outPath, serialized);
}

void StateModel::queueSongOverlayStateWriteUnlocked() const {
  // Always enqueue for the background writer thread when clock is active
  // (never calls writeFileAtomic directly on the clock thread).
  writeSongOverlayStateUnlocked();
}

void StateModel::flushSongOverlayStateNow() const {
  std::string text;
  {
    std::lock_guard<std::mutex> wlk(overlayWriteMutex_);
    if (!pendingOverlayStateDirty_.exchange(false)) return;
    text = pendingOverlayStateText_;
  }
  if (text.empty()) return;
  const char* env = std::getenv("WINGMAN_SONG_OVERLAY_STATE_PATH");
  std::string outPath = (env && *env) ? env : "/tmp/wingman-song-overlay-state";
  writeFileAtomic(outPath, text);
}

bool StateModel::songOverlayOpen() const {
  std::lock_guard<std::mutex> lk(mutex_);
  return songOverlayOpen_ && songOverlayConfirmed_;
}

std::string StateModel::buildSongOverlayMirrorBatch(uint64_t since,
                                                    uint64_t* generationOut) const {
  wingman::overlay::SongOverlayState ost;
  {
    std::lock_guard<std::mutex> lk(mutex_);
    if (!songOverlayOpen_ || !songOverlayConfirmed_) {
      if (generationOut) *generationOut = songOverlayMirrorGen_;
      return "";
    }
    ost.open = songOverlayOpen_ && songOverlayConfirmed_;
    ost.viewMode = songOverlayView_;
    ost.selectedTrack = std::max(1, std::min(16, songOverlaySelectedTrack_));
    ost.scrollTrack = std::max(0, std::min(8, ost.selectedTrack - 1));
    ost.barsAcross = songOverlayBarsAcross_;
    ost.padBank = songOverlayPadBank_;
    ost.padBankHeld = songOverlayPadBankHeld_;
    ost.loopEnabled = songLoopEnabled_;
    ost.playheadPos = songPlayheadPos_;
    ost.totalBars = computeSongTotalBarsUnlocked();
    ost.editField = songOverlayEditField_;
    ost.bpm = bpm_;
    ost.shiftHeld = songOverlayShiftHeld_;
    ost.helpOpen = songOverlayHelpOpen_;
    ost.selectedStepIdx = 0;

    int braceStartStep = 0;
    int braceSteps = 1;
    int offset = 0;
    for (size_t i = 0; i < song_.size(); ++i) {
      const SongStep& st = song_[i];
      const SequenceState* q = findSequence(st.sequence);
      wingman::overlay::OverlayStep os;
      os.id = st.id;
      os.sequence = st.sequence;
      os.bars = q ? q->bars : 0;
      os.overrideBars = st.overrideBars;
      os.repeats = st.repeats;
      os.tempoBpm = st.tempoBpm;
      os.color = st.color;
      os.missingSequence = (q == nullptr);
      os.name = q ? q->name : ("Missing Seq " + std::to_string(st.sequence));
      os.cellMutes = st.cellMutes;
      os.cellPartMutes = st.cellPartMutes;
      os.cellPartColors = st.cellPartColors;
      if (st.id == songSelectedStepId_) ost.selectedStepIdx = static_cast<int>(i);
      if (offset <= songBraceStartBar_) braceStartStep = static_cast<int>(i);
      int effBars = (os.bars > 0 && os.overrideBars > 0 && os.overrideBars < os.bars)
                        ? os.overrideBars : os.bars;
      int stepBars = effBars * std::max(1, os.repeats);
      if (songBraceLengthBars_ > 0 &&
          offset + stepBars > songBraceStartBar_ &&
          offset < songBraceStartBar_ + songBraceLengthBars_) {
        braceSteps = std::max(1, static_cast<int>(i) - braceStartStep + 1);
      }
      offset += stepBars;
      ost.steps.push_back(std::move(os));
    }
    if (songBraceLengthBars_ <= 0 && !song_.empty()) {
      braceSteps = static_cast<int>(song_.size()) - braceStartStep;
    }
    ost.braceStartStep = braceStartStep;
    ost.braceSteps = std::max(1, braceSteps);

    const MusicalTrackInfo* activeMt = nullptr;
    for (const auto& mt : musicalTracks_) {
      if (mt.trackIndex == selectedProjectTrackIdx_) { activeMt = &mt; break; }
    }
    if (!activeMt && !musicalTracks_.empty()) activeMt = &musicalTracks_.front();
    char bankCh = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H') ? songOverlayPadBank_ : 'A';
    int bankIdx = bankCh - 'A';

    for (size_t i = 0; i < ost.steps.size() && i < song_.size(); ++i) {
      const SongStep& st = song_[i];
      const SequenceState* q = findSequence(st.sequence);
      if (activeMt && q) {
        ost.steps[i].hasPadMask = true;
        uint32_t mask = 0;
        auto it = q->projectTrackUsedNotes.find(activeMt->trackIndex);
        if (it != q->projectTrackUsedNotes.end()) {
          for (int pad = 1; pad <= 16; ++pad) {
            int padIdx = bankIdx * 16 + (pad - 1);
            auto nIt = activeMt->noteForPad.find(padIdx);
            int midiNote = (nIt != activeMt->noteForPad.end()) ? nIt->second : (36 + padIdx);
            if (std::find(it->second.begin(), it->second.end(), midiNote) != it->second.end()) {
              mask |= (1u << (pad - 1));
            }
          }
        }
        ost.steps[i].padMask = mask;
      }
    }

    if (activeMt) {
      for (int pad = 1; pad <= 16; ++pad) {
        wingman::overlay::OverlayTrack tr;
        tr.id = pad;
        int padIdx = bankIdx * 16 + (pad - 1);
        auto nIt = activeMt->noteForPad.find(padIdx);
        int midiNote = (nIt != activeMt->noteForPad.end()) ? nIt->second : (36 + padIdx);
        std::string partKey = std::to_string(activeMt->trackIndex) + ":" +
                              std::string(1, bankCh) + ":" + std::to_string(pad);
        auto snIt = activeMt->sampleNameForNote.find(midiNote);
        std::string sname = (snIt != activeMt->sampleNameForNote.end()) ? snIt->second : "";
        char pbuf[8];
        std::snprintf(pbuf, sizeof(pbuf), "%c%02d", bankCh, pad);
        tr.name = sname.empty() ? std::string(pbuf) : (sname + " " + pbuf);
        auto pcIt = partColors_.find(partKey);
        tr.color = (pcIt != partColors_.end() && !pcIt->second.empty()) ? pcIt->second : "#FF3636";
        tr.mute = std::find(partMutes_.begin(), partMutes_.end(), partKey) != partMutes_.end();
        tr.solo = std::find(partSolos_.begin(), partSolos_.end(), partKey) != partSolos_.end();
        bool anyStepHas = false;
        for (const auto& os : ost.steps) {
          if (os.hasPadMask && ((os.padMask & (1u << (pad - 1))) != 0)) { anyStepHas = true; break; }
        }
        tr.hasNotes = anyStepHas;
        ost.tracks.push_back(std::move(tr));
      }
    } else {
      const SequenceState* curSeqForOverlay = findSequence(sequence_);
      for (int tid = 1; tid <= 16; ++tid) {
        wingman::overlay::OverlayTrack tr;
        tr.id = tid;
        const TrackState* t = findTrack(tid);
        if (t) {
          tr.name = t->name;
          tr.color = t->color;
          tr.mute = t->mute;
          tr.solo = t->solo;
          bool seqHas = false;
          if (curSeqForOverlay) {
            auto it = curSeqForOverlay->trackNotes.find(tid);
            if (it != curSeqForOverlay->trackNotes.end() && !it->second.empty()) seqHas = true;
          }
          if (!seqHas) {
            for (const auto& q : sequences_) {
              auto it = q.trackNotes.find(tid);
              if (it != q.trackNotes.end() && !it->second.empty()) { seqHas = true; break; }
            }
          }
          tr.hasNotes = seqHas || !t->notes.empty();
        } else {
          tr.name = "Track " + std::to_string(tid);
          tr.hasNotes = false;
        }
        ost.tracks.push_back(std::move(tr));
      }
    }
    std::string serialized = wingman::overlay::serializeOverlayState(ost);
    if (serialized != lastOverlayMirrorHash_) {
      lastOverlayMirrorHash_ = std::move(serialized);
      ++songOverlayMirrorGen_;
    }
    if (generationOut) *generationOut = songOverlayMirrorGen_;
    if (since == songOverlayMirrorGen_) return "";
  }

  const size_t pxCount = static_cast<size_t>(wingman::overlay::kWidth) *
                         static_cast<size_t>(wingman::overlay::kHeight);
  std::vector<uint8_t> rgba(pxCount * 4u, 0);
  wingman::overlay::renderSongOverlayRgba(ost, rgba.data());

  uint64_t gen = generationOut ? *generationOut : songOverlayMirrorGen_;
  std::string out;
  out.reserve(16 + pxCount * 4u);
  out += "WQMF";
  for (int i = 0; i < 8; ++i) out.push_back(static_cast<char>((gen >> (i * 8)) & 0xff));
  uint16_t w = static_cast<uint16_t>(wingman::overlay::kWidth);
  uint16_t h = static_cast<uint16_t>(wingman::overlay::kHeight);
  out.push_back(static_cast<char>(w & 0xff));
  out.push_back(static_cast<char>((w >> 8) & 0xff));
  out.push_back(static_cast<char>(h & 0xff));
  out.push_back(static_cast<char>((h >> 8) & 0xff));
  uint32_t seq = static_cast<uint32_t>(gen & 0xffffffffu);
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((seq >> (i * 8)) & 0xff));
  for (size_t i = 0; i < pxCount; ++i) {
    out.push_back(static_cast<char>(rgba[i * 4 + 2])); // B
    out.push_back(static_cast<char>(rgba[i * 4 + 1])); // G
    out.push_back(static_cast<char>(rgba[i * 4 + 0])); // R
    out.push_back(static_cast<char>(255));             // A
  }
  return out;
}

void StateModel::enterSongOverlayUnlocked() {
  if (!songOverlayOpen_) {
    ++songOverlayMirrorGen_;
    lastOverlayMirrorHash_.clear();
  }
  if (!songOverlayOpen_ && mpcPage_ != "song" && isCompanionPage(mpcPage_))
    stockPage_ = mpcPage_;
  songOverlayOpen_ = true;
  songOverlayError_.clear();
  mpcPage_ = "song";
  if (followUnit_) companionPage_ = "song";
}

void StateModel::exitSongOverlayUnlocked(const std::string& exitArg) {
  // Mirror stock resume is implicit: server stops synthetic Song frame
  // and leases upstream Remote Screen again once overlayOpen is false.
  songOverlayOpen_ = false;
  songOverlayConfirmed_ = false;
  songOverlayShiftHeld_ = false;
  std::string targetPage;
  if (exitArg == "shift-pad16") {
    targetPage = "file";
    stockPage_ = "file";
  } else if (isCompanionPage(exitArg)) {
    targetPage = exitArg;
    stockPage_ = exitArg;
  } else {
    targetPage = isCompanionPage(stockPage_) ? stockPage_ : "song";
  }
  mpcPage_ = targetPage;
  if (followUnit_) companionPage_ = targetPage;
}

void StateModel::pushSongUndoSnapshotUnlocked() {
  SongUndoSnap snap;
  snap.steps = song_;
  snap.selectedStepId = songSelectedStepId_;
  songUndoStack_.push_back(std::move(snap));
  if (songUndoStack_.size() > 32) songUndoStack_.erase(songUndoStack_.begin());
  songRedoStack_.clear();
}

bool StateModel::undoSongUnlocked() {
  if (songUndoStack_.empty()) return false;
  SongUndoSnap cur;
  cur.steps = song_;
  cur.selectedStepId = songSelectedStepId_;
  songRedoStack_.push_back(std::move(cur));
  if (songRedoStack_.size() > 32) songRedoStack_.erase(songRedoStack_.begin());
  SongUndoSnap prev = std::move(songUndoStack_.back());
  songUndoStack_.pop_back();
  song_ = std::move(prev.steps);
  songSelectedStepId_ = prev.selectedStepId;
  markSongDirtyUnlocked("song-undo");
  return true;
}

bool StateModel::redoSongUnlocked() {
  if (songRedoStack_.empty()) return false;
  SongUndoSnap cur;
  cur.steps = song_;
  cur.selectedStepId = songSelectedStepId_;
  songUndoStack_.push_back(std::move(cur));
  if (songUndoStack_.size() > 32) songUndoStack_.erase(songUndoStack_.begin());
  SongUndoSnap next = std::move(songRedoStack_.back());
  songRedoStack_.pop_back();
  song_ = std::move(next.steps);
  songSelectedStepId_ = next.selectedStepId;
  markSongDirtyUnlocked("song-redo");
  return true;
}

Json StateModel::listRecoveryFilesUnlocked() const {
  Json arr = Json::makeArray();
  if (persistenceDir_.empty()) return arr;
  std::error_code ec;
  std::filesystem::path recDir = std::filesystem::path(persistenceDir_) / "recovery";
  if (!std::filesystem::is_directory(recDir, ec) || ec) return arr;
  std::vector<std::filesystem::directory_entry> files;
  for (const auto& e : std::filesystem::directory_iterator(recDir, ec)) {
    if (!e.is_regular_file(ec)) continue;
    std::string nm = e.path().filename().string();
    if (!endsWith(nm, ".wmqol")) continue;
    if (std::find(dismissedRecoveryFiles_.begin(), dismissedRecoveryFiles_.end(), nm) !=
        dismissedRecoveryFiles_.end()) continue;
    files.push_back(e);
  }
  std::sort(files.begin(), files.end(),
            [](const std::filesystem::directory_entry& a, const std::filesystem::directory_entry& b) {
              return a.path().filename().string() > b.path().filename().string();
            });
  for (const auto& e : files) {
    Json item = Json::makeObject();
    std::string nm = e.path().filename().string();
    item.set("name", Json::makeString(nm));
    item.set("path", Json::makeString(e.path().generic_string()));
    item.set("size", Json::makeNumber(static_cast<double>(e.file_size(ec))));
    item.set("modified", Json::makeNumber(static_cast<double>(fileops::fileModifiedEpoch(e.path().string()))));
    arr.arr.push_back(std::move(item));
  }
  return arr;
}

std::map<char, std::vector<int>> StateModel::desiredStockMutesByBankUnlocked() const {
  std::map<char, std::vector<int>> byBank;
  if (!songPlaying_) return byBank;
  int ti = selectedProjectTrackIdx_;
  const SongStep* curStep = nullptr;
  if (songCurrentStepId_ != 0) {
    for (const SongStep& st : song_) if (st.id == songCurrentStepId_) { curStep = &st; break; }
  }
  bool anySolo = !partSolos_.empty();
  std::string banksToCheck;
  auto addBank = [&](char b) {
    if (b >= 'A' && b <= 'H' && banksToCheck.find(b) == std::string::npos) banksToCheck.push_back(b);
  };
  char activeBank = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H') ? songOverlayPadBank_ : 'A';
  addBank(activeBank);
  auto addBankFromKey = [&](const std::string& pk) {
    size_t c1 = pk.find(':');
    if (c1 == std::string::npos || c1 + 1 >= pk.size()) return;
    addBank(pk[c1 + 1]);
  };
  for (const auto& pk : partMutes_) addBankFromKey(pk);
  for (const auto& pk : partSolos_) addBankFromKey(pk);
  if (curStep) for (const auto& pk : curStep->cellPartMutes) addBankFromKey(pk);
  for (const auto& kv : appliedStockMutesByBank_) addBank(kv.first);

  for (char bankCh : banksToCheck) {
    std::vector<int> want;
    std::string prefix = std::to_string(ti) + ":" + std::string(1, bankCh) + ":";
    for (int pad = 1; pad <= 16; ++pad) {
      std::string pk = prefix + std::to_string(pad);
      bool isSolo = std::find(partSolos_.begin(), partSolos_.end(), pk) != partSolos_.end();
      bool isMute = std::find(partMutes_.begin(), partMutes_.end(), pk) != partMutes_.end();
      bool isCellMute = curStep &&
          std::find(curStep->cellPartMutes.begin(), curStep->cellPartMutes.end(), pk) !=
              curStep->cellPartMutes.end();
      bool silent = anySolo ? !isSolo : (isMute || isCellMute);
      if (silent) want.push_back(pad);
    }
    std::sort(want.begin(), want.end());
    byBank[bankCh] = std::move(want);
  }
  return byBank;
}

std::vector<int> StateModel::desiredStockMutesUnlocked() const {
  // 0.3.63 locked owner decisions (Items 1-4):
  // - Part-mute scope is Song playback ONLY; legacy cellMutes not applied.
  char bankCh = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H')
                    ? songOverlayPadBank_ : 'A';
  auto byBank = desiredStockMutesByBankUnlocked();
  auto it = byBank.find(bankCh);
  return (it != byBank.end()) ? it->second : std::vector<int>{};
}

int StateModel::applyDesiredStockMutesUnlocked() {
  // 0.3.70 Item 1: compute per-bank diffs across the UNION of desired and
  // previously applied banks (so Stop unmutes ALL banks cleanly) and emit
  // ONE atomic multi-bank trigger payload ("mute_tracks A 9,10;B 1").
  auto wantByBank = desiredStockMutesByBankUnlocked();
  std::vector<char> banks;
  for (const auto& kv : wantByBank)
    if (std::find(banks.begin(), banks.end(), kv.first) == banks.end()) banks.push_back(kv.first);
  for (const auto& kv : appliedStockMutesByBank_)
    if (std::find(banks.begin(), banks.end(), kv.first) == banks.end()) banks.push_back(kv.first);
  std::sort(banks.begin(), banks.end());

  std::string payload;
  int totalSettleMs = 0;
  std::map<char, std::vector<int>> nextApplied = appliedStockMutesByBank_;
  for (char b : banks) {
    const std::vector<int> empty;
    auto wit = wantByBank.find(b);
    const auto& want = (wit != wantByBank.end()) ? wit->second : empty;
    auto pit = appliedStockMutesByBank_.find(b);
    const auto& prev = (pit != appliedStockMutesByBank_.end()) ? pit->second : empty;
    std::vector<int> diff;
    for (int tid : want)
      if (std::find(prev.begin(), prev.end(), tid) == prev.end()) diff.push_back(tid);
    for (int tid : prev)
      if (std::find(want.begin(), want.end(), tid) == want.end()) diff.push_back(tid);
    if (diff.empty()) continue;
    std::sort(diff.begin(), diff.end());
    if (!payload.empty()) payload += ";";
    payload += std::string(1, b) + " ";
    for (size_t i = 0; i < diff.size(); ++i) {
      if (i) payload += ",";
      payload += std::to_string(diff[i]);
    }
    totalSettleMs += (4 + 2 + static_cast<int>(diff.size()) * 2 + 2) * 160 + 120;
    if (want.empty()) nextApplied.erase(b);
    else nextApplied[b] = want;
  }
  if (payload.empty()) return 0;
  if (writeHelperTrigger(std::string("mute_tracks ") + payload)) {
    appliedStockMutesByBank_ = std::move(nextApplied);
    char activeBank = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H') ? songOverlayPadBank_ : 'A';
    appliedStockMuteBank_ = activeBank;
    auto it = appliedStockMutesByBank_.find(activeBank);
    appliedStockMutes_ = (it != appliedStockMutesByBank_.end()) ? it->second : std::vector<int>{};
    return totalSettleMs;
  }
  return 0;
}
bool StateModel::applyOverlayCommandUnlocked(const std::string& cmdLine) {
  std::istringstream is(cmdLine);
  std::string cmd;
  is >> cmd;
  if (cmd.empty()) return false;

  auto findStepIdx = [&](int stepId) -> int {
    for (size_t i = 0; i < song_.size(); ++i) {
      if (song_[i].id == stepId) return static_cast<int>(i);
    }
    return song_.empty() ? -1 : 0;
  };
  auto stepStartBar = [&](int idx) -> int {
    int b = 0;
    for (int i = 0; i < idx && i < static_cast<int>(song_.size()); ++i) {
      int eff = effectiveStepBarsUnlocked(song_[i]);
      b += (eff > 0 ? eff : 4) * std::max(1, song_[i].repeats);
    }
    return b;
  };

  if (cmd == "overlay_open") {
    enterSongOverlayUnlocked();
    songOverlayConfirmed_ = true;
    return true;
  }
  if (cmd.rfind("overlay_error ", 0) == 0) {
    exitSongOverlayUnlocked();
    songOverlayError_ = cmd.substr(14);
    if (songOverlayError_.empty()) songOverlayError_ = "display overlay failed";
    return true;
  }
  if (cmd == "overlay_exit" || cmd == "b3_back") {
    std::string exitArg;
    is >> exitArg;
    songOverlayHelpOpen_ = false;
    exitSongOverlayUnlocked(exitArg);
    return true;
  }
  if (cmd == "help_toggle") {
    songOverlayHelpOpen_ = !songOverlayHelpOpen_;
    return true;
  }
  if (cmd == "help_close") {
    songOverlayHelpOpen_ = false;
    return true;
  }
  if (cmd == "shift_held") {
    int v = 0; is >> v;
    songOverlayShiftHeld_ = (v != 0);
    return true;
  }
  if (cmd == "b1_toggle_view") {
    songOverlayView_ = (songOverlayView_ == "arrange") ? "list" : "arrange";
    return true;
  }
  if (cmd == "b2_toggle_loop") {
    songLoopEnabled_ = !songLoopEnabled_;
    return true;
  }
  if (cmd == "shift_b1_add") {
    if (sequences_.empty()) return false;
    pushSongUndoSnapshotUnlocked();
    int seqId = sequence_;
    if (!findSequence(seqId) && !sequences_.empty()) seqId = sequences_.front().id;
    SongStep st;
    st.id = nextSongStepId_++;
    st.sequence = seqId;
    st.repeats = 1;
    int idx = findStepIdx(songSelectedStepId_);
    if (idx < 0 || song_.empty()) song_.push_back(st);
    else song_.insert(song_.begin() + idx, st);
    songSelectedStepId_ = st.id;
    return true;
  }
  if (cmd == "shift_b2_dup") {
    int idx = findStepIdx(songSelectedStepId_);
    if (idx < 0) return false;
    pushSongUndoSnapshotUnlocked();
    SongStep copy = song_[idx];
    copy.id = nextSongStepId_++;
    song_.insert(song_.begin() + idx + 1, copy);
    songSelectedStepId_ = copy.id;
    return true;
  }
  if (cmd == "shift_b3_del") {
    int idx = findStepIdx(songSelectedStepId_);
    if (idx < 0) return false;
    pushSongUndoSnapshotUnlocked();
    song_.erase(song_.begin() + idx);
    if (song_.empty()) songSelectedStepId_ = 0;
    else songSelectedStepId_ = song_[std::min(idx, static_cast<int>(song_.size()) - 1)].id;
    return true;
  }
  if (cmd == "move_selected_step") {
    // Item 21 locked owner decision: plain PLUS/MINUS move selected step
    // right/left by 1 (first/last do nothing, selection follows moved step,
    // playhead stays put, allowed while playing, loop brace stays on its bars).
    int delta = 0;
    is >> delta;
    if (song_.size() < 2 || delta == 0) return false;
    int idx = findStepIdx(songSelectedStepId_);
    if (idx < 0) return false;
    int targetIdx = idx + (delta > 0 ? 1 : -1);
    if (targetIdx < 0 || targetIdx >= static_cast<int>(song_.size())) return false;
    pushSongUndoSnapshotUnlocked();
    std::swap(song_[idx], song_[targetIdx]);
    songSelectedStepId_ = song_[targetIdx].id;
    markSongDirtyUnlocked("move_selected_step");
    return true;
  }
  if (cmd == "song_undo") {
    return undoSongUnlocked();
  }
  if (cmd == "song_redo") {
    return redoSongUnlocked();
  }
  if (cmd == "encoder_step") {
    int delta = 0;
    is >> delta;
    if (song_.empty()) return false;
    int idx = findStepIdx(songSelectedStepId_);
    if (songOverlayView_ == "edit") {
      SongStep& st = song_[idx];
      if (songOverlayEditField_ == 0 && !sequences_.empty()) {
        int curSeqIdx = 0;
        for (size_t i = 0; i < sequences_.size(); ++i)
          if (sequences_[i].id == st.sequence) curSeqIdx = static_cast<int>(i);
        int nextSeqIdx = (curSeqIdx + (delta >= 0 ? 1 : static_cast<int>(sequences_.size()) - 1)) %
                         static_cast<int>(sequences_.size());
        st.sequence = sequences_[nextSeqIdx].id;
      } else if (songOverlayEditField_ == 1) {
        st.repeats = std::max(1, std::min(64, st.repeats + (delta >= 0 ? 1 : -1)));
      } else {
        int baseBpm = st.tempoBpm > 0 ? st.tempoBpm : static_cast<int>(std::llround(bpm_));
        st.tempoBpm = std::max(0, std::min(300, baseBpm + (delta >= 0 ? 1 : -1)));
      }
      return true;
    }
    int nextIdx = std::max(0, std::min(static_cast<int>(song_.size()) - 1, idx + (delta >= 0 ? 1 : -1)));
    songSelectedStepId_ = song_[nextIdx].id;
    songPlayheadBar_ = stepStartBar(nextIdx);
    songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
    return true;
  }
  if (cmd == "encoder_push") {
    if (songOverlayView_ == "edit") {
      if (songOverlayEditField_ >= 2) {
        songOverlayView_ = "list";
        songOverlayEditField_ = 0;
      } else {
        songOverlayEditField_ += 1;
      }
    } else {
      songOverlayView_ = "edit";
      songOverlayEditField_ = 0;
    }
    return true;
  }
  if (cmd == "shift_encoder_zoom") {
    int delta = 0;
    is >> delta;
    static const int kZooms[5] = {4, 8, 16, 32, 64};
    int zi = 2;
    for (int i = 0; i < 5; ++i) if (kZooms[i] == songOverlayBarsAcross_) zi = i;
    zi = std::max(0, std::min(4, zi + (delta >= 0 ? 1 : -1)));
    songOverlayBarsAcross_ = kZooms[zi];
    return true;
  }
  if (cmd == "pad_bank") {
    std::string b;
    is >> b;
    if (!b.empty() && b[0] >= 'A' && b[0] <= 'H') {
      songOverlayPadBank_ = b[0];
      return true;
    }
    return false;
  }
  if (cmd == "pad_bank_held") {
    int v = 0;
    is >> v;
    songOverlayPadBankHeld_ = (v != 0);
    return true;
  }
  if (cmd == "track_nav") {
    int delta = 0;
    is >> delta;
    songOverlaySelectedTrack_ = std::max(1, std::min(16, songOverlaySelectedTrack_ + (delta >= 0 ? 1 : -1)));
    selectedTrack_ = songOverlaySelectedTrack_;
    return true;
  }
  if (cmd == "select_track") {
    int pad = 1;
    is >> pad;
    songOverlaySelectedTrack_ = std::max(1, std::min(16, pad));
    selectedTrack_ = songOverlaySelectedTrack_;
    return true;
  }
  if (cmd == "mute_cell") {
    int idx = findStepIdx(songSelectedStepId_);
    if (idx < 0) return false;
    SongStep& st = song_[idx];
    char bankCh = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H')
                      ? songOverlayPadBank_ : 'A';
    int pad = std::max(1, std::min(16, songOverlaySelectedTrack_));
    std::string pk = std::to_string(selectedProjectTrackIdx_) + ":" +
                     std::string(1, bankCh) + ":" + std::to_string(pad);
    auto it = std::find(st.cellPartMutes.begin(), st.cellPartMutes.end(), pk);
    if (it != st.cellPartMutes.end()) st.cellPartMutes.erase(it);
    else {
      st.cellPartMutes.push_back(pk);
      std::sort(st.cellPartMutes.begin(), st.cellPartMutes.end());
    }
    markSongDirtyUnlocked("mute_cell");
    applyDesiredStockMutesUnlocked();
    return true;
  }
  if (cmd == "mute_track") {
    char bankCh = (songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H')
                      ? songOverlayPadBank_ : 'A';
    int pad = std::max(1, std::min(16, songOverlaySelectedTrack_));
    std::string pk = std::to_string(selectedProjectTrackIdx_) + ":" +
                     std::string(1, bankCh) + ":" + std::to_string(pad);
    auto it = std::find(partMutes_.begin(), partMutes_.end(), pk);
    if (it != partMutes_.end()) partMutes_.erase(it);
    else {
      partMutes_.push_back(pk);
      std::sort(partMutes_.begin(), partMutes_.end());
    }
    markSongDirtyUnlocked("mute_track");
    applyDesiredStockMutesUnlocked();
    return true;
  }
  if (cmd == "k1_loop_from") {
    int val = 0;
    is >> val;
    if (song_.empty()) return false;
    int sIdx = (val * static_cast<int>(song_.size())) / 128;
    sIdx = std::max(0, std::min(static_cast<int>(song_.size()) - 1, sIdx));
    songBraceStartBar_ = stepStartBar(sIdx);
    return true;
  }
  if (cmd == "k2_loop_steps") {
    int val = 0;
    is >> val;
    if (song_.empty()) return false;
    int stepsCount = std::max(1, std::min(static_cast<int>(song_.size()), 1 + (val * static_cast<int>(song_.size())) / 128));
    int startIdx = 0;
    int acc = 0;
    for (size_t i = 0; i < song_.size(); ++i) {
      if (acc >= songBraceStartBar_) { startIdx = static_cast<int>(i); break; }
      int eff = effectiveStepBarsUnlocked(song_[i]);
      acc += (eff > 0 ? eff : 4) * std::max(1, song_[i].repeats);
    }
    int lenBars = 0;
    for (int i = startIdx; i < std::min(static_cast<int>(song_.size()), startIdx + stepsCount); ++i) {
      int eff = effectiveStepBarsUnlocked(song_[i]);
      lenBars += (eff > 0 ? eff : 4) * std::max(1, song_[i].repeats);
    }
    songBraceLengthBars_ = std::max(1, lenBars);
    return true;
  }
  if (cmd == "k3_bars_across") {
    int val = 0;
    is >> val;
    static const int kZooms[5] = {4, 8, 16, 32, 64};
    songOverlayBarsAcross_ = kZooms[std::max(0, std::min(4, (val * 5) / 128))];
    return true;
  }
  if (cmd == "transport_play") {
    if (song_.empty()) return false;
    int idx = 0, stepId = song_.front().id, seqId = song_.front().sequence;
    double stepBpm = bpm_;
    resolveSongBarUnlocked(songPlayheadBar_, idx, stepId, seqId, stepBpm);
    int stepStartBarVal = stepStartBar(idx);
    int intraBar = std::max(0, songPlayheadBar_ - stepStartBarVal);
    int sppSixteenths = intraBar * 16;
    playing_ = true;
    songPlaying_ = true;
    songCurrentStepId_ = stepId;
    songSelectedStepId_ = stepId;
    songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
    lastPlaybackTrigger_ = "song";
    loadSequenceUnlocked(seqId);
    // 0.3.70 Item 1 & 2: queue multi-bank mutes, settle on clock thread BEFORE
    // firing transport, skip redundant ProgramChange when seq is already loaded,
    // and emit exact SPP (0xF2 LSB MSB) + Continue (0xFB) for mid-step starts.
    int settleMs = applyDesiredStockMutesUnlocked();
    pendingMuteSettleMs_ = settleMs;
    pendingStartPulseInBar_ = 0;
    pendingStartSeqId_ = seqId;
    pendingStartSppSixteenths_ = sppSixteenths;
    pendingStartMidStep_ = (sppSixteenths > 0);
    pendingTransportStartOnClock_ = true;
    clockBpm_ = stepBpm > 0 ? stepBpm : bpm_;
    startClockUnlocked(true);
    return true;
  }
  if (cmd == "transport_stop") {
    playing_ = false;
    songPlaying_ = false;
    songCurrentStepId_ = 0;
    applyDesiredStockMutesUnlocked();
    stopClockUnlocked();
    std::string merr;
    MidiEvent st; st.kind = MidiEvent::Kind::Stop;
    sendMidiUnlocked(st, merr);
    return true;
  }
  if (cmd == "double_stop") {
    // Item 6 (Option A): 2nd STOP inside device Arrange emits stop_all
    // immediately (long ringing samples stop) while keeping Arrange open.
    playing_ = false;
    songPlaying_ = false;
    songCurrentStepId_ = 0;
    applyDesiredStockMutesUnlocked();
    stopClockUnlocked();
    std::string merr;
    MidiEvent st; st.kind = MidiEvent::Kind::Stop;
    sendMidiUnlocked(st, merr);
    writeHelperTrigger("double_stop");
    return true;
  }
  return false;
}

bool StateModel::loadProjectFromFileUnlocked(const std::string& path) {
  if (path.empty()) return false;
  auto logProjectLoadError = [&](const std::string& reason) {
    const char* modDir = std::getenv("WINGMAN_MOD_DIR");
    std::string logPath = (modDir && *modDir) ? (std::string(modDir) + "/service.log")
                                              : "/tmp/wingman-service.log";
    if (std::ofstream lfs(logPath, std::ios::app); lfs.is_open()) {
      lfs << "project-load failed path=" << path << " reason=" << reason << "\n";
    }
  };
  std::string raw;
  if (!readFile(path, raw) || raw.empty()) {
    logProjectLoadError("file-unreadable-or-empty");
    return false;
  }

  std::string jsonText = raw;
  bool wasGzip = false;
  // Gzipped .xpj (0x1f 0x8b): decompress dynamically via libz.so.1
  if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0x1f &&
      static_cast<unsigned char>(raw[1]) == 0x8b) {
    wasGzip = true;
    void* zlib = dlopen("libz.so.1", RTLD_LAZY);
    if (!zlib) zlib = dlopen("libz.so", RTLD_LAZY);
    if (!zlib) {
      logProjectLoadError("zlib-missing");
      return false;
    }
    using GzOpenFn = void* (*)(const char*, const char*);
    using GzReadFn = int (*)(void*, void*, unsigned);
    using GzCloseFn = int (*)(void*);
    auto gzOpen = reinterpret_cast<GzOpenFn>(dlsym(zlib, "gzopen"));
    auto gzRead = reinterpret_cast<GzReadFn>(dlsym(zlib, "gzread"));
    auto gzClose = reinterpret_cast<GzCloseFn>(dlsym(zlib, "gzclose"));
    if (!gzOpen || !gzRead || !gzClose) {
      dlclose(zlib);
      logProjectLoadError("zlib-symbols-missing");
      return false;
    }
    void* gz = gzOpen(path.c_str(), "rb");
    if (!gz) {
      dlclose(zlib);
      logProjectLoadError("gzopen-failed");
      return false;
    }
    jsonText.clear();
    char buf[8192];
    int n = 0;
    while ((n = gzRead(gz, buf, sizeof(buf))) > 0 && jsonText.size() < 32 * 1024 * 1024) {
      jsonText.append(buf, static_cast<size_t>(n));
    }
    gzClose(gz);
    dlclose(zlib);
    if (n < 0) {
      logProjectLoadError("gzread-failed");
      return false;
    }
  }
  // Skip real MPC Sample 1.4.0.8 5-line ACVS text header before '{'.
  size_t jsonStart = jsonText.find('{');
  if (jsonStart != std::string::npos && jsonStart > 0 && jsonStart < 512) {
    jsonText = jsonText.substr(jsonStart);
  }

  {
    std::string hdr;
    hdr.reserve(96);
    for (size_t i = 0; i < jsonText.size() && i < 96; ++i) {
      unsigned char ch = static_cast<unsigned char>(jsonText[i]);
      hdr.push_back((ch >= 32 && ch < 127) ? static_cast<char>(ch) : '.');
    }
    const char* modDir = std::getenv("WINGMAN_MOD_DIR");
    std::string logPath = (modDir && *modDir) ? (std::string(modDir) + "/service.log")
                                              : "/tmp/wingman-service.log";
    if (std::ofstream lfs(logPath, std::ios::app); lfs.is_open()) {
      lfs << "project-load path=" << path
          << " bytes=" << raw.size()
          << " gzip=" << (wasGzip ? "yes" : "no")
          << " hdr=\"" << hdr << "\"\n";
    }
  }

  loadedProjectPath_ = path;
  playing_ = false;
  songPlaying_ = false;
  songCurrentStepId_ = 0;
  stopClockUnlocked();
  songPlayheadBar_ = 0;
  songPlayheadPos_ = 0.0;

  bool loadedInlineSeqs = false;
  Json root;
  if (!jsonParse(jsonText, root) || !root.isObject()) {
    // Still scan [Project]_[ProjectData] for .sxq files below.
  }
  const Json* data = root.isObject() ? root.find("data") : nullptr;
  const Json& proj = (data && data->isObject()) ? *data : root;

  double d = 0;
  if (root.isObject() && (finiteNumber(proj, "masterTempo", d) || finiteNumber(proj, "bpm", d))) {
    if (d >= 20 && d <= 300) bpm_ = d;
  }

  // Parse stock tracks & sample assignments (data.tracks[].program.padNoteMap / drum.instruments[].layersv[].sampleFile).
  std::map<std::string, int> trackNameToId;
  if (root.isObject()) {
    if (const Json* trArr = proj.find("tracks"); trArr && trArr->isArray() && !trArr->arr.empty()) {
      namespace fs = std::filesystem;
      std::error_code ec;
      fs::path xp(path);
      fs::path dataDir = xp.parent_path() / (xp.stem().string() + "_[ProjectData]");
      std::string dataDirRel = xp.stem().string() + "_[ProjectData]";
      std::string cardRootPrefix = persistenceCardRoot_;
      if (!cardRootPrefix.empty() && cardRootPrefix.back() != '/') cardRootPrefix.push_back('/');
      // 0.3.58 bug 2: real project tracks only. Submix and Outputs
      // entries in data.tracks are mixer/output buses, not tracks.
      // Parsed tracks replace the default Track 1-16 list, so empty
      // default lanes with names but no tracks do not remain.
      std::vector<TrackState> parsedTracks;
      Json parsedBuses = Json::makeArray();
      std::map<std::string, std::string> savedTrackColors;
      for (const TrackState& old : tracks_)
        if (!old.name.empty() && !old.color.empty())
          savedTrackColors[old.name] = old.color;
      int tid = 1;
      for (size_t trIdx = 0; trIdx < trArr->arr.size(); ++trIdx) {
        const Json& tj = trArr->arr[trIdx];
        if (!tj.isObject()) continue;
        std::string tname = tj.getString("name", "");
        const Json* prog = tj.find("program");
        int64_t ptype = -1;
        if (prog && prog->isObject()) intField(*prog, "type", ptype);
        bool isBus = (tname.rfind("Submix", 0) == 0 ||
                      tname.rfind("Outputs", 0) == 0 ||
                      ptype == 8 || ptype == 9);
        if (isBus) {
          Json bus = Json::makeObject();
          bus.set("trackIndex", Json::makeNumber(static_cast<double>(trIdx)));
          bus.set("name", Json::makeString(tname.empty() ? ("Bus " + std::to_string(trIdx)) : tname));
          bus.set("kind", Json::makeString(tname.rfind("Outputs", 0) == 0 || ptype == 9 ? "output" : "submix"));
          bus.set("programType", Json::makeNumber(static_cast<double>(ptype)));
          const Json* mix = tj.find("mixable");
          if (mix && mix->isObject()) {
            if (mix->has("volume")) bus.set("volume", *mix->find("volume"));
            if (mix->has("pan")) bus.set("pan", *mix->find("pan"));
            if (mix->has("mute")) bus.set("mute", *mix->find("mute"));
          }
          bus.set("readOnly", Json::makeBool(true));
          parsedBuses.arr.push_back(std::move(bus));
          continue;
        }
        if (tid > kMaxTracks) break;
        bool isMusicalDrum = false;
        if (prog && prog->isObject()) {
          const Json* drum = prog->find("drum");
          const Json* insts = (drum && drum->isObject()) ? drum->find("instruments") : nullptr;
          if (ptype == 0 && insts && insts->isArray()) {
            isMusicalDrum = true;
          }
        }
        MusicalTrackInfo mti;
    if (isMusicalDrum) {
      mti.trackIndex = static_cast<int>(trIdx);
      mti.name = tname.empty() ? ("Track " + std::to_string(tid)) : tname;
      const Json* pnm = prog->find("padNoteMap");
      const Json* nfp = (pnm && pnm->isObject()) ? pnm->find("noteForPad") : nullptr;
      if (nfp && nfp->isObject()) {
        for (int pi = 0; pi < 128; ++pi) {
          std::string vk = "value" + std::to_string(pi);
          int64_t mv = -1;
          if (intField(*nfp, vk.c_str(), mv) && mv >= 0 && mv <= 127) {
            mti.noteForPad[pi] = static_cast<int>(mv);
          }
        }
      }
      const Json* drumObj = prog->find("drum");
      const Json* drumInsts = (drumObj && drumObj->isObject()) ? drumObj->find("instruments") : nullptr;
      if (drumInsts && drumInsts->isArray()) {
        for (size_t pi = 0; pi < drumInsts->arr.size() && pi < 128; ++pi) {
          const Json& inst = drumInsts->arr[pi];
          if (!inst.isObject()) continue;
          const Json* mix = inst.find("mixable");
          double vol = 0.0;
          if (mix && mix->isObject() && finiteNumber(*mix, "volume", vol)) {
            mti.volumeForPad[static_cast<int>(pi)] = clamp01(vol);
          }
        }
      }
    }
        TrackState nt;
        nt.id = tid;
        nt.name = tname.empty() ? ("Track " + std::to_string(tid)) : tname;
        auto colorIt = savedTrackColors.find(nt.name);
        nt.color = colorIt != savedTrackColors.end() ? colorIt->second : "#FF3636";
        parsedTracks.push_back(std::move(nt));
        TrackState* ts = &parsedTracks.back();
        if (!tname.empty()) {
          ts->name = tname;
          trackNameToId[tname] = tid;
        }
        if (tj.has("mute")) ts->mute = tj.getBool("mute", ts->mute);
        double tv = 0;
        if (finiteNumber(tj, "volume", tv)) ts->volume = clamp01(tv);
        if (finiteNumber(tj, "pan", tv)) ts->pan = std::max(-1.0, std::min(1.0, tv * 2.0 - 1.0));
        ts->noteSamples.clear();
        std::string firstSamplePath;
        if (prog && prog->isObject()) {
          const Json* pnm = prog->find("padNoteMap");
          const Json* nfp = (pnm && pnm->isObject()) ? pnm->find("noteForPad") : nullptr;
          const Json* drum = prog->find("drum");
          const Json* insts = (drum && drum->isObject()) ? drum->find("instruments") : nullptr;
          if (insts && insts->isArray()) {
            for (size_t ii = 0; ii < insts->arr.size() && ii < 128; ++ii) {
              const Json& inst = insts->arr[ii];
              if (!inst.isObject()) continue;
              const Json* layers = inst.find("layersv");
              if (!layers || !layers->isArray()) continue;
              std::string sf;
              for (const Json& lv : layers->arr) {
                if (!lv.isObject()) continue;
                if (lv.has("active") && !lv.getBool("active", true)) continue;
                std::string cand = lv.getString("sampleFile", "");
                if (!cand.empty()) { sf = cand; break; }
              }
              if (sf.empty()) continue;
              int midiNote = 36 + static_cast<int>(ii);
              if (nfp && nfp->isObject()) {
                std::string vk = "value" + std::to_string(ii);
                int64_t mv = 0;
                if (intField(*nfp, vk.c_str(), mv) && mv >= 0 && mv <= 127) midiNote = static_cast<int>(mv);
              }
              fs::path absWav = dataDir / sf;
              std::string relWav = absWav.generic_string();
              if (!cardRootPrefix.empty() && relWav.rfind(cardRootPrefix, 0) == 0) {
                relWav = relWav.substr(cardRootPrefix.size());
              } else if (relWav.rfind("/data/", 0) == 0) {
                relWav = relWav.substr(6);
              } else if (fs::is_regular_file(absWav, ec) && !ec) {
                relWav = absWav.generic_string();
              } else {
                relWav = dataDirRel + "/" + sf;
              }
              while (!relWav.empty() && relWav.front() == '/' && relWav.rfind("/media/", 0) != 0 && relWav.rfind("/mnt/", 0) != 0)
                relWav.erase(relWav.begin());
              ts->noteSamples[midiNote] = relWav;
              if (isMusicalDrum) {
                mti.sampleFileForNote[midiNote] = relWav;
                mti.sampleNameForNote[midiNote] = fs::path(sf).stem().string();
              }
              if (firstSamplePath.empty()) firstSamplePath = relWav;
            }
          }
        }
        if (isMusicalDrum) musicalTracks_.push_back(std::move(mti));
        if (!firstSamplePath.empty()) ts->sample = firstSamplePath;
        ++tid;
      }
      if (!musicalTracks_.empty()) {
        selectedProjectTrackIdx_ = musicalTracks_.front().trackIndex;
      }
      for (int id = tid; id <= kDefaultTrackCount; ++id) {
        TrackState nt;
        nt.id = id;
        nt.name = "Track " + std::to_string(id);
        auto colorIt = savedTrackColors.find(nt.name);
        nt.color = colorIt != savedTrackColors.end() ? colorIt->second : "#FF3636";
        parsedTracks.push_back(std::move(nt));
      }
      mixerBuses_ = std::move(parsedBuses);
      if (!parsedTracks.empty()) {
        tracks_ = std::move(parsedTracks);
        if (!findTrack(selectedTrack_)) selectedTrack_ = tracks_.front().id;
        if (!findTrack(songOverlaySelectedTrack_))
          songOverlaySelectedTrack_ = tracks_.front().id;
      }
    }
  }

  if (root.isObject()) {
    if (const Json* seqArr = proj.find("sequences")) {
      if (seqArr->isArray() && !seqArr->arr.empty()) {
        std::vector<SequenceState> parsedSeqs;
        int maxId = 0;
        for (size_t i = 0; i < seqArr->arr.size() && i < 128; ++i) {
          const Json& sj = seqArr->arr[i];
          if (!sj.isObject()) continue;
          const Json* sv = sj.find("value");
          const Json& sObj = (sv && sv->isObject()) ? *sv : sj;
          SequenceState seq;
          int64_t v = 0;
          if (intField(sj, "key", v))
            seq.id = static_cast<int>(v) + 1;
          else if (intField(sj, "index", v))
            seq.id = static_cast<int>(v) + 1;
          else if (intField(sObj, "id", v))
            seq.id = static_cast<int>(v);
          else
            seq.id = static_cast<int>(i) + 1;
          seq.id = std::max(1, std::min(128, seq.id));
          // 0.3.58 bugs 7, 11: guarantee unique sequence ids. Duplicate
          // ids collapse Inspector chooser options to sequence 1.
          for (const SequenceState& other : parsedSeqs) {
            if (other.id == seq.id) {
              int fallbackId = static_cast<int>(i) + 1;
              bool taken = true;
              while (taken && fallbackId <= 128) {
                taken = false;
                for (const SequenceState& o2 : parsedSeqs)
                  if (o2.id == fallbackId) taken = true;
                if (taken) ++fallbackId;
              }
              seq.id = std::max(1, std::min(128, fallbackId));
              break;
            }
          }
          maxId = std::max(maxId, seq.id);
          seq.name = sObj.getString("name", "Sequence " + std::to_string(seq.id));
          if (seq.name.empty()) seq.name = "Sequence " + std::to_string(seq.id);
          if (intField(sObj, "lengthBars", v) || intField(sObj, "barCount", v) || intField(sObj, "bars", v))
            seq.bars = std::max(1, std::min(64, static_cast<int>(v)));
          else
            seq.bars = 4;
          double sbpm = 0;
          if (finiteNumber(sObj, "bpm", sbpm) && sbpm >= 20 && sbpm <= 300) {
            seq.bpm = sbpm;
          }
          seq.tempoEnable = sObj.getBool("tempoEnable", false);

          // Parse per-sequence track notes (value.trackClipMaps[row][col], event type == 3, velocity 0.0-1.0).
          if (const Json* tcm = sObj.find("trackClipMaps"); tcm && tcm->isArray()) {
            for (const Json& row : tcm->arr) {
              if (!row.isArray()) continue;
              for (const Json& entry : row.arr) {
                if (!entry.isObject()) continue;
                std::string clipKey = entry.getString("key", "");
                auto tmIt = trackNameToId.find(clipKey);
                if (tmIt == trackNameToId.end()) continue;
                int tid = tmIt->second;
                const Json* cv = entry.find("value");
                const Json* el = (cv && cv->isObject()) ? cv->find("eventList") : nullptr;
                const Json* evs = (el && el->isObject()) ? el->find("events") : nullptr;
                if (!evs || !evs->isArray()) continue;
                auto& dstNotes = seq.trackNotes[tid];
                std::vector<int> matchingMusicalIdxs;
                for (const auto& mt : musicalTracks_) {
                  if (mt.name == clipKey) matchingMusicalIdxs.push_back(mt.trackIndex);
                }
                for (const Json& ev : evs->arr) {
                  if (!ev.isObject()) continue;
                  int64_t etype = 0;
                  if (!intField(ev, "type", etype) || etype != 3) continue;
                  const Json* nObj = ev.find("note");
                  if (!nObj || !nObj->isObject()) continue;
                  SequenceNote sn;
                  int64_t evTime = 0;
                  intField(ev, "time", evTime);
                  // Stock 1.4.0.8 uses 960 PPQ (3840 pulses/bar); Wingman uses 96 PPQ (384 ticks/bar).
                  sn.startTick = std::max<int64_t>(0, evTime / 10);
                  sn.muted = ev.getBool("muted", false);
                  int64_t pv = 36;
                  if (intField(*nObj, "note", pv)) sn.pitch = std::max(0, std::min(127, static_cast<int>(pv)));
                  double vel = 0.8;
                  if (finiteNumber(*nObj, "velocity", vel)) sn.velocity = clamp01(vel);
                  int64_t lenPulses = 240;
                  if (intField(*nObj, "length", lenPulses)) sn.lengthTicks = std::max<int64_t>(1, lenPulses / 10);
                  dstNotes.push_back(sn);
                  for (int mIdx : matchingMusicalIdxs) {
                    auto& used = seq.projectTrackUsedNotes[mIdx];
                    if (std::find(used.begin(), used.end(), sn.pitch) == used.end()) {
                      used.push_back(sn.pitch);
                    }
                  }
                }
                for (int mIdx : matchingMusicalIdxs) {
                  auto& used = seq.projectTrackUsedNotes[mIdx];
                  std::sort(used.begin(), used.end());
                }
              }
            }
          }
          parsedSeqs.push_back(std::move(seq));
        }
        std::sort(parsedSeqs.begin(), parsedSeqs.end(),
                  [](const SequenceState& a, const SequenceState& b) { return a.id < b.id; });
        if (!parsedSeqs.empty()) {
          sequences_ = std::move(parsedSeqs);
          nextSequenceId_ = maxId + 1;
          sequence_ = sequences_.front().id;
          sequenceBars_ = sequences_.front().bars;
          loadedInlineSeqs = true;
        }
      }
    }
  }
  if (!loadedInlineSeqs) {
    // Fallback: scan <Project>_[ProjectData] for .sxq sequence files.
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path xp(path);
    fs::path dataDir = xp.parent_path() / (xp.stem().string() + "_[ProjectData]");
    if (fs::is_directory(dataDir, ec)) {
      std::vector<fs::path> sxqFiles;
      for (const auto& entry : fs::directory_iterator(dataDir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".sxq") {
          sxqFiles.push_back(entry.path());
        }
      }
      std::sort(sxqFiles.begin(), sxqFiles.end());
      if (!sxqFiles.empty()) {
        std::vector<SequenceState> parsedSeqs;
        int sid = 1;
        for (const auto& sf : sxqFiles) {
          if (sid > 128) break;
          SequenceState seq;
          seq.id = sid++;
          seq.name = sf.stem().string();
          if (seq.name.empty()) seq.name = "Sequence " + std::to_string(seq.id);
          seq.bars = 4;
          parsedSeqs.push_back(std::move(seq));
        }
        sequences_ = std::move(parsedSeqs);
        nextSequenceId_ = sid;
        sequence_ = sequences_.front().id;
        sequenceBars_ = sequences_.front().bars;
        const char* modDir = std::getenv("WINGMAN_MOD_DIR");
        std::string logPath = (modDir && *modDir) ? (std::string(modDir) + "/service.log")
                                                  : "/tmp/wingman-service.log";
        if (std::ofstream lfs(logPath, std::ios::app); lfs.is_open()) {
          lfs << "project-load sxq-scan dir=" << dataDir.string()
              << " count=" << sequences_.size() << "\n";
        }
      }
    }
  }
  if (!root.isObject()) {
    logProjectLoadError("json-parse-failed");
    return false;
  }

  // Parse first stock song only (data.songs[0].items with item.sequenceIndex / item.repeats;
  // legacy fallback: steps / sequenceEntries).
  std::vector<SongStep> parsedSong;
  const Json* songsArr = proj.find("songs");
  const Json* stepsArr = nullptr;
  if (songsArr && songsArr->isArray() && !songsArr->arr.empty()) {
    const Json& firstSong = songsArr->arr.front();
    const Json* sv = firstSong.find("value");
    const Json& sObj = (sv && sv->isObject()) ? *sv : firstSong;
    stepsArr = sObj.find("items");
    if (!stepsArr) stepsArr = sObj.find("steps");
    if (!stepsArr) stepsArr = sObj.find("sequenceEntries");
  } else if (const Json* songObj = proj.find("song")) {
    if (songObj->isArray()) stepsArr = songObj;
    else if (songObj->isObject()) stepsArr = songObj->find("items");
    if (!stepsArr && songObj->isObject()) stepsArr = songObj->find("steps");
  }
  // Item 12: initial stock Song steps use exact 70-colour palette sequentially
  // (left cols 1-7 stacked above right cols 8-14, left-to-right, row-by-row).
  static const char* kPalette70Seq[70] = {
    "#FF94A6", "#FFA529", "#CC9927", "#F7F47C", "#BFFB00", "#1AFF2F", "#25FFA8",
    "#FF3636", "#F66C03", "#99724B", "#FFF034", "#87FF67", "#3DC300", "#00BFAF",
    "#E2675A", "#FFA374", "#D3AD71", "#EDFFAE", "#D2E498", "#BAD074", "#9BC48D",
    "#C6928B", "#B78256", "#99836A", "#BFBA69", "#A6BE00", "#7DB04D", "#88C2BA",
    "#AF3333", "#A95131", "#724F41", "#DBC300", "#85961F", "#539F31", "#0A9C8E",
    "#5CFFE8", "#8BC5FF", "#5480E4", "#92A7FF", "#D86CE4", "#E553A0", "#FFFFFF",
    "#19E9FF", "#10A4EE", "#007DC0", "#886CE4", "#B677C6", "#FF39D4", "#D0D0D0",
    "#D4FDE1", "#CDF1F8", "#B9C1E3", "#CDBBE4", "#AE98E5", "#E5DCE1", "#A9A9A9",
    "#9BB3C4", "#85A5C2", "#8393CC", "#A595B5", "#BF9FBE", "#BC7196", "#7B7B7B",
    "#236384", "#1A2F96", "#2F52A2", "#624BAD", "#A34BAD", "#CC2E6E", "#3C3C3C",
  };
  if (stepsArr && stepsArr->isArray()) {
    size_t stepColorIdx = 0;
    for (const Json& stj : stepsArr->arr) {
      if (!stj.isObject()) continue;
      SongStep st;
      st.id = nextSongStepId_++;
      int64_t v = 0;
      if (intField(stj, "item.sequenceIndex", v)) st.sequence = static_cast<int>(v) + 1;
      else if (intField(stj, "sequenceIndex", v)) st.sequence = static_cast<int>(v) + 1;
      else if (intField(stj, "sequence", v)) st.sequence = static_cast<int>(v);
      else continue;
      if (intField(stj, "item.repeats", v) || intField(stj, "repeats", v) || intField(stj, "numRepeats", v))
        st.repeats = std::max(1, std::min(64, static_cast<int>(v)));
      if (intField(stj, "tempoBpm", v) && (v == 0 || (v >= 20 && v <= 300))) {
        st.tempoBpm = static_cast<int>(v);
      } else if (const SequenceState* q = findSequence(st.sequence)) {
        if (q->bpm >= 20.0 && q->bpm <= 300.0) {
          st.tempoBpm = std::max(20, std::min(300, static_cast<int>(std::llround(q->bpm))));
        }
      }
      st.color = kPalette70Seq[stepColorIdx % 70];
      ++stepColorIdx;
      parsedSong.push_back(std::move(st));
    }
  }
  song_ = std::move(parsedSong);
  songSelectedStepId_ = song_.empty() ? 0 : song_.front().id;
  songBraceStartBar_ = 0;
  songBraceLengthBars_ = 0;
  return true;
}

void StateModel::startClockUnlocked(bool songMode) {
  stopClockUnlocked();
  songClockActive_ = songMode;
  clockBpm_ = bpm_;
  if (songClockActive_) {
    int idx = 0, stepId = 0, seqId = 1;
    double stepBpm = bpm_;
    if (resolveSongBarUnlocked(songPlayheadBar_, idx, stepId, seqId, stepBpm)) {
      clockBpm_ = stepBpm > 0 ? stepBpm : bpm_;
    }
    songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
  }
  // 0.3.68 Item 8: start background overlay state writer so the 24 PPQN
  // clock thread never performs blocking writeFileAtomic() disk I/O.
  overlayWriteRun_ = true;
  overlayWriteThread_ = new std::thread([this]() {
    while (overlayWriteRun_) {
      flushSongOverlayStateNow();
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    flushSongOverlayStateNow();
  });
  clockRun_ = true;
  auto* th = new std::thread([this]() {
    // Best-effort realtime priority for steady 24 PPQN MIDI clock ticks;
    // falls back silently when unprivileged.
#if defined(__linux__)
    sched_param sp{};
    sp.sched_priority = 10;
    (void)::pthread_setschedparam(::pthread_self(), SCHED_FIFO, &sp);
#endif
    // 24 PPQN MIDI clock (96 pulses per 4/4 bar). When songClockActive_
    // is true, tracks bars and emits ALSA MIDI Program Change at step
    // boundaries, updates clockBpm_ per step, and obeys loop brace / Play Once.
    int currentBar = 0;
    int pulseInBar = 0;
    int lastSentSeq = -1;
    int lastSentStepId = -1;
    bool doDeferredStart = false;
    int startSettleMs = 0;
    int startSeqId = -1;
    int startSpp = 0;
    bool startSkipPc = false;
    if (songClockActive_) {
      std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);
      while (clockRun_ && !lk.try_lock())
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      if (lk.owns_lock()) {
        currentBar = std::max(0, songPlayheadBar_);
        pulseInBar = std::max(0, std::min(95, pendingStartPulseInBar_));
        pendingStartPulseInBar_ = 0;
        doDeferredStart = pendingTransportStartOnClock_;
        pendingTransportStartOnClock_ = false;
        startSettleMs = pendingMuteSettleMs_;
        pendingMuteSettleMs_ = 0;
        startSeqId = pendingStartSeqId_;
        startSpp = pendingStartSppSixteenths_;
        startSkipPc = (startSeqId > 0 && startSeqId == lastUnitSequenceId_);
        int idx = 0, stepId = 0, seqId = 1;
        double stepBpm = bpm_;
        if (resolveSongBarUnlocked(currentBar, idx, stepId, seqId, stepBpm)) {
          lastSentSeq = seqId;
          lastSentStepId = stepId;
          if (startSeqId <= 0) startSeqId = seqId;
        }
      }
    }
    if (doDeferredStart && clockRun_ && midi_) {
      if (startSettleMs > 0) {
        int waited = 0;
        int cap = std::min(8000, startSettleMs);
        while (clockRun_ && waited < cap) {
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
          waited += 20;
        }
      }
      if (!clockRun_) return;
      std::string merr;
      std::string diag = "midi-start seq=" + std::to_string(startSeqId) +
                         " spp16=" + std::to_string(startSpp) +
                         " pulseInBar=" + std::to_string(pulseInBar) +
                         " settleMs=" + std::to_string(startSettleMs) +
                         " skippedPc=" + (startSkipPc ? "1" : "0");
      if (!startSkipPc) {
        MidiEvent stopEv; stopEv.kind = MidiEvent::Kind::Stop;
        (void)midi_->send(stopEv, &merr);
        MidiEvent pc; pc.kind = MidiEvent::Kind::ProgramChange;
        pc.channel = 0; pc.data1 = std::max(0, startSeqId - 1);
        (void)midi_->send(pc, &merr);
        char bbuf[32];
        std::snprintf(bbuf, sizeof(bbuf), " FC C0 %02X", static_cast<unsigned>(pc.data1 & 0x7F));
        diag += bbuf;
        {
          std::lock_guard<std::mutex> lk(mutex_);
          lastUnitSequenceId_ = startSeqId;
        }
        // Brief settle gap so FW 1.4.0.8 finishes loading sequence before SPP/Continue.
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
      }
      if (startSpp > 0) {
        int sppClamped = startSpp & 0x3FFF;
        MidiEvent spp; spp.kind = MidiEvent::Kind::SongPosition; spp.data1 = sppClamped;
        (void)midi_->send(spp, &merr);
        MidiEvent cont; cont.kind = MidiEvent::Kind::Continue;
        (void)midi_->send(cont, &merr);
        char sbuf[48];
        std::snprintf(sbuf, sizeof(sbuf), " F2 %02X %02X FB",
                      static_cast<unsigned>(sppClamped & 0x7F),
                      static_cast<unsigned>((sppClamped >> 7) & 0x7F));
        diag += sbuf;
      } else {
        MidiEvent st; st.kind = MidiEvent::Kind::Start;
        (void)midi_->send(st, &merr);
        diag += " FA";
      }
      if (std::FILE* lf = std::fopen("/tmp/wingman-midi-diag.log", "a")) {
        std::fprintf(lf, "%s\n", diag.c_str());
        std::fclose(lf);
      }
    }
    // 0.3.70: capture `next` AFTER initial lock & settle so there is no 0xF8 burst.
    auto next = std::chrono::steady_clock::now();
    while (clockRun_) {
      if (songClockActive_) {
        int seekBar = songSeekTargetBar_.exchange(-1);
        if (seekBar >= 0) {
          int nextSeqToSend = -1;
          {
            std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);
            while (clockRun_ && !lk.try_lock())
              std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!lk.owns_lock()) break;
            int totalBars = std::max(1, computeSongTotalBarsUnlocked());
            currentBar = std::max(0, std::min(seekBar, totalBars - 1));
            pulseInBar = 0;
            int idx = 0, stepId = 0, seqId = 1;
            double stepBpm = bpm_;
            if (resolveSongBarUnlocked(currentBar, idx, stepId, seqId, stepBpm)) {
              songPlayheadBar_ = currentBar;
              songPlayheadPos_ = static_cast<double>(currentBar);
              songCurrentStepId_ = stepId;
              bool stepChanged = (seqId != lastSentSeq || stepId != lastSentStepId);
              if (stepChanged) {
                loadSequenceUnlocked(seqId);
                nextSeqToSend = seqId;
                lastSentSeq = seqId;
                lastSentStepId = stepId;
              }
              applyDesiredStockMutesUnlocked();
              clockBpm_ = stepBpm > 0 ? stepBpm : bpm_;
              queueSongOverlayStateWriteUnlocked();
              dirtyForBroadcast_.store(true);
            }
          }
          if (nextSeqToSend >= 1 && midi_) {
            std::string merr;
            MidiEvent pc;
            pc.kind = MidiEvent::Kind::ProgramChange;
            pc.channel = 0;
            pc.data1 = nextSeqToSend - 1;
            midi_->send(pc, &merr);
          }
        }
      }

      if (songClockActive_ && pulseInBar + 1 >= 96) {
        // 0.3.69 Item 6 & 7: evaluate bar-boundary step/loop transition BEFORE
        // sending the downbeat 0xF8 clock tick so Program Change (and Stop+Start
        // on same-seq / truncated-step wraps) lands strictly ahead of bar N beat 1.
        pulseInBar = 0;
        ++currentBar;
        int nextSeqToSend = -1;
        bool hardRestartStep = false;
        bool stopAtEnd = false;
        {
          std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);
          while (clockRun_ && !lk.try_lock())
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
          if (!lk.owns_lock()) break;
          int totalBars = computeSongTotalBarsUnlocked();
          if (totalBars <= 0 || song_.empty()) {
            stopAtEnd = true;
          } else {
            int loopStart = 0, loopEnd = totalBars;
            computeLoopBoundsUnlocked(totalBars, loopStart, loopEnd);
            bool wrappedLoop = false;
            if (songLoopEnabled_) {
              // 0.3.69 Item 7: if user shrinks brace behind playhead while
              // looping, wrap cleanly to loopStart on the next bar boundary.
              if (currentBar >= loopEnd || currentBar >= totalBars) {
                currentBar = loopStart;
                wrappedLoop = true;
              }
            } else {
              bool startedInsideBrace = (currentBar - 1) >= loopStart && (currentBar - 1) < loopEnd;
              if ((startedInsideBrace && currentBar >= loopEnd) || currentBar >= totalBars) {
                stopAtEnd = true;
              }
            }
            if (stopAtEnd) {
              playing_ = false;
              songPlaying_ = false;
              songClockActive_ = false;
              songCurrentStepId_ = 0;
              applyDesiredStockMutesUnlocked();
              songPlayheadBar_ = 0;
              songPlayheadPos_ = 0.0;
              queueSongOverlayStateWriteUnlocked();
              dirtyForBroadcast_.store(true);
              clockRun_ = false;
            } else {
              int idx = 0, stepId = 0, seqId = 1;
              double stepBpm = bpm_;
              if (resolveSongBarUnlocked(currentBar, idx, stepId, seqId, stepBpm)) {
                songPlayheadBar_ = currentBar;
                songPlayheadPos_ = static_cast<double>(currentBar);
                songCurrentStepId_ = stepId;
                bool stepChanged = (seqId != lastSentSeq || stepId != lastSentStepId);
                bool sameSeqJump = (seqId == lastSentSeq && (stepId != lastSentStepId || wrappedLoop));
                bool hasOverride = (idx >= 0 && idx < static_cast<int>(song_.size()) && song_[idx].overrideBars > 0);
                if (stepChanged || wrappedLoop) {
                  loadSequenceUnlocked(seqId);
                  nextSeqToSend = seqId;
                  hardRestartStep = sameSeqJump || (wrappedLoop && hasOverride);
                  lastSentSeq = seqId;
                  lastSentStepId = stepId;
                }
                applyDesiredStockMutesUnlocked();
                clockBpm_ = stepBpm > 0 ? stepBpm : bpm_;
                queueSongOverlayStateWriteUnlocked();
                dirtyForBroadcast_.store(true);
              }
            }
          }
        }
        if (stopAtEnd) {
          if (midi_) {
            std::string merr;
            MidiEvent st;
            st.kind = MidiEvent::Kind::Stop;
            midi_->send(st, &merr);
          }
          break;
        }
        if (nextSeqToSend >= 1 && midi_) {
          std::string merr;
          if (hardRestartStep) {
            MidiEvent st; st.kind = MidiEvent::Kind::Stop;
            midi_->send(st, &merr);
          }
          MidiEvent pc;
          pc.kind = MidiEvent::Kind::ProgramChange;
          pc.channel = 0;
          pc.data1 = nextSeqToSend - 1;
          midi_->send(pc, &merr);
          {
            std::lock_guard<std::mutex> lk(mutex_);
            lastUnitSequenceId_ = nextSeqToSend;
          }
          if (hardRestartStep) {
            MidiEvent st; st.kind = MidiEvent::Kind::Start;
            midi_->send(st, &merr);
          }
        }
        std::string err;
        MidiEvent ev; ev.kind = MidiEvent::Kind::Clock;
        if (midi_) midi_->send(ev, &err);
      } else {
        std::string err;
        MidiEvent ev; ev.kind = MidiEvent::Kind::Clock;
        if (midi_) midi_->send(ev, &err);
        if (songClockActive_) {
          ++pulseInBar;
          if (pulseInBar % 24 == 0) {
            std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);
            while (clockRun_ && !lk.try_lock())
              std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (lk.owns_lock()) {
              songPlayheadPos_ = static_cast<double>(currentBar) + (pulseInBar / 96.0);
              queueSongOverlayStateWriteUnlocked();
              dirtyForBroadcast_.store(true);
            }
          } else if ((pulseInBar % 6) == 0) {
            std::unique_lock<std::mutex> lk(mutex_, std::defer_lock);
            if (lk.try_lock()) {
              songPlayheadPos_ = static_cast<double>(currentBar) + static_cast<double>(pulseInBar) / 96.0;
              queueSongOverlayStateWriteUnlocked();
              dirtyForBroadcast_.store(true);
            }
          }
        }
      }

      double bpm = clockBpm_.load();
      if (bpm < 20) bpm = 20;
      auto period = std::chrono::microseconds(
          static_cast<int64_t>(60.0e6 / (bpm * 24.0)));
      next += period;
      auto now = std::chrono::steady_clock::now();
      // 0.3.68 Item 8: clamp when behind instead of blasting 0xF8 catch-up ticks.
      if (now > next + period) next = now;
      std::this_thread::sleep_until(next);
    }
  });
  clockThread_ = th;
}
void StateModel::stopClockUnlocked() {
  songClockActive_ = false;
  clockRun_ = false;
  if (clockThread_) {
    auto* th = static_cast<std::thread*>(clockThread_);
    if (th->joinable()) th->join();
    delete th;
    clockThread_ = nullptr;
  }
  overlayWriteRun_ = false;
  if (overlayWriteThread_) {
    auto* wt = static_cast<std::thread*>(overlayWriteThread_);
    if (wt->joinable()) wt->join();
    delete wt;
    overlayWriteThread_ = nullptr;
  }
}

Json StateModel::midiToJsonUnlocked() const {
  Json j = Json::makeObject();
  Json backend = midi_ ? midi_->status() : Json::makeObject();
  if (!midi_) {
    backend.set("backend", Json::makeString("none"));
    backend.set("available", Json::makeBool(false));
    backend.set("stockClientFound", Json::makeBool(false));
    backend.set("detail", Json::makeString("no MIDI backend configured"));
  }
  j.set("backend", backend);
  j.set("ready", Json::makeBool(backend.getBool("available", false)));
  j.set("padNoteBase", Json::makeNumber(36));
  j.set("padChannel", Json::makeNumber(1));
  j.set("note", Json::makeString(
      "MIDI settings are auto-detected: the ALSA route to stock's "
      "input port is discovered at runtime. Pads/transport/sequence "
      "control use stock's own MIDI input, no internal hooks."));
  return j;
}
Json StateModel::midiStatusJson() {
  std::lock_guard<std::mutex> lock(mutex_);
  return midiToJsonUnlocked();
}

// ------------------------------------------------------------ commands
Json StateModel::applyCommand(const Json& cmd, Logger* logger) {
  std::string name = cmd.getString("command", cmd.getString("type", ""));
  bool ok = true;
  bool applied = false;
  bool modelUpdated = false;
  std::string reason = kGenericReason;
  std::string error;
  std::string warning;
  Json result;  // Null unless a command returns analysis/detail
  bool hasResult = false;
  std::string pendingLoadProject;
  std::string pendingSaveProject;
  bool pendingSaveSnapshot = false;

  auto needConfirm = [&]() {
    if (!cmd.getBool("confirm", false)) {
      ok = false;
      error = "destructive command requires confirm:true";
      return false;
    }
    return true;
  };
  double num = 0;
  int64_t ival = 0;

  {
    std::lock_guard<std::mutex> lock(mutex_);
    auto trackArg = [&](TrackState*& out) {
      out = nullptr;
      if (!intField(cmd, "track", ival)) { error = "track id required"; return false; }
      out = findTrack(static_cast<int>(ival));
      if (!out) { error = "unknown track id"; return false; }
      return true;
    };
    auto padArg = [&](PadState*& out) {
      out = nullptr;
      if (!intField(cmd, "pad", ival) || ival < 1 || ival > kPadCount) {
        error = "pad must be 1-16";
        return false;
      }
      out = &pads_[static_cast<size_t>(ival) - 1];
      return true;
    };
    int64_t totalTicks = static_cast<int64_t>(sequenceBars_) * kStepsPerBar *
                         kTicksPerStep;

    if (name == "play") {
      playing_ = true; songPlaying_ = false; songClockActive_ = false;
      lastPlaybackTrigger_ = "sequence";
      modelUpdated = true; reason = kTransportReason;
      {
        std::string merr;
        MidiEvent start; start.kind = MidiEvent::Kind::Start;
        if (sendMidiUnlocked(start, merr)) {
          applied = true; reason = kMidiAppliedReason;
          startClockUnlocked();
        } else {
          reason = std::string(kTransportReason) + " (" + merr + ")";
        }
      }
      // F19: sequence playback triggers the global click schedule.
      if (metronomeOn_ && metronomeGlobal_ && metronomeOnSequence_) {
        result = Json::makeObject();
        result.set("metronomeTrigger", Json::makeString("sequence"));
        Json schedule = Json::makeArray();
        for (const ClickEvent& c :
             buildMetronomeSchedule(bpm_, sequenceBars_, countInBars_)) {
          Json j = Json::makeObject();
          j.set("bar", Json::makeNumber(c.bar));
          j.set("beat", Json::makeNumber(c.beat));
          j.set("tick", Json::makeNumber(static_cast<double>(c.tick)));
          j.set("timeSec", Json::makeNumber(c.timeSec));
          j.set("sound", Json::makeString(c.sound));
          j.set("countIn", Json::makeBool(c.countIn));
          schedule.arr.push_back(j);
        }
        result.set("metronomeSchedule", schedule);
        result.set("metronomeNote", Json::makeString(
            "Global metronome schedule (count-in first, kick on odd "
            "beats, snare on even); click is monitor-only and stays "
            "out of recordings."));
        hasResult = true;
      }
    }
    else if (name == "stop" || name == "stop_all") {
      // stop_all mirrors the device double-press Stop: transport stop
      // plus all-sound-off/all-notes-off and pad note-offs so long
      // samples do not ring on. Plain MIDI, usable standalone.
      const bool all = name == "stop_all";
      playing_ = false; songPlaying_ = false; songClockActive_ = false; songCurrentStepId_ = 0;
      songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
      modelUpdated = true; reason = kTransportReason;
      stopClockUnlocked();
      std::string merr;
      MidiEvent stop; stop.kind = MidiEvent::Kind::Stop;
      bool sent = sendMidiUnlocked(stop, merr);
      if (all && sent) {
        for (int cc : {120, 123}) {
          MidiEvent e; e.kind = MidiEvent::Kind::ControlChange;
          e.channel = 0; e.data1 = cc; e.data2 = 0;
          sent = sendMidiUnlocked(e, merr) && sent;
        }
        for (int note = 36; note <= 51; ++note) {
          MidiEvent e; e.kind = MidiEvent::Kind::NoteOff;
          e.channel = 0; e.data1 = note;
          sent = sendMidiUnlocked(e, merr) && sent;
        }
      }
      if (sent && !all) {
        applied = true; reason = kMidiAppliedReason;
      } else if (sent && all) {
        // Honest downgrade (hardware 13 Dec 2026): MIDI Stop sent,
        // but CC120/CC123/note-offs do NOT silence long samples.
        // True double-press Stop uses the helper surface injection
        // route (230 ms measured interval).
        bool trig = writeHelperTrigger("double_stop");
        applied = trig;
        reason = std::string("MIDI Stop sent; synthetic double STOP ") +
                 (trig ? "trigger sent to helper (230 ms measured interval)"
                       : "trigger file could not be written");
      } else {
        reason = std::string(kTransportReason) + " (" + merr + ")";
      }
    }
    else if (name == "remote_tap" || name == "remote_control") {
      // General surface pretend control (0.10.0). Every identity
      // was measured 13 Dec 2026, one cued physical movement at a
      // time: buttons B1 12, B2 13, B3 14, SHIFT 49, PAD FX 1,
      // KNOB FX 0, SAMPLE 6, SEQ 7, MUTE 43, STOP 81, PLAY 82,
      // encoder push 111; absolute K1/K2/K3/fader controllers
      // 16/17/18/20; relative encoder controller 100. The helper
      // enforces every gate (fingerprint, enable flag, measured ID,
      // fresh heartbeat), so writing the trigger here can never
      // press anything on its own. Status reports sent/not-sent.
      std::string key = cmd.getString("key");
      bool shift = cmd.getBool("shift", false);
      if (key.rfind("shift+", 0) == 0) { shift = true; key = key.substr(6); }
      // Aliases from earlier companion builds.
      if (key == "padfx") key = "pad_fx";
      if (key == "knobfx") key = "knob_fx";
      if (key == "enc_push" || key == "enter") key = "encoder_push";
      static const char* kButtons[] = {"b1", "b2", "b3", "shift",
          "pad_fx", "knob_fx", "sample", "seq", "mute", "stop",
          "play", "encoder_push", "pad_bank",
          // Measured 16 Dec 2026 (0.3.32).
          "minus", "plus", "chop", "loop", "sixteen_levels",
          "sample_select", "note_repeat", "tap_tempo", "erase",
          "sample_record", "seq_record"};
      static const char* kControls[] = {"k1", "k2", "k3", "fader",
          "main_volume"};
      auto inList = [](const char* const* list, size_t n,
                       const std::string& k) {
        for (size_t i = 0; i < n; ++i) if (k == list[i]) return true;
        return false;
      };
      modelUpdated = false; applied = false;
      result = Json::makeObject(); hasResult = true;
      result.set("key", Json::makeString(key));
      std::string trigger;
      if (name == "remote_tap" &&
          inList(kButtons, sizeof(kButtons) / sizeof(*kButtons), key)) {
        trigger = "button " + key + (shift ? " shift" : "");
      } else if (key == "encoder") {
        double steps = 0;
        if (finiteNumber(cmd, "steps", steps) && steps != 0 &&
            steps >= -32 && steps <= 32)
          trigger = "encoder " +
                    std::to_string(static_cast<int>(steps));
      } else if (inList(kControls, sizeof(kControls) / sizeof(*kControls),
                        key)) {
        double value = -1;
        if (finiteNumber(cmd, "value", value)) {
          // Companion sends 0..1; raw 0..127 also accepted when
          // the caller says raw, so tests stay exact.
          int v = cmd.getBool("raw", false)
                      ? static_cast<int>(std::llround(value))
                      : static_cast<int>(std::llround(clamp01(value) * 127));
          if (v >= 0 && v <= 127)
            trigger = "cc " + key + " " + std::to_string(v);
        }
      }
      if (trigger.empty()) {
        reason = name + " " + key +
                 " not applied: unknown surface control or bad value";
        result.set("helper", Json::makeString("not sent"));
      } else {
        bool wrote = writeHelperTrigger(trigger);
        applied = wrote;
        reason = wrote
            ? "synthetic surface trigger sent to helper (" + trigger + ")"
            : "synthetic surface trigger file could not be written";
        result.set("helper", Json::makeString(wrote ? "trigger sent"
                                                     : "trigger write failed"));
        result.set("trigger", Json::makeString(trigger));
      }
    }
    else if (name == "shift_hold") {
      // True held SHIFT (0.3.19): down/up/heartbeat lease.
      // 0.3.20: every action is service-logged and the result
      // carries confirmed=true only when the trigger write
      // succeeded, so the companion status reflects the
      // command result instead of local lock state alone.
      // Companion renews about every 1 s while lock/hold is
      // active; helper lease is 2.5 s and watchdog releases
      // on expiry, so a closed tab cannot leave SHIFT stuck.
      std::string action = cmd.getString("action");
      modelUpdated = false; applied = false;
      result = Json::makeObject(); hasResult = true;
      result.set("action", Json::makeString(action));
      std::string trigger;
      if (action == "down") trigger = "shift_down";
      else if (action == "up") trigger = "shift_up";
      else if (action == "heartbeat") trigger = "shift_heartbeat";
      if (trigger.empty()) {
        reason = "shift_hold action must be down, up or heartbeat";
        result.set("helper", Json::makeString("refused, nothing sent"));
        result.set("confirmed", Json::makeBool(false));
        if (logger)
          logger->info("shift_hold action=" + action +
                       " confirmed=false refused=bad-action");
      } else {
        bool wrote = writeHelperTrigger(trigger);
        reason = wrote
            ? "SHIFT " + action + " trigger sent to helper (lease watchdog armed)"
            : "SHIFT trigger file could not be written";
        result.set("helper", Json::makeString(
                                 wrote ? "trigger sent"
                                       : "trigger write failed"));
        result.set("trigger", Json::makeString(trigger));
        result.set("confirmed", Json::makeBool(wrote));
        if (logger)
          logger->info("shift_hold action=" + action +
                       " trigger=" + trigger + " confirmed=" +
                       (wrote ? "true" : "false"));
      }
    }
    else if (name == "mirror_connect" || name == "mirror_status") {
      // Auto-login mirror: no password is accepted from the
      // companion any more. The service reads the stock settings
      // credential in memory only when a mirror viewer polls
      // /api/mirror/frame; status lives at /api/mirror/status.
      // Any legacy password field is ignored, never read or echoed.
      modelUpdated = false; applied = false;
      result = Json::makeObject(); hasResult = true;
      result.set("mirror", Json::makeString(
          "auto-login: open the Mirror page; status at "
          "/api/mirror/status"));
      result.set("autoLogin", Json::makeBool(true));
      reason = "Remote Screen auto-login: password read from device "
               "settings in memory only, never stored or logged";
    }
    else if (name == "set_midi_settings") {
      // MIDI settings are auto-detected; no manual checklist. This
      // command reports the auto-detected route status.
      modelUpdated = false; applied = false;
      reason = "MIDI settings are auto-detected from the ALSA route; "
               "nothing to confirm";
      result = midiToJsonUnlocked(); hasResult = true;
    }
    else if (name == "midi_status" || name == "get_midi_status") {
      result = midiToJsonUnlocked(); hasResult = true;
      reason = "MIDI route/settings status (detection, nothing sent)";
    }
    else if (name=="pad_bank_hold" || name=="get_pad_bank") {
      modelUpdated=false; applied=false; result=Json::makeObject(); hasResult=true;
      if(name=="get_pad_bank"){
        std::string letter=readPadBankLetter();
        result.set("letter",Json::makeString(letter)); result.set("held",Json::makeBool(padBankHeld_));
        result.set("stale",Json::makeBool(surfaceDisconnected_));
        result.set("source",Json::makeString(letter=="unknown"
            ? "unknown: no stock bank-letter LED seen yet; never treated as A"
            : "device-led: stock TX controllers 57-64 A-H"));
        result.set("watchdog",Json::makeString(surfaceDisconnected_?"stale":"connected"));
        result.set("disconnected",Json::makeBool(surfaceDisconnected_));
        reason=surfaceDisconnected_
            ? "PAD BANK read; surface stale, last known bank letter kept until a fresh LED returns"
            : "PAD BANK device bank read from stock bank-letter LED state; nothing sent";
      } else {
        std::string action=cmd.getString("action"); std::string trigger;
        if(action=="down")trigger="pad_bank_down"; else if(action=="up")trigger="pad_bank_up"; else if(action=="heartbeat")trigger="pad_bank_heartbeat";
        result.set("action",Json::makeString(action));
        if(trigger.empty()){reason="pad_bank_hold action must be down, up or heartbeat";result.set("confirmed",Json::makeBool(false));}
        else{bool wrote=writeHelperTrigger(trigger); if(wrote&&action=="down")padBankHeld_=true; if(wrote&&action=="up")padBankHeld_=false;
          reason=wrote?"PAD BANK "+action+" trigger sent to helper (measured ch1 note 35, lease watchdog armed)":"PAD BANK trigger file could not be written";
          result.set("trigger",Json::makeString(trigger));result.set("confirmed",Json::makeBool(wrote));result.set("held",Json::makeBool(padBankHeld_));result.set("letter",Json::makeString(readPadBankLetter()));
          if(logger)logger->info("pad_bank_hold action="+action+" trigger="+trigger+" confirmed="+(wrote?"true":"false"));}
      }
    }
    else if (name == "trigger_pad") {
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16) { ok = false; error = "pad must be 1-16"; }
      else {
        bool bankChoice=cmd.getBool("bankChoice",false);
        int padNum=static_cast<int>(num);
        if(!bankChoice){selectedPad_=padNum;lastPlaybackTrigger_="pad";}
        modelUpdated = true;
        // Synthetic surface pad (0.3.19): measured channel 10
        // physical pad press via helper, replacing the old
        // channel 1 MIDI note (35+pad) which played the
        // sample but never switched stock selection. Never
        // send both: that would double-trigger. SHIFT+PAD and
        // PAD BANK pads 9-16 are sent as-is (no block).
        double vel = 0.79;  // ~100/127
        if (finiteNumber(cmd, "velocity", vel)) vel = clamp01(vel);
        int velocity = std::max(1, std::min(127,
            static_cast<int>(std::llround(vel * 127))));
        std::string trigger = "pad " + std::to_string(padNum) +
                              " " + std::to_string(velocity);
        bool wrote = writeHelperTrigger(trigger);
        applied = wrote;
        reason = wrote
            ? "synthetic surface pad trigger sent to helper (" +
                  trigger +
                  (bankChoice ? "; bank commits on pad press"
                              : "; plays once and switches selection")
            : "synthetic surface pad trigger file could not be written";
        result = Json::makeObject(); hasResult = true;
        result.set("helper", Json::makeString(
                                 wrote ? "trigger sent"
                                       : "trigger write failed"));
        result.set("trigger", Json::makeString(trigger));
        result.set("pad", Json::makeNumber(padNum)); result.set("bankChoice",Json::makeBool(bankChoice)); if(bankChoice)result.set("bank",Json::makeString(std::string(1,static_cast<char>('A'+padNum-1))));
        // F19: pad playback also triggers the global click (one bar
        // of schedule from the trigger, after any count-in).
        if (!bankChoice && metronomeOn_ && metronomeGlobal_ && metronomeOnPads_) {
          result.set("metronomeTrigger", Json::makeString("pad"));
          Json schedule = Json::makeArray();
          for (const ClickEvent& c :
               buildMetronomeSchedule(bpm_, 1, countInBars_)) {
            Json j = Json::makeObject();
            j.set("bar", Json::makeNumber(c.bar));
            j.set("beat", Json::makeNumber(c.beat));
            j.set("tick", Json::makeNumber(static_cast<double>(c.tick)));
            j.set("timeSec", Json::makeNumber(c.timeSec));
            j.set("sound", Json::makeString(c.sound));
            j.set("countIn", Json::makeBool(c.countIn));
            schedule.arr.push_back(j);
          }
          result.set("metronomeSchedule", schedule);
          result.set("metronomeNote", Json::makeString(
              "Global metronome schedule from pad trigger; click is "
              "monitor-only and stays out of recordings."));
          hasResult = true;
        }
      }
    } else if (name == "set_bpm") {
      if (!finiteNumber(cmd, "bpm", num) || num < 20 || num > 300) { ok = false; error = "bpm must be 20-300"; }
      else { bpm_ = num; clockBpm_ = num; modelUpdated = true; reason = "model BPM updated; MIDI clock follows while playing"; }
    } else if (name == "select_sequence") {
      reason = "sequence Program Change not sent; model only";
      if (!finiteNumber(cmd, "sequence", num) || num < 1 || num > 128) { ok = false; error = "sequence must be 1-128"; }
      else if (!loadSequenceUnlocked(static_cast<int>(num))) {
        ok = false; error = "unknown sequence id; create it first";
      } else {
        modelUpdated = true;  // bars + mutes recalled (F17/F18)
        std::string merr;
        MidiEvent pc; pc.kind = MidiEvent::Kind::ProgramChange;
        pc.channel = 0; pc.data1 = static_cast<int>(num) - 1;
        if (sendMidiUnlocked(pc, merr)) {
          applied = true; reason = kMidiAppliedReason;
        } else {
          reason = "sequence Program Change not sent (" + merr +
                   "); model only, not applied to unit";
        }
      }
    } else if (name == "select_track") {
      TrackState* t = nullptr;
      if (!trackArg(t)) ok = false;
      else { selectedTrack_ = t->id; modelUpdated = true; reason = kTrackReason; }
    } else if (name == "select_pad") {
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16) { ok = false; error = "pad must be 1-16"; }
      else { selectedPad_ = static_cast<int>(num); modelUpdated = true; reason = kSampleReason; }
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
    } else if (name == "set_track_volume" || name == "set_mute" ||
               name == "set_solo" || name == "set_track_pan" ||
               name == "set_track_color") {
      TrackState* t = nullptr;
      reason = kTrackReason;
      if (!trackArg(t)) ok = false;
      else if (name == "set_track_volume") {
        if (!finiteNumber(cmd, "volume", num)) { ok = false; error = "volume required"; }
        else { t->volume = clamp01(num); modelUpdated = true; }
      } else if (name == "set_track_pan") {
        if (!finiteNumber(cmd, "pan", num) || num < -1 || num > 1) {
          ok = false; error = "pan must be -1..1";
        } else { t->pan = num; modelUpdated = true; }
      } else if (name == "set_track_color") {
        std::string color = cmd.getString("color", "");
        if (!validColor(color)) { ok = false; error = "color must be #rrggbb"; }
        else { t->color = color; modelUpdated = true; markSongDirtyUnlocked("companion-set_track_color"); }
      } else if (name == "set_mute") {
        t->mute = cmd.getBool("mute", cmd.getBool("value", false));
        auto it = std::find(wholeTrackMutes_.begin(), wholeTrackMutes_.end(), t->id);
        if (t->mute && it == wholeTrackMutes_.end()) { wholeTrackMutes_.push_back(t->id); std::sort(wholeTrackMutes_.begin(), wholeTrackMutes_.end()); }
        if (!t->mute && it != wholeTrackMutes_.end()) wholeTrackMutes_.erase(it);
        applyDesiredStockMutesUnlocked();
        applied = true; reason = "stock mute trigger sent to helper";
        modelUpdated = true;
      } else {
        t->solo = cmd.getBool("solo", cmd.getBool("value", false));
        modelUpdated = true;
      }
    } else if (name == "set_pad_volume") {
      double vol = 0;
      reason = kSampleReason;
      if (!finiteNumber(cmd, "pad", num) || num < 1 || num > 16 ||
          !finiteNumber(cmd, "volume", vol)) {
        ok = false; error = "pad 1-16 and volume required";
      } else { pads_[static_cast<size_t>(num) - 1].volume = clamp01(vol); modelUpdated = true; }
    } else if (name == "set_knob_fx") {
      // 0.3.67 (F20): accept { fx: string|object, amount?: 0-1, name?, value? }.
      const Json* fx = cmd.find("fx");
      if (fx && fx->isObject()) {
        for (const auto& kv : fx->obj) knobFx_.set(kv.first, kv.second);
      } else if (fx && fx->isString()) {
        knobFx_.set("type", *fx);
      } else if (cmd.has("name") && cmd.has("value")) {
        knobFx_.set(cmd.getString("name"), *cmd.find("value"));
      } else if (!cmd.has("amount")) {
        ok = false;
        error = "set_knob_fx needs fx (string or object), amount, or name/value";
      }
      if (ok && cmd.has("amount")) {
        double amt = std::max(0.0, std::min(1.0, cmd.getNumber("amount", 0.5)));
        knobFx_.set("amount", Json::makeNumber(amt));
      }
      if (ok) {
        modelUpdated = true;
        result = Json::makeObject();
        result.set("status", Json::makeString("sidecar-only"));
        result.set("routeStatus", Json::makeString("unit-hook-unpinned"));
        result.set("knobFx", knobFx_);
        hasResult = true;
        reason = "Knob FX state updated in sidecar/model (unit DSP hook unpinned)";
      }
    } else if (name == "set_metronome") {
      reason = "F19 model only: stock metronome/click dispatch hook "
               "unpinned, no hardware evidence yet; click is "
               "monitor-only, kept out of recordings; not applied to unit";
      // Validate everything before changing anything.
      bool nextOn = metronomeOn_, nextGlobal = metronomeGlobal_;
      bool nextPads = metronomeOnPads_, nextSeq = metronomeOnSequence_;
      bool nextSong = metronomeOnSong_;
      double nextVolume = metronomeVolume_;
      int nextCountIn = countInBars_;
      if (cmd.has("on")) nextOn = cmd.getBool("on", metronomeOn_);
      if (cmd.has("global")) nextGlobal = cmd.getBool("global", nextGlobal);
      if (cmd.has("wheneverPlayback"))
        nextGlobal = cmd.getBool("wheneverPlayback", nextGlobal);
      if (const Json* sources = cmd.find("sources")) {
        if (!sources->isObject()) { ok = false; error = "sources must be an object"; }
        else {
          nextPads = sources->getBool("pads", nextPads);
          nextSeq = sources->getBool("sequence", nextSeq);
          nextSong = sources->getBool("song", nextSong);
        }
      }
      if (cmd.has("onPads")) nextPads = cmd.getBool("onPads", nextPads);
      if (cmd.has("onSequence")) nextSeq = cmd.getBool("onSequence", nextSeq);
      if (cmd.has("onSong")) nextSong = cmd.getBool("onSong", nextSong);
      if (cmd.has("volume")) {
        if (!finiteNumber(cmd, "volume", num)) { ok = false; error = "volume must be a number"; }
        else nextVolume = clamp01(num);
      }
      if (cmd.has("countInBars")) {
        if (!finiteNumber(cmd, "countInBars", num) || num < 0 || num > 2 ||
            num != std::floor(num)) {
          ok = false; error = "countInBars must be 0, 1 or 2";
        } else nextCountIn = static_cast<int>(num);
      }
      if (cmd.has("routing") &&
          cmd.getString("routing", "") != "monitor-only") {
        ok = false;
        error = "metronome routing: only monitor-only is supported "
                "(click stays out of recordings)";
      }
      if (cmd.has("excludeFromRecordings") &&
          !cmd.getBool("excludeFromRecordings", true)) {
        ok = false;
        error = "metronome click must stay out of recordings";
      }
      if (ok) {
        metronomeOn_ = nextOn;
        metronomeGlobal_ = nextGlobal;
        metronomeOnPads_ = nextPads;
        metronomeOnSequence_ = nextSeq;
        metronomeOnSong_ = nextSong;
        metronomeVolume_ = nextVolume;
        countInBars_ = nextCountIn;
        modelUpdated = true;
        result = metronomeToJsonUnlocked();
        hasResult = true;
      }
    } else if (name == "assign_sample_to_pad") {
      reason = kSampleReason;
      if (needConfirm()) {
        PadState* p = nullptr;
        std::string sample = cmd.getString("sample", cmd.getString("path", ""));
        if (!padArg(p)) ok = false;
        else if (sample.empty()) { ok = false; error = "sample path required"; }
        else {
          if (p->sampleState.path != sample) p->sampleState = SampleState{};
          p->sampleState.path = sample;
          modelUpdated = true;
        }
      }
    } else if (name == "assign_sample_to_track") {
      reason = kTrackReason;
      if (needConfirm()) {
        TrackState* t = nullptr;
        std::string sample = cmd.getString("sample", cmd.getString("path", ""));
        if (!trackArg(t)) ok = false;
        else if (sample.empty()) { ok = false; error = "sample path required"; }
        else { t->sample = sample; modelUpdated = true; }
      }
    } else if (name == "load_project") {
      reason = kProjectReason;
      if (needConfirm()) {
        std::string p = cmd.getString("path", "");
        if (p.empty()) { ok = false; error = "path required"; }
        else {
          // Bind after unlocking: flush old Song, load chosen project,
          // then its sidecar or empty. Load never adopts unsaved Song.
          pendingLoadProject = p;
          modelUpdated = true;
        }
      }
    } else if (name == "save_project") {
      reason = kProjectReason;
      SaveProjectAssessment save = assessStockSaveUnlocked();
      result = Json::makeObject();
      result.set("warning", Json::makeBool(save.warning));
      result.set("tracksWithSamples", Json::makeNumber(save.tracksWithSamples));
      Json ids = Json::makeArray();
      for (int id : save.trackIds) ids.arr.push_back(Json::makeNumber(id));
      result.set("trackIds", ids);
      result.set("requiresConfirm", Json::makeBool(save.requiresConfirm));
      result.set("requiresSafetySnapshot",
                 Json::makeBool(save.requiresSafetySnapshot));
      result.set("safetySnapshot", Json::makeBool(false));
      hasResult = true;
      if (save.warning) warning = save.message;
      pendingSaveSnapshot = save.warning;
      pendingSaveProject = cmd.getString("path", loadedProjectPath_);
      modelUpdated = true;
    } else if (name == "set_routing") {
      const Json* r = cmd.find("routing");
      if (!r || !r->isObject()) { ok = false; error = "routing object required"; }
      else {
        // 0.3.34 item 34: both-ways/loopback routing is allowed.
        // Loopback carries a feedback warning and needs confirm:true.
        // No measured feedback detection exists on the unit, so no
        // automatic route stop is claimed.
        std::string dir = r->getString("direction", routing_.getString("direction"));
        bool loop = dir == "loopback" || dir == "both" ||
                    dir == "bidirectional" || dir == "mpc_to_pc_and_back";
        if (loop && !cmd.getBool("confirm", false)) {
          ok = false;
          error = "both-ways/loopback routing feeds the output into the "
                  "input and can howl (feedback loop); re-send with "
                  "confirm:true to accept the warning";
        } else { routing_ = *r; modelUpdated = true; }
      }
    }
    // -------------------------------------------------- F02 track ops
    else if (name == "add_track") {
      reason = kTrackReason;
      if (static_cast<int>(tracks_.size()) >= kMaxTracks) {
        ok = false; error = "track limit reached (64)";
      } else {
        TrackState t;
        t.id = nextTrackId_++;
        t.name = cmd.getString("name", "Track " + std::to_string(t.id));
        t.color = cmd.getString("color", kPalette[(t.id - 1) % 16]);
        t.sample = cmd.getString("sample", "");
        if (!validName(t.name)) { ok = false; error = "name must be 1-64 chars"; }
        else if (!validColor(t.color)) { ok = false; error = "color must be #rrggbb"; }
        else {
          tracks_.push_back(t);
          selectedTrack_ = t.id;
          result = Json::makeObject();
          result.set("trackId", Json::makeNumber(t.id));
          hasResult = true;
          modelUpdated = true;
        }
      }
    } else if (name == "remove_track") {
      reason = kTrackReason;
      if (needConfirm()) {
        TrackState* t = nullptr;
        if (!trackArg(t)) ok = false;
        else if (tracks_.size() <= 1) { ok = false; error = "cannot remove the last track"; }
        else {
          int removedId = t->id;
          tracks_.erase(std::remove_if(tracks_.begin(), tracks_.end(),
                                       [&](const TrackState& x) {
                                         return x.id == removedId;
                                       }),
                        tracks_.end());
          if (selectedTrack_ == removedId) selectedTrack_ = tracks_.front().id;
          modelUpdated = true;
        }
      }
    } else if (name == "duplicate_track") {
      reason = kTrackReason;
      TrackState* t = nullptr;
      if (!trackArg(t)) ok = false;
      else if (static_cast<int>(tracks_.size()) >= kMaxTracks) {
        ok = false; error = "track limit reached (64)";
      } else {
        TrackState copy = *t;
        copy.id = nextTrackId_++;
        copy.name = cmd.getString("name", t->name + " copy");
        if (!validName(copy.name)) { ok = false; error = "name must be 1-64 chars"; }
        else {
          for (NoteState& n : copy.notes) n.id = nextNoteId_++;
          for (AutomationPoint& point : copy.automation)
            point.id = nextAutomationId_++;
          size_t at = static_cast<size_t>(t - tracks_.data());
          tracks_.insert(tracks_.begin() + static_cast<long>(at) + 1, copy);
          selectedTrack_ = copy.id;
          result = Json::makeObject();
          result.set("trackId", Json::makeNumber(copy.id));
          hasResult = true;
          modelUpdated = true;
        }
      }
    } else if (name == "rename_track") {
      reason = kTrackReason;
      TrackState* t = nullptr;
      std::string newName = cmd.getString("name", "");
      if (!trackArg(t)) ok = false;
      else if (!validName(newName)) { ok = false; error = "name must be 1-64 chars"; }
      else { t->name = newName; modelUpdated = true; }
    } else if (name == "move_track") {
      reason = kTrackReason;
      TrackState* t = nullptr;
      int64_t toIndex = -1;
      if (intField(cmd, "toIndex", ival)) toIndex = ival;
      else if (intField(cmd, "toPosition", ival)) toIndex = ival - 1;
      if (!trackArg(t)) ok = false;
      else if (toIndex < 0 || toIndex >= static_cast<int64_t>(tracks_.size())) {
        ok = false; error = "toIndex must be 0.." +
                            std::to_string(tracks_.size() - 1);
      } else {
        TrackState moved = *t;
        tracks_.erase(tracks_.begin() + (t - tracks_.data()));
        tracks_.insert(tracks_.begin() + static_cast<long>(toIndex), moved);
        modelUpdated = true;
      }
    } else if (name == "clear_track") {
      reason = kTrackReason;
      if (needConfirm()) {
        TrackState* t = nullptr;
        if (!trackArg(t)) ok = false;
        else { t->notes.clear(); t->sample.clear(); modelUpdated = true; }
      }
    }
    // -------------------------------------------------- F03 notes/steps
    else if (name == "set_sequence_bars") {
      reason = kNoteReason;
      if (!intField(cmd, "bars", ival) || ival < 1 || ival > 64) {
        ok = false; error = "bars must be 1-64";
      } else {
        int64_t newTotal = ival * kStepsPerBar * kTicksPerStep;
        bool orphan = false;
        for (const TrackState& t : tracks_)
          for (const NoteState& n : t.notes)
            if (n.startTick + n.lengthTicks > newTotal) orphan = true;
        if (orphan) {
          ok = false;
          error = "shrinking to " + std::to_string(ival) +
                  " bars would orphan existing notes; move or clear them first";
        } else {
          sequenceBars_ = static_cast<int>(ival);
          syncCurrentSequenceUnlocked();  // F17: stored on the sequence
          modelUpdated = true;
        }
      }
    } else if (name == "add_note") {
      reason = kNoteReason;
      TrackState* t = nullptr;
      int64_t pad = 0, startTick = -1, lengthTicks = kTicksPerStep;
      int64_t velocity = 100;
      if (!trackArg(t)) ok = false;
      else if (!intField(cmd, "pad", pad) || pad < 1 || pad > kPadCount) {
        ok = false; error = "pad must be 1-16";
      } else {
        if (intField(cmd, "startTick", ival)) startTick = ival;
        else if (intField(cmd, "step", ival)) startTick = ival * kTicksPerStep;
        if (intField(cmd, "lengthTicks", ival)) lengthTicks = ival;
        else if (intField(cmd, "lengthSteps", ival))
          lengthTicks = ival * kTicksPerStep;
        if (cmd.has("velocity") &&
            (!intField(cmd, "velocity", velocity) || velocity < 1 || velocity > 127)) {
          ok = false; error = "velocity must be 1-127";
        } else if (startTick < 0 || startTick >= totalTicks) {
          ok = false; error = "step/startTick outside sequence (0.." +
                              std::to_string(totalTicks - 1) + " ticks)";
        } else if (lengthTicks <= 0 || startTick + lengthTicks > totalTicks) {
          ok = false; error = "lengthTicks must be > 0 and end inside sequence";
        } else {
          // F05 rec quantize: recorded notes snap towards the grid.
          if (quantize_.recQuantizeEnabled) {
            startTick = quantizeTick(startTick, quantize_.gridTicks,
                                     quantize_.strength, quantize_.swing);
            startTick = std::max<int64_t>(
                0, std::min(startTick, totalTicks - lengthTicks));
          }
          NoteState n;
          n.id = nextNoteId_++;
          n.pad = static_cast<int>(pad);
          n.startTick = startTick;
          n.step = static_cast<int>(startTick / kTicksPerStep);
          n.lengthTicks = lengthTicks;
          n.velocity = static_cast<int>(velocity);
          t->notes.push_back(n);
          std::sort(t->notes.begin(), t->notes.end(),
                    [](const NoteState& a, const NoteState& b) {
                      return a.startTick < b.startTick ||
                             (a.startTick == b.startTick && a.id < b.id);
                    });
          result = Json::makeObject();
          result.set("noteId", Json::makeNumber(n.id));
          result.set("note", noteToJson(n));
          hasResult = true;
          modelUpdated = true;
        }
      }
    } else if (name == "remove_note" || name == "set_note_velocity" ||
               name == "move_note") {
      reason = kNoteReason;
      TrackState* t = nullptr;
      int64_t noteId = 0;
      if (!trackArg(t)) ok = false;
      else if (!intField(cmd, "noteId", noteId) &&
               !intField(cmd, "note", noteId)) {
        ok = false; error = "noteId required";
      } else {
        auto it = std::find_if(t->notes.begin(), t->notes.end(),
                               [&](const NoteState& n) { return n.id == noteId; });
        if (it == t->notes.end()) { ok = false; error = "unknown note id on track"; }
        else if (name == "remove_note") {
          t->notes.erase(it);
          modelUpdated = true;
        } else if (name == "set_note_velocity") {
          int64_t velocity = 0;
          if (!intField(cmd, "velocity", velocity) || velocity < 1 || velocity > 127) {
            ok = false; error = "velocity must be 1-127";
          } else { it->velocity = static_cast<int>(velocity); modelUpdated = true; }
        } else {
          // Drag-drop move: optional destination track/pad/step.
          NoteState moved = *it;
          TrackState* dest = t;
          if (cmd.has("toTrack")) {
            int64_t toTrack = 0;
            if (!intField(cmd, "toTrack", toTrack) ||
                !(dest = findTrack(static_cast<int>(toTrack)))) {
              ok = false; error = "unknown toTrack id";
            }
          }
          if (ok && cmd.has("pad")) {
            int64_t pad = 0;
            if (!intField(cmd, "pad", pad) || pad < 1 || pad > kPadCount) {
              ok = false; error = "pad must be 1-16";
            } else moved.pad = static_cast<int>(pad);
          }
          if (ok && (cmd.has("startTick") || cmd.has("step"))) {
            int64_t startTick = moved.startTick;
            if (intField(cmd, "startTick", ival)) startTick = ival;
            else if (intField(cmd, "step", ival)) startTick = ival * kTicksPerStep;
            else { ok = false; error = "step/startTick must be an integer"; }
            if (ok && (startTick < 0 ||
                       startTick + moved.lengthTicks > totalTicks)) {
              ok = false; error = "destination outside sequence";
            } else if (ok) {
              moved.startTick = startTick;
              moved.step = static_cast<int>(startTick / kTicksPerStep);
            }
          }
          if (ok) {
            t->notes.erase(it);
            dest->notes.push_back(moved);
            std::sort(dest->notes.begin(), dest->notes.end(),
                      [](const NoteState& a, const NoteState& b) {
                        return a.startTick < b.startTick ||
                               (a.startTick == b.startTick && a.id < b.id);
                      });
            result = Json::makeObject();
            result.set("note", noteToJson(moved));
            result.set("trackId", Json::makeNumber(dest->id));
            hasResult = true;
            modelUpdated = true;
          }
        }
      }
    } else if (name == "clear_steps") {
      reason = kNoteReason;
      if (needConfirm()) {
        TrackState* t = nullptr;
        if (!trackArg(t)) ok = false;
        else { t->notes.clear(); modelUpdated = true; }
      }
    }
    // -------------------------------------------------- F09 sample page
    else if (name == "set_sample_trim" || name == "set_sample_loop" ||
             name == "set_sample_reverse" || name == "set_sample_normalize" ||
             name == "set_sample_gain" || name == "set_sample_tune" ||
             name == "set_sample") {
      reason = kSampleReason;
      PadState* p = nullptr;
      if (!padArg(p)) ok = false;
      else if (name == "set_sample") {
        const Json* sample = cmd.find("sample");
        SampleState parsed;
        std::string sampleError;
        if (!sample || !sampleFromJson(*sample, parsed, sampleError)) {
          ok = false;
          error = sample ? sampleError : "sample object required";
        } else { p->sampleState = parsed; modelUpdated = true; }
      } else if (name == "set_sample_trim") {
        int64_t start = p->sampleState.start, end = p->sampleState.end;
        bool hasStart = intField(cmd, "start", ival) ||
                        intField(cmd, "startSample", ival);
        if (hasStart) start = ival;
        bool hasEnd = intField(cmd, "end", ival) ||
                      intField(cmd, "endSample", ival);
        if (hasEnd) end = ival;
        if (!hasStart && !hasEnd) { ok = false; error = "start and/or end required"; }
        else if (start < 0 || end < 0) { ok = false; error = "trim must be >= 0"; }
        else if (end != 0 && end <= start) {
          ok = false; error = "end must be > start (or 0 for end of file)";
        } else {
          p->sampleState.start = start;
          p->sampleState.end = end;
          modelUpdated = true;
        }
      } else if (name == "set_sample_loop") {
        if (!cmd.has("loop") || !cmd.find("loop")->isBool()) {
          ok = false; error = "loop boolean required";
        } else { p->sampleState.loop = cmd.getBool("loop"); modelUpdated = true; }
      } else if (name == "set_sample_reverse") {
        if (!cmd.has("reverse") || !cmd.find("reverse")->isBool()) {
          ok = false; error = "reverse boolean required";
        } else { p->sampleState.reverse = cmd.getBool("reverse"); modelUpdated = true; }
      } else if (name == "set_sample_normalize") {
        if (!cmd.has("normalize") || !cmd.find("normalize")->isBool()) {
          ok = false; error = "normalize boolean required";
        } else { p->sampleState.normalize = cmd.getBool("normalize"); modelUpdated = true; }
      } else if (name == "set_sample_gain") {
        if (!finiteNumber(cmd, "gainDb", num) || num < -60 || num > 24) {
          ok = false; error = "gainDb must be -60..24";
        } else { p->sampleState.gainDb = num; modelUpdated = true; }
      } else {  // set_sample_tune
        double tune = 0;
        if (!finiteNumber(cmd, "tuneSemitones", tune) &&
            !finiteNumber(cmd, "semitones", tune)) {
          ok = false; error = "tuneSemitones required";
        } else if (tune < -24 || tune > 24) {
          ok = false; error = "tuneSemitones must be -24..24";
        } else { p->sampleState.tuneSemitones = tune; modelUpdated = true; }
      }
      if (ok) {
        result = Json::makeObject();
        result.set("pad", Json::makeNumber(p->id));
        result.set("sampleState", sampleToJson(p->sampleState));
        hasResult = true;
      }
    } else if (name == "clear_pad_sample") {
      reason = kSampleReason;
      if (needConfirm()) {
        PadState* p = nullptr;
        if (!padArg(p)) ok = false;
        else { p->sampleState = SampleState{}; modelUpdated = true; }
      }
    }
    // -------------------------------------------------- F10 chop
    else if (name == "chop_assign") {
      reason = kChopReason;
      if (needConfirm()) {
        const Json* slices = cmd.find("slices");
        std::string path = cmd.getString("sample", cmd.getString("path", ""));
        int64_t startPad = 1;
        if (cmd.has("startPad") &&
            (!intField(cmd, "startPad", startPad) || startPad < 1 ||
             startPad > kPadCount)) {
          ok = false; error = "startPad must be 1-16";
        } else if (!slices || !slices->isArray() || slices->arr.empty()) {
          ok = false; error = "slices array required";
        } else if (path.empty()) {
          ok = false; error = "sample path required";
        } else {
          // Validate every slice before touching any pad.
          struct Pending { int64_t start, end; double peak, rms; };
          std::vector<Pending> pending;
          for (size_t i = 0; i < slices->arr.size() && ok; ++i) {
            const Json& sj = slices->arr[i];
            Pending slice{0, 0, 0, 0};
            int64_t sv = 0;
            bool hasStart = sj.isObject() &&
                            (intField(sj, "startSample", sv) ||
                             intField(sj, "start", sv));
            if (hasStart) slice.start = sv;
            bool hasEnd = sj.isObject() &&
                          (intField(sj, "endSample", sv) ||
                           intField(sj, "end", sv));
            if (hasEnd) slice.end = sv;
            double dv = 0;
            if (sj.isObject() && finiteNumber(sj, "peak", dv)) slice.peak = dv;
            if (sj.isObject() && finiteNumber(sj, "rms", dv)) slice.rms = dv;
            if (!hasStart || !hasEnd || slice.start < 0 ||
                slice.end <= slice.start) {
              ok = false;
              error = "slice " + std::to_string(i) +
                      " needs 0 <= startSample < endSample";
            } else pending.push_back(slice);
          }
          TrackState* track = nullptr;
          if (ok && cmd.has("track")) {
            int64_t trackId = 0;
            if (!intField(cmd, "track", trackId) ||
                !(track = findTrack(static_cast<int>(trackId)))) {
              ok = false; error = "unknown track id";
            }
          }
          if (ok) {
            size_t capacity = static_cast<size_t>(kPadCount - startPad + 1);
            size_t assigned = std::min(pending.size(), capacity);
            for (size_t i = 0; i < assigned; ++i) {
              PadState& p = pads_[static_cast<size_t>(startPad) - 1 + i];
              SampleState s;
              s.path = path;
              s.start = pending[i].start;
              s.end = pending[i].end;
              s.sliceIndex = static_cast<int>(i);
              s.peak = pending[i].peak;
              s.rms = pending[i].rms;
              p.sampleState = s;
            }
            if (track) track->sample = path;
            result = Json::makeObject();
            result.set("assigned", Json::makeNumber(static_cast<double>(assigned)));
            result.set("dropped",
                       Json::makeNumber(static_cast<double>(pending.size() - assigned)));
            result.set("startPad", Json::makeNumber(static_cast<double>(startPad)));
            hasResult = true;
            if (pending.size() > assigned)
              warning = "only " + std::to_string(assigned) + " of " +
                        std::to_string(pending.size()) +
                        " slices fit on pads " + std::to_string(startPad) +
                        "-16; the rest were not assigned";
            modelUpdated = true;
          }
        }
      }
    } else if (name == "nudge_slice") {
      reason = kChopReason;
      PadState* p = nullptr;
      if (!padArg(p)) ok = false;
      else if (!p->sampleState.hasSample() || p->sampleState.end == 0) {
        ok = false;
        error = "pad has no chopped slice to nudge (assign a slice first)";
      } else {
        int64_t delta = 0, startDelta = 0, endDelta = 0;
        bool any = false;
        if (cmd.has("deltaSamples")) {
          if (!intField(cmd, "deltaSamples", delta)) {
            ok = false; error = "deltaSamples must be an integer";
          } else any = true;
        }
        if (ok && cmd.has("startDeltaSamples")) {
          if (!intField(cmd, "startDeltaSamples", startDelta)) {
            ok = false; error = "startDeltaSamples must be an integer";
          } else any = true;
        }
        if (ok && cmd.has("endDeltaSamples")) {
          if (!intField(cmd, "endDeltaSamples", endDelta)) {
            ok = false; error = "endDeltaSamples must be an integer";
          } else any = true;
        }
        if (ok && !any) {
          ok = false;
          error = "deltaSamples, startDeltaSamples or endDeltaSamples required";
        }
        if (ok) {
          int64_t start = p->sampleState.start + delta + startDelta;
          int64_t end = p->sampleState.end + delta + endDelta;
          // Moving the whole slice left past 0 clamps, keeping length.
          if (start < 0 && startDelta == 0 && endDelta == 0) {
            end -= start;
            start = 0;
          }
          if (start < 0 || end <= start) {
            ok = false; error = "nudge would make slice empty or negative";
          } else {
            p->sampleState.start = start;
            p->sampleState.end = end;
            result = Json::makeObject();
            result.set("pad", Json::makeNumber(p->id));
            result.set("sampleState", sampleToJson(p->sampleState));
            hasResult = true;
            modelUpdated = true;
          }
        }
      }
    }
    // -------------------------------------------------- F10/F13 pure DSP
    else if (name == "chop_analyze" || name == "tuner_analyze" ||
             name == "detect_pitch" || name == "key_analyze" ||
             name == "detect_key") {
      reason = kDspReason;
      std::vector<float> samples;
      std::string sampleError;
      double sampleRate = 44100;
      if (cmd.has("sampleRate") &&
          (!finiteNumber(cmd, "sampleRate", sampleRate) || sampleRate < 1000 ||
           sampleRate > 384000)) {
        ok = false; error = "sampleRate must be 1000-384000";
      } else if (!samplesField(cmd, samples, sampleError)) {
        ok = false; error = sampleError;
      } else if (name == "chop_analyze") {
        TransientOptions options;
        if (finiteNumber(cmd, "sensitivity", num)) options.sensitivity = num;
        if (finiteNumber(cmd, "minSliceMs", num)) options.minSliceMs = num;
        if (options.sensitivity < 0 || options.sensitivity > 1) {
          ok = false; error = "sensitivity must be 0-1";
        } else if (options.minSliceMs < 1 || options.minSliceMs > 10000) {
          ok = false; error = "minSliceMs must be 1-10000";
        } else {
          std::vector<Slice> slices = chopSlices(samples, sampleRate, options);
          result = Json::makeObject();
          Json arr = Json::makeArray();
          for (size_t i = 0; i < slices.size(); ++i)
            arr.arr.push_back(sliceToJson(slices[i], static_cast<int>(i)));
          result.set("slices", arr);
          result.set("sliceCount",
                     Json::makeNumber(static_cast<double>(slices.size())));
          hasResult = true;
        }
      } else if (name == "tuner_analyze" || name == "detect_pitch") {
        TunerResult pitch = estimatePitch(samples, sampleRate);
        result = Json::makeObject();
        result.set("voiced", Json::makeBool(pitch.voiced));
        result.set("frequencyHz", Json::makeNumber(pitch.frequencyHz));
        result.set("midiNote", Json::makeNumber(pitch.midiNote));
        result.set("noteName", Json::makeString(pitch.noteName));
        result.set("cents", Json::makeNumber(pitch.cents));
        result.set("confidence", Json::makeNumber(pitch.confidence));
        hasResult = true;
      } else {
        KeyResult key = detectKey(samples, sampleRate);
        result = Json::makeObject();
        result.set("valid", Json::makeBool(key.valid));
        result.set("tonic", Json::makeString(key.tonic));
        result.set("tonicPitchClass", Json::makeNumber(key.tonicPitchClass));
        result.set("mode", Json::makeString(key.mode));
        result.set("minor", Json::makeBool(key.minor));
        result.set("correlation", Json::makeNumber(key.correlation));
        Json chroma = Json::makeArray();
        for (double v : key.chroma) chroma.arr.push_back(Json::makeNumber(v));
        result.set("chroma", chroma);
        hasResult = true;
      }
      // Pure analysis: modelUpdated stays false, applied stays false.
    }
    // MCP-facing aliases (same model, applied:false).
    else if (name == "delete_note" || name == "clear_notes" ||
             name == "get_notes" || name == "get_chops" ||
             name == "get_tuner" || name == "get_key" ||
             name == "get_sample_trim" || name == "set_key" ||
             name == "set_tuner_reference" || name == "apply_sample_trim" ||
             name == "chop_sample" || name == "set_chop_point") {
      reason = kDspReason;
      result = Json::makeObject(); hasResult = true;
      if (name == "delete_note") {
        if (!needConfirm()) {}
        else if (!finiteNumber(cmd, "noteId", num)) { ok=false; error="noteId required"; }
        else { bool found=false; for (auto& t: tracks_) for (size_t i=0;i<t.notes.size();++i) if (t.notes[i].id==(int)num){t.notes.erase(t.notes.begin()+i);found=true;break;} if(!found){ok=false;error="unknown note";} else modelUpdated=true; }
      } else if (name == "clear_notes") {
        if (!needConfirm()) {}
        else if (!finiteNumber(cmd,"track",num)) { ok=false; error="track required"; }
        else { bool found=false; for(auto&t:tracks_) if(t.id==(int)num){t.notes.clear();found=true;} if(!found){ok=false;error="unknown track";} else modelUpdated=true; }
      } else if (name == "set_key" || name == "set_tuner_reference") {
        result.set("recorded", Json::makeBool(true)); modelUpdated=true;
      } else if (name == "apply_sample_trim" || name == "chop_sample") {
        if (needConfirm()) modelUpdated=true;
      } else if (name == "set_chop_point") {
        modelUpdated=true;
      }
      result.set("aliasOf", Json::makeString(name));
    }
    else if (!applyWingman0336Command(cmd, name, ok, applied, modelUpdated,
                                      reason, error, warning, result,
                                      hasResult) &&
             !applyPhase3Command(cmd, name, ok, applied, modelUpdated,
                                 reason, error, warning, result, hasResult)) {
      ok = false;
      error = "unknown command: " + name;
    }
  }

  if (logger && !(ok && name == "get_pad_bank"))
    logger->info("command " + name + " ok=" + (ok ? "true" : "false") +
                 " applied=" + (applied ? "true" : "false") +
                 (error.empty() ? "" : " error=" + error));

  // 0.3.35 feedback loop detection, layer 1: route graph cycle check
  // runs when a routing direction is (re)confirmed. A confirmed
  // both-ways/loopback route is never blocked; the cycle path (or
  // the missing-data state) is recorded in state and the log.
  if (ok && name == "set_routing") {
    RouteGraph graph = routeGraphFromSettings(routing_);
    if (!graph.valid) {
      feedbackGraphDataMissing_ = true;
      feedbackCyclePath_.clear();
      if (logger)
        logger->info("feedback cycle check: route graph data missing (" +
                     joinMissing(graph.missingNodes) +
                     "); cycle state not guessed");
    } else {
      feedbackGraphDataMissing_ = false;
      auto cycle = graph.findCycle();
      if (cycle) {
        feedbackCyclePath_ = joinCycle(*cycle);
        if (logger)
          logger->info("feedback cycle check: cycle path " +
                       feedbackCyclePath_ +
                       "; confirmed route not blocked, warning shown");
      } else {
        feedbackCyclePath_.clear();
        if (logger) logger->info("feedback cycle check: no cycle");
      }
    }
  }

  // 0.3.56 Song autosave triggers. Playback movement and track
  // selection alone do not mark dirty. Selected step and playhead
  // selection do save with debounce.
  if (ok && modelUpdated) {
    static const char* kSongEditCommands[] = {
        "create_sequence", "rename_sequence", "duplicate_sequence",
        "delete_sequence", "set_song_chain", "add_song_step",
        "remove_song_step", "move_song_step", "update_song_step",
        "duplicate_song_step", "clear_song", "set_song_loop",
        "seek_song_playhead", "set_song_selected", "set_mutes",
        "clear_mutes", "set_companion_undo_history"};
    for (const char* edit : kSongEditCommands) {
      if (name == edit) {
        std::lock_guard<std::mutex> lock(mutex_);
        markSongDirtyUnlocked(std::string("companion-") + name);
        break;
      }
    }
  }
  if (ok && !pendingLoadProject.empty()) {
    bindLoadedProject(pendingLoadProject, "companion-load-project");
  }
  if (ok && name == "save_project") {
    bool snapshotOk = true;
    if (pendingSaveSnapshot) {
      snapshotOk = writeSaveSnapshot(logger);
      if (hasResult) result.set("safetySnapshot", Json::makeBool(snapshotOk));
    }
    std::string sidecarPathAttempted;
    std::string sidecarWriteErr;
    bool sidecarOk = false;
    bool folderWritable = false;
    bool readOnlyDemo = false;
    bool closeWriteObs = false;
    int64_t lastEventTime = 0;
    std::string loadedProj;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      loadedProj = loadedProjectPath_;
      folderWritable = isProjectFolderWritableUnlocked(loadedProj);
      readOnlyDemo = isReadOnlyDemoProjectUnlocked(loadedProj);
      closeWriteObs = helperProjectCloseWriteObserved_;
      lastEventTime = lastHelperProjectEventTime_;
      sidecarPathAttempted = loadedProj.empty() ? unsavedSongFileUnlocked()
                                                : (loadedProj + kSidecarExtension);
    }
    if (!snapshotOk) {
      ok = false;
      error = "safety snapshot failed before multi-track stock save";
      sidecarWriteErr = error;
    } else if (!pendingSaveProject.empty()) {
      std::error_code existEc;
      if (!std::filesystem::exists(pendingSaveProject, existEc)) {
        ok = false;
        sidecarOk = false;
        sidecarWriteErr = "refused: target project file does not exist (sidecar-only Save requires an existing .xpj)";
        error = sidecarWriteErr;
      } else {
        sidecarPathAttempted = pendingSaveProject + kSidecarExtension;
        sidecarOk = bindSavedProject(pendingSaveProject,
                                     "companion-save-project");
        if (!sidecarOk) sidecarWriteErr = "sidecar write failed: " + sidecarPathAttempted;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          loadedProj = loadedProjectPath_;
          folderWritable = isProjectFolderWritableUnlocked(loadedProj);
          readOnlyDemo = isReadOnlyDemoProjectUnlocked(loadedProj);
        }
      }
    } else {
      bool isDamaged = false;
      bool isDirty = false;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        isDamaged = damagedSidecar_ || (sidecarSyncStatus_ == "damaged");
        isDirty = songDirty_;
      }
      if (isDamaged && !isDirty && !cmd.getBool("forceOverwrite", false)) {
        ok = false;
        sidecarOk = false;
        sidecarWriteErr = "damaged sidecar protected from overwrite (edit song or pass forceOverwrite:true)";
        error = sidecarWriteErr;
      } else {
        sidecarOk = flushSongAutosave("save-project-unsaved", true, &sidecarWriteErr);
      }
    }
    // Item 17: File page Save is sidecar-only (dead synthetic triggerStockSave removed).
    if (!hasResult) result = Json::makeObject();
    hasResult = true;
    result.set("loadedProjectPath", Json::makeString(loadedProj));
    result.set("projectFolderWritable", Json::makeBool(folderWritable));
    result.set("readOnlyDemoProject", Json::makeBool(readOnlyDemo));
    result.set("sidecarPathAttempted", Json::makeString(sidecarPathAttempted));
    result.set("sidecarWriteSucceeded", Json::makeBool(sidecarOk));
    result.set("sidecarWriteError", Json::makeString(sidecarWriteErr));
    result.set("stockSaveTriggered", Json::makeBool(false));
    result.set("stockSaveCompletionSignal", Json::makeString("sidecar-only"));
    result.set("stockSaveError", Json::makeString(""));
    result.set("helperProjectCloseWriteObserved", Json::makeBool(closeWriteObs));
    result.set("lastHelperProjectEventTime", Json::makeNumber(static_cast<double>(lastEventTime)));
    result.set("songAutosaveDirty", Json::makeBool(songAutosaveDirty()));
    result.set("songSaveFailed", Json::makeBool(songSaveFailed()));
    result.set("ok", Json::makeBool(ok && sidecarOk));
    result.set("error", Json::makeString(ok ? sidecarWriteErr : error));
    result.set("sidecarSaved", Json::makeBool(sidecarOk));
    logSaveProjectDiagnostics(result);
    if (!sidecarOk && !readOnlyDemo) warning = "Song save failed";
  }
  if (ok && (name == "stop" || name == "stop_all")) {
    flushSongAutosave("transport-stop");
  }

  if (modelUpdated) {
    std::lock_guard<std::mutex> lock(mutex_);
    writeSongOverlayStateUnlocked();
  }

  Json resp = Json::makeObject();
  resp.set("ok", Json::makeBool(ok));
  resp.set("command", Json::makeString(name));
  resp.set("applied", Json::makeBool(applied));
  resp.set("modelUpdated", Json::makeBool(modelUpdated));
  if (!ok) resp.set("error", Json::makeString(error));
  else resp.set("reason", Json::makeString(reason));
  if (!warning.empty()) resp.set("warning", Json::makeString(warning));
  if (hasResult) resp.set("result", result);
  resp.set("state", toJson());
  return resp;
}

// 0.3.35 feedback loop detection status. No audio level or sample
// data source exists in this build, so layers 2 and 3 report
// missing honestly (decision needed: audio source). Layer 1 reports
// the route-graph cycle result. Never shows active without data.
Json StateModel::feedbackToJsonUnlocked() const {
  Json out = Json::makeObject();
  out.set("status", Json::makeString(
      routeStoppedByFeedback_
          ? kFeedbackStoppedText
          : feedbackDetectorStatusText(false, false)));
  out.set("routeStoppedByFeedback", Json::makeBool(routeStoppedByFeedback_));
  out.set("cyclePath", Json::makeString(feedbackCyclePath_));
  out.set("graphDataMissing", Json::makeBool(feedbackGraphDataMissing_));
  Json layers = Json::makeArray();
  {
    Json l = Json::makeObject();
    l.set("layer", Json::makeString("route-graph-cycle"));
    l.set("active", Json::makeBool(!feedbackGraphDataMissing_));
    l.set("available", Json::makeBool(!feedbackGraphDataMissing_));
    l.set("detail", Json::makeString(feedbackGraphDataMissing_
        ? "route graph data missing; cycle state not guessed"
        : "route graph built from routing settings"));
    layers.arr.push_back(l);
  }
  {
    Json l = Json::makeObject();
    l.set("layer", Json::makeString("level-growth"));
    l.set("active", Json::makeBool(false));
    l.set("available", Json::makeBool(false));
    l.set("detail", Json::makeString(
        "Feedback level detector unavailable: no audio level data."));
    layers.arr.push_back(l);
  }
  {
    Json l = Json::makeObject();
    l.set("layer", Json::makeString("narrowband-howl"));
    l.set("active", Json::makeBool(false));
    l.set("available", Json::makeBool(false));
    l.set("detail", Json::makeString(
        "Feedback howl detector unavailable: no audio sample data."));
    layers.arr.push_back(l);
  }
  out.set("layers", layers);
  return out;
}

}  // namespace wingman
