// WingmanQOL Phase 3 model + shared page state.
// F04 Track View selection/loop/fades, F05 rec quantize/humanize/
// spread, F17 sequences/song, F18 per-sequence mutes, F19 global
// metronome + count-in schedule, F23 erasing automation.
// Shared-model state; routes that have a measured stock path send
// it and report sent, the rest report plainly as model. No stock
// addresses anywhere.
#include "wingman/wingman.hpp"
#include "wingman/helper.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <set>

namespace wingman {
namespace {

const char* kPageReason =
    "page model: companion page updated in the shared model; "
    "stock page dispatch not wired";
const char* kPageInputReason =
    "page model: unit page recorded in the shared model and the "
    "companion follows it";
const char* kF04Reason =
    "F04 model: Track View selection/loop/fades updated in the "
    "shared model";
const char* kF05Reason =
    "F05 model: sequence/step transforms updated in the shared "
    "model";
const char* kF17Reason =
    "F17 model: sequence/song updates in the shared model";
const char* kF18Reason = "F18 model: mutes updated in the shared "
                         "model";
const char* kF19Reason =
    "F19 model: metronome/click schedule in the shared model; "
    "click is monitor-only and stays out of recordings";
const char* kF23Reason =
    "F23 model: automation erase updated in the shared model";

double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }
bool finiteNumber(const Json& cmd, const char* key, double& out) {
  const Json* v = cmd.find(key);
  if (!v || !v->isNumber() || !std::isfinite(v->number)) return false;
  out = v->number;
  return true;
}
bool intField(const Json& cmd, const char* key, int64_t& out) {
  double v = 0;
  if (!finiteNumber(cmd, key, v) || v != std::floor(v) || v < -9e15 ||
      v > 9e15)
    return false;
  out = static_cast<int64_t>(v);
  return true;
}
bool validName(const std::string& name) {
  return !trim(name).empty() && name.size() <= 64;
}
// Tick field accepting ticks or steps spelling.
bool tickField(const Json& cmd, const char* tickKey, const char* stepKey,
               int64_t& out) {
  if (intField(cmd, tickKey, out)) return true;
  int64_t step = 0;
  if (intField(cmd, stepKey, step)) {
    out = step * kTicksPerStep;
    return true;
  }
  return false;
}

Json clickToJson(const ClickEvent& c) {
  Json j = Json::makeObject();
  j.set("bar", Json::makeNumber(c.bar));
  j.set("beat", Json::makeNumber(c.beat));
  j.set("tick", Json::makeNumber(static_cast<double>(c.tick)));
  j.set("timeSec", Json::makeNumber(c.timeSec));
  j.set("sound", Json::makeString(c.sound));
  j.set("countIn", Json::makeBool(c.countIn));
  return j;
}
Json scheduleToJson(const std::vector<ClickEvent>& events) {
  Json arr = Json::makeArray();
  for (const ClickEvent& c : events) arr.arr.push_back(clickToJson(c));
  return arr;
}

// Deterministic PRNG step (xorshift64*). Pure integer math, so the
// same seed gives the same humanize result on every platform.
uint64_t prngNext(uint64_t& state) {
  uint64_t x = state ? state : 0x9E3779B97F4A7C15ULL;
  x ^= x >> 12;
  x ^= x << 25;
  x ^= x >> 27;
  state = x;
  return x * 0x2545F4914F6CDD1DULL;
}
double unitFromSeed(uint64_t seed, int noteId, uint64_t salt) {
  uint64_t state = seed ^ (static_cast<uint64_t>(noteId + 1) *
                           0x9E3779B97F4A7C15ULL) ^
                   (salt * 0xBF58476D1CE4E5B9ULL);
  uint64_t v = prngNext(state);
  // 53-bit mantissa slice -> [0, 1)
  return static_cast<double>(v >> 11) / 9007199254740992.0;
}

}  // namespace

// ------------------------------------------------------------ pages
std::vector<std::string> companionPages() {
  return {"song",    "tracks",  "sample",     "step-edit", "mixer",
          "pad-fx",  "chop",    "sample-select", "sample-record",
          "seq-record", "file", "routing",    "mirror",   "phase3",
          "settings"};
}
bool isCompanionPage(const std::string& page) {
  for (const std::string& p : companionPages())
    if (p == page) return true;
  return false;
}
std::string companionPageLabel(const std::string& page) {
  if (page == "song") return "Song Arrange";
  if (page == "tracks") return "Tracks";
  if (page == "step-edit") return "Sequence";
  if (page == "phase3") return "Phase 3";
  if (page == "sample") return "Pad Sample";
  if (page == "chop") return "Chop";
  if (page == "mixer") return "Mixer";
  if (page == "pad-fx") return "Pad FX";
  if (page == "sample-select") return "Sample Select";
  if (page == "sample-record") return "Sample Record";
  if (page == "seq-record") return "Seq Record";
  if (page == "file") return "File";
  if (page == "routing") return "Routing";
  if (page == "mirror") return "Mirror";
  if (page == "settings") return "Settings";
  return page;
}

// ------------------------------------------------------------ F05 math
int64_t quantizeTick(int64_t tick, int64_t gridTicks, double strength,
                     double swing) {
  if (gridTicks <= 0) return tick;
  double s = clamp01(strength);
  double sw = std::max(0.0, std::min(0.75, swing));
  // Nearest grid slot; exact halves round up (away from zero for
  // the non-negative ticks sequences use).
  double slot = std::floor(static_cast<double>(tick) /
                               static_cast<double>(gridTicks) +
                           0.5);
  double target = slot * static_cast<double>(gridTicks);
  int64_t slotInt = static_cast<int64_t>(slot);
  if (slotInt % 2 != 0) target += sw * static_cast<double>(gridTicks);
  double moved = static_cast<double>(tick) +
                 (target - static_cast<double>(tick)) * s;
  return static_cast<int64_t>(std::llround(moved));
}
int64_t humanizeTickOffset(uint64_t seed, int noteId, int64_t amountTicks) {
  if (amountTicks <= 0) return 0;
  double u = unitFromSeed(seed, noteId, 1);  // [0,1)
  return static_cast<int64_t>(
      std::llround((u * 2.0 - 1.0) * static_cast<double>(amountTicks)));
}
int humanizeVelocityOffset(uint64_t seed, int noteId, int amount) {
  if (amount <= 0) return 0;
  double u = unitFromSeed(seed, noteId, 2);
  return static_cast<int>(std::llround((u * 2.0 - 1.0) * amount));
}
int64_t humanizeLengthOffset(uint64_t seed, int noteId, int64_t amountTicks) {
  if (amountTicks <= 0) return 0;
  double u = unitFromSeed(seed, noteId, 3);
  return static_cast<int64_t>(std::llround((u * 2.0 - 1.0) * static_cast<double>(amountTicks)));
}
bool isClaimedPopup(const std::string& popup) {
  return popup == "time-correct" || popup == "project-save" || popup == "sample-save";
}
std::string mapCommittedPopup(const std::string& popup) {
  return (popup == "none" || isClaimedPopup(popup)) ? popup : "unknown";
}
bool committedPopupFresh(int64_t publishedMs, int64_t nowMs) {
  return publishedMs > 0 && nowMs >= publishedMs && nowMs - publishedMs <= 3000;
}
std::string claimedPopupLabel(const std::string& popup) {
  if (popup == "time-correct") return "Time Correct";
  if (popup == "project-save") return "Project Save";
  if (popup == "sample-save") return "Sample Save";
  if (popup == "none") return "None";
  return "Unknown";
}
int64_t spreadTick(int index, int count, int64_t startTick, int64_t endTick) {
  if (count <= 1 || endTick <= startTick) return startTick;
  double frac = static_cast<double>(index) / static_cast<double>(count);
  return startTick + static_cast<int64_t>(std::llround(
                         frac * static_cast<double>(endTick - startTick)));
}

// G3: optional per-step song fields shared by set_song_chain and
// add_song_step. Returns false (error set) on an invalid field.
bool songStepExtras(const Json& cmd, SongStep& step, std::string& error) {
  int64_t v = 0;
  if (cmd.has("hold")) step.hold = cmd.getBool("hold", false);
  if (cmd.has("overrideBars")) {
    if (!intField(cmd, "overrideBars", v) || v < 0 || v > 256) {
      error = "overrideBars must be 0 (full sequence) or 1-256";
      return false;
    }
    step.overrideBars = static_cast<int>(v);
  }
  if (cmd.has("tempoBpm")) {
    if (!intField(cmd, "tempoBpm", v) ||
        (v != 0 && (v < 20 || v > 300))) {
      error = "tempoBpm must be 0 (follow transport) or 20-300";
      return false;
    }
    step.tempoBpm = static_cast<int>(v);
  }
  if (cmd.has("mode")) {
    step.mode = cmd.getString("mode", "loop");
    if (step.mode != "loop" && step.mode != "once") {
      error = "mode must be loop or once";
      return false;
    }
  }
  if (cmd.has("color")) {
    std::string col = cmd.getString("color", "");
    if (!col.empty()) {
      bool valid = col.size() == 7 && col[0] == '#';
      for (size_t i = 1; valid && i < 7; ++i) {
        char c = col[i];
        valid = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
      }
      if (!valid) {
        error = "color must be empty or #rrggbb";
        return false;
      }
    }
    step.color = col;
  }
  if (const Json* cm = cmd.find("cellMutes")) {
    if (!cm->isArray()) {
      error = "cellMutes must be an array of track ids";
      return false;
    }
    std::vector<int> mutes;
    for (const Json& elem : cm->arr) {
      int tid = 0;
      if (elem.isNumber()) {
        tid = static_cast<int>(elem.number);
      } else if (elem.isObject()) {
        int64_t tv = 0;
        if (!intField(elem, "track", tv)) {
          error = "cellMutes object entries require track";
          return false;
        }
        tid = static_cast<int>(tv);
      } else {
        error = "cellMutes entries must be track ids";
        return false;
      }
      if (tid < 1 || tid > kMaxTracks) {
        error = "cellMutes track id out of range";
        return false;
      }
      if (std::find(mutes.begin(), mutes.end(), tid) == mutes.end())
        mutes.push_back(tid);
    }
    std::sort(mutes.begin(), mutes.end());
    step.cellMutes = std::move(mutes);
  }
  return true;
}

// ------------------------------------------------------------ F19 schedule
std::vector<ClickEvent> buildMetronomeSchedule(double bpm, int bars,
                                               int countInBars,
                                               int beatsPerBar) {
  std::vector<ClickEvent> events;
  if (bpm <= 0 || bars < 0 || countInBars < 0 || beatsPerBar <= 0)
    return events;
  double secPerBeat = 60.0 / bpm;
  int64_t ticksPerBeat = kTicksPerQuarter;  // one beat = quarter note
  int totalBars = countInBars + bars;
  for (int b = 0; b < totalBars; ++b) {
    bool countIn = b < countInBars;
    for (int beat = 1; beat <= beatsPerBar; ++beat) {
      ClickEvent c;
      c.bar = countIn ? (b - countInBars) : (b - countInBars);
      c.beat = beat;
      int64_t beatIndex = static_cast<int64_t>(b) * beatsPerBar + (beat - 1);
      c.tick = beatIndex * ticksPerBeat;
      c.timeSec = static_cast<double>(beatIndex) * secPerBeat;
      c.sound = (beat % 2 == 1) ? "kick" : "snare";  // odd kick, even snare
      c.countIn = countIn;
      events.push_back(c);
    }
  }
  return events;
}

// ------------------------------------------------------------ JSON views
Json StateModel::pageToJsonUnlocked() const {
  Json page = Json::makeObject();
  const std::string currentPage = songOverlayOpen_ ? "song" : mpcPage_;
  page.set("companionPage", Json::makeString(companionPage_));
  page.set("mpcPage", Json::makeString(currentPage));
  page.set("currentPage", Json::makeString(currentPage));
  page.set("stockPage", Json::makeString(stockPage_));
  page.set("page", Json::makeString(currentPage));
  page.set("companionLabel",
           Json::makeString(companionPageLabel(companionPage_)));
  page.set("mpcLabel", Json::makeString(companionPageLabel(currentPage)));
  page.set("currentLabel", Json::makeString(companionPageLabel(currentPage)));
  page.set("stockLabel", Json::makeString(companionPageLabel(stockPage_)));
  page.set("followUnit", Json::makeBool(followUnit_));
  Json pages = Json::makeArray();
  for (const std::string& p : companionPages()) {
    Json entry = Json::makeObject();
    entry.set("id", Json::makeString(p));
    entry.set("label", Json::makeString(companionPageLabel(p)));
    pages.arr.push_back(entry);
  }
  page.set("pages", pages);
  page.set("committedPopup", Json::makeString(committedPopup_));
  page.set("committedPopupLabel", Json::makeString(claimedPopupLabel(committedPopup_)));
  page.set("popupClaimed", Json::makeBool(isClaimedPopup(committedPopup_)));
  page.set("popupFailClosed", Json::makeBool(true));
  page.set("popupSource", Json::makeString(committedPopupSource_));
  page.set("popupPublishedMs", Json::makeNumber(static_cast<double>(committedPopupPublishedMs_)));
  page.set("mpcMode", Json::makeString(mpcMode_));
  page.set("mpcModeId", Json::makeString(mpcModeId_));
  page.set("mpcOverlay", Json::makeString(mpcOverlay_));
  page.set("detectedPopup", Json::makeString(detectedPopup_));
  page.set("detectedPopupId", Json::makeString(detectedPopupId_));
  page.set("popupRouteProven", Json::makeBool(false));
  page.set("syncApplied", Json::makeBool(false));
  page.set("syncReason", Json::makeString(kPageReason));
  return page;
}
Json StateModel::metronomeToJsonUnlocked() const {
  Json m = Json::makeObject();
  m.set("on", Json::makeBool(metronomeOn_));
  m.set("volume", Json::makeNumber(metronomeVolume_));
  m.set("countInBars", Json::makeNumber(countInBars_));
  m.set("global", Json::makeBool(metronomeGlobal_));
  m.set("wheneverPlayback", Json::makeBool(metronomeGlobal_));
  Json sources = Json::makeObject();
  sources.set("pads", Json::makeBool(metronomeOnPads_));
  sources.set("sequence", Json::makeBool(metronomeOnSequence_));
  sources.set("song", Json::makeBool(metronomeOnSong_));
  m.set("sources", sources);
  m.set("oddBeatSound", Json::makeString("kick"));
  m.set("evenBeatSound", Json::makeString("snare"));
  m.set("routing", Json::makeString(metronomeRouting_));
  m.set("excludeFromRecordings",
        Json::makeBool(metronomeExcludeFromRecordings_));
  m.set("recordingNote", Json::makeString(
      "Click is monitor-only by design and must stay out of USB/line "
      "recordings; routing it into a recording is not offered until "
      "the click path is pinned on hardware."));
  m.set("lastPlaybackTrigger", Json::makeString(lastPlaybackTrigger_));
  m.set("applied", Json::makeBool(false));
  m.set("reason", Json::makeString(kF19Reason));
  return m;
}
Json StateModel::sequencesToJsonUnlocked() const {
  Json arr = Json::makeArray();
  for (const SequenceState& seq : sequences_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(seq.id));
    j.set("name", Json::makeString(seq.name));
    j.set("bars", Json::makeNumber(seq.bars));
    j.set("bpm", Json::makeNumber(seq.bpm));
    j.set("tempoEnable", Json::makeBool(seq.tempoEnable));
    j.set("current", Json::makeBool(seq.id == sequence_));
    Json ptun = Json::makeObject();
    for (const auto& kv : seq.projectTrackUsedNotes) {
      Json arrNotes = Json::makeArray();
      for (int p : kv.second) arrNotes.arr.push_back(Json::makeNumber(p));
      ptun.set(std::to_string(kv.first), arrNotes);
    }
    j.set("projectTrackUsedNotes", ptun);
    Json mutes = Json::makeObject();
    for (const auto& kv : seq.mutes)
      mutes.set(std::to_string(kv.first), Json::makeBool(kv.second));
    j.set("mutes", mutes);
    Json solos = Json::makeObject();
    for (const auto& kv : seq.solos)
      solos.set(std::to_string(kv.first), Json::makeBool(kv.second));
    j.set("solos", solos);
    Json tn = Json::makeObject();
    for (const auto& kv : seq.trackNotes) {
      Json notesArr = Json::makeArray();
      for (const SequenceNote& n : kv.second) {
        if (n.muted) continue;
        Json nj = Json::makeObject();
        nj.set("pitch", Json::makeNumber(n.pitch));
        nj.set("velocity", Json::makeNumber(n.velocity));
        nj.set("startTick", Json::makeNumber(static_cast<double>(n.startTick)));
        nj.set("lengthTicks", Json::makeNumber(static_cast<double>(n.lengthTicks)));
        notesArr.arr.push_back(nj);
      }
      tn.set(std::to_string(kv.first), notesArr);
    }
    j.set("trackNotes", tn);
    arr.arr.push_back(j);
  }
  return arr;
}
Json StateModel::songToJsonUnlocked() const {
  Json song = Json::makeObject();
  Json steps = Json::makeArray();
  int totalBars = 0;
  int currentId = 0, nextId = 0;
  for (size_t i = 0; i < song_.size(); ++i) {
    const SongStep& step = song_[i];
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(step.id));
    j.set("sequence", Json::makeNumber(step.sequence));
    const SequenceState* seq = findSequence(step.sequence);
    j.set("name", Json::makeString(seq ? seq->name : ("Missing Seq " + std::to_string(step.sequence))));
    j.set("missingSequence", Json::makeBool(seq == nullptr));
    j.set("bars", Json::makeNumber(seq ? seq->bars : 0));
    j.set("overrideBars", Json::makeNumber(step.overrideBars));
    j.set("repeats", Json::makeNumber(step.repeats));
    j.set("hold", Json::makeBool(step.hold));
    j.set("tempoBpm", Json::makeNumber(step.tempoBpm));
    j.set("color", Json::makeString(step.color));
    j.set("mode", Json::makeString(step.mode == "once" ? "once" : "loop"));
    Json cm = Json::makeArray();
    for (int tid : step.cellMutes) cm.arr.push_back(Json::makeNumber(tid));
    j.set("cellMutes", cm);
    Json cpm = Json::makeArray();
    for (const std::string& pk : step.cellPartMutes) cpm.arr.push_back(Json::makeString(pk));
    j.set("cellPartMutes", cpm);
    Json cpc = Json::makeObject();
    for (const auto& kv : step.cellPartColors) cpc.set(kv.first, Json::makeString(kv.second));
    j.set("cellPartColors", cpc);
    if (songPlaying_ && step.id == songCurrentStepId_) {
      currentId = step.id;
      if (i + 1 < song_.size()) nextId = song_[i + 1].id;
    }
    if (seq) totalBars += effectiveStepBarsUnlocked(step) * std::max(1, step.repeats);
    steps.arr.push_back(j);
  }
  song.set("steps", steps);
  song.set("totalBars", Json::makeNumber(totalBars));
  song.set("playing", Json::makeBool(songPlaying_));
  song.set("current", Json::makeNumber(currentId));
  song.set("next", Json::makeNumber(nextId));
  song.set("selected", Json::makeNumber(songSelectedStepId_));
  song.set("playheadBar", Json::makeNumber(songPlayheadBar_));
  song.set("playheadPos", Json::makeNumber(songPlayheadPos_));
  song.set("loopEnabled", Json::makeBool(songLoopEnabled_));
  song.set("braceStartBar", Json::makeNumber(songBraceStartBar_));
  song.set("braceLengthBars", Json::makeNumber(songBraceLengthBars_));
  song.set("overlayOpen", Json::makeBool(songOverlayOpen_));
  song.set("overlayError", Json::makeString(songOverlayError_));
  song.set("sidecarSyncStatus", Json::makeString(sidecarSyncStatus_));
  song.set("sidecarSyncWarning", Json::makeString(sidecarSyncWarning_));
  song.set("songSaveFailed", Json::makeBool(
      isReadOnlyDemoProjectUnlocked(loadedProjectPath_) ? false : songSaveFailed_));
  song.set("readOnlyDemoProject", Json::makeBool(
      isReadOnlyDemoProjectUnlocked(loadedProjectPath_)));
  song.set("projectFingerprint", Json::makeString(computeProjectFingerprintUnlocked()));
  Json mtracks = Json::makeArray();
  for (const auto& mt : musicalTracks_) {
    Json mj = Json::makeObject();
    mj.set("trackIndex", Json::makeNumber(mt.trackIndex));
    mj.set("name", Json::makeString(mt.name));
    Json nfp = Json::makeObject();
    for (const auto& kv : mt.noteForPad)
      nfp.set(std::to_string(kv.first), Json::makeNumber(kv.second));
    mj.set("noteForPad", nfp);
    Json snm = Json::makeObject();
    for (const auto& kv : mt.sampleNameForNote)
      snm.set(std::to_string(kv.first), Json::makeString(kv.second));
    mj.set("sampleNameForNote", snm);
    Json sfl = Json::makeObject();
    for (const auto& kv : mt.sampleFileForNote)
      sfl.set(std::to_string(kv.first), Json::makeString(kv.second));
    mj.set("sampleFileForNote", sfl);
    Json vfp = Json::makeObject();
    for (const auto& kv : mt.volumeForPad)
      vfp.set(std::to_string(kv.first), Json::makeNumber(kv.second));
    mj.set("volumeForPad", vfp);
    mtracks.arr.push_back(mj);
  }
  song.set("musicalTracks", mtracks);
  song.set("selectedProjectTrackIdx", Json::makeNumber(selectedProjectTrackIdx_));
  song.set("selectedPartKey", Json::makeString(selectedPartKey_));
  song.set("rowLabelMode", Json::makeString(rowLabelMode_ == "A" ? "A" : "B"));
  Json pmArr = Json::makeArray();
  for (const std::string& k : partMutes_) pmArr.arr.push_back(Json::makeString(k));
  song.set("partMutes", pmArr);
  Json psArr = Json::makeArray();
  for (const std::string& k : partSolos_) psArr.arr.push_back(Json::makeString(k));
  song.set("partSolos", psArr);
  Json pcObj = Json::makeObject();
  for (const auto& kv : partColors_) pcObj.set(kv.first, Json::makeString(kv.second));
  song.set("partColors", pcObj);
  Json usedByPt = Json::makeObject();
  for (const auto& mt : musicalTracks_) {
    std::set<int> usedSet;
    for (const SongStep& st : song_) {
      if (const SequenceState* q = findSequence(st.sequence)) {
        auto it = q->projectTrackUsedNotes.find(mt.trackIndex);
        if (it != q->projectTrackUsedNotes.end()) {
          for (int p : it->second) usedSet.insert(p);
        }
      }
    }
    Json arrN = Json::makeArray();
    for (int p : usedSet) arrN.arr.push_back(Json::makeNumber(p));
    usedByPt.set(std::to_string(mt.trackIndex), arrN);
  }
  song.set("usedNotesByProjectTrack", usedByPt);
  return song;
}
Json StateModel::trackViewToJsonUnlocked() const {
  Json view = Json::makeObject();
  view.set("track", Json::makeNumber(selectionRange_.track));
  view.set("startTick",
           Json::makeNumber(static_cast<double>(selectionRange_.startTick)));
  view.set("endTick",
           Json::makeNumber(static_cast<double>(selectionRange_.endTick)));
  view.set("startStep", Json::makeNumber(static_cast<double>(
                            selectionRange_.startTick / kTicksPerStep)));
  view.set("endStep", Json::makeNumber(static_cast<double>(
                          selectionRange_.endTick / kTicksPerStep)));
  Json loop = Json::makeObject();
  loop.set("enabled", Json::makeBool(selectionRange_.loopEnabled));
  loop.set("startTick", Json::makeNumber(
                            static_cast<double>(selectionRange_.loopStartTick)));
  loop.set("endTick", Json::makeNumber(
                          static_cast<double>(selectionRange_.loopEndTick)));
  view.set("loop", loop);
  view.set("fadeInTicks",
           Json::makeNumber(static_cast<double>(selectionRange_.fadeInTicks)));
  view.set("fadeOutTicks", Json::makeNumber(
                               static_cast<double>(selectionRange_.fadeOutTicks)));
  view.set("fadeTarget", Json::makeString(
      selectionRange_.fadeTarget == "filter"
          ? "filter"
          : (selectionRange_.fadeTarget == "both" ? "both" : "volume")));
  Json ids = Json::makeArray();
  const TrackState* t = findTrack(selectionRange_.track);
  if (t) {
    for (const NoteState& n : t->notes)
      if (n.startTick >= selectionRange_.startTick &&
          n.startTick < selectionRange_.endTick)
        ids.arr.push_back(Json::makeNumber(n.id));
  }
  view.set("selectedNoteIds", ids);
  view.set("selectedNoteCount",
           Json::makeNumber(static_cast<double>(ids.arr.size())));
  return view;
}
Json StateModel::quantizeToJsonUnlocked() const {
  Json q = Json::makeObject();
  q.set("recQuantizeEnabled", Json::makeBool(quantize_.recQuantizeEnabled));
  q.set("gridTicks", Json::makeNumber(static_cast<double>(quantize_.gridTicks)));
  q.set("strength", Json::makeNumber(quantize_.strength));
  q.set("swing", Json::makeNumber(quantize_.swing));
  q.set("humanizeTicks",
        Json::makeNumber(static_cast<double>(quantize_.humanizeTicks)));
  q.set("humanizeVelocity", Json::makeNumber(quantize_.humanizeVelocity));
  q.set("humanizeLengthTicks", Json::makeNumber(static_cast<double>(quantize_.humanizeLengthTicks)));
  q.set("humanizeSeed",
        Json::makeNumber(static_cast<double>(quantize_.humanizeSeed)));
  return q;
}

// ------------------------------------------------------------ sequences
SequenceState* StateModel::findSequence(int id) {
  for (auto& seq : sequences_)
    if (seq.id == id) return &seq;
  return nullptr;
}
const SequenceState* StateModel::findSequence(int id) const {
  for (const auto& seq : sequences_)
    if (seq.id == id) return &seq;
  return nullptr;
}
void StateModel::syncCurrentSequenceUnlocked() {
  SequenceState* seq = findSequence(sequence_);
  if (!seq) return;
  seq->bars = sequenceBars_;
  seq->mutes.clear();
  seq->solos.clear();
  for (const TrackState& t : tracks_) {
    seq->mutes[t.id] = t.mute;
    seq->solos[t.id] = t.solo;
  }
}
bool StateModel::loadSequenceUnlocked(int id) {
  SequenceState* target = findSequence(id);
  if (!target) return false;
  syncCurrentSequenceUnlocked();
  target = findSequence(id);  // sync does not reallocate, kept for clarity
  sequence_ = id;
  sequenceBars_ = target->bars;
  selectionRange_.loopEnabled = false;  // 0.3.26: loop never leaks across switch
  for (TrackState& t : tracks_) {
    (void)target;
    t.mute = std::find(wholeTrackMutes_.begin(), wholeTrackMutes_.end(), t.id) != wholeTrackMutes_.end();
    auto so = target->solos.find(t.id);
    t.solo = so != target->solos.end() ? so->second : false;
  }
  return true;
}

// ------------------------------------------------------------ sidecar
Json StateModel::phase3ToJsonUnlocked() const {
  Json out = phase3Unknown_;  // unknown fields preserved
  out.set("phase3Version", Json::makeNumber(1));
  out.set("companionPage", Json::makeString(companionPage_));
  out.set("mpcPage", Json::makeString(mpcPage_));
  // Item 13: do NOT persist copied project sequence names in sidecar.
  // Store explicit Wingman rename overrides only.
  Json seqSidecarArr = sequencesToJsonUnlocked();
  for (Json& sj : seqSidecarArr.arr) {
    if (sj.isObject()) {
      sj.obj.erase(
          std::remove_if(sj.obj.begin(), sj.obj.end(),
                         [](const auto& kv) { return kv.first == "name"; }),
          sj.obj.end());
    }
  }
  out.set("sequences", seqSidecarArr);
  if (!explicitSequenceRenames_.empty()) {
    Json renames = Json::makeObject();
    for (const auto& kv : explicitSequenceRenames_) {
      renames.set(std::to_string(kv.first), Json::makeString(kv.second));
    }
    out.set("explicitSequenceRenames", renames);
  }
  { Json wm = Json::makeArray(); for (int tid : wholeTrackMutes_) wm.arr.push_back(Json::makeNumber(tid)); out.set("wholeTrackMutes", wm); }
  Json pstate = Json::makeObject();
  pstate.set("selectedProjectTrackIdx", Json::makeNumber(selectedProjectTrackIdx_));
  pstate.set("rowLabelMode", Json::makeString(rowLabelMode_ == "A" ? "A" : "B"));
  { Json arr = Json::makeArray(); for (const auto& k : partMutes_) arr.arr.push_back(Json::makeString(k)); pstate.set("partMutes", arr); }
  { Json arr = Json::makeArray(); for (const auto& k : partSolos_) arr.arr.push_back(Json::makeString(k)); pstate.set("partSolos", arr); }
  { Json obj = Json::makeObject(); for (const auto& kv : partColors_) obj.set(kv.first, Json::makeString(kv.second)); pstate.set("partColors", obj); }
  out.set("songPartState", pstate);
  out.set("song", songToJsonUnlocked());
  out.set("trackView", trackViewToJsonUnlocked());
  out.set("quantize", quantizeToJsonUnlocked());
  Json metro = metronomeToJsonUnlocked();
  // Persist settings only, not the derived schedule/reason text.
  Json metroSettings = Json::makeObject();
  metroSettings.set("on", *metro.find("on"));
  metroSettings.set("volume", *metro.find("volume"));
  metroSettings.set("countInBars", *metro.find("countInBars"));
  metroSettings.set("global", *metro.find("global"));
  metroSettings.set("sources", *metro.find("sources"));
  metroSettings.set("routing", *metro.find("routing"));
  metroSettings.set("excludeFromRecordings",
                    *metro.find("excludeFromRecordings"));
  out.set("metronome", metroSettings);
  out.set("nextSequenceId", Json::makeNumber(nextSequenceId_));
  out.set("nextSongStepId", Json::makeNumber(nextSongStepId_));
  out.set("nextAutomationId", Json::makeNumber(nextAutomationId_));
  return out;
}
Json StateModel::phase3ToJson() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return phase3ToJsonUnlocked();
}

bool StateModel::loadPhase3Json(const Json& phase3, std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  if (!phase3.isObject()) return fail("phase3 must be an object");
  // Parse into temporaries first: a bad sidecar changes nothing.
  std::string companionPage = "tracks", mpcPage = "tracks";
  if (phase3.has("companionPage")) {
    companionPage = phase3.getString("companionPage", "");
    if (!isCompanionPage(companionPage))
      return fail("phase3.companionPage is not a known page");
  }
  if (phase3.has("mpcPage")) {
    mpcPage = phase3.getString("mpcPage", "");
    if (!isCompanionPage(mpcPage))
      return fail("phase3.mpcPage is not a known page");
  }
  std::vector<SequenceState> sequences;
  int maxSeqId = 0;
  if (const Json* arr = phase3.find("sequences")) {
    if (!arr->isArray() || arr->arr.size() > 128)
      return fail("phase3.sequences must be an array of at most 128 sequences");
    for (const Json& sj : arr->arr) {
      if (!sj.isObject()) return fail("phase3 sequence must be an object");
      SequenceState seq;
      int64_t v = 0;
      if (!intField(sj, "id", v) || v < 1 || v > 128)
        return fail("sequence.id must be 1-128");
      seq.id = static_cast<int>(v);
      for (const SequenceState& other : sequences)
        if (other.id == seq.id) return fail("duplicate sequence id in phase3");
      maxSeqId = std::max(maxSeqId, seq.id);
      seq.name = sj.getString("name", "Sequence " + std::to_string(seq.id));
      if (!validName(seq.name)) return fail("sequence.name must be 1-64 chars");
      seq.bars = 4;
      if (sj.has("bars")) {
        if (!intField(sj, "bars", v) || v < 1 || v > 64)
          return fail("sequence.bars must be 1-64");
        seq.bars = static_cast<int>(v);
      }
      if (const Json* mutes = sj.find("mutes")) {
        if (!mutes->isObject()) return fail("sequence.mutes must be an object");
        for (const auto& kv : mutes->obj) {
          int trackId = 0;
          try {
            trackId = std::stoi(kv.first);
          } catch (...) {
            return fail("sequence.mutes keys must be track ids");
          }
          if (trackId < 1 || !kv.second.isBool())
            return fail("sequence.mutes must map track id to boolean");
          seq.mutes[trackId] = kv.second.boolean;
        }
      }
      if (const Json* solos = sj.find("solos")) {
        if (!solos->isObject()) return fail("sequence.solos must be an object");
        for (const auto& kv : solos->obj) {
          int trackId = 0;
          try {
            trackId = std::stoi(kv.first);
          } catch (...) {
            return fail("sequence.solos keys must be track ids");
          }
          if (trackId < 1 || !kv.second.isBool())
            return fail("sequence.solos must map track id to boolean");
          seq.solos[trackId] = kv.second.boolean;
        }
      }
      sequences.push_back(seq);
    }
  }
  std::vector<SongStep> song;
  int maxSongId = 0;
  bool songLoopEnabled = true;
  int songBraceStartBar = 0;
  int songBraceLengthBars = 0;
  int songPlayheadBar = 0;
  int songSelectedId = 0;
  if (const Json* songJson = phase3.find("song")) {
    const Json* steps =
        songJson->isObject() ? songJson->find("steps") : nullptr;
    if (!steps || !steps->isArray() || steps->arr.size() > 256)
      return fail("phase3.song.steps must be an array of at most 256 steps");
    songLoopEnabled = songJson->getBool("loopEnabled", true);
    int64_t lv = 0;
    if (songJson->has("braceStartBar") && intField(*songJson, "braceStartBar", lv) && lv >= 0)
      songBraceStartBar = static_cast<int>(lv);
    if (songJson->has("braceLengthBars") && intField(*songJson, "braceLengthBars", lv) && lv >= 0)
      songBraceLengthBars = static_cast<int>(lv);
    if (songJson->has("playheadBar") && intField(*songJson, "playheadBar", lv) && lv >= 0)
      songPlayheadBar = static_cast<int>(lv);
    if (songJson->has("selected") && intField(*songJson, "selected", lv) && lv >= 0)
      songSelectedId = static_cast<int>(lv);
    for (const Json& sj : steps->arr) {
      if (!sj.isObject()) return fail("song step must be an object");
      SongStep step;
      int64_t v = 0;
      if (!intField(sj, "id", v) || v < 1) return fail("song step.id >= 1");
      step.id = static_cast<int>(v);
      maxSongId = std::max(maxSongId, step.id);
      if (!intField(sj, "sequence", v) || v < 1 || v > 128)
        return fail("song step.sequence must be 1-128");
      step.sequence = static_cast<int>(v);
      step.repeats = 1;
      if (sj.has("repeats")) {
        if (!intField(sj, "repeats", v) || v < 1 || v > 64)
          return fail("song step.repeats must be 1-64");
        step.repeats = static_cast<int>(v);
      }
      step.hold = sj.getBool("hold", false);
      step.tempoBpm = 0;
      if (sj.has("tempoBpm")) {
        if (!intField(sj, "tempoBpm", v) || v < 0 || v > 300)
          return fail("song step.tempoBpm must be 0 or 20-300");
        step.tempoBpm = static_cast<int>(v);
      }
      step.mode = sj.getString("mode", "loop");
      if (step.mode != "loop" && step.mode != "once")
        return fail("song step.mode must be loop or once");
      std::string extraErr;
      if (!songStepExtras(sj, step, extraErr)) return fail(extraErr);
      if (const Json* cpm = sj.find("cellPartMutes"); cpm && cpm->isArray()) {
        for (const Json& elem : cpm->arr) {
          if (elem.isString() && !elem.str.empty() &&
              std::find(step.cellPartMutes.begin(), step.cellPartMutes.end(), elem.str) == step.cellPartMutes.end()) {
            step.cellPartMutes.push_back(elem.str);
          }
        }
        std::sort(step.cellPartMutes.begin(), step.cellPartMutes.end());
      }
      if (const Json* cpc = sj.find("cellPartColors"); cpc && cpc->isObject()) {
        for (const auto& kv : cpc->obj) {
          if (kv.second.isString() && !kv.second.str.empty())
            step.cellPartColors[kv.first] = kv.second.str;
        }
      }
      song.push_back(step);
    }
  }
  TrackSelectionState selection;
  if (const Json* view = phase3.find("trackView")) {
    if (!view->isObject()) return fail("phase3.trackView must be an object");
    int64_t v = 0;
    if (view->has("track")) {
      if (!intField(*view, "track", v) || v < 1)
        return fail("trackView.track must be >= 1");
      selection.track = static_cast<int>(v);
    }
    if (view->has("startTick") && !intField(*view, "startTick", selection.startTick))
      return fail("trackView.startTick must be an integer");
    if (view->has("endTick") && !intField(*view, "endTick", selection.endTick))
      return fail("trackView.endTick must be an integer");
    if (selection.startTick < 0 || selection.endTick <= selection.startTick)
      return fail("trackView needs 0 <= startTick < endTick");
    selection.loopStartTick = selection.startTick;
    selection.loopEndTick = selection.endTick;
    if (const Json* loop = view->find("loop")) {
      if (!loop->isObject()) return fail("trackView.loop must be an object");
      selection.loopEnabled = loop->getBool("enabled", false);
      if (loop->has("startTick") &&
          !intField(*loop, "startTick", selection.loopStartTick))
        return fail("trackView.loop.startTick must be an integer");
      if (loop->has("endTick") &&
          !intField(*loop, "endTick", selection.loopEndTick))
        return fail("trackView.loop.endTick must be an integer");
      if (selection.loopStartTick < 0 ||
          selection.loopEndTick <= selection.loopStartTick)
        return fail("trackView.loop needs 0 <= startTick < endTick");
    }
    if (view->has("fadeInTicks") &&
        (!intField(*view, "fadeInTicks", selection.fadeInTicks) ||
         selection.fadeInTicks < 0))
      return fail("trackView.fadeInTicks must be >= 0");
    if (view->has("fadeOutTicks") &&
        (!intField(*view, "fadeOutTicks", selection.fadeOutTicks) ||
         selection.fadeOutTicks < 0))
      return fail("trackView.fadeOutTicks must be >= 0");
    selection.fadeTarget = view->getString("fadeTarget", "volume");
    if (selection.fadeTarget != "volume" && selection.fadeTarget != "filter" &&
        selection.fadeTarget != "both")
      return fail("trackView.fadeTarget must be volume, filter or both");
  }
  QuantizeSettings quantize;
  if (const Json* q = phase3.find("quantize")) {
    if (!q->isObject()) return fail("phase3.quantize must be an object");
    quantize.recQuantizeEnabled = q->getBool("recQuantizeEnabled", false);
    int64_t v = 0;
    double d = 0;
    if (q->has("gridTicks")) {
      if (!intField(*q, "gridTicks", v) || v < 1 || v > kTicksPerQuarter * 4)
        return fail("quantize.gridTicks out of range");
      quantize.gridTicks = v;
    }
    if (q->has("strength")) {
      if (!finiteNumber(*q, "strength", d) || d < 0 || d > 1)
        return fail("quantize.strength must be 0-1");
      quantize.strength = d;
    }
    if (q->has("swing")) {
      if (!finiteNumber(*q, "swing", d) || d < 0 || d > 0.75)
        return fail("quantize.swing must be 0-0.75");
      quantize.swing = d;
    }
    if (q->has("humanizeTicks")) {
      if (!intField(*q, "humanizeTicks", v) || v < 0 || v > kTicksPerQuarter)
        return fail("quantize.humanizeTicks out of range");
      quantize.humanizeTicks = v;
    }
    if (q->has("humanizeVelocity")) {
      if (!intField(*q, "humanizeVelocity", v) || v < 0 || v > 63)
        return fail("quantize.humanizeVelocity must be 0-63");
      quantize.humanizeVelocity = static_cast<int>(v);
    }
    if (q->has("humanizeLengthTicks")) {
      if (!intField(*q, "humanizeLengthTicks", v) || v < 0 ||
          v > kTicksPerQuarter)
        return fail("quantize.humanizeLengthTicks out of range");
      quantize.humanizeLengthTicks = v;
    }
    if (q->has("humanizeSeed")) {
      if (!finiteNumber(*q, "humanizeSeed", d) || d < 0 || d > 9e15)
        return fail("quantize.humanizeSeed must be >= 0");
      quantize.humanizeSeed = static_cast<uint64_t>(d);
    }
  }
  bool metroOn = false, metroGlobal = true, onPads = true, onSeq = true,
       onSong = true, exclude = true;
  double metroVolume = 0.5;
  int countIn = 1;
  std::string routing = "monitor-only";
  if (const Json* m = phase3.find("metronome")) {
    if (!m->isObject()) return fail("phase3.metronome must be an object");
    metroOn = m->getBool("on", false);
    metroGlobal = m->getBool("global", m->getBool("wheneverPlayback", true));
    double d = 0;
    int64_t v = 0;
    if (m->has("volume")) {
      if (!finiteNumber(*m, "volume", d)) return fail("metronome.volume");
      metroVolume = clamp01(d);
    }
    if (m->has("countInBars")) {
      if (!intField(*m, "countInBars", v) || v < 0 || v > 2)
        return fail("metronome.countInBars must be 0-2");
      countIn = static_cast<int>(v);
    }
    if (const Json* sources = m->find("sources")) {
      if (!sources->isObject()) return fail("metronome.sources object");
      onPads = sources->getBool("pads", true);
      onSeq = sources->getBool("sequence", true);
      onSong = sources->getBool("song", true);
    }
    routing = m->getString("routing", "monitor-only");
    if (routing != "monitor-only")
      return fail("metronome.routing: only monitor-only is supported "
                  "(click stays out of recordings)");
    exclude = m->getBool("excludeFromRecordings", true);
    if (!exclude)
      return fail("metronome click must stay out of recordings");
  }
  Json unknown = Json::makeObject();
  static const char* kKnown[] = {
      "phase3Version", "companionPage", "mpcPage",   "sequences",
      "song",          "trackView",     "quantize",  "metronome",
      "nextSequenceId", "nextSongStepId", "nextAutomationId", "wholeTrackMutes",
      "explicitSequenceRenames", "songPartState"};
  for (const auto& kv : phase3.obj) {
    bool known = false;
    for (const char* k : kKnown)
      if (kv.first == k) known = true;
    if (!known) unknown.set(kv.first, kv.second);
  }

  std::vector<int> wholeMutes;
  if (const Json* wm = phase3.find("wholeTrackMutes")) {
    if (!wm->isArray()) return fail("phase3.wholeTrackMutes must be an array");
    for (const Json& v : wm->arr) {
      if (!v.isNumber() || v.number < 1 || v.number > 16) return fail("wholeTrackMutes entries must be 1-16");
      wholeMutes.push_back(static_cast<int>(v.number));
    }
    std::sort(wholeMutes.begin(), wholeMutes.end());
  }
  std::map<int, std::string> renamesLoaded;
  if (const Json* ren = phase3.find("explicitSequenceRenames"); ren && ren->isObject()) {
    for (const auto& kv : ren->obj) {
      if (kv.second.isString() && !kv.second.str.empty()) {
        int sid = std::atoi(kv.first.c_str());
        if (sid >= 1 && sid <= 128) renamesLoaded[sid] = kv.second.str;
      }
    }
  }
  std::vector<std::string> partMutesLoaded;
  std::vector<std::string> partSolosLoaded;
  std::map<std::string, std::string> partColorsLoaded;
  std::string rowLabelLoaded = "B";
  int selProjTrackLoaded = 0;
  bool hasPartState = false;
  if (const Json* ps = phase3.find("songPartState"); ps && ps->isObject()) {
    hasPartState = true;
    int64_t pt = 0;
    if (intField(*ps, "selectedProjectTrackIdx", pt) && pt >= 0)
      selProjTrackLoaded = static_cast<int>(pt);
    std::string rlm = ps->getString("rowLabelMode", "B");
    rowLabelLoaded = (rlm == "A") ? "A" : "B";
    if (const Json* arr = ps->find("partMutes"); arr && arr->isArray()) {
      for (const Json& v : arr->arr) if (v.isString() && !v.str.empty()) partMutesLoaded.push_back(v.str);
      std::sort(partMutesLoaded.begin(), partMutesLoaded.end());
    }
    if (const Json* arr = ps->find("partSolos"); arr && arr->isArray()) {
      for (const Json& v : arr->arr) if (v.isString() && !v.str.empty()) partSolosLoaded.push_back(v.str);
      std::sort(partSolosLoaded.begin(), partSolosLoaded.end());
    }
    if (const Json* obj = ps->find("partColors"); obj && obj->isObject()) {
      for (const auto& kv : obj->obj)
        if (kv.second.isString() && !kv.second.str.empty()) partColorsLoaded[kv.first] = kv.second.str;
    }
  }
  std::lock_guard<std::mutex> lock(mutex_);
  wholeTrackMutes_ = wholeMutes;
  explicitSequenceRenames_ = std::move(renamesLoaded);
  if (hasPartState) {
    partMutes_ = std::move(partMutesLoaded);
    partSolos_ = std::move(partSolosLoaded);
    partColors_ = std::move(partColorsLoaded);
    rowLabelMode_ = rowLabelLoaded;
    selectedProjectTrackIdx_ = selProjTrackLoaded;
  }
  companionPage_ = companionPage;
  mpcPage_ = mpcPage;
  if (!sequences.empty()) {
    sequences_ = std::move(sequences);
    // Recall current sequence bars/mutes when it exists in the list.
    if (findSequence(sequence_)) {
      int current = sequence_;
      sequence_ = -1;  // avoid syncing stale live state over the load
      loadSequenceUnlocked(current);
    } else {
      sequence_ = sequences_.front().id;
      sequenceBars_ = sequences_.front().bars;
    }
  }
  song_ = std::move(song);
  songLoopEnabled_ = songLoopEnabled;
  songBraceStartBar_ = songBraceStartBar;
  songBraceLengthBars_ = songBraceLengthBars;
  songPlayheadBar_ = songPlayheadBar;
  songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
  songSelectedStepId_ = song_.empty() ? 0 : songSelectedId;
  songPlaying_ = false;
  playing_ = false;
  songCurrentStepId_ = 0;
  selectionRange_ = selection;
  if (!findTrack(selectionRange_.track) && !tracks_.empty())
    selectionRange_.track = tracks_.front().id;
  quantize_ = quantize;
  metronomeOn_ = metroOn;
  metronomeVolume_ = metroVolume;
  countInBars_ = countIn;
  metronomeGlobal_ = metroGlobal;
  metronomeOnPads_ = onPads;
  metronomeOnSequence_ = onSeq;
  metronomeOnSong_ = onSong;
  metronomeRouting_ = routing;
  metronomeExcludeFromRecordings_ = exclude;
  if (!sequences_.empty() || maxSeqId > 0)
    nextSequenceId_ = std::max(nextSequenceId_, maxSeqId + 1);
  nextSongStepId_ = std::max(nextSongStepId_, maxSongId + 1);
  int64_t v = 0;
  if (intField(phase3, "nextAutomationId", v) && v >= 1)
    nextAutomationId_ = static_cast<int>(v);
  phase3Unknown_ = std::move(unknown);
  return true;
}

// ------------------------------------------------------------ commands
// Targeted byte-span JSON patcher for data.tracks[trackIndex].program.drum.instruments[padIdx].mixable.volume.
// Never re-serializes the full ~5.3 MB project JSON; replaces only the single numeric token.
namespace {

void skipJsonWs(const std::string& s, size_t& i) {
  while (i < s.size()) {
    char c = s[i];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++i;
    else break;
  }
}

bool skipJsonString(const std::string& s, size_t& i, std::string* out = nullptr) {
  if (i >= s.size() || s[i] != '"') return false;
  ++i;
  if (out) out->clear();
  while (i < s.size()) {
    char c = s[i++];
    if (c == '\\') {
      if (i >= s.size()) return false;
      char e = s[i++];
      if (out) out->push_back(e);
    } else if (c == '"') {
      return true;
    } else {
      if (out) out->push_back(c);
    }
  }
  return false;
}

bool skipJsonValue(const std::string& s, size_t& i) {
  skipJsonWs(s, i);
  if (i >= s.size()) return false;
  char c = s[i];
  if (c == '"') return skipJsonString(s, i);
  if (c == '{') {
    ++i;
    skipJsonWs(s, i);
    if (i < s.size() && s[i] == '}') { ++i; return true; }
    while (i < s.size()) {
      skipJsonWs(s, i);
      if (!skipJsonString(s, i)) return false;
      skipJsonWs(s, i);
      if (i >= s.size() || s[i] != ':') return false;
      ++i;
      if (!skipJsonValue(s, i)) return false;
      skipJsonWs(s, i);
      if (i < s.size() && s[i] == ',') { ++i; continue; }
      if (i < s.size() && s[i] == '}') { ++i; return true; }
      return false;
    }
    return false;
  }
  if (c == '[') {
    ++i;
    skipJsonWs(s, i);
    if (i < s.size() && s[i] == ']') { ++i; return true; }
    while (i < s.size()) {
      if (!skipJsonValue(s, i)) return false;
      skipJsonWs(s, i);
      if (i < s.size() && s[i] == ',') { ++i; continue; }
      if (i < s.size() && s[i] == ']') { ++i; return true; }
      return false;
    }
    return false;
  }
  size_t start = i;
  while (i < s.size()) {
    char ch = s[i];
    if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') break;
    ++i;
  }
  return i > start;
}

bool findObjectMemberSpan(const std::string& s, size_t objStart, const char* targetKey,
                          size_t& valStart, size_t& valEnd) {
  size_t i = objStart;
  skipJsonWs(s, i);
  if (i >= s.size() || s[i] != '{') return false;
  ++i;
  skipJsonWs(s, i);
  if (i < s.size() && s[i] == '}') return false;
  std::string key;
  while (i < s.size()) {
    skipJsonWs(s, i);
    if (!skipJsonString(s, i, &key)) return false;
    skipJsonWs(s, i);
    if (i >= s.size() || s[i] != ':') return false;
    ++i;
    skipJsonWs(s, i);
    size_t vs = i;
    if (!skipJsonValue(s, i)) return false;
    size_t ve = i;
    if (key == targetKey) {
      valStart = vs;
      valEnd = ve;
      return true;
    }
    skipJsonWs(s, i);
    if (i < s.size() && s[i] == ',') { ++i; continue; }
    if (i < s.size() && s[i] == '}') return false;
    return false;
  }
  return false;
}

bool findArrayElementSpan(const std::string& s, size_t arrStart, size_t targetIdx,
                          size_t& elStart, size_t& elEnd) {
  size_t i = arrStart;
  skipJsonWs(s, i);
  if (i >= s.size() || s[i] != '[') return false;
  ++i;
  skipJsonWs(s, i);
  if (i < s.size() && s[i] == ']') return false;
  size_t idx = 0;
  while (i < s.size()) {
    skipJsonWs(s, i);
    size_t vs = i;
    if (!skipJsonValue(s, i)) return false;
    size_t ve = i;
    if (idx == targetIdx) {
      elStart = vs;
      elEnd = ve;
      return true;
    }
    ++idx;
    skipJsonWs(s, i);
    if (i < s.size() && s[i] == ',') { ++i; continue; }
    if (i < s.size() && s[i] == ']') return false;
    return false;
  }
  return false;
}

bool patchMixableVolumeInJsonText(std::string& text, int trackIndex, int padIdx,
                                  double volume, std::string& err) {
  size_t jsonStart = text.find('{');
  if (jsonStart == std::string::npos) { err = "project JSON object not found"; return false; }
  size_t curStart = jsonStart, curEnd = text.size();
  size_t ds = 0, de = 0;
  if (findObjectMemberSpan(text, curStart, "data", ds, de) && ds < text.size() && text[ds] == '{') {
    curStart = ds;
    curEnd = de;
  }
  size_t ts = 0, te = 0;
  if (!findObjectMemberSpan(text, curStart, "tracks", ts, te)) { err = "tracks array missing"; return false; }
  size_t trs = 0, tre = 0;
  if (!findArrayElementSpan(text, ts, static_cast<size_t>(trackIndex), trs, tre)) { err = "trackIndex out of range"; return false; }
  size_t ps = 0, pe = 0;
  if (!findObjectMemberSpan(text, trs, "program", ps, pe)) { err = "program object missing"; return false; }
  size_t drs = 0, dre = 0;
  if (!findObjectMemberSpan(text, ps, "drum", drs, dre)) { err = "drum object missing"; return false; }
  size_t is = 0, ie = 0;
  if (!findObjectMemberSpan(text, drs, "instruments", is, ie)) { err = "instruments array missing"; return false; }
  size_t ins = 0, ine = 0;
  if (!findArrayElementSpan(text, is, static_cast<size_t>(padIdx), ins, ine)) { err = "padIdx out of range"; return false; }
  size_t ms = 0, me = 0;
  if (!findObjectMemberSpan(text, ins, "mixable", ms, me)) { err = "mixable object missing"; return false; }
  size_t vs = 0, ve = 0;
  if (!findObjectMemberSpan(text, ms, "volume", vs, ve)) { err = "mixable.volume field missing"; return false; }
  char numBuf[32];
  if (volume <= 0.0) std::snprintf(numBuf, sizeof(numBuf), "0.0");
  else if (volume >= 1.0) std::snprintf(numBuf, sizeof(numBuf), "1.0");
  else std::snprintf(numBuf, sizeof(numBuf), "%.9g", volume);
  text.replace(vs, ve - vs, numBuf);
  (void)curEnd;
  return true;
}

bool patchXpjMixableVolume(const std::string& path, int trackIndex, int padIdx,
                           double volume, std::string& backupPathOut, std::string& err) {
  std::string raw;
  if (!readFile(path, raw) || raw.empty()) { err = "project file unreadable"; return false; }
  bool isGzip = (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0x1f &&
                 static_cast<unsigned char>(raw[1]) == 0x8b);
  std::string text;
  void* zlib = nullptr;
  using GzOpenFn = void* (*)(const char*, const char*);
  using GzReadFn = int (*)(void*, void*, unsigned);
  using GzWriteFn = int (*)(void*, const void*, unsigned);
  using GzCloseFn = int (*)(void*);
  GzOpenFn gzOpen = nullptr;
  GzReadFn gzRead = nullptr;
  GzWriteFn gzWrite = nullptr;
  GzCloseFn gzClose = nullptr;
  if (isGzip) {
    zlib = ::dlopen("libz.so.1", RTLD_LAZY);
    if (!zlib) zlib = ::dlopen("libz.so", RTLD_LAZY);
    if (!zlib) { err = "libz.so.1 missing"; return false; }
    gzOpen = reinterpret_cast<GzOpenFn>(::dlsym(zlib, "gzopen"));
    gzRead = reinterpret_cast<GzReadFn>(::dlsym(zlib, "gzread"));
    gzWrite = reinterpret_cast<GzWriteFn>(::dlsym(zlib, "gzwrite"));
    gzClose = reinterpret_cast<GzCloseFn>(::dlsym(zlib, "gzclose"));
    if (!gzOpen || !gzRead || !gzWrite || !gzClose) {
      ::dlclose(zlib);
      err = "libz gz symbols missing";
      return false;
    }
    void* gz = gzOpen(path.c_str(), "rb");
    if (!gz) { ::dlclose(zlib); err = "gzopen read failed"; return false; }
    char buf[8192];
    int n = 0;
    while ((n = gzRead(gz, buf, sizeof(buf))) > 0 && text.size() < 32u * 1024u * 1024u) {
      text.append(buf, static_cast<size_t>(n));
    }
    gzClose(gz);
    if (n < 0) { ::dlclose(zlib); err = "gzread failed"; return false; }
  } else {
    text = std::move(raw);
  }
  if (!patchMixableVolumeInJsonText(text, trackIndex, padIdx, volume, err)) {
    if (zlib) ::dlclose(zlib);
    return false;
  }
  backupPathOut = path + ".wmqol-bak";
  std::error_code ec;
  if (!std::filesystem::exists(backupPathOut, ec)) {
    std::filesystem::copy_file(path, backupPathOut,
                               std::filesystem::copy_options::none, ec);
    if (ec) {
      if (zlib) ::dlclose(zlib);
      err = "backup failed: " + ec.message();
      return false;
    }
  }
  std::string tmpPath = path + ".wmqol-tmp";
  if (isGzip) {
    void* gzw = gzOpen(tmpPath.c_str(), "wb");
    if (!gzw) { ::dlclose(zlib); err = "gzopen write failed"; return false; }
    size_t off = 0;
    while (off < text.size()) {
      unsigned chunk = static_cast<unsigned>(std::min<size_t>(65536, text.size() - off));
      if (gzWrite(gzw, text.data() + off, chunk) <= 0) {
        gzClose(gzw);
        ::dlclose(zlib);
        std::filesystem::remove(tmpPath, ec);
        err = "gzwrite failed";
        return false;
      }
      off += chunk;
    }
    gzClose(gzw);
    ::dlclose(zlib);
    if (::rename(tmpPath.c_str(), path.c_str()) != 0) {
      std::filesystem::remove(tmpPath, ec);
      err = "atomic rename failed";
      return false;
    }
  } else {
    if (!writeFileAtomic(path, text)) {
      err = "atomic write failed";
      return false;
    }
  }
  // Item 18: re-read and verify patched mixable.volume actually persisted.
  std::string verifyRaw;
  if (!readFile(path, verifyRaw) || verifyRaw.empty()) {
    err = "verification read failed after write";
    return false;
  }
  std::string verifyText;
  if (isGzip) {
    void* zlibV = ::dlopen("libz.so.1", RTLD_LAZY);
    if (!zlibV) zlibV = ::dlopen("libz.so", RTLD_LAZY);
    if (!zlibV) { err = "libz.so.1 missing during verify"; return false; }
    auto gzOpenV = reinterpret_cast<GzOpenFn>(::dlsym(zlibV, "gzopen"));
    auto gzReadV = reinterpret_cast<GzReadFn>(::dlsym(zlibV, "gzread"));
    auto gzCloseV = reinterpret_cast<GzCloseFn>(::dlsym(zlibV, "gzclose"));
    if (!gzOpenV || !gzReadV || !gzCloseV) {
      ::dlclose(zlibV); err = "libz gz symbols missing during verify"; return false;
    }
    void* gz = gzOpenV(path.c_str(), "rb");
    if (!gz) { ::dlclose(zlibV); err = "gzopen verify failed"; return false; }
    char buf[8192];
    int n = 0;
    while ((n = gzReadV(gz, buf, sizeof(buf))) > 0 && verifyText.size() < 32u * 1024u * 1024u) {
      verifyText.append(buf, static_cast<size_t>(n));
    }
    gzCloseV(gz);
    ::dlclose(zlibV);
  } else {
    verifyText = std::move(verifyRaw);
  }
  {
    size_t js = verifyText.find('{');
    if (js == std::string::npos) { err = "verify JSON missing"; return false; }
    size_t curStart = js, ds = 0, de = 0;
    if (findObjectMemberSpan(verifyText, curStart, "data", ds, de) && ds < verifyText.size() && verifyText[ds] == '{')
      curStart = ds;
    size_t ts = 0, te = 0, trs = 0, tre = 0, ps = 0, pe = 0, drs = 0, dre = 0;
    size_t is = 0, ie = 0, ins = 0, ine = 0, ms = 0, me = 0, vs = 0, ve = 0;
    if (!findObjectMemberSpan(verifyText, curStart, "tracks", ts, te) ||
        !findArrayElementSpan(verifyText, ts, static_cast<size_t>(trackIndex), trs, tre) ||
        !findObjectMemberSpan(verifyText, trs, "program", ps, pe) ||
        !findObjectMemberSpan(verifyText, ps, "drum", drs, dre) ||
        !findObjectMemberSpan(verifyText, drs, "instruments", is, ie) ||
        !findArrayElementSpan(verifyText, is, static_cast<size_t>(padIdx), ins, ine) ||
        !findObjectMemberSpan(verifyText, ins, "mixable", ms, me) ||
        !findObjectMemberSpan(verifyText, ms, "volume", vs, ve)) {
      err = "verify path mixable.volume missing after write";
      return false;
    }
    double readBack = std::atof(verifyText.substr(vs, ve - vs).c_str());
    if (std::fabs(readBack - volume) > 1e-4) {
      err = "verify mismatch after write";
      return false;
    }
  }
  return true;
}

}  // namespace

bool StateModel::applyPhase3Command(const Json& cmd, const std::string& name,
                                    bool& ok, bool& applied,
                                    bool& modelUpdated, std::string& reason,
                                    std::string& error, std::string& warning,
                                    Json& result, bool& hasResult) {
  (void)warning;
  applied = false;  // set true below when a route was actually sent
  auto needConfirm = [&]() {
    if (!cmd.getBool("confirm", false)) {
      ok = false;
      error = "destructive command requires confirm:true";
      return false;
    }
    return true;
  };
  int64_t ival = 0;
  double num = 0;
  int64_t totalTicks =
      static_cast<int64_t>(sequenceBars_) * kStepsPerBar * kTicksPerStep;
  auto trackArg = [&](TrackState*& out) {
    out = nullptr;
    if (!intField(cmd, "track", ival)) {
      error = "track id required";
      return false;
    }
    out = findTrack(static_cast<int>(ival));
    if (!out) {
      error = "unknown track id";
      return false;
    }
    return true;
  };
  // Range for note-editing commands: explicit start/end, else the
  // Track View selection, else the whole sequence.
  auto rangeArg = [&](int64_t& start, int64_t& end) {
    start = 0;
    end = totalTicks;
    int64_t v = 0;
    if (tickField(cmd, "startTick", "startStep", v)) start = v;
    else if (cmd.getBool("useSelection", false))
      start = selectionRange_.startTick;
    if (tickField(cmd, "endTick", "endStep", v)) end = v;
    else if (cmd.getBool("useSelection", false))
      end = selectionRange_.endTick;
    if (start < 0 || end <= start || end > totalTicks) {
      error = "range needs 0 <= startTick < endTick <= sequence length";
      return false;
    }
    return true;
  };

  auto snapshotTrack = [&](TrackState* t, const std::string& label) {
    phase3Snapshot_.valid = true; phase3Snapshot_.track = t->id;
    phase3Snapshot_.label = label; phase3Snapshot_.notes = t->notes;
    phase3Snapshot_.automation = t->automation;
  };
  // 0.3.26: one-level snapshot undo for transforms / range erase.
  if (name == "undo_phase3") {
    reason = "0.3.26 snapshot undo in shared model";
    if (!phase3Snapshot_.valid) { ok=false; error="nothing to undo"; return true; }
    TrackState* t = findTrack(phase3Snapshot_.track);
    if (!t) { ok=false; error="snapshot track no longer exists"; return true; }
    t->notes = phase3Snapshot_.notes; t->automation = phase3Snapshot_.automation;
    result = Json::makeObject();
    result.set("undone", Json::makeString(phase3Snapshot_.label));
    result.set("track", Json::makeNumber(t->id));
    phase3Snapshot_.valid = false; modelUpdated = true; hasResult = true;
    return true;
  }
  // 0.3.29: helper popup-read opt-in route (helper.popup_read in
  // settings; claimed popups only). The helper publishes
  // "<epoch-ms> <popup> helper-committed-popup" to
  // /tmp/wingman-committed-popup from its read-only route. A stale,
  // malformed or unclaimed publication keeps the last known popup.
  // set_committed_popup remains the model test route.
  if (name == "set_committed_popup" || name == "get_committed_popup") {
    reason = "0.3.31 helper popup-read opt-in route; follows helper-committed-popup for claimed popups";
    if (name == "set_committed_popup") {
      committedPopup_ = mapCommittedPopup(cmd.getString("popup", "unknown"));
      committedPopupSource_ = "model";
      committedPopupPublishedMs_ = 0;
      modelUpdated = true;
    } else {
      const char* env = std::getenv("WINGMAN_POPUP_STATE_PATH");
      std::string path = (env && *env) ? env : "/tmp/wingman-committed-popup";
      if (FILE* f = std::fopen(path.c_str(), "r")) {
        long long published = 0; char popup[64] = {0}; char source[64] = {0};
        int got = std::fscanf(f, "%lld %63s %63s", &published, popup, source);
        std::fclose(f);
        auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        if (got == 3 && std::string(source) == "helper-committed-popup" &&
            committedPopupFresh(published, now)) {
          std::string mapped = mapCommittedPopup(popup);
          if (mapped != "unknown") {
            committedPopup_ = mapped;
            committedPopupSource_ = "helper-committed-popup";
            committedPopupPublishedMs_ = published;
          }
          // unmapped id: keep last known
        }
        // stale or malformed publication: keep last known
      }
    }
    result = pageToJsonUnlocked(); hasResult = true; return true;
  }
  if (name == "clear_selection_loop") {
    reason = kF04Reason;
    selectionRange_.loopEnabled = false; modelUpdated = true;
    result = trackViewToJsonUnlocked(); hasResult = true; return true;
  }

  // ---------------------------------------------------------- status (items 1-8)
  if (name == "phase3_status") {
    reason = "Phase 3 items 1-8 status: real / model / partial, named plainly";
    auto item = [](int n, const char* title, const char* status,
                   const char* route) {
      Json j = Json::makeObject();
      j.set("item", Json::makeNumber(n));
      j.set("title", Json::makeString(title));
      j.set("status", Json::makeString(status));
      j.set("route", Json::makeString(route));
      return j;
    };
    Json items = Json::makeArray();
    items.arr.push_back(item(1, "Track View selection/loop/fades",
        "model", "selection, loop, fades and dry-run preview in shared model"));
    items.arr.push_back(item(2, "Rec Quantize/Humanize/Spread",
        "model", "deterministic transforms with dry-run preview in shared model"));
    items.arr.push_back(item(3, "Sequences and Song",
        "partial", "sequence select and song start via stock MIDI Program Change "
        "+ Start/clock when MIDI route is ready; chain edits model"));
    items.arr.push_back(item(4, "Mutes per sequence",
        "model", "mutes stored per sequence and recalled in shared model"));
    items.arr.push_back(item(5, "Metronome and count-in",
        "model", "click schedule model plus browser preview"));
    items.arr.push_back(item(6, "Erasing automation",
        "model", "range/param erase with preview count in model; "
        "stock hold-ERASE lane clear unchanged"));
    items.arr.push_back(item(7, "Page following",
        "partial", "companion Sample/Sequence pages send measured SAMPLE/SEQ; "
        "helper popup-read opt-in for Time Correct/Project Save/Sample Save"));
    items.arr.push_back(item(8, "PAD BANK plus pad bank choice",
        "partial", "PAD BANK measured ch1 note 35; stock held PAD BANK + pads "
        "jump A-H, bank commits on pad press; synthetic hold + device-led indicator"));
    result = Json::makeObject();
    result.set("items", items);
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- page sync
  if (name == "get_page") {
    reason = kPageReason;
    result = pageToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "set_follow_unit") {
    followUnit_ = cmd.getBool("followUnit", followUnit_);
    if (followUnit_) {
      companionPage_ = songOverlayOpen_ ? "song" : mpcPage_;
    }
    modelUpdated = true;
    applied = true;
    reason = followUnit_ ? "follow unit enabled" : "follow unit disabled";
    result = pageToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "set_companion_page" || name == "set_mpc_page" ||
      name == "set_page") {
    std::string page = cmd.getString("page", "");
    std::string origin = cmd.getString(
        "origin", name == "set_mpc_page" ? "mpc" : "companion");
    if (!isCompanionPage(page)) {
      ok = false;
      error = "page must be one of: song, tracks, sample, step-edit, "
              "mixer, pad-fx, chop, sample-select, sample-record, "
              "seq-record, file, routing, mirror, phase3, settings";
      return true;
    }
    if (origin == "mpc" || origin == "unit") {
      // A page change reported from the unit: companion follows when Follow is on.
      // While Song overlay is open this is the normal stock page
      // underneath the overlay, so current page stays Song.
      stockPage_ = page;
      mpcPage_ = songOverlayOpen_ ? "song" : page;
      if (followUnit_) {
        companionPage_ = songOverlayOpen_ ? "song" : page;
      }
      reason = kPageInputReason;
    } else if (origin == "companion") {
      if (cmd.has("followUnit")) followUnit_ = cmd.getBool("followUnit", followUnit_);
      companionPage_ = page;
      reason = kPageReason;
      if (followUnit_) {
        if (page == "song") {
          songOverlayView_ = "arrange";
          enterSongOverlayUnlocked();
          // Item 14: keep Mirror on real stock framebuffer until helper acks overlay_open.
          songOverlayConfirmed_ = false;
          writeSongOverlayStateUnlocked();
          bool sent = writeHelperTriggerForPhase3("overlay_open follow");
          applied = sent;
          reason = sent ? "overlay_open trigger sent to helper; awaiting ack before Mirror switches"
                        : "song overlay pending in model; helper trigger write failed";
        } else if (songOverlayOpen_) {
          exitSongOverlayUnlocked();
          companionPage_ = page;
          writeSongOverlayStateUnlocked();
          writeHelperTriggerForPhase3("overlay_exit follow");
        }
      }
      // 0.3.24 partial page following: only measured SAMPLE (6) /
      // SEQ (7) buttons are sent to the helper surface route.
      std::string key = page == "sample" ? "sample"
                        : page == "step-edit" ? "seq" : "";
      if (!key.empty()) {
        bool wrote = writeHelperTriggerForPhase3("button " + key);
        applied = wrote;
        reason = wrote
            ? "measured " + key + " surface button trigger sent for "
              "page following"
            : "page model updated; surface trigger write failed";
        result = pageToJsonUnlocked();
        result.set("surfaceTrigger", Json::makeString(key));
        result.set("triggerSent", Json::makeBool(wrote));
        modelUpdated = true;
        hasResult = true;
        return true;
      }
    } else {
      ok = false;
      error = "origin must be companion or mpc";
      return true;
    }
    modelUpdated = true;
    result = pageToJsonUnlocked();
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- F04
  if (name == "get_track_view") {
    reason = kF04Reason;
    result = trackViewToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "set_track_selection") {
    reason = kF04Reason;
    TrackState* t = nullptr;
    int64_t start = 0, end = 0;
    if (cmd.has("track") && !trackArg(t)) {
      ok = false;
      return true;
    }
    if (!tickField(cmd, "startTick", "startStep", start) ||
        !tickField(cmd, "endTick", "endStep", end) || start < 0 ||
        end <= start || end > totalTicks) {
      ok = false;
      error = "selection needs 0 <= startTick < endTick <= sequence length";
      return true;
    }
    if (t) {
      selectionRange_.track = t->id;
      selectedTrack_ = t->id;
    }
    selectionRange_.startTick = start;
    selectionRange_.endTick = end;
    modelUpdated = true;
    result = trackViewToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "set_selection_loop") {
    reason = kF04Reason;
    int64_t start = selectionRange_.loopStartTick;
    int64_t end = selectionRange_.loopEndTick;
    int64_t v = 0;
    if (tickField(cmd, "startTick", "startStep", v)) start = v;
    if (tickField(cmd, "endTick", "endStep", v)) end = v;
    if (cmd.getBool("useSelection", false)) {
      start = selectionRange_.startTick;
      end = selectionRange_.endTick;
    }
    if (start < 0 || end <= start || end > totalTicks) {
      ok = false;
      error = "loop needs 0 <= startTick < endTick <= sequence length";
      return true;
    }
    selectionRange_.loopStartTick = start;
    selectionRange_.loopEndTick = end;
    if (cmd.has("enabled"))
      selectionRange_.loopEnabled = cmd.getBool("enabled", false);
    modelUpdated = true;
    result = trackViewToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "apply_selection_fades") {
    reason = kF04Reason;
    const bool preview = cmd.getBool("preview", false) ||
                         cmd.getBool("dryRun", false);
    if (!preview && !needConfirm()) return true;
    int64_t fadeIn = selectionRange_.fadeInTicks;
    int64_t fadeOut = selectionRange_.fadeOutTicks;
    int64_t v = 0;
    if (tickField(cmd, "fadeInTicks", "fadeInSteps", v)) fadeIn = v;
    if (tickField(cmd, "fadeOutTicks", "fadeOutSteps", v)) fadeOut = v;
    if (fadeIn < 0 || fadeOut < 0 || fadeIn > totalTicks ||
        fadeOut > totalTicks) {
      ok = false;
      error = "fades must be 0..sequence length in ticks";
      return true;
    }
    std::string fadeTarget = selectionRange_.fadeTarget;
    if (cmd.has("fadeTarget")) {
      fadeTarget = cmd.getString("fadeTarget", fadeTarget);
      if (fadeTarget != "volume" && fadeTarget != "filter" &&
          fadeTarget != "both") {
        ok = false;
        error = "fadeTarget must be volume, filter or both";
        return true;
      }
    }
    TrackState* t = findTrack(selectionRange_.track);
    if (cmd.has("track") && !trackArg(t)) {
      ok = false;
      return true;
    }
    int64_t start = selectionRange_.startTick;
    int64_t end = selectionRange_.endTick;
    if (!rangeArg(start, end)) {
      // rangeArg defaults to whole sequence when no fields given;
      // fades default to the selection instead.
      ok = false;
      return true;
    }
    if (!cmd.has("startTick") && !cmd.has("startStep") &&
        !cmd.has("endTick") && !cmd.has("endStep")) {
      start = selectionRange_.startTick;
      end = selectionRange_.endTick;
    }
    int changed = 0;
    if (t) {
      for (NoteState& n : t->notes) {
        if (n.startTick >= start && n.startTick < end) {
          if (!preview) {
            n.fadeInTicks = fadeIn;
            n.fadeOutTicks = fadeOut;
          }
          ++changed;
        }
      }
    }
    if (!preview) {
      selectionRange_.fadeInTicks = fadeIn;
      selectionRange_.fadeOutTicks = fadeOut;
      selectionRange_.fadeTarget = fadeTarget;
      modelUpdated = true;
    }
    result = Json::makeObject();
    result.set("track", Json::makeNumber(t ? t->id : 0));
    result.set("notesChanged", Json::makeNumber(changed));
    result.set("fadeInTicks", Json::makeNumber(static_cast<double>(fadeIn)));
    result.set("fadeOutTicks", Json::makeNumber(static_cast<double>(fadeOut)));
    result.set("fadeTarget", Json::makeString(fadeTarget));
    result.set("preview", Json::makeBool(preview));
    result.set("trackView", trackViewToJsonUnlocked());
    hasResult = true;
    return true;
  }

  // G1: note probability. 0 = muted note; 1 = full. Model only, one
  // snapshot for undo_phase3; preview reports the would-be change.
  if (name == "set_note_probability") {
    reason = kF04Reason;
    const bool preview = cmd.getBool("preview", false) ||
                         cmd.getBool("dryRun", false);
    if (!preview && !needConfirm()) return true;
    TrackState* t = nullptr;
    if (!trackArg(t)) {
      ok = false;
      return true;
    }
    double probability = 0;
    if (!finiteNumber(cmd, "probability", probability) ||
        probability < 0 || probability > 1) {
      ok = false;
      error = "probability must be 0-1 (0 mutes the note)";
      return true;
    }
    int64_t start = 0, end = totalTicks;
    if (!rangeArg(start, end)) {
      ok = false;
      return true;
    }
    if (!cmd.has("startTick") && !cmd.has("startStep") &&
        !cmd.has("endTick") && !cmd.has("endStep")) {
      start = selectionRange_.startTick;
      end = selectionRange_.endTick;
    }
    int64_t noteId = -1;
    if (cmd.has("noteId") && !intField(cmd, "noteId", noteId)) {
      ok = false;
      error = "noteId must be an integer";
      return true;
    }
    if (!preview) snapshotTrack(t, name);
    int changed = 0;
    for (NoteState& n : t->notes) {
      bool inRange = n.startTick >= start && n.startTick < end;
      bool isNote = noteId >= 0 && n.id == noteId;
      if (!inRange && !isNote) continue;
      if (!preview) n.probability = probability;
      ++changed;
    }
    if (!preview) modelUpdated = true;
    result = Json::makeObject();
    result.set("track", Json::makeNumber(t->id));
    result.set("notesChanged", Json::makeNumber(changed));
    result.set("probability", Json::makeNumber(probability));
    result.set("muted", Json::makeBool(probability == 0));
    result.set("preview", Json::makeBool(preview));
    result.set("trackView", trackViewToJsonUnlocked());
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- F05
  if (name == "set_rec_quantize") {
    reason = kF05Reason;
    QuantizeSettings next = quantize_;
    if (cmd.has("enabled"))
      next.recQuantizeEnabled = cmd.getBool("enabled", false);
    if (cmd.has("recQuantizeEnabled"))
      next.recQuantizeEnabled = cmd.getBool("recQuantizeEnabled", false);
    int64_t v = 0;
    if (cmd.has("gridTicks")) {
      if (!intField(cmd, "gridTicks", v) || v < 1 ||
          v > kTicksPerQuarter * 4) {
        ok = false;
        error = "gridTicks out of range";
        return true;
      }
      next.gridTicks = v;
    }
    if (cmd.has("grid")) {
      std::string grid = cmd.getString("grid", "");
      if (grid == "1/4") next.gridTicks = kTicksPerQuarter;
      else if (grid == "1/8") next.gridTicks = kTicksPerQuarter / 2;
      else if (grid == "1/16") next.gridTicks = kTicksPerStep;
      else if (grid == "1/32") next.gridTicks = kTicksPerStep / 2;
      else {
        ok = false;
        error = "grid must be 1/4, 1/8, 1/16 or 1/32";
        return true;
      }
    }
    if (cmd.has("strength")) {
      if (!finiteNumber(cmd, "strength", num) || num < 0 || num > 1) {
        ok = false;
        error = "strength must be 0-1";
        return true;
      }
      next.strength = num;
    }
    if (cmd.has("swing")) {
      if (!finiteNumber(cmd, "swing", num) || num < 0 || num > 0.75) {
        ok = false;
        error = "swing must be 0-0.75";
        return true;
      }
      next.swing = num;
    }
    if (cmd.has("humanizeTicks")) {
      if (!intField(cmd, "humanizeTicks", v) || v < 0 ||
          v > kTicksPerQuarter) {
        ok = false;
        error = "humanizeTicks out of range";
        return true;
      }
      next.humanizeTicks = v;
    }
    if (cmd.has("humanizeVelocity")) {
      if (!intField(cmd, "humanizeVelocity", v) || v < 0 || v > 63) {
        ok = false;
        error = "humanizeVelocity must be 0-63";
        return true;
      }
      next.humanizeVelocity = static_cast<int>(v);
    }
    if (cmd.has("humanizeLengthTicks")) {
      if (!intField(cmd, "humanizeLengthTicks", v) || v < 0 ||
          v > kTicksPerQuarter) {
        ok = false;
        error = "humanizeLengthTicks out of range";
        return true;
      }
      next.humanizeLengthTicks = v;
    }
    if (cmd.has("seed") || cmd.has("humanizeSeed")) {
      double seed = 0;
      if (!finiteNumber(cmd, cmd.has("seed") ? "seed" : "humanizeSeed",
                        seed) ||
          seed < 0 || seed > 9e15) {
        ok = false;
        error = "seed must be >= 0";
        return true;
      }
      next.humanizeSeed = static_cast<uint64_t>(seed);
    }
    quantize_ = next;
    modelUpdated = true;
    result = quantizeToJsonUnlocked();
    hasResult = true;
    return true;
  }
  if (name == "quantize_notes" || name == "humanize_notes" ||
      name == "spread_notes") {
    reason = kF05Reason;
    const bool preview = cmd.getBool("preview", false) ||
                         cmd.getBool("dryRun", false);
    if (!preview && !needConfirm()) return true;
    TrackState* t = nullptr;
    if (!trackArg(t)) {
      ok = false;
      return true;
    }
    int64_t start = 0, end = totalTicks;
    if (!rangeArg(start, end)) {
      ok = false;
      return true;
    }
    // Optional per-call overrides, validated like set_rec_quantize.
    int64_t grid = quantize_.gridTicks;
    double strength = quantize_.strength, swing = quantize_.swing;
    int64_t humanTicks = quantize_.humanizeTicks;
    int humanVel = quantize_.humanizeVelocity;
    int64_t humanLen = quantize_.humanizeLengthTicks; int64_t v = 0;
    std::string spreadMode = cmd.getString("spreadMode", "tick");
    double spreadSemitones = 12;
    if (cmd.has("humanizeLengthTicks") && (!intField(cmd,"humanizeLengthTicks",v) || v<0 || v>kTicksPerQuarter)) { ok=false; error="humanizeLengthTicks out of range"; return true; }
    if (cmd.has("humanizeLengthTicks")) humanLen = v;
    if (spreadMode != "tick" && spreadMode != "tune" && spreadMode != "slice") { ok=false; error="spreadMode must be tick, tune or slice"; return true; }
    if (cmd.has("spreadSemitones") && (!finiteNumber(cmd,"spreadSemitones",spreadSemitones) || spreadSemitones < -24 || spreadSemitones > 24)) { ok=false; error="spreadSemitones must be -24..24"; return true; }
    uint64_t seed = quantize_.humanizeSeed;
    if (cmd.has("gridTicks")) {
      if (!intField(cmd, "gridTicks", v) || v < 1 ||
          v > kTicksPerQuarter * 4) {
        ok = false;
        error = "gridTicks out of range";
        return true;
      }
      grid = v;
    }
    if (cmd.has("strength")) {
      if (!finiteNumber(cmd, "strength", num) || num < 0 || num > 1) {
        ok = false;
        error = "strength must be 0-1";
        return true;
      }
      strength = num;
    }
    if (cmd.has("swing")) {
      if (!finiteNumber(cmd, "swing", num) || num < 0 || num > 0.75) {
        ok = false;
        error = "swing must be 0-0.75";
        return true;
      }
      swing = num;
    }
    if (cmd.has("humanizeTicks") || cmd.has("amountTicks")) {
      if (!intField(cmd, cmd.has("amountTicks") ? "amountTicks"
                                                : "humanizeTicks",
                    v) ||
          v < 0 || v > kTicksPerQuarter) {
        ok = false;
        error = "humanizeTicks out of range";
        return true;
      }
      humanTicks = v;
    }
    if (cmd.has("humanizeVelocity") || cmd.has("velocityAmount")) {
      if (!intField(cmd,
                    cmd.has("velocityAmount") ? "velocityAmount"
                                              : "humanizeVelocity",
                    v) ||
          v < 0 || v > 63) {
        ok = false;
        error = "humanizeVelocity must be 0-63";
        return true;
      }
      humanVel = static_cast<int>(v);
    }
    if (cmd.has("seed") || cmd.has("humanizeSeed")) {
      double seedNum = 0;
      if (!finiteNumber(cmd, cmd.has("seed") ? "seed" : "humanizeSeed",
                        seedNum) ||
          seedNum < 0 || seedNum > 9e15) {
        ok = false;
        error = "seed must be >= 0";
        return true;
      }
      seed = static_cast<uint64_t>(seedNum);
    }
    std::vector<NoteState*> targets;
    for (NoteState& n : t->notes)
      if (n.startTick >= start && n.startTick < end) targets.push_back(&n);
    std::sort(targets.begin(), targets.end(),
              [](const NoteState* a, const NoteState* b) {
                return a->startTick < b->startTick ||
                       (a->startTick == b->startTick && a->id < b->id);
              });
    if (!preview) snapshotTrack(t, name);
    int changed = 0;
    Json moves = Json::makeArray();
    for (size_t i = 0; i < targets.size(); ++i) {
      NoteState& n = *targets[i];
      int64_t from = n.startTick;
      int64_t to = from;
      int velFrom = n.velocity;
      if (name == "quantize_notes") {
        to = quantizeTick(from, grid, strength, swing);
      } else if (name == "humanize_notes") {
        to = from + humanizeTickOffset(seed, n.id, humanTicks);
        int64_t newLen = std::max<int64_t>(1, n.lengthTicks + humanizeLengthOffset(seed, n.id, humanLen));
        if (!preview) n.lengthTicks = newLen;
        int newVel = std::max(
            1, std::min(127, n.velocity +
                                 humanizeVelocityOffset(seed, n.id, humanVel)));
        if (!preview) n.velocity = newVel;
        else {
          // Preview reports the would-be velocity without mutating.
          Json move = Json::makeObject();
          move.set("noteId", Json::makeNumber(n.id));
          move.set("fromTick", Json::makeNumber(static_cast<double>(from)));
          int64_t pto = std::max<int64_t>(0, std::min(to, totalTicks - n.lengthTicks));
          move.set("toTick", Json::makeNumber(static_cast<double>(pto)));
          move.set("velocity", Json::makeNumber(newVel));
          moves.arr.push_back(move);
          if (pto != from || newVel != velFrom) ++changed;
          continue;
        }
      } else if (spreadMode == "tune") {
        double frac = targets.size() <= 1 ? 0 : static_cast<double>(i) / static_cast<double>(targets.size() - 1);
        double newTune = -spreadSemitones / 2 + frac * spreadSemitones;
        if (!preview) n.tuneSemitones = newTune;
        Json move = Json::makeObject();
        move.set("noteId", Json::makeNumber(n.id));
        move.set("fromTick", Json::makeNumber(static_cast<double>(from)));
        move.set("toTick", Json::makeNumber(static_cast<double>(from)));
        move.set("tuneSemitones", Json::makeNumber(newTune));
        moves.arr.push_back(move); ++changed; continue;
      } else if (spreadMode == "slice") {
        if (!preview) n.sliceIndex = static_cast<int>(i);
        Json move = Json::makeObject();
        move.set("noteId", Json::makeNumber(n.id));
        move.set("fromTick", Json::makeNumber(static_cast<double>(from)));
        move.set("toTick", Json::makeNumber(static_cast<double>(from)));
        move.set("sliceIndex", Json::makeNumber(static_cast<double>(i)));
        moves.arr.push_back(move); ++changed; continue;
      } else {
        to = spreadTick(static_cast<int>(i),
                        static_cast<int>(targets.size()), start, end);
      }
      to = std::max<int64_t>(0, std::min(to, totalTicks - n.lengthTicks));
      if (!preview) {
        n.startTick = to;
        n.step = static_cast<int>(to / kTicksPerStep);
      }
      if (to != from || n.velocity != velFrom) ++changed;
      Json move = Json::makeObject();
      move.set("noteId", Json::makeNumber(n.id));
      move.set("fromTick", Json::makeNumber(static_cast<double>(from)));
      move.set("toTick", Json::makeNumber(static_cast<double>(to)));
      move.set("velocity", Json::makeNumber(n.velocity));
      moves.arr.push_back(move);
    }
    if (!preview) {
      std::sort(t->notes.begin(), t->notes.end(),
                [](const NoteState& a, const NoteState& b) {
                  return a.startTick < b.startTick ||
                         (a.startTick == b.startTick && a.id < b.id);
                });
      modelUpdated = true;
    }
    result = Json::makeObject();
    result.set("track", Json::makeNumber(t->id));
    result.set("notesConsidered",
               Json::makeNumber(static_cast<double>(targets.size())));
    result.set("notesChanged", Json::makeNumber(changed));
    result.set("seed", Json::makeNumber(static_cast<double>(seed)));
    result.set("spreadMode", Json::makeString(spreadMode));
    result.set("spreadSemitones", Json::makeNumber(
        static_cast<double>(spreadSemitones)));
    result.set("humanizeLengthTicks",
               Json::makeNumber(static_cast<double>(humanLen)));
    result.set("preview", Json::makeBool(preview));
    result.set("moves", moves);
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- F17/F18
  if (name == "get_sequences") {
    reason = kF17Reason;
    result = Json::makeObject();
    result.set("sequences", sequencesToJsonUnlocked());
    result.set("song", songToJsonUnlocked());
    result.set("current", Json::makeNumber(sequence_));
    hasResult = true;
    return true;
  }
  if (name == "create_sequence") {
    reason = kF17Reason;
    if (sequences_.size() >= 128) {
      ok = false;
      error = "sequence limit reached (128)";
      return true;
    }
    SequenceState seq;
    seq.id = nextSequenceId_;
    while (findSequence(seq.id)) ++seq.id;
    if (seq.id > 128) {
      ok = false;
      error = "sequence limit reached (128)";
      return true;
    }
    nextSequenceId_ = seq.id + 1;
    seq.name = cmd.getString("name", "Sequence " + std::to_string(seq.id));
    seq.bars = sequenceBars_;
    int64_t v = 0;
    if (cmd.has("bars")) {
      if (!intField(cmd, "bars", v) || v < 1 || v > 64) {
        ok = false;
        error = "bars must be 1-64";
        return true;
      }
      seq.bars = static_cast<int>(v);
    }
    if (!validName(seq.name)) {
      ok = false;
      error = "name must be 1-64 chars";
      return true;
    }
    for (const TrackState& t : tracks_) seq.mutes[t.id] = t.mute;
    sequences_.push_back(seq);
    if (cmd.getBool("select", false)) loadSequenceUnlocked(seq.id);
    modelUpdated = true;
    result = Json::makeObject();
    result.set("sequenceId", Json::makeNumber(seq.id));
    result.set("sequences", sequencesToJsonUnlocked());
    hasResult = true;
    return true;
  }
  if (name == "rename_sequence" || name == "duplicate_sequence" ||
      name == "delete_sequence") {
    reason = kF17Reason;
    int64_t id = 0;
    if (!intField(cmd, "sequence", id) || !findSequence(static_cast<int>(id))) {
      ok = false;
      error = "unknown sequence id";
      return true;
    }
    if (name == "rename_sequence") {
      std::string newName = cmd.getString("name", "");
      if (!validName(newName)) {
        ok = false;
        error = "name must be 1-64 chars";
        return true;
      }
      findSequence(static_cast<int>(id))->name = newName;
      explicitSequenceRenames_[static_cast<int>(id)] = newName;
    } else if (name == "duplicate_sequence") {
      if (sequences_.size() >= 128) {
        ok = false;
        error = "sequence limit reached (128)";
        return true;
      }
      syncCurrentSequenceUnlocked();
      SequenceState copy = *findSequence(static_cast<int>(id));
      copy.id = nextSequenceId_;
      while (findSequence(copy.id)) ++copy.id;
      if (copy.id > 128) {
        ok = false;
        error = "sequence limit reached (128)";
        return true;
      }
      nextSequenceId_ = copy.id + 1;
      copy.name = cmd.getString("name", copy.name + " copy");
      if (!validName(copy.name)) {
        ok = false;
        error = "name must be 1-64 chars";
        return true;
      }
      sequences_.push_back(copy);
      result = Json::makeObject();
      result.set("sequenceId", Json::makeNumber(copy.id));
      hasResult = true;
    } else {
      if (!needConfirm()) return true;
      if (sequences_.size() <= 1) {
        ok = false;
        error = "cannot delete the last sequence";
        return true;
      }
      sequences_.erase(
          std::remove_if(sequences_.begin(), sequences_.end(),
                         [&](const SequenceState& s) { return s.id == id; }),
          sequences_.end());
      song_.erase(std::remove_if(song_.begin(), song_.end(),
                                 [&](const SongStep& s) {
                                   return s.sequence == id;
                                 }),
                  song_.end());
      if (sequence_ == id) {
        sequence_ = sequences_.front().id;
        sequenceBars_ = sequences_.front().bars;
        loadSequenceUnlocked(sequence_);
      }
    }
    modelUpdated = true;
    if (!hasResult) {
      result = Json::makeObject();
      hasResult = true;
    }
    result.set("sequences", sequencesToJsonUnlocked());
    result.set("song", songToJsonUnlocked());
    return true;
  }
  if (name == "set_song_chain" || name == "add_song_step" ||
      name == "remove_song_step" || name == "move_song_step" ||
      name == "move_selected_step" || name == "song_undo" || name == "song_redo" ||
      name == "update_song_step" || name == "duplicate_song_step" ||
      name == "clear_song" || name == "play_song" ||
      name == "set_song_loop" || name == "seek_song_playhead" ||
      name == "set_song_selected" || name == "set_companion_undo_history") {
    reason = kF17Reason;
    if (name == "song_undo" || name == "song_redo") {
      bool did = (name == "song_undo") ? undoSongUnlocked() : redoSongUnlocked();
      modelUpdated = did;
      result = Json::makeObject();
      result.set("undoneOrRedone", Json::makeBool(did));
      result.set("song", songToJsonUnlocked());
      result.set("selectedStepId", Json::makeNumber(songSelectedStepId_));
      hasResult = true;
      return true;
    }
    if (name == "move_selected_step") {
      int64_t delta = 0;
      if (!intField(cmd, "delta", delta) || delta == 0) {
        ok = false; error = "non-zero delta required"; return true;
      }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == songSelectedStepId_; });
      if (it == song_.end() || song_.size() < 2) {
        result = Json::makeObject();
        result.set("moved", Json::makeBool(false));
        result.set("song", songToJsonUnlocked());
        hasResult = true;
        return true;
      }
      int idx = static_cast<int>(it - song_.begin());
      int targetIdx = idx + (delta > 0 ? 1 : -1);
      bool moved = false;
      if (targetIdx >= 0 && targetIdx < static_cast<int>(song_.size())) {
        pushSongUndoSnapshotUnlocked();
        std::swap(song_[idx], song_[targetIdx]);
        songSelectedStepId_ = song_[targetIdx].id;
        moved = true;
        modelUpdated = true;
        markSongDirtyUnlocked("move_selected_step");
      }
      result = Json::makeObject();
      result.set("moved", Json::makeBool(moved));
      result.set("selectedStepId", Json::makeNumber(songSelectedStepId_));
      result.set("song", songToJsonUnlocked());
      hasResult = true;
      return true;
    }
    if (name == "set_companion_undo_history") {
      const Json* hist = cmd.find("history");
      if (!hist || !hist->isObject()) {
        ok = false;
        error = "history object required";
        return true;
      }
      if (sidecarSyncStatus_ == "mismatch" || sidecarSyncStatus_ == "damaged" ||
          sidecarSyncStatus_ == "missing_fingerprint") {
        // When sidecar sync disabled old undo, writing fresh companion edits re-arms sync status.
        sidecarSyncStatus_ = "ok";
        sidecarSyncWarning_.clear();
      }
      companionUndoHistory_ = *hist;
      modelUpdated = true;
      result = Json::makeObject();
      result.set("stored", Json::makeBool(true));
      hasResult = true;
      return true;
    }
    if (name == "clear_song") {
      if (!needConfirm()) return true;
      song_.clear();
      songPlaying_ = false;
      songClockActive_ = false;
      songCurrentStepId_ = 0;
      songSelectedStepId_ = 0;
      songPlayheadBar_ = 0;
      songPlayheadPos_ = 0.0;
      songBraceStartBar_ = 0;
      songBraceLengthBars_ = 0;
    } else if (name == "set_song_loop") {
      int64_t v = 0;
      if (cmd.has("loopEnabled")) {
        songLoopEnabled_ = cmd.getBool("loopEnabled", true);
      }
      if (cmd.has("braceStartBar")) {
        if (!intField(cmd, "braceStartBar", v) || v < 0) {
          ok = false;
          error = "braceStartBar must be >= 0";
          return true;
        }
        songBraceStartBar_ = static_cast<int>(v);
      }
      if (cmd.has("braceLengthBars")) {
        if (!intField(cmd, "braceLengthBars", v) || v < 0) {
          ok = false;
          error = "braceLengthBars must be >= 0";
          return true;
        }
        songBraceLengthBars_ = static_cast<int>(v);
      }
      queueSongOverlayStateWriteUnlocked();
      dirtyForBroadcast_.store(true);
    } else if (name == "seek_song_playhead") {
      double barPos = 0.0;
      if (!finiteNumber(cmd, "bar", barPos) || barPos < 0.0) {
        ok = false;
        error = "bar >= 0 required";
        return true;
      }
      int totalBars = computeSongTotalBarsUnlocked();
      double clampedPos = totalBars > 0
                              ? std::max(0.0, std::min(barPos, static_cast<double>(totalBars)))
                              : 0.0;
      // Snap display/playhead bar to floor while keeping exact beat fraction.
      int clampedBar = totalBars > 0
                           ? std::max(0, std::min(static_cast<int>(std::floor(clampedPos)), totalBars - 1))
                           : 0;
      songPlayheadBar_ = clampedBar;
      songPlayheadPos_ = clampedPos;
      int idx = 0, stepId = 0, seqId = 1;
      double stepBpm = bpm_;
      if (resolveSongBarUnlocked(clampedBar, idx, stepId, seqId, stepBpm)) {
        songSelectedStepId_ = stepId;
        if (songPlaying_) {
          songCurrentStepId_ = stepId;
          songSeekTargetBar_.store(clampedBar);
        }
      }
    } else if (name == "set_song_selected") {
      int64_t stepId = 0;
      if (!intField(cmd, "songStepId", stepId) &&
          !intField(cmd, "stepId", stepId)) {
        ok = false;
        error = "songStepId required";
        return true;
      }
      songSelectedStepId_ = static_cast<int>(stepId);
    } else if (name == "play_song") {
      if (song_.empty()) {
        ok = false;
        error = "song chain is empty; add a sequence step first";
        return true;
      }
      int64_t startBarArg = songPlayheadBar_;
      if (cmd.has("startBar")) {
        if (!intField(cmd, "startBar", startBarArg) || startBarArg < 0) {
          ok = false;
          error = "startBar must be >= 0";
          return true;
        }
      }
      int totalBars = computeSongTotalBarsUnlocked();
      int startBar = totalBars > 0
                         ? std::max(0, std::min(static_cast<int>(startBarArg), totalBars - 1))
                         : 0;
      songPlayheadBar_ = startBar;
      double startFrac = 0.0;
      if (cmd.has("startPos")) {
        double sp = cmd.getNumber("startPos", static_cast<double>(startBar));
        if (sp >= static_cast<double>(startBar) && sp < static_cast<double>(startBar + 1)) {
          startFrac = sp - static_cast<double>(startBar);
        }
      }
      songPlayheadPos_ = static_cast<double>(startBar) + startFrac;
      int idx = 0, stepId = song_.front().id, seqId = song_.front().sequence;
      double stepBpm = bpm_;
      resolveSongBarUnlocked(startBar, idx, stepId, seqId, stepBpm);
      int stepStartBarVal = 0;
      for (int i = 0; i < idx && i < static_cast<int>(song_.size()); ++i) {
        int eff = effectiveStepBarsUnlocked(song_[i]);
        stepStartBarVal += (eff > 0 ? eff : 4) * std::max(1, song_[i].repeats);
      }
      int intraSixteenths = std::max(0, (startBar - stepStartBarVal) * 16 +
                                            static_cast<int>(std::llround(startFrac * 16.0)));
      playing_ = true;
      songPlaying_ = true;
      songCurrentStepId_ = stepId;
      songSelectedStepId_ = stepId;
      lastPlaybackTrigger_ = "song";
      {
        loadSequenceUnlocked(seqId);
        // 0.3.70 Item 1 & 2: queue multi-bank mutes, settle on clock thread BEFORE
        // sending transport, skip redundant ProgramChange when seq is already loaded,
        // and emit exact SPP (0xF2 LSB MSB) + Continue (0xFB) for mid-step starts.
        int settleMs = applyDesiredStockMutesUnlocked();
        bool skipPc = (seqId > 0 && seqId == lastUnitSequenceId_);
        int startPulseInBar = std::max(0, std::min(95, static_cast<int>(std::llround(startFrac * 96.0))));
        pendingMuteSettleMs_ = settleMs;
        pendingStartPulseInBar_ = startPulseInBar;
        pendingStartSeqId_ = seqId;
        pendingStartSppSixteenths_ = intraSixteenths;
        pendingStartMidStep_ = (intraSixteenths > 0);
        pendingTransportStartOnClock_ = true;
        bool midiReady = (midi_ != nullptr);
        char sbuf[160];
        if (intraSixteenths > 0) {
          int sppClamped = intraSixteenths & 0x3FFF;
          std::snprintf(sbuf, sizeof(sbuf),
                        "seq=%d spp16=%d pulseInBar=%d settleMs=%d skippedPc=%d bytes=%sF2 %02X %02X FB",
                        seqId, intraSixteenths, startPulseInBar, settleMs, skipPc ? 1 : 0,
                        skipPc ? "" : "FC C0 .. ",
                        static_cast<unsigned>(sppClamped & 0x7F),
                        static_cast<unsigned>((sppClamped >> 7) & 0x7F));
        } else {
          std::snprintf(sbuf, sizeof(sbuf),
                        "seq=%d spp16=0 pulseInBar=%d settleMs=%d skippedPc=%d bytes=%sFA",
                        seqId, startPulseInBar, settleMs, skipPc ? 1 : 0,
                        skipPc ? "" : "FC C0 .. ");
        }
        if (midiReady) {
          applied = true;
          clockBpm_ = stepBpm > 0 ? stepBpm : bpm_;
          startClockUnlocked(true);
          reason = intraSixteenths > 0
              ? std::string("song playback started mid-step via mute-settle + ") +
                    (skipPc ? "SPP+Continue (PC skipped)" : "Stop+PC+40ms+SPP+Continue")
              : "song playback started via ALSA MIDI Program Change + Start/24 PPQN clock sequencer";
        } else {
          songClockActive_ = false;
          reason = std::string(kF17Reason) + " (MIDI backend unavailable)";
        }
        result = Json::makeObject();
        result.set("firstSequence", Json::makeNumber(seqId));
        result.set("startBar", Json::makeNumber(startBar));
        result.set("intraSeqSixteenths", Json::makeNumber(intraSixteenths));
        result.set("startPulseInBar", Json::makeNumber(startPulseInBar));
        result.set("muteSettleMs", Json::makeNumber(settleMs));
        result.set("skippedProgramChange", Json::makeBool(skipPc));
        result.set("midiStartDiag", Json::makeString(sbuf));
        result.set("midiProgramChangeSent", Json::makeBool(midiReady && !skipPc));
        result.set("midiSongPosSent", Json::makeBool(midiReady && intraSixteenths > 0));
        result.set("midiContinueSent", Json::makeBool(midiReady && intraSixteenths > 0));
        result.set("midiStartSent", Json::makeBool(midiReady && intraSixteenths == 0));
        result.set("chainSwitching",
                   Json::makeString(midiReady ? "alsa-midi-clock" : "model"));
      }
      // F19: song playback triggers the global click schedule.
      if (!result.isObject()) result = Json::makeObject();
      result.set("song", songToJsonUnlocked());
      if (metronomeOn_ && metronomeGlobal_ && metronomeOnSong_) {
        int bars = 0;
        for (const SongStep& step : song_) {
          int eff = effectiveStepBarsUnlocked(step);
          if (eff > 0) bars += eff * std::max(1, step.repeats);
        }
        result.set("metronomeSchedule",
                   scheduleToJson(buildMetronomeSchedule(
                       bpm_, bars, countInBars_)));
        result.set("metronomeNote",
                   Json::makeString("Global metronome schedule for song "
                                    "playback; click is monitor-only and "
                                    "stays out of recordings."));
      }
      hasResult = true;
    } else if (name == "duplicate_song_step") {
      int64_t stepId = 0;
      if (!intField(cmd, "songStepId", stepId) &&
          !intField(cmd, "stepId", stepId)) {
        ok = false;
        error = "songStepId required";
        return true;
      }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == stepId; });
      if (it == song_.end()) {
        ok = false;
        error = "unknown song step";
        return true;
      }
      if (song_.size() >= 256) {
        ok = false;
        error = "song chain limit reached (256 steps)";
        return true;
      }
      SongStep copy = *it;
      copy.id = nextSongStepId_++;
      auto insertPos = it + 1;
      song_.insert(insertPos, copy);
      songSelectedStepId_ = copy.id;
      result = Json::makeObject();
      result.set("songStepId", Json::makeNumber(copy.id));
      hasResult = true;
    } else if (name == "set_song_chain") {
      const Json* steps = cmd.find("steps");
      if (!steps || !steps->isArray() || steps->arr.size() > 256) {
        ok = false;
        error = "steps array (max 256) required";
        return true;
      }
      std::vector<SongStep> next;
      for (const Json& sj : steps->arr) {
        SongStep step;
        int64_t v = 0;
        if (sj.isNumber()) {
          step.sequence = static_cast<int>(sj.number);
        } else if (sj.isObject() && intField(sj, "sequence", v)) {
          step.sequence = static_cast<int>(v);
          if (sj.has("repeats")) {
            if (!intField(sj, "repeats", v) || v < 1 || v > 64) {
              ok = false;
              error = "repeats must be 1-64";
              return true;
            }
            step.repeats = static_cast<int>(v);
          }
          if (!songStepExtras(sj, step, error)) { ok = false; return true; }
          if (const Json* cpm = sj.find("cellPartMutes"); cpm && cpm->isArray()) {
            for (const Json& elem : cpm->arr) {
              if (elem.isString() && !elem.str.empty() &&
                  std::find(step.cellPartMutes.begin(), step.cellPartMutes.end(), elem.str) == step.cellPartMutes.end()) {
                step.cellPartMutes.push_back(elem.str);
              }
            }
            std::sort(step.cellPartMutes.begin(), step.cellPartMutes.end());
          }
          if (const Json* cpc = sj.find("cellPartColors"); cpc && cpc->isObject()) {
            for (const auto& kv : cpc->obj) {
              if (kv.second.isString() && !kv.second.str.empty())
                step.cellPartColors[kv.first] = kv.second.str;
            }
          }
        } else {
          ok = false;
          error = "each song step needs a sequence id";
          return true;
        }
        if (!findSequence(step.sequence)) {
          ok = false;
          error = "unknown sequence id in song chain";
          return true;
        }
        int64_t wantedId = 0;
        if (sj.isObject() && intField(sj, "id", wantedId) && wantedId >= 1) {
          step.id = static_cast<int>(wantedId);
          if (step.id >= nextSongStepId_) nextSongStepId_ = step.id + 1;
        } else {
          step.id = nextSongStepId_++;
        }
        next.push_back(step);
      }
      song_ = std::move(next);
      if (cmd.has("loopEnabled")) songLoopEnabled_ = cmd.getBool("loopEnabled", songLoopEnabled_);
      int64_t lv = 0;
      if (cmd.has("braceStartBar") && intField(cmd, "braceStartBar", lv) && lv >= 0)
        songBraceStartBar_ = static_cast<int>(lv);
      if (cmd.has("braceLengthBars") && intField(cmd, "braceLengthBars", lv) && lv >= 0)
        songBraceLengthBars_ = static_cast<int>(lv);
      if (cmd.has("playheadBar") && intField(cmd, "playheadBar", lv) && lv >= 0) {
        songPlayheadBar_ = static_cast<int>(lv);
        songPlayheadPos_ = static_cast<double>(songPlayheadBar_);
      }
      if (cmd.has("selected") && intField(cmd, "selected", lv) && lv >= 0)
        songSelectedStepId_ = static_cast<int>(lv);
    } else if (name == "add_song_step") {
      int64_t seqId = 0, repeats = 1;
      if (!intField(cmd, "sequence", seqId) ||
          !findSequence(static_cast<int>(seqId))) {
        ok = false;
        error = "unknown sequence id";
        return true;
      }
      if (cmd.has("repeats") &&
          (!intField(cmd, "repeats", repeats) || repeats < 1 ||
           repeats > 64)) {
        ok = false;
        error = "repeats must be 1-64";
        return true;
      }
      if (song_.size() >= 256) {
        ok = false;
        error = "song chain limit reached (256 steps)";
        return true;
      }
      SongStep step;
      step.id = nextSongStepId_++;
      step.sequence = static_cast<int>(seqId);
      step.repeats = static_cast<int>(repeats);
      if (!songStepExtras(cmd, step, error)) { ok = false; return true; }
      int64_t at = static_cast<int64_t>(song_.size());
      if (cmd.has("index")) {
        if (!intField(cmd, "index", at) || at < 0 ||
            at > static_cast<int64_t>(song_.size())) {
          ok = false;
          error = "index out of range";
          return true;
        }
      }
      pushSongUndoSnapshotUnlocked();
      song_.insert(song_.begin() + static_cast<long>(at), step);
      songSelectedStepId_ = step.id;
      result = Json::makeObject();
      result.set("songStepId", Json::makeNumber(step.id));
      hasResult = true;
    } else if (name == "remove_song_step") {
      int64_t stepId = 0;
      if (!intField(cmd, "songStepId", stepId) &&
          !intField(cmd, "stepId", stepId) &&
          !intField(cmd, "index", stepId)) {
        ok = false;
        error = "songStepId required";
        return true;
      }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == stepId; });
      if (it == song_.end() && cmd.has("index") && stepId >= 0 &&
          stepId < static_cast<int64_t>(song_.size()))
        it = song_.begin() + static_cast<long>(stepId);
      if (it == song_.end()) {
        ok = false;
        error = "unknown song step";
        return true;
      }
      pushSongUndoSnapshotUnlocked();
      size_t erasedIdx = static_cast<size_t>(it - song_.begin());
      int erasedId = it->id;
      song_.erase(it);
      if (songSelectedStepId_ == erasedId) {
        if (song_.empty()) {
          songSelectedStepId_ = 0;
        } else {
          size_t nearest = std::min(erasedIdx, song_.size() - 1);
          songSelectedStepId_ = song_[nearest].id;
        }
      }
    } else if (name == "move_song_step") {
      int64_t stepId = 0, toIndex = -1;
      if ((!intField(cmd, "songStepId", stepId) &&
           !intField(cmd, "stepId", stepId)) ||
          !intField(cmd, "toIndex", toIndex) || toIndex < 0 ||
          toIndex >= static_cast<int64_t>(song_.size())) {
        ok = false;
        error = "songStepId and in-range toIndex required";
        return true;
      }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == stepId; });
      if (it == song_.end()) {
        ok = false;
        error = "unknown song step";
        return true;
      }
      pushSongUndoSnapshotUnlocked();
      SongStep moved = *it;
      song_.erase(it);
      song_.insert(song_.begin() + static_cast<long>(toIndex), moved);
    } else {  // update_song_step
      int64_t stepId = 0;
      if (!intField(cmd, "songStepId", stepId) &&
          !intField(cmd, "stepId", stepId)) {
        ok = false;
        error = "songStepId required";
        return true;
      }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == stepId; });
      if (it == song_.end()) {
        ok = false;
        error = "unknown song step";
        return true;
      }
      SongStep& step = *it;
      int64_t v = 0;
      // Validate sequence before mutating repeats, so a rejected
      // command changes nothing.
      int64_t newSequence = step.sequence;
      if (cmd.has("sequence")) {
        if (!intField(cmd, "sequence", v) || !findSequence(static_cast<int>(v))) {
          ok = false;
          error = "unknown sequence id";
          return true;
        }
        newSequence = v;
      }
      if (cmd.has("repeats")) {
        if (!intField(cmd, "repeats", v) || v < 1 || v > 64) {
          ok = false;
          error = "repeats must be 1-64";
          return true;
        }
        step.repeats = static_cast<int>(v);
      }
      step.sequence = static_cast<int>(newSequence);
      if (cmd.has("toggleCellMuteTrack")) {
        if (!intField(cmd, "toggleCellMuteTrack", v) || v < 1 || v > kMaxTracks) {
          ok = false;
          error = "toggleCellMuteTrack must be 1-64";
          return true;
        }
        int tid = static_cast<int>(v);
        auto cmIt = std::find(step.cellMutes.begin(), step.cellMutes.end(), tid);
        if (cmIt != step.cellMutes.end()) {
          step.cellMutes.erase(cmIt);
        } else {
          step.cellMutes.push_back(tid);
          std::sort(step.cellMutes.begin(), step.cellMutes.end());
        }
      }
      if (!songStepExtras(cmd, step, error)) { ok = false; return true; }
      songSelectedStepId_ = static_cast<int>(stepId);
      applyDesiredStockMutesUnlocked();
    }
    modelUpdated = true;
    if (!hasResult) {
      result = Json::makeObject();
      hasResult = true;
    }
    if (!result.has("song")) result.set("song", songToJsonUnlocked());
    return true;
  }
  if (name == "get_mutes" || name == "set_mutes" ||
      name == "clear_mutes") {
    reason = kF18Reason;
    if (name == "set_mutes") {
      const Json* mutes = cmd.find("mutes");
      const Json* solos = cmd.find("solo");
      if (!mutes && !solos) {
        ok = false;
        error = "mutes object (track id -> boolean) required";
        return true;
      }
      // Validate all before changing any.
      auto validate = [&](const Json* map, const char* what) -> bool {
        if (!map) return true;
        if (!map->isObject()) {
          ok = false;
          error = std::string(what) +
                  " object (track id -> boolean) required";
          return false;
        }
        for (const auto& kv : map->obj) {
          int trackId = 0;
          try {
            trackId = std::stoi(kv.first);
          } catch (...) {
            ok = false;
            error = std::string(what) + " keys must be track ids";
            return false;
          }
          if (!findTrack(trackId) || !kv.second.isBool()) {
            ok = false;
            error = std::string(what) +
                    " must map known track ids to booleans";
            return false;
          }
        }
        return true;
      };
      if (!validate(mutes, "mutes") || !validate(solos, "solo"))
        return true;
      if (mutes)
        for (const auto& kv : mutes->obj) {
          int tid = std::stoi(kv.first);
          findTrack(tid)->mute = kv.second.boolean;
          auto it = std::find(wholeTrackMutes_.begin(), wholeTrackMutes_.end(), tid);
          if (kv.second.boolean && it == wholeTrackMutes_.end()) { wholeTrackMutes_.push_back(tid); std::sort(wholeTrackMutes_.begin(), wholeTrackMutes_.end()); }
          if (!kv.second.boolean && it != wholeTrackMutes_.end()) wholeTrackMutes_.erase(it);
        }
      if (solos)
        for (const auto& kv : solos->obj)
          findTrack(std::stoi(kv.first))->solo = kv.second.boolean;
      syncCurrentSequenceUnlocked();
      if (mutes) { applyDesiredStockMutesUnlocked(); applied = true; reason = "stock mute trigger sent to helper"; }
      modelUpdated = true;
    } else if (name == "clear_mutes") {
      for (TrackState& t : tracks_) {
        t.mute = false;
        t.solo = false;
      }
      wholeTrackMutes_.clear();
      syncCurrentSequenceUnlocked();
      applyDesiredStockMutesUnlocked(); applied = true; reason = "stock mute trigger sent to helper";
      modelUpdated = true;
    }
    result = Json::makeObject();
    Json mutes = Json::makeObject();
    Json solos = Json::makeObject();
    for (const TrackState& t : tracks_) {
      mutes.set(std::to_string(t.id), Json::makeBool(t.mute));
      solos.set(std::to_string(t.id), Json::makeBool(t.solo));
    }
    result.set("sequence", Json::makeNumber(sequence_));
    result.set("storedPerSequence", Json::makeBool(true));
    result.set("queueTiming",
               Json::makeString("at-sequence-switch"));
    result.set("queueTimingNote",
               Json::makeString("Model queue timing: mutes and solos "
                                "commit when the sequence switch loads "
                                "in the shared model; stock queue "
                                "timing unmeasured."));
    result.set("mutes", mutes);
    result.set("solo", solos);
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- F19
  if (name == "get_metronome_schedule") {
    reason = kF19Reason;
    int64_t bars = sequenceBars_, countIn = countInBars_;
    double bpm = bpm_;
    if (cmd.has("bars") &&
        (!intField(cmd, "bars", bars) || bars < 0 || bars > 256)) {
      ok = false;
      error = "bars must be 0-256";
      return true;
    }
    if (cmd.has("countInBars") &&
        (!intField(cmd, "countInBars", countIn) || countIn < 0 ||
         countIn > 2)) {
      ok = false;
      error = "countInBars must be 0-2";
      return true;
    }
    if (cmd.has("bpm") &&
        (!finiteNumber(cmd, "bpm", bpm) || bpm < 20 || bpm > 300)) {
      ok = false;
      error = "bpm must be 20-300";
      return true;
    }
    std::string trigger = cmd.getString("trigger", "sequence");
    result = Json::makeObject();
    result.set("trigger", Json::makeString(trigger));
    result.set("bpm", Json::makeNumber(bpm));
    result.set("bars", Json::makeNumber(static_cast<double>(bars)));
    result.set("countInBars", Json::makeNumber(static_cast<double>(countIn)));
    result.set("oddBeatSound", Json::makeString("kick"));
    result.set("evenBeatSound", Json::makeString("snare"));
    result.set("routing", Json::makeString(metronomeRouting_));
    result.set("excludeFromRecordings",
               Json::makeBool(metronomeExcludeFromRecordings_));
    result.set("recordingNote",
               Json::makeString("Click is monitor-only and must stay out "
                                "of USB/line recordings."));
    result.set("schedule", scheduleToJson(buildMetronomeSchedule(
                               bpm, static_cast<int>(bars),
                               static_cast<int>(countIn))));
    hasResult = true;
    return true;
  }

  // ---------------------------------------------------------- F23
  if (name == "get_automation" || name == "add_automation_point" ||
      name == "preview_automation_erase" ||
      name == "erase_automation" || name == "clear_automation") {
    reason = kF23Reason;
    TrackState* t = nullptr;
    if (!trackArg(t)) {
      ok = false;
      return true;
    }
    std::string param = cmd.getString("param", "");
    if (name == "add_automation_point") {
      int64_t tick = 0;
      double value = 0;
      if (param.empty() || param.size() > 64) {
        ok = false;
        error = "param required (1-64 chars)";
        return true;
      }
      if (!tickField(cmd, "tick", "step", tick) || tick < 0 ||
          tick >= totalTicks) {
        ok = false;
        error = "tick/step outside sequence";
        return true;
      }
      if (!finiteNumber(cmd, "value", value) || value < 0 || value > 1) {
        ok = false;
        error = "value must be 0-1";
        return true;
      }
      AutomationPoint point;
      point.id = nextAutomationId_++;
      point.param = param;
      // G6: parameter name/type/owner fields. Fail-closed defaults:
      // empty name = param lane; type/owner unknown until mapped.
      point.name = cmd.getString("name", "");
      if (point.name.size() > 64) {
        ok = false;
        error = "name must be at most 64 chars";
        return true;
      }
      if (point.name.empty()) point.name = param;
      point.type = cmd.getString("type", "unknown");
      if (point.type.size() > 64) {
        ok = false;
        error = "type must be at most 64 chars";
        return true;
      }
      point.owner = cmd.getString("owner", "unknown");
      if (point.owner.size() > 64) {
        ok = false;
        error = "owner must be at most 64 chars";
        return true;
      }
      point.tick = tick;
      point.value = value;
      t->automation.push_back(point);
      std::sort(t->automation.begin(), t->automation.end(),
                [](const AutomationPoint& a, const AutomationPoint& b) {
                  return a.tick < b.tick || (a.tick == b.tick && a.id < b.id);
                });
      modelUpdated = true;
      result = Json::makeObject();
      result.set("automationId", Json::makeNumber(point.id));
      hasResult = true;
    } else if (name == "preview_automation_erase" ||
               name == "erase_automation" || name == "clear_automation") {
      const bool preview = name == "preview_automation_erase";
      if (name == "erase_automation" && param.empty()) { ok=false; error="erase_automation requires param lane; refusing to guess lane"; return true; }
      if (!preview && !needConfirm()) return true;
      if (!preview) snapshotTrack(t, name);
      int64_t start = 0, end = totalTicks;
      if (name != "clear_automation" && !rangeArg(start, end)) {
        ok = false;
        return true;
      }
      size_t before = t->automation.size();
      if (preview) {
        size_t would = 0;
        for (const AutomationPoint& pt : t->automation)
          if (pt.tick >= start && pt.tick < end &&
              (param.empty() || pt.param == param)) ++would;
        result = Json::makeObject();
        result.set("track", Json::makeNumber(t->id));
        result.set("param", Json::makeString(param));
        result.set("preview", Json::makeBool(true));
        result.set("pointsWouldErase", Json::makeNumber(static_cast<double>(would)));
        result.set("pointsRemaining", Json::makeNumber(static_cast<double>(before)));
        hasResult = true;
        // fall through to points list below without mutating
      } else {
      t->automation.erase(
          std::remove_if(t->automation.begin(), t->automation.end(),
                         [&](const AutomationPoint& p) {
                           bool inRange =
                               name == "clear_automation" ||
                               (p.tick >= start && p.tick < end);
                           bool paramMatch =
                               param.empty() || p.param == param;
                           return inRange && paramMatch;
                         }),
          t->automation.end());
      modelUpdated = true;
      result = Json::makeObject();
      result.set("track", Json::makeNumber(t->id));
      result.set("param", Json::makeString(param));
      result.set("pointsErased",
                 Json::makeNumber(static_cast<double>(before -
                                                      t->automation.size())));
      result.set("pointsRemaining",
                 Json::makeNumber(static_cast<double>(t->automation.size())));
      hasResult = true;
      }
    }
    if (!hasResult) {
      result = Json::makeObject();
      hasResult = true;
    }
    Json points = Json::makeArray();
    for (const AutomationPoint& p : t->automation) {
      if (!param.empty() && p.param != param) continue;
      Json j = Json::makeObject();
      j.set("id", Json::makeNumber(p.id));
      j.set("param", Json::makeString(p.param));
      j.set("name", Json::makeString(p.name.empty() ? p.param : p.name));
      j.set("type", Json::makeString(p.type));
      j.set("owner", Json::makeString(p.owner));
      j.set("tick", Json::makeNumber(static_cast<double>(p.tick)));
      j.set("step", Json::makeNumber(static_cast<double>(p.tick /
                                                         kTicksPerStep)));
      j.set("value", Json::makeNumber(p.value));
      points.arr.push_back(j);
    }
    result.set("track", Json::makeNumber(t->id));
    result.set("points", points);
    // G6: honest model fields. Thinning is not implemented (false);
    // the count-in gate behaviour is not measured.
    if (result.isObject()) {
      result.set("thinningSupported", Json::makeBool(false));
      result.set("countInGate", Json::makeString("unknown"));
    }
    return true;
  }

  if (name == "select_project_track" || name == "select_song_part" ||
      name == "set_part_mute" || name == "set_part_solo" ||
      name == "set_part_color" || name == "set_cell_part_mute" ||
      name == "set_cell_part_color" || name == "set_row_label_mode" ||
      name == "set_part_volume") {
    reason = kF17Reason;
    if (name == "set_part_volume") {
      // Decision 2 (hardware proven 22 Dec 2026):
      // Patch ONLY data.tracks[trackIndex].program.drum.instruments[padIdx].mixable.volume (0.0-1.0).
      int64_t ti = selectedProjectTrackIdx_;
      int64_t padIdx = -1;
      std::string pk = cmd.getString("partKey", "");
      if (!pk.empty()) {
        size_t c1 = pk.find(':');
        size_t c2 = (c1 != std::string::npos) ? pk.find(':', c1 + 1) : std::string::npos;
        if (c1 != std::string::npos && c2 != std::string::npos) {
          ti = std::atoi(pk.substr(0, c1).c_str());
          std::string bankStr = pk.substr(c1 + 1, c2 - c1 - 1);
          int padNum = std::atoi(pk.substr(c2 + 1).c_str());
          if (!bankStr.empty() && bankStr[0] >= 'A' && bankStr[0] <= 'H' && padNum >= 1 && padNum <= 16) {
            padIdx = (bankStr[0] - 'A') * 16 + (padNum - 1);
          }
        }
      }
      int64_t cmdTi = 0, cmdPad = 0;
      if (intField(cmd, "trackIndex", cmdTi)) ti = cmdTi;
      if (intField(cmd, "padIdx", cmdPad)) padIdx = cmdPad;
      double vol = 0.0;
      if (!finiteNumber(cmd, "volume", vol) || vol < 0.0 || vol > 1.0) {
        ok = false; error = "volume must be 0.0-1.0"; return true;
      }
      if (padIdx < 0 || padIdx > 127) {
        ok = false; error = "valid padIdx (0-127) or partKey required"; return true;
      }
      if (loadedProjectPath_.empty()) {
        ok = false; error = "no project loaded"; return true;
      }
      if (isReadOnlyDemoProjectUnlocked(loadedProjectPath_) ||
          !isProjectFolderWritableUnlocked(loadedProjectPath_)) {
        ok = false; error = "project file is read-only; cannot patch mixable.volume"; return true;
      }
      std::string backupPath, patchErr;
      if (!patchXpjMixableVolume(loadedProjectPath_, static_cast<int>(ti),
                                 static_cast<int>(padIdx), vol, backupPath, patchErr)) {
        ok = false; error = "mixable.volume patch failed: " + patchErr; return true;
      }
      for (auto& mt : musicalTracks_) {
        if (mt.trackIndex == ti) {
          mt.volumeForPad[static_cast<int>(padIdx)] = vol;
          break;
        }
      }
      applied = true;
      modelUpdated = true;
      result = Json::makeObject();
      result.set("trackIndex", Json::makeNumber(static_cast<double>(ti)));
      result.set("padIdx", Json::makeNumber(static_cast<double>(padIdx)));
      result.set("volume", Json::makeNumber(vol));
      result.set("backupPath", Json::makeString(backupPath));
      result.set("filePatched", Json::makeBool(true));
      result.set("unitReloaded", Json::makeBool(false));
      result.set("reloaded", Json::makeBool(false));
      result.set("warning", Json::makeString("Project file updated; reload interrupts playback and discards unsaved stock edits"));
      hasResult = true;
      return true;
    }
    reason = kF17Reason;
    if (name == "select_project_track") {
      int64_t ti = 0;
      if (!intField(cmd, "trackIndex", ti) || ti < 0) {
        ok = false; error = "trackIndex >= 0 required"; return true;
      }
      selectedProjectTrackIdx_ = static_cast<int>(ti);
      modelUpdated = true;
    } else if (name == "select_song_part") {
      selectedPartKey_ = cmd.getString("partKey", "");
      modelUpdated = true;
    } else if (name == "set_row_label_mode") {
      std::string mode = cmd.getString("mode", "B");
      if (mode != "A" && mode != "B") {
        ok = false; error = "mode must be A or B"; return true;
      }
      rowLabelMode_ = mode;
      markSongDirtyUnlocked("set_row_label_mode");
      modelUpdated = true;
    } else if (name == "set_part_mute") {
      std::string pk = cmd.getString("partKey", "");
      if (pk.empty()) { ok = false; error = "partKey required"; return true; }
      bool muted = cmd.getBool("muted", true);
      auto it = std::find(partMutes_.begin(), partMutes_.end(), pk);
      if (muted && it == partMutes_.end()) { partMutes_.push_back(pk); std::sort(partMutes_.begin(), partMutes_.end()); }
      else if (!muted && it != partMutes_.end()) partMutes_.erase(it);
      markSongDirtyUnlocked("set_part_mute");
      applyDesiredStockMutesUnlocked();
      modelUpdated = true;
    } else if (name == "set_part_solo") {
      std::string pk = cmd.getString("partKey", "");
      if (pk.empty()) { ok = false; error = "partKey required"; return true; }
      bool soloed = cmd.getBool("soloed", true);
      auto it = std::find(partSolos_.begin(), partSolos_.end(), pk);
      if (soloed) {
        if (it == partSolos_.end()) { partSolos_.push_back(pk); std::sort(partSolos_.begin(), partSolos_.end()); }
        // Locked owner decision (Items 1-4): turning Solo on clears that row's Mute.
        auto mit = std::find(partMutes_.begin(), partMutes_.end(), pk);
        if (mit != partMutes_.end()) partMutes_.erase(mit);
      } else if (it != partSolos_.end()) {
        partSolos_.erase(it);
      }
      markSongDirtyUnlocked("set_part_solo");
      applyDesiredStockMutesUnlocked();
      modelUpdated = true;
    } else if (name == "set_part_color") {
      std::string pk = cmd.getString("partKey", "");
      std::string col = cmd.getString("color", "");
      if (pk.empty()) { ok = false; error = "partKey required"; return true; }
      if (col.empty()) partColors_.erase(pk);
      else partColors_[pk] = col;
      markSongDirtyUnlocked("set_part_color");
      modelUpdated = true;
    } else if (name == "set_cell_part_mute" || name == "set_cell_part_color") {
      int64_t sid = 0;
      if (!intField(cmd, "songStepId", sid) && !intField(cmd, "stepId", sid)) {
        ok = false; error = "songStepId required"; return true;
      }
      std::string pk = cmd.getString("partKey", "");
      if (pk.empty()) { ok = false; error = "partKey required"; return true; }
      auto it = std::find_if(song_.begin(), song_.end(),
                             [&](const SongStep& s) { return s.id == sid; });
      if (it == song_.end()) { ok = false; error = "unknown song step"; return true; }
      if (name == "set_cell_part_mute") {
        bool muted = cmd.getBool("muted", true);
        auto mit = std::find(it->cellPartMutes.begin(), it->cellPartMutes.end(), pk);
        if (muted && mit == it->cellPartMutes.end()) {
          it->cellPartMutes.push_back(pk);
          std::sort(it->cellPartMutes.begin(), it->cellPartMutes.end());
        } else if (!muted && mit != it->cellPartMutes.end()) {
          it->cellPartMutes.erase(mit);
        }
        applyDesiredStockMutesUnlocked();
      } else {
        std::string col = cmd.getString("color", "");
        if (col.empty()) it->cellPartColors.erase(pk);
        else it->cellPartColors[pk] = col;
      }
      markSongDirtyUnlocked(name);
      modelUpdated = true;
    }
    result = Json::makeObject();
    result.set("song", songToJsonUnlocked());
    hasResult = true;
    return true;
  }

  return false;  // not a Phase 3 / page command
}

}  // namespace wingman
