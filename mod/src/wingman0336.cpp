// WingmanQOL 0.3.36 page models, .wmqol sidecar persistence, Overdub/Tracks-Full,
// DFOS Arrange, 128-slice Chop, Match Key/Kit/Keygroup/SXQ, Mixer, Pad FX (no F43),
// Sample Record, Feedback thresholds, and Debug Black Box telemetry.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace wingman {
namespace {

const char* kPalette36[16] = {"#e74c3c", "#e67e22", "#f1c40f", "#2ecc71",
                              "#1abc9c", "#3498db", "#9b59b6", "#e84393",
                              "#fd79a8", "#fdcb6e", "#00b894", "#00cec9",
                              "#0984e3", "#6c5ce7", "#d63031", "#636e72"};

void mergeObject(Json& dst, const Json& patch) {
  if (!dst.isObject()) dst = Json::makeObject();
  if (!patch.isObject()) return;
  for (const auto& kv : patch.obj) {
    if (kv.first == "command" || kv.first == "type") continue;
    dst.set(kv.first, kv.second);
  }
}

const Json* constObj(const Json& obj, const char* key) {
  const Json* v = obj.find(key);
  return (v && v->isObject()) ? v : nullptr;
}

}  // namespace

void StateModel::initWingman0336Unlocked() {
  wingman0336_ = Json::makeObject();

  // Song Arrange (DFOS + sidecar)
  Json songArrange = Json::makeObject();
  songArrange.set("dfosOverlayHint", Json::makeString("SHIFT+PAD12 override reserved; no extra hardware maps"));
  songArrange.set("lanes", Json::makeArray());
  songArrange.set("blocks", Json::makeArray());
  wingman0336_.set("songArrange", songArrange);

  // Tracks extended data
  Json tracksExtra = Json::makeObject();
  tracksExtra.set("clipboard", Json::makeArray());
  tracksExtra.set("audioRegions", Json::makeArray());
  wingman0336_.set("tracksExtra", tracksExtra);

  // Sequence extended data
  Json seqExtra = Json::makeObject();
  seqExtra.set("bank", Json::makeString("A"));
  seqExtra.set("tempoMode", Json::makeString("seq"));  // seq | global
  seqExtra.set("stepEdit", Json::makeBool(false));
  seqExtra.set("locators", Json::makeArray());
  seqExtra.set("silentTracks", Json::makeArray());
  seqExtra.set("capturedState", Json::null());
  seqExtra.set("soloMovesRecorded", Json::makeArray());
  wingman0336_.set("sequenceExtra", seqExtra);

  // Sample & Chop 128-slice A-H + Warp + Stems + Jobs
  Json chop128 = Json::makeObject();
  chop128.set("mode", Json::makeString("threshold"));
  chop128.set("threshold", Json::makeNumber(0.5));
  chop128.set("link", Json::makeBool(false));
  chop128.set("slices", Json::makeArray());  // up to 128 entries A1..H16
  chop128.set("regions", Json::makeArray());
  chop128.set("lastDetectError", Json::makeString(""));
  wingman0336_.set("chop128", chop128);

  Json sampleExtra = Json::makeObject();
  sampleExtra.set("tailSamples", Json::makeNumber(0));
  sampleExtra.set("warpEngine", Json::makeString("rubberband-r3"));
  sampleExtra.set("warpQuality", Json::makeString("r3"));
  sampleExtra.set("warpBpm", Json::makeNumber(120));
  sampleExtra.set("warpTargetGrid", Json::makeString("1/16"));
  sampleExtra.set("warpTransientThreshold", Json::makeNumber(0.35));
  sampleExtra.set("warpMinSpacingMs", Json::makeNumber(60));
  sampleExtra.set("warpMarkers", Json::makeArray());
  sampleExtra.set("stemEngineUnit", Json::makeString("ht-demucs"));
  sampleExtra.set("stemEngineCompanion", Json::makeString("ht-demucs"));
  sampleExtra.set("pluginInstrumentHandling", Json::makeString("model"));
  wingman0336_.set("sampleExtra", sampleExtra);

  wingman0336_.set("jobs", Json::makeArray());

  // Sample Select: Pool, Tags, Recent, Home Folder, Match Key, Kits/Keygroups/FLAC-MP3
  Json sampleSelect = Json::makeObject();
  sampleSelect.set("homeFolder", Json::makeString("Samples"));
  sampleSelect.set("kitHome", Json::makeString("Kits"));
  sampleSelect.set("rememberFolder", Json::makeBool(true));
  sampleSelect.set("lastFolder", Json::makeString(""));
  sampleSelect.set("hideAutorun", Json::makeBool(true));
  sampleSelect.set("pool", Json::makeArray());
  sampleSelect.set("tags", Json::makeObject());
  sampleSelect.set("recent", Json::makeArray());
  sampleSelect.set("decodedSources", Json::makeArray());
  sampleSelect.set("loadedKitReport", Json::null());
  Json matchKey = Json::makeObject();
  matchKey.set("detectedKey", Json::makeString("unknown"));
  matchKey.set("detectedMidi", Json::makeNumber(-1));
  matchKey.set("targetNote", Json::makeString("C"));
  matchKey.set("targetMidi", Json::makeNumber(60));
  matchKey.set("semitones", Json::makeNumber(0));
  matchKey.set("autoWarp", Json::makeBool(false));
  sampleSelect.set("matchKey", matchKey);
  wingman0336_.set("sampleSelect", sampleSelect);

  // Mixer (no F43)
  Json mixer = Json::makeObject();
  mixer.set("multiSelect", Json::makeArray());
  mixer.set("muteGroups", Json::makeObject());
  mixer.set("inserts", Json::makeObject());   // track -> 4 slots
  mixer.set("sends", Json::makeObject());
  mixer.set("returns", Json::makeObject());
  mixer.set("outputs", Json::makeObject());
  mixer.set("killEq", Json::makeObject());
  mixer.set("padEq", Json::makeObject());
  mixer.set("eqPresets", Json::makeObject());
  mixer.set("autoMode", Json::makeString("read"));
  mixer.set("autoShape", Json::makeString("linear"));
  mixer.set("silentTrackWrite", Json::makeBool(false));
  mixer.set("soloWrite", Json::makeBool(false));
  wingman0336_.set("mixer", mixer);

  // Pad FX (no F43)
  Json padFx = Json::makeObject();
  padFx.set("selectedSlot", Json::makeNumber(1));
  padFx.set("stack", Json::makeArray());  // up to 4
  padFx.set("amount", Json::makeNumber(0.5));
  padFx.set("latch", Json::makeBool(false));
  padFx.set("fixedFader", Json::makeBool(false));
  padFx.set("fixedValue", Json::makeNumber(100));
  padFx.set("bypass", Json::makeArray());
  padFx.set("hidePadFx", Json::makeBool(false));
  padFx.set("hideFlexBeat", Json::makeBool(false));
  padFx.set("hideColorComp", Json::makeBool(false));
  padFx.set("hideKnobFx", Json::makeBool(false));
  padFx.set("hideMasterSlot", Json::makeBool(false));
  padFx.set("flexBeat", Json::makeBool(false));
  padFx.set("knobFxSelected", Json::makeString("None"));
  padFx.set("knobFxHold", Json::makeBool(false));
  padFx.set("knobFxBypass", Json::makeBool(false));
  padFx.set("printHistory", Json::makeArray());
  wingman0336_.set("padFx", padFx);

  // Sample Record
  Json sampleRec = Json::makeObject();
  sampleRec.set("armed", Json::makeBool(false));
  sampleRec.set("recording", Json::makeBool(false));
  sampleRec.set("inputSource", Json::makeString("Rear+USB"));
  sampleRec.set("thresholdDb", Json::makeNumber(-36));
  sampleRec.set("seqLengthBars", Json::makeNumber(4));
  sampleRec.set("targetPad", Json::makeNumber(1));
  sampleRec.set("monitor", Json::makeBool(true));
  sampleRec.set("inputVolume", Json::makeNumber(0.8));
  sampleRec.set("recordVolume", Json::makeNumber(1.0));
  sampleRec.set("inputFx", Json::makeArray());
  sampleRec.set("toSeq", Json::makeBool(false));
  sampleRec.set("looperLoops", Json::makeNumber(4));
  sampleRec.set("looperMergedPasses", Json::makeNumber(0));
  sampleRec.set("skipBackSec", Json::makeNumber(40));
  sampleRec.set("audioTrackMaxMin", Json::makeNumber(10));
  sampleRec.set("looperMetronome", Json::makeBool(true));
  sampleRec.set("looperCountIn", Json::makeBool(true));
  sampleRec.set("looperCountInBars", Json::makeNumber(1));
  sampleRec.set("lastTakeState", Json::makeString("none"));  // keep|discard|flattened
  wingman0336_.set("sampleRecord", sampleRec);

  // Seq Record
  Json seqRec = Json::makeObject();
  seqRec.set("armed", Json::makeBool(false));
  seqRec.set("recording", Json::makeBool(false));
  seqRec.set("overdubNewTrack", Json::makeBool(false));  // default off!
  seqRec.set("shiftHeldOverlay", Json::makeBool(false));
  seqRec.set("lastPassNoteCount", Json::makeNumber(0));
  seqRec.set("tracksFullState", Json::makeString("idle"));  // idle|prompt|keep-current|stopped|new-sequence
  seqRec.set("trackMuteStaysOpen", Json::makeBool(true));
  seqRec.set("perSeqMuteRecall", Json::makeBool(true));
  seqRec.set("noteRepeatRate", Json::makeString("1/16"));
  seqRec.set("clickMode", Json::makeString("Rec+Play"));
  seqRec.set("history", Json::makeArray());
  wingman0336_.set("seqRecord", seqRec);

  // Feedback config + Routing extras + Settings extras
  Json fbCfg = Json::makeObject();
  fbCfg.set("growthDbThreshold", Json::makeNumber(6.0));
  fbCfg.set("sustainSec", Json::makeNumber(0.5));
  fbCfg.set("clippingSec", Json::makeNumber(0.25));
  fbCfg.set("narrowbandDbAbove", Json::makeNumber(18.0));
  fbCfg.set("autoStopSignsNeeded", Json::makeNumber(2));
  fbCfg.set("events", Json::makeArray());
  wingman0336_.set("feedbackConfig", fbCfg);

  Json settingsExtra = Json::makeObject();
  settingsExtra.set("serviceDefaultOn", Json::makeBool(true));
  settingsExtra.set("httpsDefaultOn", Json::makeBool(true));
  settingsExtra.set("remoteScreenPasswordConfigured", Json::makeBool(false));
  wingman0336_.set("settings", settingsExtra);

  // 0.3.68 Phase 5 (Option A locked decisions):
  // F14 KEYS / 16 Levels Scale / Chord / Arp
  Json keysScale = Json::makeObject();
  keysScale.set("enabled", Json::makeBool(false));
  keysScale.set("mode", Json::makeString("scale"));  // scale|chord|arp
  keysScale.set("rootNote", Json::makeNumber(60));   // C4
  keysScale.set("scale", Json::makeString("major"));
  keysScale.set("chordType", Json::makeString("triad"));
  keysScale.set("arpEnabled", Json::makeBool(false));
  keysScale.set("arpRate", Json::makeString("1/16"));
  keysScale.set("midiChannel", Json::makeNumber(1)); // 1..16
  keysScale.set("lastNotes", Json::makeArray());
  wingman0336_.set("keysScale", keysScale);

  // F15 MIDI Learn (Lowtide-style: 64 slots, default pickup)
  Json midiLearn = Json::makeObject();
  midiLearn.set("maxSlots", Json::makeNumber(64));
  midiLearn.set("defaultTakeover", Json::makeString("pickup"));
  midiLearn.set("learningSlot", Json::makeNumber(-1));
  midiLearn.set("slots", Json::makeArray());
  wingman0336_.set("midiLearn", midiLearn);

  // F16 MIDI out per track + PC sequence select (default Ch 1)
  Json midiOut = Json::makeObject();
  midiOut.set("pcSequenceChannel", Json::makeNumber(1));
  midiOut.set("trackChannels", Json::makeObject());
  wingman0336_.set("midiOut", midiOut);

  // F33 Fader functions
  Json faderFn = Json::makeObject();
  faderFn.set("mode", Json::makeString("volume"));  // volume|filter|pad-fx|midi-cc|none
  faderFn.set("target", Json::makeString("master"));
  faderFn.set("cc", Json::makeNumber(20));
  faderFn.set("min", Json::makeNumber(0));
  faderFn.set("max", Json::makeNumber(127));
  faderFn.set("slots", Json::makeArray());
  wingman0336_.set("faderFunctions", faderFn);
}

Json StateModel::wingman0336ToJsonUnlocked() const { return wingman0336_; }

bool StateModel::loadWingman0336Json(const Json& w, std::string* error) {
  if (!w.isObject()) {
    if (error) *error = "wingman0336 sidecar section must be an object";
    return false;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto& kv : w.obj) wingman0336_.set(kv.first, kv.second);
  return true;
}

std::string StateModel::loadedProjectPath() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return loadedProjectPath_;
}

void StateModel::recordSlowAction(const std::string& action, double ms) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (ms > maxActionMs_) {
    maxActionMs_ = ms;
    lastSlowAction_ = action;
  }
  if (ms >= 50.0) ++slowActionsCount_;
}

void StateModel::recordAudioDropout() {
  std::lock_guard<std::mutex> lock(mutex_);
  ++audioDropouts_;
}

Json StateModel::blackBoxSummaryUnlocked() const {
  Json out = Json::makeObject();
  out.set("modVersion", Json::makeString(kModVersion));
  out.set("firmware", Json::makeString(kTargetFirmware));
  out.set("buildFingerprint", Json::makeString(
      std::string("WingmanQOL-") + kModVersion + "-fw-" + kTargetFirmware));
  out.set("loadedProjectPath", Json::makeString(loadedProjectPath_));
  out.set("audioDropouts", Json::makeNumber(audioDropouts_));
  out.set("slowActionsCount", Json::makeNumber(slowActionsCount_));
  out.set("maxActionMs", Json::makeNumber(maxActionMs_));
  out.set("lastSlowAction", Json::makeString(lastSlowAction_));
  out.set("routeStoppedByFeedback", Json::makeBool(routeStoppedByFeedback_));
  out.set("feedbackCyclePath", Json::makeString(feedbackCyclePath_));
  out.set("secretsIncluded", Json::makeBool(false));
  out.set("projectAudioIncluded", Json::makeBool(false));
  return out;
}

Json StateModel::blackBoxSummaryJson() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return blackBoxSummaryUnlocked();
}

bool StateModel::applyWingman0336Command(const Json& cmd, const std::string& name,
                                         bool& ok, bool& applied,
                                         bool& modelUpdated,
                                         std::string& reason, std::string& error,
                                         std::string& warning, Json& result,
                                         bool& hasResult) {
  // Reject strictly forbidden F43 or mirror-blind-text requests upfront.
  if (name.rfind("f43_", 0) == 0 || name == "set_macro" || name == "set_xy_pad" ||
      name == "save_snapshot_f43" || name == "set_mastering_macro" ||
      name == "mirror_text_blind_mode") {
    ok = false;
    applied = false;
    error = name + " rejected by project specification (F43/F31 prohibited)";
    return true;
  }

  // ---- Song DFOS Arrange & Export ----
  if (name == "set_song_arrange") {
    Json cur = wingman0336_.has("songArrange") ? *wingman0336_.find("songArrange") : Json::makeObject();
    if (cmd.has("lanes")) cur.set("lanes", *cmd.find("lanes"));
    if (cmd.has("blocks")) cur.set("blocks", *cmd.find("blocks"));
    wingman0336_.set("songArrange", cur);
    modelUpdated = true;
    reason = "DFOS Song Arrange updated in shared model & .wmqol sidecar (device SHIFT+PAD12 overlay hook unpinned)";
    return true;
  }
  if (name == "flatten_song_to_sequence") {
    int totalBars = 0;
    for (const SongStep& st : song_) {
      const SequenceState* q = findSequence(st.sequence);
      totalBars += (q ? q->bars : 4) * std::max(1, st.repeats);
    }
    totalBars = std::max(1, std::min(64, totalBars));
    SequenceState out;
    out.id = nextSequenceId_++;
    out.name = cmd.getString("name", "Song Flatten " + std::to_string(out.id));
    out.bars = totalBars;
    sequences_.push_back(out);
    modelUpdated = true;
    result = Json::makeObject();
    result.set("sequenceId", Json::makeNumber(out.id));
    result.set("bars", Json::makeNumber(out.bars));
    hasResult = true;
    reason = "Song converted into model sequence (stock audio mixdown/project flatten hook unpinned)";
    return true;
  }

  // ---- Tracks Extended (Type, MIDI Clock, Copy/Paste Region, Explode, Audio Regions) ----
  if (name == "set_track_meta") {
    int tid = static_cast<int>(cmd.getNumber("track", 0));
    TrackState* t = findTrack(tid);
    if (!t) { ok = false; error = "unknown track id"; return true; }
    if (cmd.has("trackType")) {
      std::string tt = cmd.getString("trackType");
      if (tt != "drum" && tt != "keygroup" && tt != "plugin" && tt != "midi" && tt != "cv" && tt != "audio") {
        ok = false; error = "invalid trackType"; return true;
      }
      t->trackType = tt;
    }
    if (cmd.has("midiClock")) t->midiClock = cmd.getBool("midiClock", false);
    if (cmd.has("muteGroup")) t->muteGroup = static_cast<int>(cmd.getNumber("muteGroup", 0));
    modelUpdated = true;
    reason = "Track metadata updated in shared model & .wmqol sidecar (stock track engine hook unpinned)";
    return true;
  }
  if (name == "copy_track_region" || name == "paste_track_region") {
    Json te = wingman0336_.has("tracksExtra") ? *wingman0336_.find("tracksExtra") : Json::makeObject();
    int tid = static_cast<int>(cmd.getNumber("track", selectedTrack_));
    TrackState* t = findTrack(tid);
    if (!t) { ok = false; error = "unknown track"; return true; }
    int64_t s0 = static_cast<int64_t>(cmd.getNumber("startTick", selectionRange_.startTick));
    int64_t s1 = static_cast<int64_t>(cmd.getNumber("endTick", selectionRange_.endTick));
    if (name == "copy_track_region") {
      Json clip = Json::makeArray();
      for (const NoteState& n : t->notes) {
        if (n.startTick >= s0 && n.startTick < s1) {
          Json nj = Json::makeObject();
          nj.set("pad", Json::makeNumber(n.pad));
          nj.set("relTick", Json::makeNumber(static_cast<double>(n.startTick - s0)));
          nj.set("lengthTicks", Json::makeNumber(static_cast<double>(n.lengthTicks)));
          nj.set("velocity", Json::makeNumber(n.velocity));
          clip.arr.push_back(nj);
        }
      }
      te.set("clipboard", clip);
      wingman0336_.set("tracksExtra", te);
      modelUpdated = true;
      result = Json::makeObject();
      result.set("copiedNotes", Json::makeNumber(static_cast<double>(clip.arr.size())));
      hasResult = true;
      reason = "Copied notes from track selection into Wingman clipboard";
    } else {
      const Json* clip = te.find("clipboard");
      int64_t targetStart = static_cast<int64_t>(cmd.getNumber("targetTick", s0));
      int pasted = 0;
      if (clip && clip->isArray()) {
        for (const Json& nj : clip->arr) {
          NoteState n;
          n.id = nextNoteId_++;
          n.pad = std::max(1, std::min(16, static_cast<int>(nj.getNumber("pad", 1))));
          n.startTick = std::max<int64_t>(0, targetStart + static_cast<int64_t>(nj.getNumber("relTick", 0)));
          n.lengthTicks = std::max<int64_t>(1, static_cast<int64_t>(nj.getNumber("lengthTicks", kTicksPerStep)));
          n.velocity = std::max(1, std::min(127, static_cast<int>(nj.getNumber("velocity", 100))));
          n.step = static_cast<int>(n.startTick / kTicksPerStep);
          t->notes.push_back(n);
          ++pasted;
        }
      }
      modelUpdated = true;
      result = Json::makeObject();
      result.set("pastedNotes", Json::makeNumber(pasted));
      hasResult = true;
      reason = "Pasted clipboard notes into track model (unit engine hook unpinned)";
    }
    return true;
  }
  if (name == "explode_track") {
    if (!cmd.getBool("confirm", false)) {
      ok = false; error = "explode_track requires confirm:true"; return true;
    }
    int tid = static_cast<int>(cmd.getNumber("track", selectedTrack_));
    TrackState* src = findTrack(tid);
    if (!src) { ok = false; error = "unknown track"; return true; }
    std::map<int, std::vector<NoteState>> byPad;
    for (const NoteState& n : src->notes) byPad[n.pad].push_back(n);
    int created = 0;
    std::string srcName = src->name;
    for (const auto& kv : byPad) {
      if (tracks_.size() >= static_cast<size_t>(kMaxTracks)) {
        warning = "Track limit (64) reached while exploding";
        break;
      }
      TrackState nt;
      nt.id = nextTrackId_++;
      nt.name = srcName + " Pad " + std::to_string(kv.first);
      nt.color = kPalette36[(nt.id - 1) % 16];
      nt.notes = kv.second;
      for (NoteState& nn : nt.notes) nn.id = nextNoteId_++;
      tracks_.push_back(nt);
      ++created;
    }
    modelUpdated = true;
    result = Json::makeObject();
    result.set("createdTracks", Json::makeNumber(created));
    hasResult = true;
    reason = "Exploded track notes into per-pad tracks in model & sidecar (unit engine hook unpinned)";
    return true;
  }
  if (name == "add_audio_region") {
    Json te = wingman0336_.has("tracksExtra") ? *wingman0336_.find("tracksExtra") : Json::makeObject();
    Json arr = te.has("audioRegions") && te.find("audioRegions")->isArray()
        ? *te.find("audioRegions") : Json::makeArray();
    Json reg = Json::makeObject();
    reg.set("id", Json::makeNumber(static_cast<double>(arr.arr.size() + 1)));
    reg.set("track", Json::makeNumber(cmd.getNumber("track", selectedTrack_)));
    reg.set("path", Json::makeString(cmd.getString("path")));
    reg.set("startTick", Json::makeNumber(cmd.getNumber("startTick", 0)));
    reg.set("endTick", Json::makeNumber(cmd.getNumber("endTick", 384)));
    arr.arr.push_back(reg);
    te.set("audioRegions", arr);
    wingman0336_.set("tracksExtra", te);
    modelUpdated = true;
    reason = "Audio region recorded in .wmqol sidecar (unit audio track region hook unpinned)";
    return true;
  }

  // ---- Sequence Extended ----
  if (name == "set_sequence_extra") {
    Json sx = wingman0336_.has("sequenceExtra") ? *wingman0336_.find("sequenceExtra") : Json::makeObject();
    mergeObject(sx, cmd);
    wingman0336_.set("sequenceExtra", sx);
    modelUpdated = true;
    reason = "Sequence settings (bank/tempo mode/locators/silent marks) updated in sidecar/model";
    return true;
  }
  if (name == "capture_sequence_state" || name == "recall_sequence_state") {
    Json sx = wingman0336_.has("sequenceExtra") ? *wingman0336_.find("sequenceExtra") : Json::makeObject();
    if (name == "capture_sequence_state") {
      Json snap = Json::makeObject();
      snap.set("bpm", Json::makeNumber(bpm_));
      snap.set("bars", Json::makeNumber(sequenceBars_));
      snap.set("sequence", Json::makeNumber(sequence_));
      snap.set("quantize", quantizeToJsonUnlocked());
      sx.set("capturedState", snap);
      wingman0336_.set("sequenceExtra", sx);
      modelUpdated = true;
      reason = "Sequence state captured to sidecar";
    } else {
      const Json* snap = constObj(sx, "capturedState");
      if (!snap) { ok = false; error = "no captured sequence state to recall"; return true; }
      bpm_ = snap->getNumber("bpm", bpm_);
      sequenceBars_ = static_cast<int>(snap->getNumber("bars", sequenceBars_));
      modelUpdated = true;
      reason = "Captured sequence state recalled into shared model";
    }
    return true;
  }

  // ---- Sample / Chop 128-slice A-H / Jobs / Warp / Stems ----
  if (name == "set_chop_128") {
    Json ch = wingman0336_.has("chop128") ? *wingman0336_.find("chop128") : Json::makeObject();
    if (cmd.has("mode")) ch.set("mode", Json::makeString(cmd.getString("mode", "threshold")));
    if (cmd.has("threshold")) ch.set("threshold", Json::makeNumber(cmd.getNumber("threshold", 0.5)));
    if (cmd.has("link")) ch.set("link", Json::makeBool(cmd.getBool("link", false)));
    if (cmd.has("lastDetectError")) ch.set("lastDetectError", Json::makeString(cmd.getString("lastDetectError", "")));
    if (cmd.has("slices") && cmd.find("slices")->isArray()) {
      const Json* sl = cmd.find("slices");
      if (sl->arr.size() > 128) { ok = false; error = "maximum 128 slices allowed (A-H x 16)"; return true; }
      ch.set("slices", *sl);
    }
    wingman0336_.set("chop128", ch);
    modelUpdated = true;
    reason = "128-slice Chop bank/slice state updated in shared model & .wmqol sidecar";
    return true;
  }
  if (name == "chop_extract" || name == "chop_assign_all" || name == "chop_remap") {
    if ((name == "chop_extract" || name == "chop_assign_all") && !cmd.getBool("confirm", false)) {
      ok = false; error = name + " requires confirm:true before overwriting pad assignments"; return true;
    }
    Json ch = wingman0336_.has("chop128") ? *wingman0336_.find("chop128") : Json::makeObject();
    if (name == "chop_remap" && cmd.has("slices")) ch.set("slices", *cmd.find("slices"));
    wingman0336_.set("chop128", ch);
    modelUpdated = true;
    reason = name + " updated in shared model & sidecar (unit memory extract hook unpinned)";
    return true;
  }
  if (name == "start_sample_job" || name == "start_stem_job" || name == "cancel_sample_job" ||
      name == "set_sample_extra") {
    if (name == "set_sample_extra") {
      Json se = wingman0336_.has("sampleExtra") ? *wingman0336_.find("sampleExtra") : Json::makeObject();
      mergeObject(se, cmd);
      wingman0336_.set("sampleExtra", se);
      modelUpdated = true;
      reason = "Sample/Warp/Stem settings saved in shared model & sidecar";
      return true;
    }
    Json jobs = wingman0336_.has("jobs") && wingman0336_.find("jobs")->isArray()
        ? *wingman0336_.find("jobs") : Json::makeArray();
    if (name == "cancel_sample_job") {
      std::string jid = cmd.getString("jobId");
      for (auto& j : jobs.arr) {
        if (j.getString("id") == jid) j.set("status", Json::makeString("cancelled"));
      }
      wingman0336_.set("jobs", jobs);
      modelUpdated = true;
      reason = "Sample job cancelled";
      return true;
    }
    std::string engine = cmd.getString("engine", name == "start_stem_job" ? "ht-demucs" : "rubberband-r3");
    if (name == "start_sample_job" && cmd.getBool("destructive", false) && !cmd.getBool("confirm", false)) {
      ok = false; error = "destructive sample process requires confirm:true"; return true;
    }
    Json job = Json::makeObject();
    job.set("id", Json::makeString("job-" + std::to_string(jobs.arr.size() + 1)));
    job.set("type", Json::makeString(name == "start_stem_job" ? "stems" : "warp-process"));
    job.set("engine", Json::makeString(engine));
    if (name == "start_stem_job" || engine == "rubberband-r2") {
      // Honest failure: no silent fallback when external model weights/libraries are not bundled.
      std::string why = name == "start_stem_job"
          ? ("stem separation unavailable: ONNX Runtime / " + engine + " weights not bundled in package (no silent fallback)")
          : (engine + " is not bundled; select rubberband-r3, signalsmith, or wingman-dsp (no silent fallback)");
      job.set("status", Json::makeString("failed"));
      job.set("progress", Json::makeNumber(0));
      job.set("error", Json::makeString(why));
      jobs.arr.push_back(job);
      wingman0336_.set("jobs", jobs);
      ok = false;
      error = why;
      modelUpdated = true;
      return true;
    }
    if (engine == "rubberband-r3" || engine == "signalsmith") {
      std::string srcAbs = cmd.getString("sourcePath", "");
      if (srcAbs.empty() && cmd.has("path")) srcAbs = cmd.getString("path");
      if (srcAbs.empty()) {
        ok = false; error = "no sample loaded for warp (sourcePath empty)"; return true;
      }
      if (srcAbs[0] != '/' && !loadedProjectPath_.empty()) {
        size_t sl = loadedProjectPath_.find_last_of('/');
        if (sl != std::string::npos) srcAbs = loadedProjectPath_.substr(0, sl + 1) + srcAbs;
      }
      if (!std::filesystem::is_regular_file(srcAbs)) {
        ok = false; error = "source sample file not found: " + srcAbs; return true;
      }
      std::string low = srcAbs;
      for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      if (low.size() < 4 || low.compare(low.size() - 4, 4, ".wav") != 0) {
        ok = false; error = "warp currently supports WAV files only: " + srcAbs; return true;
      }
      bool replaceOrig = cmd.getBool("replaceOriginal", true);
      if (replaceOrig && !cmd.getBool("confirm", false)) {
        ok = false; error = "replacing original sample requires confirm:true"; return true;
      }
      std::string backupPath = srcAbs + ".wmqol-bak";
      std::error_code ec;
      if (replaceOrig && !std::filesystem::exists(backupPath, ec)) {
        std::filesystem::copy_file(srcAbs, backupPath,
                                   std::filesystem::copy_options::none, ec);
        if (ec) {
          ok = false; error = "warp backup snapshot failed: " + ec.message(); return true;
        }
      }
      std::string dstAbs = replaceOrig ? (srcAbs + ".wmqol-warp-tmp.wav")
                                       : cmd.getString("outputPath", srcAbs + ".warped.wav");
      Json opts = Json::makeObject();
      opts.set("engine", Json::makeString(engine));
      double timeFactor = cmd.getNumber("timeFactor", 1.0);
      double semitones = cmd.getNumber("semitones", 0.0);
      if (timeFactor < 0.25 || timeFactor > 4.0) {
        ok = false; error = "global warp ratio must be between 0.25 and 4.00"; return true;
      }
      opts.set("timeFactor", Json::makeNumber(timeFactor));
      opts.set("semitones", Json::makeNumber(semitones));
      std::string tmPath = cmd.getString("timeMapPath", "");
      std::string tmpTm;
      bool clampedWarn = false;
      if (tmPath.empty() && cmd.has("timeMap") && cmd.find("timeMap")->isArray()) {
        tmpTm = srcAbs + ".wmqol-timemap.txt";
        std::ofstream tf(tmpTm);
        if (tf) {
          int64_t prevS = -1, prevD = -1;
          for (const auto& pair : cmd.find("timeMap")->arr) {
            int64_t s = static_cast<int64_t>(pair.getNumber("src", pair.getNumber("sourceFrame", -1)));
            int64_t d = static_cast<int64_t>(pair.getNumber("dst", pair.getNumber("targetFrame", -1)));
            if (s < 0 || d < 0) continue;
            if (prevS >= 0 && (s <= prevS || d <= prevD)) continue;
            if (prevS >= 0) {
              double ds = static_cast<double>(s - prevS);
              double dd = static_cast<double>(d - prevD);
              double r = dd / std::max(1.0, ds);
              if (r < 0.50) { d = prevD + static_cast<int64_t>(std::llround(ds * 0.50)); clampedWarn = true; }
              else if (r > 2.00) { d = prevD + static_cast<int64_t>(std::llround(ds * 2.00)); clampedWarn = true; }
            }
            tf << s << " " << d << "\n";
            prevS = s; prevD = d;
          }
          tf.close();
          tmPath = tmpTm;
        }
      }
      if (!tmPath.empty()) opts.set("timeMapPath", Json::makeString(tmPath));
      Json res = media::processWavFile(srcAbs, dstAbs, opts);
      if (!tmpTm.empty()) std::filesystem::remove(tmpTm, ec);
      if (!res.getBool("ok", false)) {
        std::filesystem::remove(dstAbs, ec);
        std::string why = res.getString("error", engine + " warp failed");
        job.set("status", Json::makeString("failed"));
        job.set("progress", Json::makeNumber(0));
        job.set("error", Json::makeString(why));
        jobs.arr.push_back(job);
        wingman0336_.set("jobs", jobs);
        ok = false; error = why; modelUpdated = true; return true;
      }
      if (replaceOrig) {
        if (::rename(dstAbs.c_str(), srcAbs.c_str()) != 0) {
          std::filesystem::remove(dstAbs, ec);
          ok = false; error = "atomic replace after warp failed"; return true;
        }
        ++peakProjectGen_;
      }
      job.set("status", Json::makeString("completed"));
      job.set("progress", Json::makeNumber(1));
      job.set("path", Json::makeString(replaceOrig ? srcAbs : dstAbs));
      if (replaceOrig) job.set("backupPath", Json::makeString(backupPath));
      if (clampedWarn) job.set("warning", Json::makeString("One or more warp segments clamped to [0.50, 2.00]"));
      jobs.arr.push_back(job);
      wingman0336_.set("jobs", jobs);
      modelUpdated = true;
      result = job;
      hasResult = true;
      applied = true;
      reason = engine + " warp completed" + (replaceOrig ? " (original replaced atomically after backup)" : "");
      return true;
    }
    job.set("status", Json::makeString("completed"));
    job.set("progress", Json::makeNumber(1));
    jobs.arr.push_back(job);
    wingman0336_.set("jobs", jobs);
    modelUpdated = true;
    result = job;
    hasResult = true;
    reason = "Wingman DSP sample job completed";
    return true;
  }

  // ---- Sample Select / Pool / Tags / Kits / Keygroups / SXQ / Match Key / FLAC-MP3 ----
  if (name == "set_sample_select" || name == "match_key_apply" ||
      name == "load_kit" || name == "load_keygroup" || name == "load_sxq" ||
      name == "load_pad_bank" || name == "record_decoded_source") {
    if ((name == "load_kit" || name == "load_keygroup" || name == "load_sxq" || name == "load_pad_bank") &&
        !cmd.getBool("confirm", false)) {
      ok = false; error = name + " requires confirm:true before overwriting pads/sequences"; return true;
    }
    Json ss = wingman0336_.has("sampleSelect") ? *wingman0336_.find("sampleSelect") : Json::makeObject();
    if (name == "set_sample_select") {
      mergeObject(ss, cmd);
      reason = "Sample Select settings/pool/tags/recent updated in sidecar";
    } else if (name == "match_key_apply") {
      int targetMidi = static_cast<int>(cmd.getNumber("targetMidi", 60));
      int detectedMidi = static_cast<int>(cmd.getNumber("detectedMidi", 60));
      int semitones = static_cast<int>(cmd.getNumber("semitones", targetMidi - detectedMidi));
      semitones = std::max(-24, std::min(24, semitones));
      Json mk = ss.has("matchKey") ? *ss.find("matchKey") : Json::makeObject();
      mk.set("targetNote", Json::makeString(cmd.getString("targetNote", "C")));
      mk.set("targetMidi", Json::makeNumber(targetMidi));
      mk.set("detectedMidi", Json::makeNumber(detectedMidi));
      mk.set("detectedKey", Json::makeString(cmd.getString("detectedKey", "unknown")));
      mk.set("semitones", Json::makeNumber(semitones));
      mk.set("autoWarp", Json::makeBool(cmd.getBool("autoWarp", true)));
      ss.set("matchKey", mk);
      int pad = std::max(1, std::min(16, static_cast<int>(cmd.getNumber("pad", selectedPad_))));
      pads_[static_cast<size_t>(pad) - 1].sampleState.tuneSemitones = semitones;
      reason = "Match Key semitone shift applied to target pad model (unit engine hook unpinned)";
    } else if (name == "record_decoded_source") {
      Json arr = ss.has("decodedSources") && ss.find("decodedSources")->isArray()
          ? *ss.find("decodedSources") : Json::makeArray();
      Json entry = Json::makeObject();
      entry.set("originalPath", Json::makeString(cmd.getString("originalPath")));
      entry.set("wavPath", Json::makeString(cmd.getString("wavPath")));
      entry.set("status", Json::makeString(cmd.getString("status", "transcoded-loaded")));
      arr.arr.push_back(entry);
      ss.set("decodedSources", arr);
      reason = "Decoded FLAC/MP3 source status saved in .wmqol sidecar";
    } else {
      // Partial kit/keygroup/sxq load rule: missing pads marked empty.
      ss.set("loadedKitReport", cmd);
      if (cmd.has("pads") && cmd.find("pads")->isArray()) {
        for (const Json& pj : cmd.find("pads")->arr) {
          int pad = static_cast<int>(pj.getNumber("pad", 0));
          if (pad >= 1 && pad <= 16) {
            if (pj.getBool("missing", false)) {
              pads_[static_cast<size_t>(pad) - 1].sampleState = SampleState{};
            } else if (pj.has("samplePath")) {
              pads_[static_cast<size_t>(pad) - 1].sampleState.path = pj.getString("samplePath");
            }
          }
        }
      }
      reason = name + " applied to model/sidecar with missing-pad clearing rule (unit engine hook unpinned)";
    }
    wingman0336_.set("sampleSelect", ss);
    modelUpdated = true;
    return true;
  }

  // ---- Mixer & Pad FX (no F43) ----
  if (name == "set_mixer_extra" || name == "set_mute_group_active" ||
      name == "set_pad_eq" ||
      name == "set_pad_fx" || name == "print_pad_fx" ||
      name == "print_knob_fx" || name == "remove_pad_fx") {
    if ((name == "print_pad_fx" || name == "print_knob_fx" || name == "remove_pad_fx") &&
        !cmd.getBool("confirm", false)) {
      ok = false; error = name + " requires confirm:true"; return true;
    }
    if (name == "set_mute_group_active") {
      int group = static_cast<int>(cmd.getNumber("group", 0));
      if (group < 1 || group > 4) {
        ok = false; error = "group must be 1..4"; return true;
      }
      bool active = cmd.getBool("active", true);
      std::string bankStr = cmd.getString("bank", "");
      char bankCh = (!bankStr.empty() && bankStr[0] >= 'A' && bankStr[0] <= 'H')
                        ? bankStr[0]
                        : ((songOverlayPadBank_ >= 'A' && songOverlayPadBank_ <= 'H') ? songOverlayPadBank_ : 'A');
      int changed = 0;
      for (const TrackState& t : tracks_) {
        if (t.muteGroup != group) continue;
        std::string pk = std::to_string(selectedProjectTrackIdx_) + ":" +
                         std::string(1, bankCh) + ":" + std::to_string(t.id);
        auto it = std::find(partMutes_.begin(), partMutes_.end(), pk);
        if (active && it == partMutes_.end()) {
          partMutes_.push_back(pk);
          ++changed;
        } else if (!active && it != partMutes_.end()) {
          partMutes_.erase(it);
          ++changed;
        }
      }
      std::sort(partMutes_.begin(), partMutes_.end());
      Json mx = wingman0336_.has("mixer") ? *wingman0336_.find("mixer") : Json::makeObject();
      Json amg = mx.has("activeMuteGroups") && mx.find("activeMuteGroups")->isObject()
                     ? *mx.find("activeMuteGroups") : Json::makeObject();
      amg.set(std::to_string(group), Json::makeBool(active));
      mx.set("activeMuteGroups", amg);
      wingman0336_.set("mixer", mx);
      markSongDirtyUnlocked("set_mute_group_active");
      applyDesiredStockMutesUnlocked();
      modelUpdated = true;
      result = Json::makeObject();
      result.set("group", Json::makeNumber(group));
      result.set("active", Json::makeBool(active));
      result.set("bank", Json::makeString(std::string(1, bankCh)));
      result.set("partsChanged", Json::makeNumber(changed));
      result.set("status", Json::makeString("song-scope-part-mutes"));
      hasResult = true;
      reason = "Mute group updated in Song-playback-only partMutes_";
      return true;
    }
    if (name == "set_pad_eq") {
      // 0.3.67 (F08): per-part 3-band EQ (±12 dB), Kill Low/Mid/High, presets, envelope.
      std::string pk = cmd.getString("partKey", "");
      if (pk.empty()) { ok = false; error = "partKey required"; return true; }
      Json mx = wingman0336_.has("mixer") ? *wingman0336_.find("mixer") : Json::makeObject();
      Json padEq = (mx.has("padEq") && mx.find("padEq")->isObject())
                       ? *mx.find("padEq") : Json::makeObject();
      Json cur = (padEq.has(pk) && padEq.find(pk)->isObject())
                     ? *padEq.find(pk) : Json::makeObject();
      auto clamp12 = [](double v) { return std::max(-12.0, std::min(12.0, v)); };
      if (cmd.has("low")) cur.set("low", Json::makeNumber(clamp12(cmd.getNumber("low", 0))));
      if (cmd.has("mid")) cur.set("mid", Json::makeNumber(clamp12(cmd.getNumber("mid", 0))));
      if (cmd.has("high")) cur.set("high", Json::makeNumber(clamp12(cmd.getNumber("high", 0))));
      if (cmd.has("killLow")) cur.set("killLow", Json::makeBool(cmd.getBool("killLow", false)));
      if (cmd.has("killMid")) cur.set("killMid", Json::makeBool(cmd.getBool("killMid", false)));
      if (cmd.has("killHigh")) cur.set("killHigh", Json::makeBool(cmd.getBool("killHigh", false)));
      if (cmd.has("enabled")) cur.set("enabled", Json::makeBool(cmd.getBool("enabled", true)));
      if (cmd.has("presetName")) cur.set("presetName", Json::makeString(cmd.getString("presetName", "")));
      if (cmd.has("envelope") && cmd.find("envelope")->isArray()) {
        cur.set("envelope", *cmd.find("envelope"));
      }
      padEq.set(pk, cur);
      mx.set("padEq", padEq);
      if (cmd.has("savePresetAs")) {
        std::string pn = cmd.getString("savePresetAs", "");
        if (!pn.empty()) {
          Json presets = (mx.has("eqPresets") && mx.find("eqPresets")->isObject())
                             ? *mx.find("eqPresets") : Json::makeObject();
          presets.set(pn, cur);
          mx.set("eqPresets", presets);
        }
      }
      wingman0336_.set("mixer", mx);
      modelUpdated = true;
      result = Json::makeObject();
      result.set("partKey", Json::makeString(pk));
      result.set("padEq", cur);
      result.set("status", Json::makeString("sidecar-only"));
      result.set("routeStatus", Json::makeString("unit-hook-unpinned"));
      hasResult = true;
      reason = "Pad EQ / Kill EQ saved in sidecar/model (unit DSP hook unpinned)";
      return true;
    }
    if (name == "set_mixer_extra") {
      Json mx = wingman0336_.has("mixer") ? *wingman0336_.find("mixer") : Json::makeObject();
      static const char* kMapKeys[] = {"inserts", "sends", "returns", "outputs", "killEq", "padEq", "eqPresets", "muteGroups", "activeMuteGroups"};
      for (const auto& kv : cmd.obj) {
        if (kv.first == "command" || kv.first == "type" ||
            kv.first == "_sourceId" || kv.first == "_sourceColor") continue;
        bool isMapKey = false;
        for (const char* mk : kMapKeys) {
          if (kv.first == mk) { isMapKey = true; break; }
        }
        if (isMapKey && kv.second.isObject()) {
          Json existing = (mx.has(kv.first) && mx.find(kv.first)->isObject())
                              ? *mx.find(kv.first) : Json::makeObject();
          for (const auto& sub : kv.second.obj) {
            existing.set(sub.first, sub.second);
          }
          mx.set(kv.first, existing);
        } else {
          mx.set(kv.first, kv.second);
        }
      }
      wingman0336_.set("mixer", mx);
      modelUpdated = true;
      result = Json::makeObject();
      result.set("status", Json::makeString("sidecar-only"));
      result.set("routeStatus", Json::makeString("unit-hook-unpinned"));
      result.set("xpjWrite", Json::makeString("mixable.volume-only-via-set_part_volume"));
      hasResult = true;
      reason = "Mixer routing/inserts/sends/returns/groups/mode merged in sidecar (unit DSP hook unpinned)";
      return true;
    }
    Json pf = wingman0336_.has("padFx") ? *wingman0336_.find("padFx") : Json::makeObject();
    if (name == "set_pad_fx") {
      if (cmd.has("stack") && cmd.find("stack")->isArray() && cmd.find("stack")->arr.size() > 4) {
        ok = false; error = "Pad FX stack limit is 4 slots"; return true;
      }
      for (const auto& kv : cmd.obj) {
        if (kv.first == "command" || kv.first == "type" ||
            kv.first == "_sourceId" || kv.first == "_sourceColor") continue;
        if (kv.first == "fixedValue") {
          double fv = std::max(0.0, std::min(100.0, cmd.getNumber("fixedValue", 100.0)));
          pf.set("fixedValue", Json::makeNumber(fv));
        } else {
          pf.set(kv.first, kv.second);
        }
      }
      result = Json::makeObject();
      result.set("status", Json::makeString("sidecar-only"));
      result.set("routeStatus", Json::makeString("unit-hook-unpinned"));
      hasResult = true;
      reason = "Pad FX/Knob FX/Fixed fader/Flex Beat updated in sidecar (unit engine hook unpinned)";
    } else if (name == "remove_pad_fx") {
      pf.set("stack", Json::makeArray());
      pf.set("bypass", Json::makeArray());
      pf.set("amount", Json::makeNumber(0));
      reason = "Pad FX stack removed in model & sidecar";
    } else {
      Json hist = pf.has("printHistory") && pf.find("printHistory")->isArray()
          ? *pf.find("printHistory") : Json::makeArray();
      Json rec = Json::makeObject();
      rec.set("kind", Json::makeString(name));
      rec.set("pad", Json::makeNumber(cmd.getNumber("pad", selectedPad_)));
      hist.arr.push_back(rec);
      pf.set("printHistory", hist);
      reason = name + " queued/recorded in model & sidecar (unit render hook unpinned)";
    }
    wingman0336_.set("padFx", pf);
    modelUpdated = true;
    return true;
  }

  // ---- Sample Record ----
  if (name == "set_sample_record" || name == "sample_record_action") {
    Json sr = wingman0336_.has("sampleRecord") ? *wingman0336_.find("sampleRecord") : Json::makeObject();
    std::string act = cmd.getString("action", "");
    if (act == "discard" && !cmd.getBool("confirm", false)) {
      ok = false; error = "discard recorded take requires confirm:true"; return true;
    }
    if (!act.empty()) {
      if (act == "arm") sr.set("armed", Json::makeBool(true));
      else if (act == "start") { sr.set("armed", Json::makeBool(true)); sr.set("recording", Json::makeBool(true)); }
      else if (act == "stop") { sr.set("recording", Json::makeBool(false)); }
      else if (act == "flatten") { sr.set("lastTakeState", Json::makeString("flattened")); }
      else if (act == "keep") { sr.set("lastTakeState", Json::makeString("keep")); }
      else if (act == "discard") { sr.set("lastTakeState", Json::makeString("discard")); sr.set("recording", Json::makeBool(false)); }
    } else {
      mergeObject(sr, cmd);
    }
    wingman0336_.set("sampleRecord", sr);
    modelUpdated = true;
    reason = "Sample Record state updated in sidecar (direct unit audio recorder hook unpinned)";
    return true;
  }

  // ---- Seq Record (Overdub-into-new-track, SHIFT+B1, empty pass, Tracks-full B1/B2/B3) ----
  if (name == "set_seq_record" || name == "toggle_overdub_new_track" ||
      name == "finish_overdub_pass" || name == "tracks_full_choice") {
    Json qr = wingman0336_.has("seqRecord") ? *wingman0336_.find("seqRecord") : Json::makeObject();
    if (name == "toggle_overdub_new_track") {
      bool cur = qr.getBool("overdubNewTrack", false);
      bool next = cmd.has("enabled") ? cmd.getBool("enabled", !cur) : !cur;
      qr.set("overdubNewTrack", Json::makeBool(next));
      wingman0336_.set("seqRecord", qr);
      modelUpdated = true;
      reason = next ? "Overdub into new track enabled (SHIFT+B1)"
                    : "Overdub into new track disabled (default off)";
      return true;
    }
    if (name == "finish_overdub_pass") {
      int notesRecorded = static_cast<int>(cmd.getNumber("notesRecorded", 0));
      qr.set("lastPassNoteCount", Json::makeNumber(notesRecorded));
      if (!qr.getBool("overdubNewTrack", false) || notesRecorded <= 0) {
        wingman0336_.set("seqRecord", qr);
        modelUpdated = true;
        result = Json::makeObject();
        result.set("createdTrack", Json::makeBool(false));
        hasResult = true;
        reason = notesRecorded <= 0
            ? "Empty overdub pass: no new track created"
            : "Overdub-into-new-track is off: no new track created";
        return true;
      }
      if (tracks_.size() >= static_cast<size_t>(kMaxTracks)) {
        qr.set("tracksFullState", Json::makeString("prompt"));
        wingman0336_.set("seqRecord", qr);
        modelUpdated = true;
        result = Json::makeObject();
        result.set("tracksFull", Json::makeBool(true));
        result.set("choices", Json::makeString("B1=Keep current, B2=Stop, B3=New sequence (no overwrite)"));
        hasResult = true;
        reason = "Tracks full during overdub pass: prompt B1 Keep current / B2 Stop / B3 New sequence";
        return true;
      }
      TrackState* baseTrack = findTrack(selectedTrack_);
      std::string baseName = baseTrack ? baseTrack->name : "Track";
      TrackState nt;
      nt.id = nextTrackId_++;
      nt.name = baseName + " " + std::to_string(nt.id);
      nt.color = kPalette36[(nt.id - 1) % 16];
      tracks_.push_back(nt);
      selectedTrack_ = nt.id;
      wingman0336_.set("seqRecord", qr);
      modelUpdated = true;
      result = Json::makeObject();
      result.set("createdTrack", Json::makeBool(true));
      result.set("trackName", Json::makeString(nt.name));
      hasResult = true;
      reason = "Overdub pass created new track: " + nt.name;
      return true;
    }
    if (name == "tracks_full_choice") {
      std::string choice = cmd.getString("choice");  // keep-current | stop | new-sequence
      if (choice != "keep-current" && choice != "stop" && choice != "new-sequence") {
        ok = false; error = "choice must be keep-current, stop, or new-sequence (no overwrite)"; return true;
      }
      qr.set("tracksFullState", Json::makeString(choice));
      if (choice == "stop") {
        playing_ = false;
        qr.set("recording", Json::makeBool(false));
        qr.set("armed", Json::makeBool(false));
      } else if (choice == "new-sequence") {
        SequenceState seq;
        seq.id = nextSequenceId_++;
        seq.name = "Sequence " + std::to_string(seq.id);
        seq.bars = sequenceBars_;
        sequences_.push_back(seq);
        sequence_ = seq.id;
      }
      wingman0336_.set("seqRecord", qr);
      modelUpdated = true;
      reason = "Tracks full choice applied (" + choice + "); no tracks overwritten";
      return true;
    }
    mergeObject(qr, cmd);
    wingman0336_.set("seqRecord", qr);
    modelUpdated = true;
    reason = "Seq Record config updated in shared model & .wmqol sidecar";
    return true;
  }

  // ---- Feedback config & Debug Black Box telemetry ----
  if (name == "set_feedback_config") {
    Json fc = wingman0336_.has("feedbackConfig") ? *wingman0336_.find("feedbackConfig") : Json::makeObject();
    mergeObject(fc, cmd);
    wingman0336_.set("feedbackConfig", fc);
    modelUpdated = true;
    reason = "Feedback detector thresholds updated (layers 2/3 await live audio tap)";
    return true;
  }
  if (name == "clear_feedback_stop") {
    routeStoppedByFeedback_ = false;
    modelUpdated = true;
    reason = "Feedback route-stop flag reset in model";
    return true;
  }
  if (name == "record_debug_metric") {
    if (cmd.getBool("dropout", false)) ++audioDropouts_;
    if (cmd.has("loadedProjectPath")) loadedProjectPath_ = cmd.getString("loadedProjectPath");
    modelUpdated = true;
    reason = "Debug Black Box metric recorded";
    return true;
  }

  // ---- 0.3.66 Recovery & Reset Defaults ----
  if (name == "dismiss_recovery") {
    std::string file = cmd.getString("name", "");
    if (file.empty() || file.find('/') != std::string::npos || file.find("..") != std::string::npos) {
      ok = false; error = "invalid recovery filename"; return true;
    }
    if (std::find(dismissedRecoveryFiles_.begin(), dismissedRecoveryFiles_.end(), file) ==
        dismissedRecoveryFiles_.end()) {
      dismissedRecoveryFiles_.push_back(file);
    }
    modelUpdated = true;
    result = Json::makeObject();
    result.set("dismissed", Json::makeString(file));
    result.set("fileKeptInRecovery", Json::makeBool(true));
    hasResult = true;
    reason = "Recovery prompt dismissed; dated file left intact in WingmanQOL/recovery/";
    return true;
  }
  if (name == "restore_recovery") {
    if (!cmd.getBool("confirm", false)) {
      ok = false; error = "restore_recovery requires confirm:true"; return true;
    }
    std::string file = cmd.getString("name", "");
    if (file.empty() || file.find('/') != std::string::npos || file.find("..") != std::string::npos) {
      ok = false; error = "invalid recovery filename"; return true;
    }
    if (persistenceDir_.empty()) {
      ok = false; error = "persistence directory unavailable"; return true;
    }
    std::filesystem::path recPath = std::filesystem::path(persistenceDir_) / "recovery" / file;
    std::string raw;
    if (!readFile(recPath.string(), raw)) {
      ok = false; error = "recovery file unreadable: " + file; return true;
    }
    Json doc;
    std::string perr;
    if (!jsonParse(raw, doc, &perr) || !doc.isObject()) {
      ok = false; error = "recovery file corrupted: " + perr; return true;
    }
    // Snapshot current active sidecar before restoring.
    std::string activePath = loadedProjectPath_.empty()
                                 ? unsavedSongFileUnlocked()
                                 : (loadedProjectPath_ + kSidecarExtension);
    if (!persistenceCardRoot_.empty() && std::filesystem::exists(activePath)) {
      PathGuard g(persistenceCardRoot_, persistenceDir_);
      SafetyNet safety(g, nullptr);
      safety.snapshotBeforeRiskyWrite(activePath, "before-restore-recovery");
    }
    if (const Json* w36 = doc.find("wingman0336"); w36 && w36->isObject()) wingman0336_ = *w36;
    if (const Json* p3 = doc.find("phase3"); p3 && p3->isObject()) {
      if (const Json* sg = p3->find("song"); sg && sg->isObject()) {
        if (const Json* pm = sg->find("partMutes"); pm && pm->isArray()) {
          partMutes_.clear();
          for (const auto& v : pm->arr) if (v.isString()) partMutes_.push_back(v.str);
        }
        if (const Json* ps = sg->find("partSolos"); ps && ps->isArray()) {
          partSolos_.clear();
          for (const auto& v : ps->arr) if (v.isString()) partSolos_.push_back(v.str);
        }
        if (const Json* pc = sg->find("partColors"); pc && pc->isObject()) {
          partColors_.clear();
          for (const auto& kv : pc->obj) if (kv.second.isString()) partColors_[kv.first] = kv.second.str;
        }
      }
    }
    if (const Json* uh = doc.find("companionUndoHistory"); uh && uh->isObject()) companionUndoHistory_ = *uh;
    if (!activePath.empty()) writeFileAtomic(activePath, raw);
    currentSidecarDoc_ = doc;
    damagedSidecar_ = false;
    markSongDirtyUnlocked("restore-recovery");
    applyDesiredStockMutesUnlocked();
    applied = true;
    modelUpdated = true;
    result = Json::makeObject();
    result.set("restored", Json::makeString(file));
    result.set("stockProjectOverwritten", Json::makeBool(false));
    hasResult = true;
    reason = "Recovery sidecar restored into Wingman model (stock .xpj untouched)";
    return true;
  }
  if (name == "reset_wingman_defaults") {
    if (!cmd.getBool("confirm", false)) {
      ok = false; error = "reset_wingman_defaults requires confirm:true"; return true;
    }
    std::string snapPath;
    if (!persistenceCardRoot_.empty() && !persistenceDir_.empty()) {
      std::string activePath = loadedProjectPath_.empty()
                                   ? unsavedSongFileUnlocked()
                                   : (loadedProjectPath_ + kSidecarExtension);
      if (std::filesystem::exists(activePath)) {
        PathGuard g(persistenceCardRoot_, persistenceDir_);
        SafetyNet safety(g, nullptr);
        auto sn = safety.snapshotBeforeRiskyWrite(activePath, "before-reset-defaults");
        if (sn) snapPath = *sn;
      }
    }
    initWingman0336Unlocked();
    partMutes_.clear();
    partSolos_.clear();
    partColors_.clear();
    wholeTrackMutes_.clear();
    companionUndoHistory_ = Json::makeObject();
    markSongDirtyUnlocked("reset-wingman-defaults");
    applyDesiredStockMutesUnlocked();
    applied = true;
    modelUpdated = true;
    result = Json::makeObject();
    result.set("reset", Json::makeBool(true));
    result.set("snapshotPath", Json::makeString(snapPath));
    result.set("stockProjectOverwritten", Json::makeBool(false));
    hasResult = true;
    reason = "Wingman sidecar/model reset to defaults after safety snapshot (stock .xpj untouched)";
    return true;
  }

  // ---- 0.3.68 Phase 5: F14 KEYS/Scale/Chord/Arp ----
  if (name == "set_keys_scale") {
    Json ks = wingman0336_.has("keysScale") && wingman0336_.find("keysScale")->isObject()
        ? *wingman0336_.find("keysScale") : Json::makeObject();
    if (cmd.has("enabled")) ks.set("enabled", Json::makeBool(cmd.getBool("enabled", false)));
    if (cmd.has("mode")) {
      std::string m = cmd.getString("mode", "scale");
      if (m != "scale" && m != "chord" && m != "arp") {
        ok = false; error = "mode must be scale, chord, or arp"; return true;
      }
      ks.set("mode", Json::makeString(m));
    }
    if (cmd.has("rootNote")) {
      int rn = std::max(0, std::min(127, static_cast<int>(cmd.getNumber("rootNote", 60))));
      ks.set("rootNote", Json::makeNumber(rn));
    }
    if (cmd.has("scale")) ks.set("scale", Json::makeString(cmd.getString("scale", "major")));
    if (cmd.has("chordType")) ks.set("chordType", Json::makeString(cmd.getString("chordType", "triad")));
    if (cmd.has("arpEnabled")) ks.set("arpEnabled", Json::makeBool(cmd.getBool("arpEnabled", false)));
    if (cmd.has("arpRate")) ks.set("arpRate", Json::makeString(cmd.getString("arpRate", "1/16")));
    if (cmd.has("midiChannel")) {
      int ch = std::max(1, std::min(16, static_cast<int>(cmd.getNumber("midiChannel", 1))));
      ks.set("midiChannel", Json::makeNumber(ch));
    }
    wingman0336_.set("keysScale", ks);
    modelUpdated = true;
    markSongDirtyUnlocked("set_keys_scale");
    result = Json::makeObject();
    result.set("keysScale", ks);
    result.set("status", Json::makeString("sidecar-only"));
    result.set("routeStatus", Json::makeString("stock-pad-intercept-unpinned"));
    hasResult = true;
    reason = "KEYS/Scale/Chord/Arp saved in sidecar (Companion MIDI trigger live; stock pad intercept unpinned)";
    return true;
  }
  if (name == "play_scale_note" || name == "stop_scale_note") {
    bool isOn = (name == "play_scale_note");
    Json ks = wingman0336_.has("keysScale") && wingman0336_.find("keysScale")->isObject()
        ? *wingman0336_.find("keysScale") : Json::makeObject();
    int ch = std::max(1, std::min(16, static_cast<int>(cmd.getNumber("channel", ks.getNumber("midiChannel", 1)))));
    int vel = isOn ? std::max(1, std::min(127, static_cast<int>(cmd.getNumber("velocity", 100)))) : 0;
    std::vector<int> notes;
    if (const Json* arr = cmd.find("notes"); arr && arr->isArray()) {
      for (const Json& n : arr->arr) {
        if (n.isNumber()) notes.push_back(std::max(0, std::min(127, static_cast<int>(n.number))));
      }
    } else if (cmd.has("note")) {
      notes.push_back(std::max(0, std::min(127, static_cast<int>(cmd.getNumber("note", 60)))));
    }
    if (notes.empty()) {
      ok = false; error = "note or notes[] required"; return true;
    }
    int sentCount = 0;
    std::string lastErr;
    for (int note : notes) {
      MidiEvent ev;
      ev.kind = isOn ? MidiEvent::Kind::NoteOn : MidiEvent::Kind::NoteOff;
      ev.channel = ch - 1;
      ev.data1 = note;
      ev.data2 = vel;
      std::string merr;
      if (sendMidiUnlocked(ev, merr)) ++sentCount;
      else lastErr = merr;
    }
    Json arrOut = Json::makeArray();
    for (int n : notes) arrOut.arr.push_back(Json::makeNumber(n));
    ks.set("lastNotes", arrOut);
    wingman0336_.set("keysScale", ks);
    applied = (sentCount > 0);
    modelUpdated = true;
    result = Json::makeObject();
    result.set("channel", Json::makeNumber(ch));
    result.set("notes", arrOut);
    result.set("sent", Json::makeNumber(sentCount));
    result.set("routeStatus", Json::makeString(applied ? "alsa-midi-sent" : "midi-unavailable"));
    if (!lastErr.empty()) result.set("midiError", Json::makeString(lastErr));
    hasResult = true;
    reason = applied
        ? (isOn ? "ALSA MIDI NoteOn sent for Scale/Chord trigger (stock pad intercept unpinned)"
                : "ALSA MIDI NoteOff sent for Scale/Chord trigger")
        : ("ALSA MIDI not sent: " + (lastErr.empty() ? "no backend" : lastErr));
    return true;
  }

  // ---- 0.3.68 Phase 5: F15 MIDI Learn (64 slots, default pickup) ----
  if (name == "set_midi_learn_slot" || name == "clear_midi_learn_slot") {
    Json ml = wingman0336_.has("midiLearn") && wingman0336_.find("midiLearn")->isObject()
        ? *wingman0336_.find("midiLearn") : Json::makeObject();
    int slotIdx = static_cast<int>(cmd.getNumber("slot", -1));
    if (slotIdx < 0 || slotIdx >= 64) {
      ok = false; error = "slot must be 0-63 (64 slots)"; return true;
    }
    Json slots = ml.has("slots") && ml.find("slots")->isArray() ? *ml.find("slots") : Json::makeArray();
    // Remove any existing entry for slotIdx.
    Json nextSlots = Json::makeArray();
    for (const Json& s : slots.arr) {
      if (s.isObject() && static_cast<int>(s.getNumber("slot", -1)) == slotIdx) continue;
      nextSlots.arr.push_back(s);
    }
    if (name == "set_midi_learn_slot") {
      std::string takeover = cmd.getString("takeover", ml.getString("defaultTakeover", "pickup"));
      if (takeover != "jump" && takeover != "pickup" && takeover != "scale") {
        ok = false; error = "takeover must be jump, pickup, or scale"; return true;
      }
      double speed = std::max(0.1, std::min(4.0, cmd.getNumber("knobSpeed", 1.0)));
      Json entry = Json::makeObject();
      entry.set("slot", Json::makeNumber(slotIdx));
      entry.set("channel", Json::makeNumber(std::max(1, std::min(16, static_cast<int>(cmd.getNumber("channel", 1))))));
      entry.set("cc", Json::makeNumber(std::max(0, std::min(127, static_cast<int>(cmd.getNumber("cc", 0))))));
      entry.set("target", Json::makeString(cmd.getString("target", "")));
      entry.set("takeover", Json::makeString(takeover));
      entry.set("knobSpeed", Json::makeNumber(speed));
      entry.set("enabled", Json::makeBool(cmd.getBool("enabled", true)));
      nextSlots.arr.push_back(entry);
    }
    std::sort(nextSlots.arr.begin(), nextSlots.arr.end(), [](const Json& a, const Json& b) {
      return a.getNumber("slot", 0) < b.getNumber("slot", 0);
    });
    ml.set("maxSlots", Json::makeNumber(64));
    ml.set("slots", nextSlots);
    if (cmd.has("learningSlot")) ml.set("learningSlot", Json::makeNumber(cmd.getNumber("learningSlot", -1)));
    wingman0336_.set("midiLearn", ml);
    modelUpdated = true;
    markSongDirtyUnlocked(name);
    result = Json::makeObject();
    result.set("midiLearn", ml);
    result.set("status", Json::makeString("sidecar-only"));
    hasResult = true;
    reason = name == "set_midi_learn_slot"
        ? "MIDI Learn slot saved (64 slots, default pickup)"
        : "MIDI Learn slot cleared";
    return true;
  }

  // ---- 0.3.68 Phase 5: F16 MIDI out per track + PC sequence select ----
  if (name == "set_midi_out_channel") {
    Json mo = wingman0336_.has("midiOut") && wingman0336_.find("midiOut")->isObject()
        ? *wingman0336_.find("midiOut") : Json::makeObject();
    if (cmd.has("pcSequenceChannel")) {
      int pcCh = static_cast<int>(cmd.getNumber("pcSequenceChannel", 1));
      if (pcCh < 1 || pcCh > 16) {
        ok = false; error = "pcSequenceChannel must be 1-16"; return true;
      }
      mo.set("pcSequenceChannel", Json::makeNumber(pcCh));
    }
    if (cmd.has("track")) {
      int tid = static_cast<int>(cmd.getNumber("track", 0));
      int ch = static_cast<int>(cmd.getNumber("channel", 0));
      if (tid < 1 || tid > kMaxTracks || ch < 0 || ch > 16) {
        ok = false; error = "track 1-64 and channel 0 (Off) or 1-16 required"; return true;
      }
      Json tc = mo.has("trackChannels") && mo.find("trackChannels")->isObject()
          ? *mo.find("trackChannels") : Json::makeObject();
      tc.set(std::to_string(tid), Json::makeNumber(ch));
      mo.set("trackChannels", tc);
    }
    wingman0336_.set("midiOut", mo);
    modelUpdated = true;
    markSongDirtyUnlocked("set_midi_out_channel");
    result = Json::makeObject();
    result.set("midiOut", mo);
    result.set("status", Json::makeString("sidecar-only"));
    hasResult = true;
    reason = "MIDI out channel assignment saved (PC select default Ch 1)";
    return true;
  }

  // ---- 0.3.68 Phase 5: F33 Fader functions ----
  if (name == "set_fader_function") {
    Json ff = wingman0336_.has("faderFunctions") && wingman0336_.find("faderFunctions")->isObject()
        ? *wingman0336_.find("faderFunctions") : Json::makeObject();
    if (cmd.has("mode")) {
      std::string m = cmd.getString("mode", "volume");
      if (m != "volume" && m != "filter" && m != "pad-fx" && m != "midi-cc" && m != "none") {
        ok = false; error = "mode must be volume, filter, pad-fx, midi-cc, or none"; return true;
      }
      ff.set("mode", Json::makeString(m));
    }
    if (cmd.has("target")) ff.set("target", Json::makeString(cmd.getString("target", "master")));
    if (cmd.has("cc")) ff.set("cc", Json::makeNumber(std::max(0, std::min(127, static_cast<int>(cmd.getNumber("cc", 20))))));
    if (cmd.has("min")) ff.set("min", Json::makeNumber(std::max(0, std::min(127, static_cast<int>(cmd.getNumber("min", 0))))));
    if (cmd.has("max")) ff.set("max", Json::makeNumber(std::max(0, std::min(127, static_cast<int>(cmd.getNumber("max", 127))))));
    wingman0336_.set("faderFunctions", ff);
    modelUpdated = true;
    markSongDirtyUnlocked("set_fader_function");
    result = Json::makeObject();
    result.set("faderFunctions", ff);
    result.set("status", Json::makeString("sidecar-only"));
    result.set("routeStatus", Json::makeString("stock-dsp-hook-unpinned"));
    hasResult = true;
    reason = "Fader function saved in sidecar (stock DSP fader hook unpinned)";
    return true;
  }

  return false;
}

}  // namespace wingman
