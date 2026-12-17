// WingmanQOL Phase 3 model + shared page state.
// F04 Track View selection/loop/fades, F05 rec quantize/humanize/
// spread, F17 sequences/song, F18 per-sequence mutes, F19 global
// metronome + count-in schedule, F23 erasing automation.
// Everything is model-only: stock dispatch stays applied:false with
// a precise per-feature unpinned reason until hardware evidence pins
// the matching hook. No stock addresses anywhere.
#include "wingman/wingman.hpp"
#include "wingman/helper.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace wingman {
namespace {

const char* kPageReason =
    "page model only: companion page updated in the shared model; "
    "MPC screen page dispatch hook unpinned, no hardware evidence "
    "yet; not applied to unit";
const char* kPageInputReason =
    "page model only: unit page recorded in the shared model and the "
    "companion follows it; MPC button/input hook unpinned, no "
    "hardware evidence yet; not applied to unit";
const char* kF04Reason =
    "F04 model only: stock Track View selection/loop/fade dispatch "
    "hook unpinned, no hardware evidence yet; not applied to unit";
const char* kF05Reason =
    "F05 model only: stock sequence/step dispatch hook unpinned, no "
    "hardware evidence yet; not applied to unit";
const char* kF17Reason =
    "F17 model only: stock sequence/song dispatch hook unpinned, no "
    "hardware evidence yet; not applied to unit";
const char* kF18Reason =
    "F18 model only: stock mute dispatch hook unpinned, no hardware "
    "evidence yet; not applied to unit";
const char* kF19Reason =
    "F19 model only: stock metronome/click dispatch hook unpinned, "
    "no hardware evidence yet; click schedule is model data and is "
    "monitor-only, kept out of recordings; not applied to unit";
const char* kF23Reason =
    "F23 model only: stock automation dispatch hook unpinned, no "
    "hardware evidence yet; not applied to unit";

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
  return {"tracks",   "step-edit", "sample",  "chop",
          "mixer",    "browser",   "tuner-key", "metronome",
          "routing",  "mirror",    "phase3", "settings"};
}
bool isCompanionPage(const std::string& page) {
  for (const std::string& p : companionPages())
    if (p == page) return true;
  return false;
}
std::string companionPageLabel(const std::string& page) {
  if (page == "tracks") return "Tracks";
  if (page == "step-edit") return "Sequence";
  if (page == "phase3") return "Phase 3";
  if (page == "sample") return "Sample";
  if (page == "chop") return "Chop";
  if (page == "mixer") return "Mixer";
  if (page == "browser") return "Browser";
  if (page == "tuner-key") return "Tuner/Key";
  if (page == "metronome") return "Metronome";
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
  page.set("companionPage", Json::makeString(companionPage_));
  page.set("mpcPage", Json::makeString(mpcPage_));
  page.set("page", Json::makeString(companionPage_));
  page.set("companionLabel",
           Json::makeString(companionPageLabel(companionPage_)));
  page.set("mpcLabel", Json::makeString(companionPageLabel(mpcPage_)));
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
    j.set("current", Json::makeBool(seq.id == sequence_));
    Json mutes = Json::makeObject();
    for (const auto& kv : seq.mutes)
      mutes.set(std::to_string(kv.first), Json::makeBool(kv.second));
    j.set("mutes", mutes);
    Json solos = Json::makeObject();
    for (const auto& kv : seq.solos)
      solos.set(std::to_string(kv.first), Json::makeBool(kv.second));
    j.set("solos", solos);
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
    j.set("name", Json::makeString(seq ? seq->name : ""));
    j.set("bars", Json::makeNumber(seq ? seq->bars : 0));
    j.set("repeats", Json::makeNumber(step.repeats));
    j.set("hold", Json::makeBool(step.hold));
    j.set("tempoBpm", Json::makeNumber(step.tempoBpm));
    j.set("mode", Json::makeString(step.mode == "once" ? "once" : "loop"));
    if (songPlaying_ && step.id == songCurrentStepId_) {
      currentId = step.id;
      if (i + 1 < song_.size()) nextId = song_[i + 1].id;
    }
    if (seq) totalBars += seq->bars * step.repeats;
    steps.arr.push_back(j);
  }
  song.set("steps", steps);
  song.set("totalBars", Json::makeNumber(totalBars));
  song.set("playing", Json::makeBool(songPlaying_));
  song.set("current", Json::makeNumber(currentId));
  song.set("next", Json::makeNumber(nextId));
  song.set("selected", Json::makeNumber(songSelectedStepId_));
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
    auto it = target->mutes.find(t.id);
    t.mute = it != target->mutes.end() ? it->second : false;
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
  out.set("sequences", sequencesToJsonUnlocked());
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
    if (!arr->isArray() || arr->arr.empty() || arr->arr.size() > 128)
      return fail("phase3.sequences must be an array of 1-128 sequences");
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
  if (const Json* songJson = phase3.find("song")) {
    const Json* steps =
        songJson->isObject() ? songJson->find("steps") : nullptr;
    if (!steps || !steps->isArray() || steps->arr.size() > 256)
      return fail("phase3.song.steps must be an array of at most 256 steps");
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
      "nextSequenceId", "nextSongStepId", "nextAutomationId"};
  for (const auto& kv : phase3.obj) {
    bool known = false;
    for (const char* k : kKnown)
      if (kv.first == k) known = true;
    if (!known) unknown.set(kv.first, kv.second);
  }

  std::lock_guard<std::mutex> lock(mutex_);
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
  nextSequenceId_ = maxSeqId + 1;
  nextSongStepId_ = maxSongId + 1;
  int64_t v = 0;
  if (intField(phase3, "nextAutomationId", v) && v >= 1)
    nextAutomationId_ = static_cast<int>(v);
  phase3Unknown_ = std::move(unknown);
  return true;
}

// ------------------------------------------------------------ commands
bool StateModel::applyPhase3Command(const Json& cmd, const std::string& name,
                                    bool& ok, bool& applied,
                                    bool& modelUpdated, std::string& reason,
                                    std::string& error, std::string& warning,
                                    Json& result, bool& hasResult) {
  (void)warning;
  applied = false;  // stock-facing Phase 3 / page sync: never applied yet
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
    reason = "0.3.26 snapshot undo in shared model; unit route unproven, applied:false";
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
  // 0.3.29: helper popup-read opt-in route (default off until hardware proof), fail-closed. The
  // helper publishes "<epoch-ms> <popup> helper-committed-popup"
  // to /tmp/wingman-committed-popup from its read-only route
  // (claimed popups only). Following is hardware-unproven
  // until Mirror + API agree per claimed popup, so this stays
  // applied:false and popupRouteProven:false; a stale,
  // malformed or unclaimed publication maps to unknown.
  // set_committed_popup remains the model test route.
  if (name == "set_committed_popup" || name == "get_committed_popup") {
    reason = "0.3.31 helper popup-read opt-in route (default off until hardware proof) fail-closed; hardware following unproven, applied:false";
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
          committedPopup_ = mapCommittedPopup(popup);
          committedPopupSource_ = "helper-committed-popup";
          committedPopupPublishedMs_ = published;
        } else {
          committedPopup_ = "unknown";
          committedPopupSource_ = "helper-committed-popup";
          committedPopupPublishedMs_ = published;
        }
      }
    }
    result = pageToJsonUnlocked(); hasResult = true; return true;
  }
  if (name == "clear_selection_loop") {
    reason = kF04Reason;
    selectionRange_.loopEnabled = false; modelUpdated = true;
    result = trackViewToJsonUnlocked(); hasResult = true; return true;
  }

  // ---------------------------------------------------------- status (0.3.25)
  if (name == "phase3_status") {
    reason = "Phase 3 items 1-8 status: proven routes and model-only "
             "routes named honestly; nothing sent to the unit";
    auto item = [](int n, const char* title, const char* status,
                   bool appliedRoute, const char* route,
                   const char* nextProof) {
      Json j = Json::makeObject();
      j.set("item", Json::makeNumber(n));
      j.set("title", Json::makeString(title));
      j.set("status", Json::makeString(status));
      j.set("appliedRoute", Json::makeBool(appliedRoute));
      j.set("route", Json::makeString(route));
      j.set("nextProof", Json::makeString(nextProof));
      return j;
    };
    Json items = Json::makeArray();
    items.arr.push_back(item(1, "Track View selection/loop/fades",
        "model-only", false,
        "selection, loop, fades and dry-run preview in shared model",
        "throwaway project: unit selection/loop/fades survive save/reload"));
    items.arr.push_back(item(2, "Rec Quantize/Humanize/Spread",
        "model-only", false,
        "deterministic transforms with dry-run preview in shared model",
        "throwaway sequences: recorded notes change on unit"));
    items.arr.push_back(item(3, "Sequences and Song",
        "partial-route", true,
        "sequence select and song start via stock MIDI Program Change "
        "+ Start/clock when MIDI route is ready; chain edits model-only",
        "song chain switches sequences in order on unit"));
    items.arr.push_back(item(4, "Mutes per sequence",
        "model-only", false,
        "mutes stored per sequence and recalled in shared model",
        "unit mute state recalls per sequence"));
    items.arr.push_back(item(5, "Metronome and count-in",
        "model-only", false,
        "click schedule model plus browser preview; no unit click claimed",
        "unit click at BPM, count-in, absent from recordings"));
    items.arr.push_back(item(6, "Erasing automation",
        "model-only", false,
        "range/param erase with preview count and confirm gate in model; "
        "stock hold-ERASE lane clear unchanged",
        "throwaway project: unit automation erased in range only"));
    items.arr.push_back(item(7, "Page following",
        "partial-route", false,
        "companion Sample/Sequence pages send measured SAMPLE/SEQ; "
        "Kramer hardware-proved Sample and Sequence screens follow; "
        "0.3.31 helper popup-read opt-in only (default off after "
        "0.3.28 startup crash) for Time Correct/Project Save/"
        "Sample Save only, fail-closed unknown, hardware unproven",
        "claimed popup open/cancel: fresh Mirror frame + API agreement each"));
    items.arr.push_back(item(8, "PAD BANK plus pad bank choice",
        "partial-route", false,
        "PAD BANK measured ch1 note 35; stock held PAD BANK + pads 1-8 jumps A-H, "
        "bank commits on pad press; synthetic hold + device-led indicator built, verify pending",
        "companion hold PAD BANK, tap pad 5, bank E + indicator match, disconnect watchdog"));
    result = Json::makeObject();
    result.set("items", items);
    result.set("rebootB2", Json::makeString("disabled in code, held until after all phases"));
    hasResult = true;
    return true;
  }

  if (name == "phase3_confirm" || name == "phase3_confirm_all") {
    struct Confirm { const char* title; const char* status; const char* automated; const char* manual; const char* pass; const char* fail; const char* unknown; const char* safety; };
    static const Confirm confirms[8] = {
      {"Track View selection/loop/fades","model-only","Synthetic transport timing, Mirror, project compare before/after save/reload, audio wrap/fade level where recording route is available.","Throwaway screen names, loop wrap heard, volume then filter fade smooth, probability-zero note visible and silent.","Throwaway loop wraps at chosen range, fade heard without jump/click, saved/reloaded state matches claim.","Wrap/fade/probability differs, save loses claimed state, or screen does not match.","Parameter identity/range, runtime loop write survival, or audio evidence missing.","Throwaway duplicated sequence/project only; stop playback before edits; never save over real project."},
      {"Rec Quantize/Humanize/Spread","model-only transforms; stock quantize/Time Correct real","Project tick compare, synthetic pads/transport, RT Swing audio offset, undo project compare.","Screen swing/RT values, pad lights first-after-All, undo feel, recorded feel after RT off.","Known off-grid starts move as claimed, lengths/automation preserved, undo restores, RT changes playback not stored ticks.","Starts/lengths/automation move wrongly, undo differs, or RT rewrites ticks.","Swing display mapping, event scope, collisions, or tick evidence missing.","Throwaway sequence only; no real recording; strength/Humanize/Spread not claimed as stock settings."},
      {"Sequences and Song","partial-route","Synthetic Song pads where measured, Mirror, LED log, audio bar-switch timing, project compare convert/undo.","Screen wording, selected/current/next state, HLD hold exit, convert undo offered.","Seq A switches to Seq B at bar boundary, HLD holds past advance point, indicator/screen/audio agree.","Switch early/late/missing, HLD advances, or screen/LED/audio disagree.","Beyond-16 mapping, hold exit, convert reachability, or bar evidence missing.","Throwaway Seq1/Seq2/song only; enter Song stopped; low volume; stop before editing."},
      {"Mutes per sequence","model-only; stock setting/storage real","Project compare A/B mutes, LED log, audio presence/absence, queued switch timing.","Record and restore original TRACK MUTE STATE PER SEQUENCE setting; audible/lights setting on/off, solo/pad lights.","Setting on recalls destination mutes; setting off mechanism matches project evidence; lights/audio agree at commit.","Wrong sequence mutes recall, lights/audio disagree, or original setting not restored.","Setting-off propagation/copy/suppress mechanism, solo/pad route, or timing evidence missing.","Throwaway sequences only; record original setting first and restore it after."},
      {"Metronome and count-in","model + browser preview; stock one-bar click real","Mirror output names, settings/project compare, line/USB audio click timing and recording transient check.","Exact output names if Mirror unclear, headphone/line ear check, first count timing, loop/Song cases.","One-bar count-in at BPM, click routing matches screen, click absent from throwaway recording if claimed.","Count length/timing wrong, click in recording, or output differs from screen.","Output count/names, RecordEvents scope, recording tap point, or audio evidence missing.","Throwaway sequence/project, low volume; two-bar count-in is not stock and must not be claimed."},
      {"Erasing automation","model-only range erase; stock whole-lane erase real","Synthetic knob/ERASE where measured, project event count/type/owner/parameter compare, undo compare, notes remain check.","Hand movement first, screen/knob identity, playback automation, mode messages, erase dialog.","Whole lane clears only matching type/owner/parameter, notes remain, undo restores; range claim only if range evidence proves it.","Notes removed, wrong lane/range erased, undo differs, or playback still moves.","Parameter ID/owner/thinning/count-in gate or event evidence missing.","Throwaway project only; automation erase destructive inside throwaway; confirm before erase."},
      {"Page following","partial Sample/Sequence proven","Synthetic measured SAMPLE/SEQ, Mirror frame/screen label, LED repaint log, API page state.","Conditional popup setup/screen names, second Sequence condition, Note Repeat identity, overlay appearance.","Claimed page screen follows each time and Mirror/LED/API agree; unmeasured pages remain unknown.","Screen does not follow, wrong page/popup/overlay, or API claims more than screen.","Committed dispatch pointer, popup reachability, overlay state, or screen evidence missing.","Stop playback; one button at a time; do not press PLAY/MUTE/ERASE/record in page capture."},
      {"PAD BANK plus pad bank choice","partial synthetic route built","LED log PAD BANK controller35 and bank letters57-64, API device bank, Mirror/screen unchanged check, watchdog log.","Companion hold plus PAD5 bank/screen/lights/indicator, physical cycle, disconnect watchdog, light appearance.","Bank jumps A-H as chosen, commits on pad press, indicator matches MPC, release does not cycle again, watchdog releases.","Wrong bank, screen changes, indicator mismatch, stuck held PAD BANK, or release cycles again.","Synthetic timing/watchdog/indicator evidence missing until hardware proof.","Stop playback or harmless sequence; bank change only; pads9-16 refused while held."}
    };
    static const char* known[8] = {
      "Manual/analysis: stock has no Track View or saved selection loop; automation and probability data are real.",
      "Akai manual: Rec Quantize, Time Correct selected/All Q/Shift/Swing/Do It/Cancel/undo, RT Swing live behaviour. Do not retest documented stock controls.",
      "Akai manual: Song list insert/remove/play order/start highlighted/export. Do not retest documented Song basics.",
      "Akai manual: pad mute colours/events remain/unmute all; analysis: per-sequence track mute storage and setting default on.",
      "Akai manual: SHIFT+TAP TEMPO/METRO Off/On/Record, SHIFT+PAD4 count-in toggle, one-bar count-in. Do not retest documented controls.",
      "Akai manual: K1-K3/fader automation recording and hold-ERASE plus parameter control whole-lane erase with confirm.",
      "Akai manual routes plus prior Mirror proof: SAMPLE, SEQ, SHIFT+SEQ, PAD FX, KNOB FX overlay. Do not repeat proven page tests.",
      "Akai manual PAD BANK cycle/direct jump plus prior synthetic A/E/F, LED and API timing proof. Do not repeat proven bank choice."
    };
    static const char* unknownClaim[8] = {
      "Wingman runtime selection-loop survival, volume/filter fade parameter writing, probability-zero gate/preservation.",
      "Wingman Strength/Humanize/Spread transforms, sidecar restore/undo, numeric swing mapping if displayed.",
      "Companion current/next/selected truth, HLD exit, beyond-16 route, convert undo exposure if claimed.",
      "Mute setting-off mechanism, solo/pad recall rule, queue-to-commit timing.",
      "Click output names/routing and presence in USB/line/headphone/browser/Audinaut/recorded take; count-in event scope.",
      "Automation parameter map, Wingman range erase, thinning, special IDs, count-in automation gate.",
      "Companion following for claimed popups/overlays only, committed page identity, Note Repeat surface identity, second Sequence condition if distinguished.",
      "Companion indicator lag fix, physical tap timing, disconnect watchdog, every-page claim if made."
    };
    static const char* route[8] = {
      "Consolidated route: Wingman selection/sidecar plus throwaway runtime-loop, fade and probability evidence; deviation flagged, model-only until unit evidence.",
      "Consolidated route: stock quantize/Time Correct/RT left to stock; Wingman transforms with sidecar restore and undo evidence.",
      "Consolidated route: stock Song queue/bar commit/HLD observation through Mirror/LED/API/audio; direct controller write is a deviation.",
      "Consolidated route: throwaway A/B project compare, LED and audio timing; original mute setting recorded and restored.",
      "Consolidated route: Mirror/settings evidence plus USB/line audio and recorded-take transient check; longer/global count-in is a deviation.",
      "Consolidated route: stock whole-lane erase left to stock; Wingman range erase only with parameter map, confirm and undo snapshot evidence.",
      "Consolidated route: measured synthetic routes, Mirror/LED/API agreement, claimed popups only; committed-pointer polling is a deviation.",
      "Consolidated route: 250 ms bank-truth poll, LED/API timing, physical tap measurement and watchdog evidence."
    };
    auto makeConfirm = [&](int n) {
      const Confirm& c = confirms[n-1]; Json j = Json::makeObject();
      j.set("item", Json::makeNumber(n)); j.set("title", Json::makeString(c.title));
      j.set("status", Json::makeString(c.status)); j.set("verdict", Json::makeString("unknown"));
      j.set("appliedRoute", Json::makeBool(false));
      j.set("automatedChecks", Json::makeString(c.automated));
      j.set("manualPrompts", Json::makeString(c.manual));
      j.set("passCriteria", Json::makeString(c.pass));
      j.set("failCriteria", Json::makeString(c.fail));
      j.set("unknownCriteria", Json::makeString(c.unknown));
      j.set("safety", Json::makeString(c.safety));
      j.set("knownDocumented", Json::makeString(known[n-1]));
      j.set("unknownClaim", Json::makeString(unknownClaim[n-1]));
      j.set("confirmationRoute", Json::makeString(route[n-1]));
      j.set("manualFirst", Json::makeBool(true));
      j.set("doNotRetestDocumented", Json::makeBool(true));
      j.set("evidenceSources", Json::makeString("synthetic measured presses, Mirror, LED/surface log, companion API, project compare, audio timing/level where available, Kramer screen/light/ear report"));
      return j;
    };
    if (name == "phase3_confirm_all") {
      bool wrote = writeHelperTriggerForPhase3("capture_marker phase3_confirm_all");
      int markersQueued = wrote ? 1 : 0;
      Json items = Json::makeArray();
      for (int n=1;n<=8;++n) {
        items.arr.push_back(makeConfirm(n));
        if (writeHelperTriggerForPhase3("capture_marker phase3_confirm_item"+std::to_string(n))) ++markersQueued;
      }
      wrote = markersQueued == 9;
      reason = wrote ? "Phase 3 confirmation plan for all groups 1-8; nine queued markers sent, no control sent, verdicts unknown until evidence" : "Phase 3 confirmation plan for all groups 1-8; marker queue incomplete, no control sent, verdicts unknown until evidence";
      result = Json::makeObject(); result.set("items", items); result.set("marker", Json::makeString("phase3_confirm_all")); result.set("markerSent", Json::makeBool(wrote)); result.set("markersQueued", Json::makeNumber(markersQueued)); result.set("manualFirst", Json::makeBool(true)); result.set("verdict", Json::makeString("unknown")); hasResult = true; return true;
    }
    int64_t itemNum=0; if(!intField(cmd,"item",itemNum)||itemNum<1||itemNum>8){ok=false;error="phase3_confirm item must be 1-8";return true;}
    bool wrote = writeHelperTriggerForPhase3("capture_marker phase3_confirm_item"+std::to_string(itemNum));
    reason = wrote ? "Phase 3 confirmation plan; marker sent, no control sent, verdict unknown until evidence" : "Phase 3 confirmation plan; marker could not be written, no control sent, verdict unknown until evidence";
    result = makeConfirm(static_cast<int>(itemNum)); result.set("marker", Json::makeString("phase3_confirm_item"+std::to_string(itemNum))); result.set("markerSent", Json::makeBool(wrote)); hasResult = true; return true;
  }

  if (name == "capture_pad_bank") {
    bool wrote = writeHelperTriggerForPhase3("capture_marker pad_bank");
    reason = wrote
        ? "PAD BANK capture marker sent to helper log; identity already measured ch1 note 35. "
          "Use phase3_capture item 8 for synthetic proof; no bank change was sent by marker"
        : "PAD BANK capture marker could not be written; nothing sent";
    result = Json::makeObject();
    result.set("helper", Json::makeString(wrote ? "capture marker sent" : "trigger write failed"));
    result.set("identityMeasured", Json::makeBool(true)); result.set("identity", Json::makeString("channel 1 note 35 press 90 23 7f release 80 23 00"));
    result.set("instruction", Json::makeString(
        "PAD BANK identity measured. For proof: companion hold PAD BANK, tap pad 5, report bank/screen/indicator."));
    hasResult = true;
    return true;
  }

  if (name == "capture_buttons_plan") {
    bool wrote = writeHelperTriggerForPhase3("capture_marker buttons_plan_start");
    const auto& unNotes = wingman::helper::unmeasuredButtonNotes();
    std::set<int> surfaceNotes;
    std::set<int> logNotes;
    bool logCc19Seen = false;
    std::map<int, std::set<int>> correlatedTxLeds;

    for (size_t i = 0; i < unNotes.size(); ++i) {
      if (unmeasuredNoteMask_ & (1u << i)) surfaceNotes.insert(unNotes[i]);
    }

    // Parse WINGMAN_HELPER_CAPTURE_LOG (fallback /tmp/wingman-capture.log)
    // to detect already-captured Ch1 notes from {9,11,36,40,53,54,55,73,74,75,80}
    // and CC 19 along with TX LED CCs within +/-250ms.
    const char* logEnv = std::getenv("WINGMAN_HELPER_CAPTURE_LOG");
    std::string logPath = (logEnv && *logEnv) ? logEnv : "/tmp/wingman-capture.log";
    if (FILE* f = std::fopen(logPath.c_str(), "r")) {
      struct TxLedHit { long long t; int cc; };
      struct RxNoteHit { long long t; int note; };
      std::vector<TxLedHit> txHits;
      std::vector<RxNoteHit> rxHits;
      char line[2048];
      while (std::fgets(line, sizeof(line), f)) {
        long long tMs = 0;
        char dir[16] = {0};
        const char* hexPos = std::strstr(line, "hex=");
        if (!hexPos) continue;
        if (std::sscanf(line, "t=%lld dir=%15s", &tMs, dir) < 2) continue;
        std::string dirStr(dir);
        if (dirStr != "rx" && dirStr != "tx") continue;
        std::vector<uint8_t> bytes;
        const char* p = hexPos + 4;
        while (*p) {
          while (*p == ' ') ++p;
          if (!*p || *p == '\n' || *p == '\r') break;
          if (std::strncmp(p, "truncated", 9) == 0) break;
          unsigned int b = 0;
          if (std::sscanf(p, "%2x", &b) == 1) {
            bytes.push_back(static_cast<uint8_t>(b));
            p += 2;
            while (*p && *p != ' ' && *p != '\n' && *p != '\r') ++p;
          } else {
            break;
          }
        }
        auto evs = wingman::helper::parseSurfaceEvents(bytes.data(), bytes.size());
        for (const auto& ev : evs) {
          uint8_t kind = ev.status & 0xF0;
          uint8_t ch = ev.status & 0x0F;
          if (dirStr == "rx" && ch == 0) {
            if (kind == 0x90 && ev.data2 > 0 &&
                wingman::helper::unmeasuredButtonIndex(ev.data1) >= 0) {
              logNotes.insert(ev.data1);
              rxHits.push_back({tMs, ev.data1});
            } else if (kind == 0xB0 && ev.data1 == 19) {
              logCc19Seen = true;
            }
          } else if (dirStr == "tx" && kind == 0xB0 && ch == 0 && ev.data1 != 0x35) {
            txHits.push_back({tMs, ev.data1});
          }
        }
      }
      std::fclose(f);
      for (const auto& rx : rxHits) {
        for (const auto& tx : txHits) {
          if (std::llabs(tx.t - rx.t) <= 250) {
            correlatedTxLeds[rx.note].insert(tx.cc);
          }
        }
      }
    }

    Json arrUnmeasured = Json::makeArray();
    Json arrSurface = Json::makeArray();
    Json arrLog = Json::makeArray();
    Json arrObserved = Json::makeArray();
    Json arrMissing = Json::makeArray();
    for (int n : unNotes) {
      arrUnmeasured.arr.push_back(Json::makeNumber(n));
      bool inSurf = surfaceNotes.count(n) != 0;
      bool inLog = logNotes.count(n) != 0;
      if (inSurf) arrSurface.arr.push_back(Json::makeNumber(n));
      if (inLog) arrLog.arr.push_back(Json::makeNumber(n));
      if (inSurf || inLog) arrObserved.arr.push_back(Json::makeNumber(n));
      else arrMissing.arr.push_back(Json::makeNumber(n));
    }

    Json correlated = Json::makeObject();
    for (const auto& kv : correlatedTxLeds) {
      Json ccs = Json::makeArray();
      for (int cc : kv.second) ccs.arr.push_back(Json::makeNumber(cc));
      correlated.set(std::to_string(kv.first), ccs);
    }

    struct Step { const char* button; const char* safety; const char* action; };
    static const Step kSteps[] = {
      {"MINUS (-)", "safe", "With playback stopped in a throwaway sequence, tap physical MINUS (-) once cleanly."},
      {"PLUS (+)", "safe", "Tap physical PLUS (+) once cleanly."},
      {"CHOP", "safe", "Tap physical CHOP once cleanly and note the screen change."},
      {"LOOP", "safe", "Tap physical LOOP once cleanly and note the screen change."},
      {"16 LEVELS", "safe", "Tap physical 16 LEVELS once cleanly and note LED/screen state."},
      {"SAMPLE SELECT", "safe", "Tap physical SAMPLE SELECT once cleanly and note LED/screen state."},
      {"NOTE REPEAT", "safe", "Press and release physical NOTE REPEAT once cleanly and note overlay/LED."},
      {"TAP TEMPO", "safe", "Tap physical TAP TEMPO once cleanly (avoid tempo confusion in active project)."},
      {"ERASE", "guarded", "In THROWAWAY empty sequence only, tap physical ERASE once and cancel if prompt opens."},
      {"SAMPLE RECORD", "guarded", "Stopped in THROWAWAY project with mic/input muted, tap SAMPLE RECORD once then back out."},
      {"SEQ RECORD", "guarded", "Stopped in THROWAWAY project, tap SEQ RECORD once to inspect note/LED then tap again to disarm."},
      {"MAIN VOLUME CC19", "measured", "Captured 16 Dec 2026: MAIN VOLUME is CC19."},
      {"REC GAIN unknown-CC capture", "capture", "Turn REC GAIN slowly; generic unknown-CC snapshot records last CC/value/count if it sends CC."},
      {"SHIFT+button functions", "capture", "SHIFT combinations/page functions not yet proven; capture one at a time."},
      {"LED TX mapping", "capture", "Correlate TX LED CCs for newly measured buttons."},
      {"Popup/mode/overlay proof", "capture", "Popup-read on: open Time Correct, compare Mirror/API/screen-state."}
    };
    Json protocol = Json::makeArray();
    for (size_t i = 0; i < sizeof(kSteps) / sizeof(kSteps[0]); ++i) {
      Json st = Json::makeObject();
      st.set("step", Json::makeNumber(static_cast<double>(i + 1)));
      st.set("label", Json::makeString(kSteps[i].button));
      st.set("safety", Json::makeString(kSteps[i].safety));
      st.set("instruction", Json::makeString(kSteps[i].action));
      protocol.arr.push_back(st);
    }

    reason = wrote
        ? "11-button + MAIN VOLUME CC19 capture complete 16 Dec 2026; remaining routes listed, no guesses sent"
        : "11-button + MAIN VOLUME CC19 capture complete 16 Dec 2026; remaining routes listed";
    result = Json::makeObject();
    result.set("marker", Json::makeString("buttons_plan_start"));
    result.set("markerSent", Json::makeBool(wrote));
    result.set("logPath", Json::makeString(logPath));
    result.set("unmeasuredNotes", Json::makeArray());
    result.set("measuredNotes", arrUnmeasured);
    result.set("complete", Json::makeBool(true));
    Json measuredButtons = Json::makeArray();
    const struct { const char* key; int note; } kMeasured[] = {
      {"minus",55},{"plus",54},{"chop",75},{"loop",74},
      {"sixteen_levels",40},{"sample_select",36},{"note_repeat",11},
      {"tap_tempo",53},{"erase",9},{"sample_record",73},{"seq_record",80}};
    for (auto m : kMeasured) { Json b=Json::makeObject();
      b.set("key",Json::makeString(m.key)); b.set("channel",Json::makeNumber(1));
      b.set("note",Json::makeNumber(m.note)); measuredButtons.arr.push_back(b); }
    result.set("measuredButtons", measuredButtons);
    result.set("mainVolumeCc", Json::makeNumber(19));
    Json remaining = Json::makeArray();
    for (const char* r : {"REC GAIN turn (unknown-CC capture)",
        "SHIFT+button page functions", "LED TX mapping for new buttons",
        "popup/mode/overlay hardware proof",
        "synthetic proof of new buttons after install"})
      remaining.arr.push_back(Json::makeString(r));
    result.set("remainingCaptureRoutes", remaining);
    result.set("observedSurfaceNotes", arrSurface);
    result.set("observedLogNotes", arrLog);
    result.set("observedNotes", arrObserved);
    result.set("missingNotes", Json::makeArray());
    result.set("cc19Observed", Json::makeBool(cc19Seen_ || logCc19Seen));
    result.set("correlatedTxLeds", correlated);
    result.set("protocol", protocol);
    result.set("safety", Json::makeString(
"Capture complete; remaining routes only. Kramer always throwaway project."));
    result.set("appliedRoute", Json::makeBool(false));
    hasResult = true;
    return true;
  }


  if (name == "phase3_capture") {
    int64_t itemNum=0; if(!intField(cmd,"item",itemNum)||itemNum<1||itemNum>8){ok=false;error="phase3_capture item must be 1-8";return true;}
    struct Cap{const char* title;const char* safety;const char* actions;const char* evidence;};
    static const Cap caps[8]={
      {"Track View selection/loop/fades","Throwaway duplicated sequence/project only. Do not save over a real project; stop playback first.","1 Press Capture. 2 Physical SEQ. 3 On stock Sequence screen select a small note range using labelled screen controls/encoder exactly as shown, report screen. 4 Set loop to that range, report screen. 5 Change one note fade/velocity only if stock labels it, report screen. 6 Save throwaway, reload it, report whether selection/loop/fade survived.","Marker then RX identities/order for SEQ/encoder/buttons, TX LED/screen-correlated bursts, Kramer screen reports, save/reload survival. No identity guessed from labels alone."},
      {"Rec Quantize/Humanize/Spread","Throwaway sequence only, empty or duplicated. No real recording.","1 Press Capture. 2 SEQ RECORD, PLAY, tap PAD 1 four times deliberately off-grid, STOP, SEQ RECORD off. 3 Open stock Time Correct/quantize as labelled on screen, set 1/16, apply to throwaway, report screen. 4 Play back and report timing change. Humanize/spread have no claimed stock route; do not hunt menus.","Marker, pad ch10 notes/timing, SEQ RECORD/PLAY/STOP identities if pressed, quantize screen actions RX/TX order, before/after playback report. Humanize/spread stay model-only unless evidence shows a stock route."},
      {"Sequences and Song","Throwaway sequences/song only. Keep volume low; stop playback before editing.","1 Press Capture. 2 Make/open throwaway Seq 1 and Seq 2 with different pad pattern. 3 Open stock Song as labelled, chain Seq1 x1 then Seq2 x1. 4 PLAY from song start, report screen/sequence at each bar and when Seq2 starts. 5 STOP.","Marker, song/transport RX identities, sequence-change timing vs bars, LED/screen reports, any Program Change/Start/clock evidence in logs. Chain switching must be observed, not assumed."},
      {"Mutes per sequence","Throwaway sequences only. Mute changes must be harmless if saved.","1 Press Capture. 2 In Seq1 press MUTE, tap PAD1 to mute, MUTE off, report pad lights/screen. 3 Switch to Seq2 by stock sequence selection, report lights. 4 Mute PAD2 in Seq2. 5 Switch back Seq1, report whether PAD1 mute returned and PAD2 did not.","Marker, MUTE ch1 note43, pad ch10 identities, sequence switch actions, TX pad LED colours per sequence, Kramer light/screen reports."},
      {"Metronome and count-in","Throwaway sequence/project only. Low volume. Recording check only into throwaway sample/project.","1 Press Capture. 2 Enable stock click/count-in exactly as labelled in settings/screen, count-in 1 bar, report screen. 3 PLAY, report click beats and count-in bars. 4 Repeat count-in 2 bars. 5 Record throwaway USB/line take while click plays, play take back, report click present or absent.","Marker, settings/PLAY RX identities, click timing vs BPM from Kramer report, count-in length, recording playback report. No unit click claimed until heard and absent from recording."},
      {"Erasing automation","Throwaway project/sequence only. Automation erase is destructive inside throwaway only. No ERASE+knob proving steps in this build.","1 Press Capture. 2 Select PAD1, SEQ RECORD, PLAY, turn K1 slowly up then down, SEQ RECORD off, STOP. 3 Play back, report parameter movement. 4 Stop. No lane-clear proving step: whole-lane erase stays stock behaviour, unproven here.","Marker, K1 CC16 values during record, playback before/after. Range erase stays model-only until unit automation data route is proven."},
      {"Page following","Stop playback. One physical button at a time; report screen before next press. Do not press PLAY, MUTE, ERASE or record buttons in this capture.","1 Press Capture. 2 Press SAMPLE, report screen. 3 SEQ, report. 4 PAD FX, report. 5 KNOB FX, report. 6 Only if Kramer chooses, press one labelled page button at a time such as CHOP or LOOP, report exact screen after each.","Marker, RX identity/channel/note for each press, TX LED repaint, Kramer screen label each time. Only measured+screen-confirmed pages may be wired for following."},
      {"PAD BANK plus pad bank choice","Stop playback or harmless sequence. Bank change only; no recording.","1 Press Capture. 2 Note current bank. 3 Companion Mirror hold PAD BANK at least 1 second, tap companion PAD5, release PAD BANK, report bank/screen/pad lights/companion indicator. 4 Physical PAD BANK tap once, report bank cycle. 5 Disconnect/close companion while holding synthetic PAD BANK only if Kramer chooses watchdog test, report PAD BANK light/bank after.","Marker, synthetic PAD BANK ch1 note35 down/up, PAD5 ch10 note40, TX bank LED A off/E on controllers57/61, indicator match, watchdog release log if tested."}
    };
    const Cap& c=caps[itemNum-1];
    bool wrote=writeHelperTriggerForPhase3("capture_marker phase3_item"+std::to_string(itemNum));
    reason=wrote?"Phase 3 capture marker sent; follow exact throwaway actions and report screen/lights. Marker sends no control and guesses no identity":"Phase 3 capture marker could not be written; nothing sent";
    result=Json::makeObject(); result.set("item",Json::makeNumber(static_cast<double>(itemNum))); result.set("title",Json::makeString(c.title));
    result.set("marker",Json::makeString("phase3_item"+std::to_string(itemNum))); result.set("markerSent",Json::makeBool(wrote));
    result.set("safety",Json::makeString(c.safety)); result.set("actions",Json::makeString(c.actions)); result.set("evidenceNeeded",Json::makeString(c.evidence));
    result.set("appliedRoute",Json::makeBool(false)); hasResult=true; return true;
  }

  // ---------------------------------------------------------- page sync
  if (name == "get_page") {
    reason = kPageReason;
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
      error = "page must be one of: tracks, step-edit, sample, chop, "
              "mixer, browser, tuner-key, metronome, routing, mirror, "
              "phase3, settings";
      return true;
    }
    if (origin == "mpc" || origin == "unit") {
      // A page change reported from the unit: companion follows.
      mpcPage_ = page;
      companionPage_ = page;
      reason = kPageInputReason;
    } else if (origin == "companion") {
      companionPage_ = page;
      reason = kPageReason;
      // 0.3.24 partial page following: only measured SAMPLE (6) /
      // SEQ (7) buttons are sent; applied stays false until the
      // unit screen is hardware-confirmed to follow.
      std::string key = page == "sample" ? "sample"
                        : page == "step-edit" ? "seq" : "";
      if (!key.empty()) {
        bool wrote = writeHelperTriggerForPhase3("button " + key);
        reason = wrote
            ? "measured " + key + " surface button trigger sent for "
              "page following; hardware verify pending, applied:false "
              "until unit screen confirms"
            : "page model updated; surface trigger write failed, "
              "not applied to unit";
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
      name == "update_song_step" || name == "clear_song" ||
      name == "play_song") {
    reason = kF17Reason;
    if (name == "clear_song") {
      if (!needConfirm()) return true;
      song_.clear();
      songPlaying_ = false;
      songCurrentStepId_ = 0;
    } else if (name == "play_song") {
      if (song_.empty()) {
        ok = false;
        error = "song chain is empty; add a sequence step first";
        return true;
      }
      playing_ = true;
      songPlaying_ = true;
      songCurrentStepId_ = song_.front().id;
      lastPlaybackTrigger_ = "song";
      // 0.3.24 partial route: select first song sequence via stock
      // MIDI Program Change, then Start + clock. Later chain steps
      // are model-only until timed switching is hardware-proven.
      {
        int firstSeq = song_.front().sequence;
        loadSequenceUnlocked(firstSeq);
        std::string merr;
        MidiEvent pc; pc.kind = MidiEvent::Kind::ProgramChange;
        pc.channel = 0; pc.data1 = firstSeq - 1;
        bool pcSent = sendMidiUnlocked(pc, merr);
        MidiEvent start; start.kind = MidiEvent::Kind::Start;
        bool startSent = pcSent && sendMidiUnlocked(start, merr);
        if (startSent) {
          applied = true;
          startClockUnlocked();
          reason = "song start applied via stock MIDI Program Change "
                   "+ Start/clock for first sequence; later chain "
                   "switching model-only, hardware verify pending";
        } else {
          reason = std::string(kF17Reason) + " (MIDI song start not sent: " +
                   merr + ")";
        }
        result = Json::makeObject();
        result.set("firstSequence", Json::makeNumber(firstSeq));
        result.set("midiProgramChangeSent", Json::makeBool(pcSent));
        result.set("midiStartSent", Json::makeBool(startSent));
        result.set("chainSwitching", Json::makeString("model-only"));
      }
      // F19: song playback triggers the global click schedule.
      if (!result.isObject()) result = Json::makeObject();
      result.set("song", songToJsonUnlocked());
      if (metronomeOn_ && metronomeGlobal_ && metronomeOnSong_) {
        int bars = 0;
        for (const SongStep& step : song_) {
          const SequenceState* seq = findSequence(step.sequence);
          if (seq) bars += seq->bars * step.repeats;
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
        step.id = nextSongStepId_++;
        next.push_back(step);
      }
      song_ = std::move(next);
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
      song_.insert(song_.begin() + static_cast<long>(at), step);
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
      song_.erase(it);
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
      if (cmd.has("repeats")) {
        if (!intField(cmd, "repeats", v) || v < 1 || v > 64) {
          ok = false;
          error = "repeats must be 1-64";
          return true;
        }
        step.repeats = static_cast<int>(v);
      }
      if (cmd.has("sequence")) {
        if (!intField(cmd, "sequence", v) || !findSequence(static_cast<int>(v))) {
          ok = false;
          error = "unknown sequence id";
          return true;
        }
        step.sequence = static_cast<int>(v);
      }
      if (!songStepExtras(cmd, step, error)) { ok = false; return true; }
      songSelectedStepId_ = static_cast<int>(stepId);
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
        for (const auto& kv : mutes->obj)
          findTrack(std::stoi(kv.first))->mute = kv.second.boolean;
      if (solos)
        for (const auto& kv : solos->obj)
          findTrack(std::stoi(kv.first))->solo = kv.second.boolean;
      syncCurrentSequenceUnlocked();
      modelUpdated = true;
    } else if (name == "clear_mutes") {
      for (TrackState& t : tracks_) {
        t.mute = false;
        t.solo = false;
      }
      syncCurrentSequenceUnlocked();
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
    // the count-in automation gate is unmeasured (unknown, fail-closed).
    if (result.isObject()) {
      result.set("thinningSupported", Json::makeBool(false));
      result.set("countInGate", Json::makeString("unknown"));
    }
    return true;
  }

  return false;  // not a Phase 3 / page command
}

}  // namespace wingman
