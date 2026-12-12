// WingmanQOL Phase 3 model + shared page state.
// F04 Track View selection/loop/fades, F05 rec quantize/humanize/
// spread, F17 sequences/song, F18 per-sequence mutes, F19 global
// metronome + count-in schedule, F23 erasing automation.
// Everything is model-only: stock dispatch stays applied:false with
// a precise per-feature unpinned reason until hardware evidence pins
// the matching hook. No stock addresses anywhere.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cmath>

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
          "routing",  "mirror",    "settings"};
}
bool isCompanionPage(const std::string& page) {
  for (const std::string& p : companionPages())
    if (p == page) return true;
  return false;
}
std::string companionPageLabel(const std::string& page) {
  if (page == "tracks") return "Tracks";
  if (page == "step-edit") return "Step Edit";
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
int64_t spreadTick(int index, int count, int64_t startTick, int64_t endTick) {
  if (count <= 1 || endTick <= startTick) return startTick;
  double frac = static_cast<double>(index) / static_cast<double>(count);
  return startTick + static_cast<int64_t>(std::llround(
                         frac * static_cast<double>(endTick - startTick)));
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
    arr.arr.push_back(j);
  }
  return arr;
}
Json StateModel::songToJsonUnlocked() const {
  Json song = Json::makeObject();
  Json steps = Json::makeArray();
  int totalBars = 0;
  for (const SongStep& step : song_) {
    Json j = Json::makeObject();
    j.set("id", Json::makeNumber(step.id));
    j.set("sequence", Json::makeNumber(step.sequence));
    const SequenceState* seq = findSequence(step.sequence);
    j.set("name", Json::makeString(seq ? seq->name : ""));
    j.set("bars", Json::makeNumber(seq ? seq->bars : 0));
    j.set("repeats", Json::makeNumber(step.repeats));
    if (seq) totalBars += seq->bars * step.repeats;
    steps.arr.push_back(j);
  }
  song.set("steps", steps);
  song.set("totalBars", Json::makeNumber(totalBars));
  song.set("playing", Json::makeBool(songPlaying_));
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
  for (const TrackState& t : tracks_) seq->mutes[t.id] = t.mute;
}
bool StateModel::loadSequenceUnlocked(int id) {
  SequenceState* target = findSequence(id);
  if (!target) return false;
  syncCurrentSequenceUnlocked();
  target = findSequence(id);  // sync does not reallocate, kept for clarity
  sequence_ = id;
  sequenceBars_ = target->bars;
  for (TrackState& t : tracks_) {
    auto it = target->mutes.find(t.id);
    t.mute = it != target->mutes.end() ? it->second : false;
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
              "settings";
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
    if (!needConfirm()) return true;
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
    selectionRange_.fadeInTicks = fadeIn;
    selectionRange_.fadeOutTicks = fadeOut;
    int changed = 0;
    if (t) {
      for (NoteState& n : t->notes) {
        if (n.startTick >= start && n.startTick < end) {
          n.fadeInTicks = fadeIn;
          n.fadeOutTicks = fadeOut;
          ++changed;
        }
      }
    }
    modelUpdated = true;
    result = Json::makeObject();
    result.set("track", Json::makeNumber(t ? t->id : 0));
    result.set("notesChanged", Json::makeNumber(changed));
    result.set("fadeInTicks", Json::makeNumber(static_cast<double>(fadeIn)));
    result.set("fadeOutTicks", Json::makeNumber(static_cast<double>(fadeOut)));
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
    if (!needConfirm()) return true;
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
    uint64_t seed = quantize_.humanizeSeed;
    int64_t v = 0;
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
        n.velocity = std::max(
            1, std::min(127, n.velocity +
                                 humanizeVelocityOffset(seed, n.id, humanVel)));
      } else {
        to = spreadTick(static_cast<int>(i),
                        static_cast<int>(targets.size()), start, end);
      }
      to = std::max<int64_t>(0, std::min(to, totalTicks - n.lengthTicks));
      n.startTick = to;
      n.step = static_cast<int>(to / kTicksPerStep);
      if (to != from || n.velocity != velFrom) ++changed;
      Json move = Json::makeObject();
      move.set("noteId", Json::makeNumber(n.id));
      move.set("fromTick", Json::makeNumber(static_cast<double>(from)));
      move.set("toTick", Json::makeNumber(static_cast<double>(to)));
      move.set("velocity", Json::makeNumber(n.velocity));
      moves.arr.push_back(move);
    }
    std::sort(t->notes.begin(), t->notes.end(),
              [](const NoteState& a, const NoteState& b) {
                return a.startTick < b.startTick ||
                       (a.startTick == b.startTick && a.id < b.id);
              });
    modelUpdated = true;
    result = Json::makeObject();
    result.set("track", Json::makeNumber(t->id));
    result.set("notesConsidered",
               Json::makeNumber(static_cast<double>(targets.size())));
    result.set("notesChanged", Json::makeNumber(changed));
    result.set("seed", Json::makeNumber(static_cast<double>(seed)));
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
      name == "clear_song" || name == "play_song") {
    reason = kF17Reason;
    if (name == "clear_song") {
      if (!needConfirm()) return true;
      song_.clear();
      songPlaying_ = false;
    } else if (name == "play_song") {
      if (song_.empty()) {
        ok = false;
        error = "song chain is empty; add a sequence step first";
        return true;
      }
      playing_ = true;
      songPlaying_ = true;
      lastPlaybackTrigger_ = "song";
      // F19: song playback triggers the global click schedule.
      result = Json::makeObject();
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
    } else {  // move_song_step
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
      if (!mutes || !mutes->isObject()) {
        ok = false;
        error = "mutes object (track id -> boolean) required";
        return true;
      }
      // Validate all before changing any.
      for (const auto& kv : mutes->obj) {
        int trackId = 0;
        try {
          trackId = std::stoi(kv.first);
        } catch (...) {
          ok = false;
          error = "mutes keys must be track ids";
          return true;
        }
        if (!findTrack(trackId) || !kv.second.isBool()) {
          ok = false;
          error = "mutes must map known track ids to booleans";
          return true;
        }
      }
      for (const auto& kv : mutes->obj)
        findTrack(std::stoi(kv.first))->mute = kv.second.boolean;
      syncCurrentSequenceUnlocked();
      modelUpdated = true;
    } else if (name == "clear_mutes") {
      for (TrackState& t : tracks_) t.mute = false;
      syncCurrentSequenceUnlocked();
      modelUpdated = true;
    }
    result = Json::makeObject();
    Json mutes = Json::makeObject();
    for (const TrackState& t : tracks_)
      mutes.set(std::to_string(t.id), Json::makeBool(t.mute));
    result.set("sequence", Json::makeNumber(sequence_));
    result.set("mutes", mutes);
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
    } else if (name == "erase_automation" || name == "clear_automation") {
      if (!needConfirm()) return true;
      int64_t start = 0, end = totalTicks;
      if (name == "erase_automation" && !rangeArg(start, end)) {
        ok = false;
        return true;
      }
      size_t before = t->automation.size();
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
      j.set("tick", Json::makeNumber(static_cast<double>(p.tick)));
      j.set("step", Json::makeNumber(static_cast<double>(p.tick /
                                                         kTicksPerStep)));
      j.set("value", Json::makeNumber(p.value));
      points.arr.push_back(j);
    }
    result.set("track", Json::makeNumber(t->id));
    result.set("points", points);
    return true;
  }

  return false;  // not a Phase 3 / page command
}

}  // namespace wingman
