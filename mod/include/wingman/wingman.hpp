// WingmanQOL mod core: declarations.
// Phase 0 foundations + Phase 1 on-unit service skeleton.
// Design rule throughout: fail closed. Anything unpinned or unverified
// leaves stock behaviour in place and the feature off.
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include <memory>
#include "wingman/json.hpp"
#include "wingman/remote_screen.hpp"

namespace wingman {

inline const char* kModVersion = "0.3.71";
inline const char* kTargetFirmware = "1.4.0.8";
inline const char* kModFolderName = "WingmanQOL";
inline const char* kSidecarExtension = ".wmqol";

// ---------------------------------------------------------------- paths
// All card writes go through this guard. Writes are allowed only inside
// the actual mod directory or to a *.wmqol sidecar file under <root>.
// The mod directory is explicit (0.3.16): both <root>/WingmanQOL and
// <root>/autorun/WingmanQOL are supported, and a stray incomplete
// <root>/WingmanQOL must never shadow or receive writes meant for
// <root>/autorun/WingmanQOL. Reads are allowed anywhere under <root>
// (the card), never outside it.
class PathGuard {
 public:
  // modDir may be absolute (under root) or relative to root; empty or
  // invalid (outside root / traversal) falls back to <root>/WingmanQOL.
  explicit PathGuard(std::string root, std::string modDir = "");
  const std::string& root() const { return root_; }
  const std::string& modDir() const { return modDir_; }
  // Mod directory relative to the card root, e.g. "WingmanQOL" or
  // "autorun/WingmanQOL". Companion/settings/TLS/logs/MCP-PC/snapshot
  // paths are built from this, never from a hard-coded folder name.
  const std::string& modRel() const { return modRel_; }

  // Normalise a client-supplied relative path. Returns nullopt on
  // absolute paths, NUL bytes, or traversal escaping the root.
  std::optional<std::string> normaliseRelative(const std::string& rel) const;
  std::optional<std::string> resolveRead(const std::string& rel) const;
  std::optional<std::string> resolveWrite(const std::string& rel) const;
  bool writeAllowedRelative(const std::string& normalisedRel) const;
  // 0.3.36: DFOS Trash / rename / move safety guard. Returns empty string
  // when permitted or a plain refusal reason when protected (system,
  // autorun.sh, mod folder itself, or loaded project folder/parents).
  std::string deleteRefusalReason(const std::string& rel,
                                  const std::string& loadedProjectRel = "") const;

 private:
  std::string root_;    // absolute, no trailing slash
  std::string modDir_;  // absolute, under root_, no trailing slash
  std::string modRel_;  // modDir_ relative to root_
  bool underRootCanonical(const std::string& absPath) const;
};

bool endsWith(const std::string& s, const std::string& suffix);
std::string trim(const std::string& s);
bool readFile(const std::string& path, std::string& out);
bool writeFileAtomic(const std::string& path, const std::string& data);

// ---------------------------------------------------------------- internal memory
// 0.3.35: /data user-area allow-list. The File page Internal tab must
// never fake internal memory with a card folder named "Internal".
// /data is an internal root filtered by allow-list: reads only from
// discovered user-area folders, writes only to the WingmanQOL folder,
// project sidecars (.wmqol inside allowed Projects folders) and a
// chosen import folder inside an allowed area. TempProjects is
// read-only evidence and hidden from the normal list. Everything
// else under /data is blocked, and the /data root itself is never
// written directly. Root overridable via WINGMAN_INTERNAL_ROOT for
// host tests.
class InternalGuard {
 public:
  explicit InternalGuard(std::string root = "");
  const std::string& root() const { return root_; }

  struct Discovery {
    bool rootReadable = false;
    std::vector<std::string> topLevel;      // names only, no contents
    std::vector<std::string> allowedFound;  // allow-list hits present
    int blockedSkipped = 0;                 // non-allowed dirs skipped
    std::string status;  // "ok" | "unavailable" | "no-user-area"
  };
  // Discover the actual top-level folders under /data at runtime.
  Discovery discover() const;
  // Exact File-tab messages (approved spec wording).
  static const char* unavailableMessage();
  static const char* noUserAreaMessage();

  // Reads: allowed folder or TempProjects (read-only evidence) under
  // the root; traversal/symlink escape refused. Writes: only the
  // WingmanQOL folder and .wmqol sidecars inside allowed Projects
  // folders; never the /data root, never TempProjects/factory/system.
  std::optional<std::string> resolveRead(const std::string& rel) const;
  std::optional<std::string> resolveWrite(const std::string& rel) const;
  // 0.3.36: allow writes to explicit user-chosen import folders inside
  // an allowed area, plus Delete/Move safety guard (never deletes
  // /data root, TempProjects, system folders, or loaded project/parents).
  bool importFolderAllowed(const std::string& rel) const;
  std::string deleteRefusalReason(const std::string& rel,
                                  const std::string& loadedProjectRel = "") const;
  // Hide TempProjects + system entries from the normal list.
  bool listableName(const std::string& name) const;
  // 0.3.35: true when the name is a top-level allow-list folder
  // (Projects/Samples/User/MPC-Sample/WingmanQOL). The Internal tab
  // root lists allowed folders only.
  bool topLevelAllowedName(const std::string& name) const;
  // Debug Black Box fields, secret-free.
  Json statusJson(const std::string& cardMount) const;

 private:
  std::string root_;
  static std::vector<std::string> allowList();
  std::optional<std::string> normalise(const std::string& rel) const;
  bool allowedReadFolder(const std::string& n) const;
  bool allowedWriteFolder(const std::string& n) const;
};

// ---------------------------------------------------------------- logging
class Logger {
 public:
  // logFile must already be inside the WingmanQOL folder.
  explicit Logger(std::string logFile);
  void log(const std::string& level, const std::string& message);
  void info(const std::string& m) { log("INFO", m); }
  void warn(const std::string& m) { log("WARN", m); }
  void error(const std::string& m) { log("ERROR", m); }
 private:
  std::string file_;
  std::mutex mutex_;
};

// ---------------------------------------------------------------- settings
// Line-based key=value file. Unknown keys, comments and blank lines are
// preserved verbatim across load/save. Bad lines are kept, not fatal.
class Settings {
 public:
  bool load(const std::string& path);          // missing file = empty, ok
  bool save(const std::string& path) const;
  std::string get(const std::string& key, const std::string& dflt = "") const;
  bool getBool(const std::string& key, bool dflt = false) const;
  void set(const std::string& key, const std::string& value);
  void setBool(const std::string& key, bool value);
  bool has(const std::string& key) const;
  // 0.3.59: enumerate keys (first-seen order, duplicates collapsed)
  // and erase every line for a key. Used by saved network servers
  // (network.server.<id>.*) so no separate index key can drift.
  std::vector<std::string> keys() const;
  void erase(const std::string& key);
  size_t unknownKeyCount(const std::vector<std::string>& knownKeys) const;
 private:
  struct Line { std::string raw; std::string key; };  // key empty = comment/blank/bad
  std::vector<Line> lines_;
};

// ---------------------------------------------------------------- sidecar
// Versioned JSON sidecar (.wmqol). Unknown fields are preserved because
// the whole document is kept and re-serialised.
class Sidecar {
 public:
  static const int kCurrentVersion = 1;
  bool load(const std::string& path, std::string* error = nullptr);
  // 0.3.56: separates missing (clean none) from damaged/unreadable.
  bool loadWithStatus(const std::string& path, bool& exists,
                      std::string* error = nullptr);
  bool save(const std::string& path) const;
  Json& doc() { return doc_; }
  const Json& doc() const { return doc_; }
  int version() const { return static_cast<int>(doc_.getNumber("version", 0)); }
 private:
  Json doc_ = Json::makeObject();
};

// ---------------------------------------------------------------- build id
// The expected stock build identity is build-time / config data, never
// guessed. Empty expected value = unpinned = mod stays off.
struct BuildIdentity {
  std::string firmware;        // e.g. "1.4.0.8" once captured on the unit
  std::string stockBuildId;    // captured on the unit, see docs/INSTALL.md
  std::string stockBinaryHash; // sha256, capture mode in config
};
bool buildMatches(const BuildIdentity& expected, const BuildIdentity& actual,
                  std::string* reason = nullptr);

// ---------------------------------------------------------------- hooks
// A hook point is config data. Until a point is pinned with hardware
// evidence (offset + expected instruction word captured on the unit),
// it stays unpinned and its feature stays off. No stock addresses are
// hardcoded anywhere in this codebase.
struct HookPoint {
  std::string feature;
  std::string name;
  bool pinned = false;
  uint64_t offset = 0;          // valid only when pinned
  uint32_t expectedWord = 0;    // valid only when pinned
};

// The shipped table: every point unpinned, features off, stock runs.
// Pinning happens only from evidence captured on the target unit.
std::vector<HookPoint> defaultHookTable();

class FeatureRegistry {
 public:
  void addHook(const HookPoint& hook);
  // Verify one hook against the instruction word read at its site.
  // Returns true only when pinned AND the word matches exactly.
  bool verifyHook(const std::string& feature, const std::string& name,
                  uint32_t actualWord, std::string* reason = nullptr);
  bool featureEnabled(const std::string& feature) const;
  std::string featureReason(const std::string& feature) const;
  Json toJson() const;
 private:
  struct Entry { HookPoint hook; bool verified = false; std::string reason = "unpinned"; };
  std::map<std::string, std::vector<Entry>> byFeature_;  // feature -> hooks
};

// ---------------------------------------------------------------- surfaces
// Abstractions for the three stock-facing surfaces. Phase 0 ships
// recording/null implementations; real backends need hardware evidence
// for the drawing path, input dispatch point and LED path.
struct OverlaySink {
  virtual ~OverlaySink() = default;
  virtual void drawBadge(const std::string& text) = 0;
  virtual void clearBadge() = 0;
};
struct RecordingOverlay : OverlaySink {
  std::string lastBadge;
  int drawCount = 0;
  int clearCount = 0;
  void drawBadge(const std::string& text) override { lastBadge = text; ++drawCount; }
  void clearBadge() override { lastBadge.clear(); ++clearCount; }
};

enum class InputEventKind { Pad, Button, Knob, Encoder, Fader };
struct InputEvent { InputEventKind kind; int id; int value; };
// Return true = consumed by the mod, false = pass through to stock.
// Default policy: pass everything through.
struct InputInterceptor {
  virtual ~InputInterceptor() = default;
  virtual bool onEvent(const InputEvent&) { return false; }
};

struct LedSink {
  virtual ~LedSink() = default;
  virtual void setPadLed(int pad, bool on) = 0;
  virtual void setButtonLed(int button, bool on) = 0;
};
struct NullLedSink : LedSink {
  void setPadLed(int, bool) override {}
  void setButtonLed(int, bool) override {}
};

// ---------------------------------------------------------------- safety net
class SafetyNet {
 public:
  SafetyNet(PathGuard guard, Logger* logger);
  // Copy src (file or directory) into <mod-dir>/snapshots/ before a
  // risky write. Returns snapshot path, or nullopt on failure. Callers
  // must abort the risky write when this fails.
  std::optional<std::string> snapshotBeforeRiskyWrite(const std::string& srcAbsPath,
                                                      const std::string& label);
  // Protect a temp project: copy it into <mod-dir>/temp-protection/
  // without touching the original. Returns the protected copy path.
  std::optional<std::string> protectTempProject(const std::string& tempAbsPath);
  bool writeCrashLog(const std::string& detail);
 private:
  PathGuard guard_;
  Logger* logger_;
  std::atomic<unsigned long> counter_{0};
  std::optional<std::string> copyInto(const std::string& srcAbsPath,
                                      const std::string& destRelDir,
                                      const std::string& label);
};

// Non-stalling autosave: enqueue returns immediately; work runs on a
// worker thread and only while the idle predicate says playback is idle
// (or the max-wait deadline passes). Jobs are file copies.
class AutosaveQueue {
 public:
  struct Job { std::string srcAbsPath; std::string dstAbsPath; std::string label; };
  explicit AutosaveQueue(Logger* logger = nullptr);
  ~AutosaveQueue();
  void setIdlePredicate(std::function<bool()> idle) { idle_ = std::move(idle); }
  void enqueue(Job job);              // never blocks on file IO
  size_t pending() const;
  // Run at most one queued job if idle (or forced). Used by the worker
  // thread and directly by tests. Returns true if a job ran.
  bool processOne(bool force = false);
  void startWorker();
  void stopWorker();
 private:
  Logger* logger_;
  std::function<bool()> idle_ = [] { return true; };
  mutable std::mutex mutex_;
  std::vector<Job> queue_;
  std::atomic<bool> workerRun_{false};
  void* threadImpl_ = nullptr;
};

// ---------------------------------------------------------------- hashes
std::string sha1Hex(const std::string& input);       // for WebSocket handshake
std::string base64Encode(const std::string& input);  // for WebSocket handshake
std::string webSocketAcceptKey(const std::string& clientKey);

// ---------------------------------------------------------------- DSP (Phase 2)
// Pure, synthetic-testable DSP in src/dsp.cpp. No stock addresses, no
// unit IO: callers supply mono float samples in [-1, 1] (values outside
// are tolerated) and a sample rate. Analysis results are model data
// only until a stock hook is pinned with hardware evidence.
struct Slice {
  int64_t startSample = 0;  // inclusive
  int64_t endSample = 0;    // exclusive
  double peak = 0;          // max |sample| in [start, end)
  double rms = 0;           // RMS in [start, end)
};
struct TransientOptions {
  double sensitivity = 0.5;  // 0 (only huge onsets) .. 1 (very eager)
  double minSliceMs = 50;    // minimum spacing between onsets
};
// Energy/onset transient detection. Returns onset sample positions,
// ascending, at least minSliceMs apart. Empty/silent input -> empty.
std::vector<int64_t> detectTransients(const std::vector<float>& samples,
                                      double sampleRate,
                                      const TransientOptions& options = {});
// Chop at detected onsets: one slice per onset to the next onset (or
// end of audio), with peak/RMS per slice. No onset but non-silent
// audio -> one whole-file slice. Silent/empty -> no slices.
std::vector<Slice> chopSlices(const std::vector<float>& samples,
                              double sampleRate,
                              const TransientOptions& options = {});
Slice measureSlice(const std::vector<float>& samples, int64_t start, int64_t end);

struct TunerResult {
  bool voiced = false;       // false = silence / no confident pitch
  double frequencyHz = 0;
  int midiNote = -1;         // nearest equal-tempered note, 69 = A4
  std::string noteName;      // e.g. "A4", "C#3"; empty when unvoiced
  double cents = 0;          // deviation from midiNote, -50..+50
  double confidence = 0;     // normalised autocorrelation peak, 0..1
};
// Autocorrelation pitch estimate (F13 tuner).
TunerResult estimatePitch(const std::vector<float>& samples, double sampleRate,
                          double minHz = 50, double maxHz = 1000);

struct KeyResult {
  bool valid = false;
  int tonicPitchClass = -1;  // 0 = C .. 11 = B
  std::string tonic;         // e.g. "C", "F#"
  bool minor = false;
  std::string mode;          // "major" / "minor"
  double correlation = 0;    // Krumhansl-Schmuckler profile correlation
  std::vector<double> chroma;  // 12 pitch-class weights, C first
};
// Chroma histogram (dominant pitch classes per frame, Goertzel).
std::vector<double> chromaHistogram(const std::vector<float>& samples,
                                    double sampleRate);
// Key detection: chroma vs major/minor key profiles (F13).
KeyResult detectKeyFromChroma(const std::vector<double>& chroma);
KeyResult detectKey(const std::vector<float>& samples, double sampleRate);

// ---------------------------------------------------------------- mDNS (pure)
// Packet builder/parser for a wingman.local A-record response.
// UNTESTED ON UNIT: no socket responder is started by this code; these
// are pure byte functions so the wire format is host-testable first.
bool parseIpv4(const std::string& text, std::vector<uint8_t>& out4);
std::vector<uint8_t> buildMdnsResponse(const std::string& hostname,
                                       const std::vector<uint8_t>& ipv4,
                                       uint32_t ttlSeconds = 120,
                                       uint16_t queryId = 0);
struct MdnsARecord {
  std::string name;
  uint16_t type = 0;
  uint16_t recordClass = 0;  // cache-flush bit stripped
  bool cacheFlush = false;
  uint32_t ttlSeconds = 0;
  std::vector<uint8_t> ipv4;  // 4 bytes
};
// Parse the first A record answer; handles name compression pointers.
bool parseMdnsResponse(const std::vector<uint8_t>& packet, MdnsARecord& out,
                       std::string* error = nullptr);
// True when packet is a standard query asking for hostname (any type,
// or A when requireA). Pure; for a future responder, untested on unit.
bool mdnsQueryAsksFor(const std::vector<uint8_t>& packet,
                      const std::string& hostname, bool requireA = false);

// ---------------------------------------------------------------- MIDI out
// Legitimate stock control through stock's own MIDI input, pinned on
// hardware 13 Dec 2026: pads are channel 1 notes 36-51 (PAD n =
// 35+n), transport honours MIDI Start/Clock/Stop, and Receive
// Program Change = Sequence. Requires stock settings: MIDI Port
// USB, Pad MIDI In On, MIDI Sync In = MIDI Clock, Receive Program
// Change = Sequence. The unit-side backend sends via the ALSA
// sequencer to stock's input port (dlopen libasound, no link dep).
struct MidiEvent {
  enum class Kind { NoteOn, NoteOff, ProgramChange, ControlChange, Start, Continue, SongPosition, Clock, Stop };
  Kind kind;
  int channel = 0;   // 0-based
  int data1 = 0;     // note / program
  int data2 = 0;     // velocity
};
struct MidiBackend {
  virtual ~MidiBackend() = default;
  virtual bool send(const MidiEvent& ev, std::string* error = nullptr) = 0;
  virtual Json status() = 0;  // backend/stock-client detection
  virtual std::string name() const = 0;
};
// Test backend: records events, always succeeds.
struct RecordingMidiBackend : MidiBackend {
  std::vector<MidiEvent> events;
  bool failNext = false;
  bool send(const MidiEvent& ev, std::string* error = nullptr) override {
    if (failNext) { failNext = false; if (error) *error = "recording backend forced failure"; return false; }
    events.push_back(ev); return true;
  }
  Json status() override {
    Json j = Json::makeObject();
    j.set("backend", Json::makeString("recording"));
    j.set("available", Json::makeBool(true));
    j.set("stockClientFound", Json::makeBool(false));
    j.set("detail", Json::makeString("test/recording backend; no unit MIDI"));
    return j;
  }
  std::string name() const override { return "recording"; }
};
// Real unit backend (src/midi.cpp). Construction never fails hard:
// status() reports why when ALSA/stock port is unavailable.
std::shared_ptr<MidiBackend> makeAlsaMidiBackend(Logger* logger = nullptr);

// ---------------------------------------------------------------- state model
// Phase 2 model (F01/F02/F03/F09/F10): exploded tracks, per-track
// notes (step sequencer / piano roll), per-pad sample settings.
// Everything here is model-only: stock dispatch stays applied:false
// with a precise per-feature unpinned reason until hardware evidence
// pins the matching hook. No stock addresses are fabricated.
inline const int kTicksPerQuarter = 96;
inline const int kStepsPerBar = 16;                       // 16th notes
inline const int kTicksPerStep = kTicksPerQuarter / 4;    // 24
inline const int kDefaultTrackCount = 16;
inline const int kMaxTracks = 64;
inline const int kPadCount = 16;

struct NoteState {
  int id = 0;
  int pad = 1;             // 1-16
  int step = 0;            // 16th-note step index, derived from startTick
  int64_t startTick = 0;
  int64_t lengthTicks = kTicksPerStep;
  int velocity = 100;      // 1-127
  int64_t fadeInTicks = 0;   // F04 note fades, 0 = none
  int64_t fadeOutTicks = 0;
  double probability = 1;  // F04 note probability 0..1; 0 = muted
  double tuneSemitones = 0;  // F05 Spread tune transform
  int sliceIndex = -1;       // F05 Spread slice transform, -1 = none
};
struct AutomationPoint {
  int id = 0;
  std::string param;       // e.g. "volume", "pan", "filter"
  std::string name;        // F23 parameter display name (empty = param)
  std::string type = "unknown";   // F23 parameter type; unknown = fail-closed
  std::string owner = "unknown";  // F23 parameter owner; unknown = fail-closed
  int64_t tick = 0;
  double value = 0;        // 0..1 (pan-style params use 0.5 = centre)
};
struct SampleState {
  std::string path;        // empty = no sample assigned
  int64_t start = 0;       // trim start, samples (inclusive)
  int64_t end = 0;         // trim end, samples (exclusive); 0 = to EOF
  bool loop = false;
  bool reverse = false;
  bool normalize = false;
  double gainDb = 0;           // -60..+24
  double tuneSemitones = 0;    // -24..+24
  int sliceIndex = -1;         // chop slice this came from, -1 = none
  double peak = 0;             // measured at chop time, 0 = unknown
  double rms = 0;
  bool hasSample() const { return !path.empty(); }
};
struct SequenceNote {
  int pitch = 36;
  double velocity = 0.8;   // 0.0-1.0
  int64_t startTick = 0;   // 96 PPQ
  int64_t lengthTicks = 24;
  bool muted = false;
};

struct TrackState {
  int id = 0;
  std::string name;
  double volume = 0.8;
  double pan = 0;          // -1..+1
  bool mute = false;
  bool solo = false;
  std::string color;       // hex, e.g. "#FF3636"
  std::string sample;      // track-level sample path, may be empty
  std::map<int, std::string> noteSamples;  // MIDI note -> WAV path
  std::string trackType = "drum";  // drum|keygroup|plugin|midi|cv|audio
  bool midiClock = false;
  int muteGroup = 0;
  std::vector<NoteState> notes;
  std::vector<AutomationPoint> automation;  // F23
};

// ------------------------------------------------------------ Phase 3
// F04 Track View selection/loop/fades, F05 rec quantize/humanize/
// spread, F17 sequences/song, F18 per-sequence mutes, F19 global
// metronome + count-in, F23 erasing automation, plus shared
// companion/MPC page state for the sidebar redesign. Model only:
// every stock-facing change stays applied:false with an unpinned
// reason until hardware evidence pins the matching hook.
struct MusicalTrackInfo {
  int trackIndex = 0;
  std::string name;
  std::map<int, int> noteForPad;
  std::map<int, std::string> sampleNameForNote;
  std::map<int, std::string> sampleFileForNote;
  std::map<int, double> volumeForPad;  // padIdx (0..127) -> mixable.volume (0.0..1.0)
};

struct SequenceState {
  int id = 0;
  std::string name;
  int bars = 4;
  double bpm = 0.0;
  bool tempoEnable = false;
  std::map<int, bool> mutes;  // track id -> muted (F18 recall)
  std::map<int, bool> solos;  // track id -> soloed (F18 recall)
  std::map<int, std::vector<SequenceNote>> trackNotes;  // track id -> notes
  std::map<int, std::vector<int>> projectTrackUsedNotes;  // projectTrackIndex -> sorted pitches (incl. muted)
};
struct SongStep {
  int id = 0;
  int sequence = 1;
  int repeats = 1;
  bool hold = false;          // legacy F17 field kept for backwards-compatible deserialization
  int tempoBpm = 0;           // F17 per-step tempo; 0 = follow transport
  std::string color;          // #rrggbb from fixed 70-colour palette, empty = default
  std::string mode = "loop";  // legacy F17 field kept for backwards-compatible deserialization
  std::vector<int> cellMutes; // legacy per-step silenced 1-based track IDs (kept for downgrade)
  std::vector<std::string> cellPartMutes;  // exact "<projTrack>:<bank>:<pad>" silenced in this step
  std::map<std::string, std::string> cellPartColors;  // exact partKey -> "#rrggbb" in this step
  int overrideBars = 0;       // 0.3.68: 0 = full seq.bars, 1..seq.bars = truncated
};
struct TrackSelectionState {
  int track = 1;
  int64_t startTick = 0;
  int64_t endTick = kStepsPerBar * kTicksPerStep;  // one bar
  bool loopEnabled = false;
  int64_t loopStartTick = 0;
  int64_t loopEndTick = kStepsPerBar * kTicksPerStep;
  int64_t fadeInTicks = 0;
  int64_t fadeOutTicks = 0;
  std::string fadeTarget = "volume";  // F04 volume, filter or both
};
struct QuantizeSettings {
  bool recQuantizeEnabled = false;
  int64_t gridTicks = kTicksPerStep;  // 24 = 16th, 48 = 8th, 96 = quarter
  double strength = 1;                // 0..1 towards the grid
  double swing = 0;                   // 0..0.75, delays off-beat grid slots
  int64_t humanizeTicks = 6;          // max +/- timing offset
  int humanizeVelocity = 8;           // max +/- velocity offset
  int64_t humanizeLengthTicks = 0;    // max +/- length offset (0.3.26)
  uint64_t humanizeSeed = 1;          // deterministic: same seed, same result
};

// Sidebar pages shared by companion and unit (redesign item 1).
std::vector<std::string> companionPages();
bool isCompanionPage(const std::string& page);
std::string companionPageLabel(const std::string& page);

// Pure F05 math, host-testable. Quantize moves a tick towards the
// nearest grid slot by strength; swing delays odd grid slots by
// swing * gridTicks (applied to the target slot before strength).
int64_t quantizeTick(int64_t tick, int64_t gridTicks, double strength,
                     double swing = 0);
// Deterministic humanize offsets in [-amount, +amount], seeded by
// (seed, noteId, salt). Same inputs always give the same offset.
int64_t humanizeTickOffset(uint64_t seed, int noteId, int64_t amountTicks);
int humanizeVelocityOffset(uint64_t seed, int noteId, int amount);
int64_t humanizeLengthOffset(uint64_t seed, int noteId, int64_t amountTicks);
// 0.3.26 claimed popup following: only these three are claimed;
// anything else must report unknown (fail-closed).
bool isClaimedPopup(const std::string& popup);
std::string claimedPopupLabel(const std::string& popup);
// 0.3.31 helper popup-read opt-in route (default off until hardware proof): claimed names only,
// every other identity maps to unknown. Helper publishes from
// its read-only route; following stays applied:false until
// hardware proof vs Mirror per claimed popup.
std::string mapCommittedPopup(const std::string& popup);
bool committedPopupFresh(int64_t publishedMs, int64_t nowMs);
// Spread: tick for the index-th of count notes evenly redistributed
// across [startTick, endTick). First note lands on startTick.
int64_t spreadTick(int index, int count, int64_t startTick, int64_t endTick);

// F19 metronome schedule model. Odd beats (1, 3) click kick, even
// beats (2, 4) click snare. Count-in bars come first (countIn=true,
// bar numbers negative counting up to -1), then playback bars.
// The click is monitor-only by design: it must stay out of USB/line
// recordings (see metronome state "excludeFromRecordings").
struct ClickEvent {
  int bar = 0;          // count-in: -countInBars..-1, playback: 0..
  int beat = 1;         // 1..beatsPerBar
  int64_t tick = 0;     // from schedule start (count-in included)
  double timeSec = 0;   // from schedule start at the given BPM
  std::string sound;    // "kick" on odd beats, "snare" on even
  bool countIn = false;
};
std::vector<ClickEvent> buildMetronomeSchedule(double bpm, int bars,
                                               int countInBars,
                                               int beatsPerBar = 4);
struct PadState {
  int id = 0;
  std::string name;
  double volume = 0.8;
  std::string color;
  SampleState sampleState;
};

// Stock-save safety assessment: saving a multi-track project through
// stock is the risky path (stock may only keep one track's samples),
// so >1 track carrying samples demands confirm + a safety snapshot.
struct SaveProjectAssessment {
  bool warning = false;
  int tracksWithSamples = 0;
  std::vector<int> trackIds;
  bool requiresConfirm = false;
  bool requiresSafetySnapshot = false;
  std::string message;
};

bool writeHelperTriggerForPhase3(const std::string& trigger);
class StateModel {
 public:
  StateModel();
  Json toJson() const;
  // Apply one command object to the model. Response shape:
  // {ok, applied, modelUpdated, reason?, error?, warning?, result?,
  // state}. "applied" is true only when the change reached the unit
  // (mod-side toggle) — stock dispatch stays applied:false with a
  // precise unpinned reason until its hook is pinned with evidence.
  Json applyCommand(const Json& command, Logger* logger = nullptr);
  bool songOverlayOpen() const;
  uint64_t peakProjectGen() const { return peakProjectGen_; }
  std::string buildSongOverlayMirrorBatch(uint64_t since, uint64_t* generationOut) const;
  void setBadge(bool on) { badge_ = on; }
  bool badge() const { return badge_; }
  void setConnected(bool c) { connected_ = c; }
  void setMidiBackend(std::shared_ptr<MidiBackend> b) { midi_ = std::move(b); }
  Json midiStatusJson();  // detection of the ALSA route to stock input
  ~StateModel();

  SaveProjectAssessment assessStockSave() const;
  // 0.3.35 feedback loop detection: model-side status. Layers with
  // no data source report missing honestly; never active without
  // data. Route stop state is model-only (no unit routing hook).
  bool routeStoppedByFeedback() const { return routeStoppedByFeedback_; }
  std::string feedbackCyclePath() const { return feedbackCyclePath_; }
  // 0.3.34 item 31: directory for the automatic pre-save safety
  // snapshot (model state JSON). Empty = no snapshot possible; a
  // multi-track save then fails closed with "safety snapshot failed".
  void setSnapshotDir(std::string d) { snapshotDir_ = std::move(d); }
  std::string loadedProjectPath() const;
  // 0.3.56 Song persistence. Configure once before serving Companion:
  // startup restore runs here, before any client can see a pre-restore
  // empty song. modDir holds remembered-project.txt, unsaved-song.wmqol
  // and song-autosave-debug.log. Card and internal roots are used only
  // to store card paths relative to the card root where possible;
  // internal-memory project paths stay absolute and are remembered.
  void configureSongPersistence(const std::string& modDir,
                                const std::string& cardRoot,
                                const std::string& internalRoot = "/data");
  bool flushSongAutosave(const std::string& reason, bool force = false,
                         std::string* errorOut = nullptr);
  bool isReadOnlyDemoProjectUnlocked(const std::string& path) const;
  bool isProjectFolderWritableUnlocked(const std::string& path) const;
  void logSaveProjectDiagnostics(const Json& diag) const;
  bool songSaveFailed() const;
  bool songAutosaveDirty() const;
  // 0.3.36: record telemetry/blackbox health events without secrets/audio.
  void recordSlowAction(const std::string& action, double ms);
  void recordAudioDropout();
  Json blackBoxSummaryJson() const;

  // .wmqol sidecar persistence of the Phase 2 model. Writing touches
  // only doc["phase2"], so unknown sidecar fields survive verbatim;
  // unknown fields inside "phase2" are also preserved on re-write.
  Json phase2ToJson() const;
  bool loadPhase2Json(const Json& phase2, std::string* error = nullptr);
  // .wmqol sidecar persistence of the Phase 3 model (sequences, song,
  // mutes, selection/loop, quantize, metronome, page). Writing touches
  // only doc["phase3"]; unknown fields inside it are preserved.
  Json phase3ToJson() const;
  bool loadPhase3Json(const Json& phase3, std::string* error = nullptr);
  void writeToSidecar(Sidecar& sidecar) const;
  bool readFromSidecar(const Sidecar& sidecar, std::string* error = nullptr);
  bool loadSidecarFile(const std::string& path, std::string* error = nullptr);
  // Poll live helper state files (/tmp/wingman-pad-bank, committed-popup,
  // screen-state, surface-state). Returns true when any observable state changed.
  bool syncFromHelperFiles();

 private:
  bool playing_ = false;
  double bpm_ = 120;
  int sequence_ = 1;
  int sequenceBars_ = 4;
  int selectedTrack_ = 1;
  int selectedPad_ = 1;
  bool badge_ = true;
  bool connected_ = false;
  bool metronomeOn_ = false;
  double metronomeVolume_ = 0.5;
  int countInBars_ = 1;
  // F19: click whenever playback is triggered (pads/sequence/song).
  bool metronomeGlobal_ = true;
  bool metronomeOnPads_ = true;
  bool metronomeOnSequence_ = true;
  bool metronomeOnSong_ = true;
  std::string metronomeRouting_ = "monitor-only";
  bool metronomeExcludeFromRecordings_ = true;
  std::string lastPlaybackTrigger_;  // "pad" / "sequence" / "song" / ""
  // 0.3.35 feedback loop detection (approved spec 18 Dec 2026). The
  // pure detectors live in src/feedback.cpp; the model only carries
  // the route-graph cycle result and the stop state. No audio level
  // or sample data source exists in this build, so layers 2/3 report
  // missing (decision needed: audio source) -- never silently safe.
  bool routeStoppedByFeedback_ = false;
  std::string feedbackCyclePath_;    // empty = no cycle seen / unknown
  bool feedbackGraphDataMissing_ = false;
  bool songPlaying_ = false;
  int songCurrentStepId_ = 0;   // F17 step playing (0 = none)
  int songSelectedStepId_ = 0;  // F17 step last selected/edited
  bool songLoopEnabled_ = true; // Whole-song Loop (true) or Play Once (false)
  int songBraceStartBar_ = 0;   // Whole-song loop brace start bar (0-based)
  int songBraceLengthBars_ = 0; // Whole-song loop brace length in bars (0 = full song)
  int songPlayheadBar_ = 0;     // Current placed/playing bar (0-based, bar-snapped)
  double songPlayheadPos_ = 0.0; // Continuous bar+beat position during playback
  bool songOverlayOpen_ = false;
  bool songOverlayConfirmed_ = false;
  mutable uint64_t songOverlayMirrorGen_ = 1000000;
  mutable std::string lastOverlayMirrorHash_;
  std::string songOverlayError_;
  std::string songOverlayView_ = "arrange";  // arrange | list | edit
  int songOverlayBarsAcross_ = 16;
  char songOverlayPadBank_ = 'A';
  bool songOverlayPadBankHeld_ = false;
  int songOverlaySelectedTrack_ = 1;
  int songOverlayEditField_ = 0;
  bool songOverlayShiftHeld_ = false;
  bool songOverlayHelpOpen_ = false;
  std::vector<int> wholeTrackMutes_;  // legacy song-wide track mutes (kept for downgrade)
  std::vector<int> appliedStockMutes_;  // assumed stock mute set (legacy single-bank mirror)
  char appliedStockMuteBank_ = 'A';
  std::map<char, std::vector<int>> appliedStockMutesByBank_;  // 0.3.70 per-bank diff tracking
  int lastUnitSequenceId_ = -1;  // 0.3.70 skip redundant PC when sequence already loaded
  int pendingStartPulseInBar_ = 0;  // 0.3.70 exact mid-step start fraction (0..95)
  int pendingMuteSettleMs_ = 0;     // 0.3.70 wait for helper mute queue before transport start
  bool pendingTransportStartOnClock_ = false;
  bool pendingStartMidStep_ = false;
  int pendingStartSeqId_ = -1;
  int pendingStartSppSixteenths_ = 0;
  struct SongUndoSnap {
    std::vector<SongStep> steps;
    int selectedStepId = 0;
  };
  std::vector<SongUndoSnap> songUndoStack_;
  std::vector<SongUndoSnap> songRedoStack_;
  std::string lastCoalescedCloseWritePath_;
  int64_t lastCoalescedCloseWriteMs_ = 0;
  std::vector<MusicalTrackInfo> musicalTracks_;
  Json mixerBuses_ = Json::makeArray();  // read-only .xpj Submix/Outputs/Master buses (F06)
  int selectedProjectTrackIdx_ = 0;
  std::string selectedPartKey_;
  std::string rowLabelMode_ = "B";  // "B" = sample first, "A" = bank+pad first
  std::vector<std::string> partMutes_;
  std::vector<std::string> partSolos_;
  std::map<std::string, std::string> partColors_;
  std::map<int, std::string> explicitSequenceRenames_;
  int64_t lastOverlayCmdSeq_ = 0;
  std::string lastHelperLoadedProject_;
  std::string lastHelperProjectEvent_;
  size_t lastProjectEventLineCount_ = 0;
  std::string lastProjectEventFirstLine_;
  std::string lastProjectEventLastLine_;
  int64_t lastHelperProjectEventTime_ = 0;
  bool helperProjectCloseWriteObserved_ = false;
  std::string sidecarSyncStatus_ = "none";  // ok | mismatch | missing_fingerprint | damaged | none
  std::string sidecarSyncWarning_;
  std::string sidecarFingerprint_;
  // 0.3.56 Song autosave state. generation_ changes on every Song edit
  // or selection change that must save; a write snapshots one
  // generation outside mutex_ and only clears dirty when no newer
  // generation arrived during the write.
  std::string persistenceDir_;
  std::string persistenceCardRoot_;
  std::string persistenceInternalRoot_ = "/data";
  std::string rememberedProjectPath_;
  bool unsavedCurrent_ = false;
  bool songDirty_ = false;
  bool songSaveFailed_ = false;
  bool damagedSidecar_ = false;
  uint64_t songGeneration_ = 0;
  uint64_t songSavedGeneration_ = 0;
  uint64_t songFailedGeneration_ = 0;
  int64_t songLastEditMs_ = 0;
  int64_t lastRecoveryCopyMs_ = 0;
  std::vector<std::string> dismissedRecoveryFiles_;
  std::string loadFingerprint_;
  Json currentSidecarDoc_ = Json::makeObject();
  mutable std::mutex songFlushMutex_;
  mutable std::mutex songDebugMutex_;
  Json companionUndoHistory_ = Json::makeObject();
  int64_t lastStopPressSeq_ = 0;
  bool stopPressBaselineSet_ = false;
  int64_t lastSongComboSeq_ = 0;
  bool songComboBaselineSet_ = false;
  std::atomic<bool> songClockActive_{false};
  std::atomic<int> songSeekTargetBar_{-1};
  std::atomic<bool> dirtyForBroadcast_{false};
  bool padBankHeld_ = false;
  // G8 watchdog: surface state freshness. Once surface data has been
  // seen, a stale/missing surface state fails closed: held PAD BANK
  // releases and the bank reports disconnected.
  int64_t lastSurfaceSyncMs_ = 0;
  bool surfaceDisconnected_ = false;
  // Shared page state (redesign): companion sidebar selection and the
  // last page reported for the unit screen. Sync to the unit screen
  // stays applied:false until the page dispatch/input hooks are pinned.
  std::string companionPage_ = "song";
  std::string mpcPage_ = "song";
  std::string stockPage_ = "song";
  bool followUnit_ = true;
  std::vector<SequenceState> sequences_;
  std::vector<SongStep> song_;
  std::vector<SongStep> initialStockSong_;
  bool hasInitialStockSong_ = false;
  uint64_t peakProjectGen_ = 1;
  int nextSequenceId_ = 1;
  int nextSongStepId_ = 1;
  int nextAutomationId_ = 1;
  TrackSelectionState selectionRange_;
  QuantizeSettings quantize_;
  std::string committedPopup_ = "unknown";  // fail-closed
  std::string committedPopupSource_ = "model";
  int64_t committedPopupPublishedMs_ = 0;
  std::string cachedBankLetter_ = "unknown";
  std::string mpcMode_ = "unknown";
  std::string mpcModeId_ = "0x0000";
  std::string mpcOverlay_ = "unknown";
  std::string detectedPopup_ = "unknown";
  std::string detectedPopupId_ = "0x0000";
  std::string lastHelperModePage_;
  int64_t lastSurfaceSeq_ = -1;
  int lastSurfaceSelectedPad_ = 0;
  std::map<int, int> surfaceLeds_;
  std::string surfacePadColors_[16];
  int surfaceKnobK1_ = -1;
  int surfaceKnobK2_ = -1;
  int surfaceKnobK3_ = -1;
  int surfaceCc19_ = -1;
  int surfaceFader_ = -1;
  bool surfaceShiftHeld_ = false;
  int surfaceLastRxChannel_ = -1;
  int surfaceLastRxNote_ = -1;
  int surfaceLastRxVelocity_ = 0;
  bool surfaceLastRxPressed_ = false;
  uint32_t unmeasuredNoteMask_ = 0;
  bool cc19Seen_ = false;
  int lastUnknownCc_ = -1;
  int lastUnknownCcValue_ = -1;
  int unknownCcCount_ = 0;
  struct Phase3Snapshot { bool valid=false; int track=0; std::string label; std::vector<NoteState> notes; std::vector<AutomationPoint> automation; };
  Phase3Snapshot phase3Snapshot_;
  Json phase3Unknown_ = Json::makeObject();  // preserved unknown fields
  int nextTrackId_ = kDefaultTrackCount + 1;
  int nextNoteId_ = 1;
  std::vector<TrackState> tracks_;
  std::vector<PadState> pads_;
  std::shared_ptr<MidiBackend> midi_;
  std::atomic<bool> clockRun_{false};
  std::atomic<double> clockBpm_{120};
  void* clockThread_ = nullptr;
  mutable std::mutex overlayWriteMutex_;
  mutable std::string pendingOverlayStateText_;
  mutable std::atomic<bool> pendingOverlayStateDirty_{false};
  void* overlayWriteThread_ = nullptr;
  std::atomic<bool> overlayWriteRun_{false};
  void startClockUnlocked(bool songMode = false);
  void stopClockUnlocked();
  void queueSongOverlayStateWriteUnlocked() const;
  void flushSongOverlayStateNow() const;
  bool sendMidiUnlocked(const MidiEvent& ev, std::string& error);
  Json midiToJsonUnlocked() const;
  Json routing_ = Json::makeObject();
  Json knobFx_ = Json::makeObject();
  Json phase2Unknown_ = Json::makeObject();  // preserved unknown fields
  // 0.3.36 consolidated model/sidecar domains (Song Arrange, Chop 128,
  // Sample Select/Kits/MatchKey, Mixer, PadFX, SampleRecord, SeqRecord,
  // BlackBox telemetry). Persisted in .wmqol under "wingman0336".
  Json wingman0336_ = Json::makeObject();
  std::string loadedProjectPath_;
  int audioDropouts_ = 0;
  int slowActionsCount_ = 0;
  double maxActionMs_ = 0;
  std::string lastSlowAction_;
  mutable std::mutex mutex_;
  Json blackBoxSummaryUnlocked() const;
  void initWingman0336Unlocked();
  Json wingman0336ToJsonUnlocked() const;
  bool loadWingman0336Json(const Json& w, std::string* error = nullptr);
  bool applyWingman0336Command(const Json& cmd, const std::string& name,
                               bool& ok, bool& applied, bool& modelUpdated,
                               std::string& reason, std::string& error,
                               std::string& warning, Json& result,
                               bool& hasResult);

  TrackState* findTrack(int id);
  const TrackState* findTrack(int id) const;
  bool trackHasSample(const TrackState& track) const;
  SaveProjectAssessment assessStockSaveUnlocked() const;
  // 0.3.34 item 31: write the current model state as a snapshot file
  // before a multi-track stock save. Returns false when the snapshot
  // cannot be written (no snapshot dir or write failure).
  bool writeSaveSnapshot(Logger* logger) const;
  std::string snapshotDir_;
  Json phase2ToJsonUnlocked() const;
  Json phase3ToJsonUnlocked() const;
  Json pageToJsonUnlocked() const;
  Json feedbackToJsonUnlocked() const;
  Json surfaceToJsonUnlocked() const;
  Json metronomeToJsonUnlocked() const;
  Json sequencesToJsonUnlocked() const;
  Json songToJsonUnlocked() const;
  Json trackViewToJsonUnlocked() const;
  Json quantizeToJsonUnlocked() const;
  SequenceState* findSequence(int id);
  const SequenceState* findSequence(int id) const;
  int effectiveStepBarsUnlocked(const SongStep& st) const;
  int computeSongTotalBarsUnlocked() const;
  void computeLoopBoundsUnlocked(int totalBars, int& loopStart, int& loopEnd) const;
  bool resolveSongBarUnlocked(int bar, int& stepIdx, int& stepId, int& seqId,
                              double& stepBpm) const;
  std::string computeProjectFingerprintUnlocked() const;
  void markSongDirtyUnlocked(const std::string& reason);
  void debugSongAutosave(const std::string& event) const;
  std::string rememberedProjectFileUnlocked() const;
  std::string unsavedSongFileUnlocked() const;
  std::string storedProjectPathUnlocked(const std::string& path) const;
  std::string resolvedStoredProjectPathUnlocked(const std::string& stored) const;
  bool writeRememberedProject(const std::string& path);
  void clearSongForProjectSwitchUnlocked();
  bool bindLoadedProject(const std::string& path, const std::string& source);
  bool bindSavedProject(const std::string& path, const std::string& source);
  bool loadBoundSidecarOrEmpty(const std::string& source);
  void maybeFlushSongAutosaveDebounced();
  bool readFromSidecarUnlocked(const Sidecar& sidecar, std::string* error = nullptr);
  bool loadProjectFromFileUnlocked(const std::string& path);
  void writeSongOverlayStateUnlocked() const;
  bool applyOverlayCommandUnlocked(const std::string& cmdLine);
  void pushSongUndoSnapshotUnlocked();
  bool restoreSongSnapshotJsonUnlocked(const std::string& jsonStr);
  bool undoSongUnlocked();
  bool redoSongUnlocked();
  Json listRecoveryFilesUnlocked() const;
  std::vector<int> desiredStockMutesUnlocked() const;
  std::map<char, std::vector<int>> desiredStockMutesByBankUnlocked() const;
  int applyDesiredStockMutesUnlocked();  // returns estimated helper settle ms (0 = no write)
  void enterSongOverlayUnlocked();
  void exitSongOverlayUnlocked(const std::string& exitArg = "");
  // Copy live bars/mutes into the current sequence entry (F17/F18).
  void syncCurrentSequenceUnlocked();
  // Switch to a sequence entry: bars + mutes recall (F17/F18).
  bool loadSequenceUnlocked(int id);
  // Phase 3 + page commands, called from applyCommand under mutex_.
  // Returns true when the command name was handled here.
  bool applyPhase3Command(const Json& cmd, const std::string& name, bool& ok,
                          bool& applied, bool& modelUpdated,
                          std::string& reason, std::string& error,
                          std::string& warning, Json& result,
                          bool& hasResult);
};

// ---------------------------------------------------------------- service
struct ServiceConfig {
  std::string cardRoot;       // writes guarded under here
  std::string modDir;         // actual mod dir under cardRoot (0.3.16);
                              // empty = <cardRoot>/WingmanQOL
  std::string bindAddress = "0.0.0.0";
  // 0.3.35: HTTP 7411 removed completely. The service binds HTTPS
  // only (default 7443). Browsers only prompt for audio-input
  // permission in a secure context; Companion, API and MCP are all
  // HTTPS. TLS uses the unit's OpenSSL via dlopen (no link
  // dependency, same pattern as libzstd/libasound); when no usable
  // libssl exists on the unit, HTTPS stays off and status says so
  // honestly -- the service never falls back to HTTP. Settings keys
  // service.https_enabled / service.https_port override these.
  bool httpsEnabled = true;
  int httpsPort = 7443;
  std::string firmware = kTargetFirmware;
};

class Service {
 public:
  Service(ServiceConfig config, Logger* logger = nullptr);
  bool start();               // binds HTTPS and serves on a background thread
  void stop();
  int httpsPort() const { return boundHttpsPort_; }  // 0 = HTTPS off
  bool tlsAvailable() const { return tlsAvailable_; }
  // Honest TLS status: availability, port, URLs, self-signed cert
  // warning expectation. Never contains key material.
  Json tlsStatusJson() const;
  StateModel& state() { return state_; }
  // Handle one HTTP request text, return full HTTP response text.
  // Exposed for tests; the socket loop uses the same path.
  std::string handleRequest(const std::string& rawRequest, bool* upgradeToWebSocket = nullptr,
                            std::string* webSocketKey = nullptr);
  void broadcastState();      // push state JSON to WebSocket clients
 private:
  ServiceConfig config_;
  Logger* logger_;
  PathGuard guard_;
  InternalGuard internalGuard_;  // 0.3.35: /data user-area allow-list
  bool internalDiscoveryLogged_ = false;
  StateModel state_;
  MirrorManager mirror_;
  std::atomic<bool> running_{false};
  std::atomic<int> activeClients_{0};
  int tlsListenFd_ = -1;
  int boundHttpsPort_ = 0;
  bool tlsAvailable_ = false;
  std::string tlsDetail_ = "https not started";
  void* tlsCtx_ = nullptr;  // OpenSSL SSL_CTX via dlopen, server.cpp
  void* tlsThreadImpl_ = nullptr;
  void* syncThreadImpl_ = nullptr;
  std::mutex clientsMutex_;
  struct WsClient { int fd; void* ssl; };  // ssl null = plain HTTP
  std::vector<WsClient> wsClients_;
  std::string route(const std::string& method, const std::string& path,
                    const std::map<std::string, std::string>& query,
                    const std::map<std::string, std::string>& headers,
                    const std::string& body, bool* upgrade, std::string* wsKey);
  void serveLoop(int listenFd, bool tls);
  void handleClient(int fd, void* ssl);  // ssl null = plain HTTP
  bool startTls();  // the only listener since 0.3.35: failure = no service port
  friend struct ServiceThreadHelper;
};

std::string urlDecode(const std::string& s);
std::map<std::string, std::string> parseQuery(const std::string& qs);

// ---------------------------------------------------------------- 0.3.36 media & file ops
namespace media {
Json probeAudioFile(const std::string& absPath, const std::string& relPath);
Json processWavFile(const std::string& srcAbs, const std::string& dstAbs,
                    const Json& options);
Json scanExpansions(const std::string& cardRoot,
                    const std::string& internalRoot,
                    const std::string& currentFolderRel,
                    const std::string& kitHomeRel);
Json inspectKitOrKeygroup(const std::string& absPath,
                          const std::string& relPath,
                          const std::string& cardRoot,
                          const std::string& internalRoot);
Json inspectSxqFile(const std::string& absPath, const std::string& relPath);
Json listXpnEntries(const std::string& absPath, const std::string& relPath);
Json unpackXpn(const std::string& xpnAbs, const std::string& destDirAbs,
               bool overwrite);
}  // namespace media

namespace fileops {
Json trashList(const PathGuard& card, const InternalGuard& internal);
Json deleteToTrash(const PathGuard& card, const InternalGuard& internal,
                   const std::string& rootKind, const std::string& rel,
                   const std::string& loadedProjectRel, bool confirm);
Json restoreFromTrash(const PathGuard& card, const InternalGuard& internal,
                      const std::string& trashId, bool confirm, bool overwrite);
Json renamePath(const PathGuard& card, const InternalGuard& internal,
                const std::string& rootKind, const std::string& rel,
                const std::string& newName,
                const std::string& loadedProjectRel);
Json moveOrCopyPath(const PathGuard& card, const InternalGuard& internal,
                    const std::string& rootKind, const std::string& srcRel,
                    const std::string& dstRel, bool isMove, bool confirm,
                    bool overwrite, const std::string& loadedProjectRel);
Json makeDirectory(const PathGuard& card, const InternalGuard& internal,
                   const std::string& rootKind, const std::string& rel);
Json listSnapshots(const PathGuard& card);
Json restoreSnapshot(const PathGuard& card, const std::string& snapshotName,
                     bool confirm);
Json listCrashDumps(const PathGuard& card);
int64_t fileModifiedEpoch(const std::string& absPath);
Json fileEntryJson(const std::string& name, bool isDir, uint64_t size,
                   int64_t modifiedEpoch);
}  // namespace fileops

}  // namespace wingman
