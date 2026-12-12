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
#include "wingman/json.hpp"

namespace wingman {

inline const char* kModVersion = "0.2.0-phase2-vm";
inline const char* kTargetFirmware = "1.4.0.8";
inline const char* kModFolderName = "WingmanQOL";
inline const char* kSidecarExtension = ".wmqol";

// ---------------------------------------------------------------- paths
// All card writes go through this guard. Writes are allowed only inside
// <root>/WingmanQOL/ or to a *.wmqol sidecar file under <root>.
// Reads are allowed anywhere under <root> (the card), never outside it.
class PathGuard {
 public:
  explicit PathGuard(std::string root);
  const std::string& root() const { return root_; }
  std::string modDir() const { return root_ + "/" + kModFolderName; }

  // Normalise a client-supplied relative path. Returns nullopt on
  // absolute paths, NUL bytes, or traversal escaping the root.
  std::optional<std::string> normaliseRelative(const std::string& rel) const;
  std::optional<std::string> resolveRead(const std::string& rel) const;
  std::optional<std::string> resolveWrite(const std::string& rel) const;
  bool writeAllowedRelative(const std::string& normalisedRel) const;

 private:
  std::string root_;  // absolute, no trailing slash
  bool underRootCanonical(const std::string& absPath) const;
};

bool endsWith(const std::string& s, const std::string& suffix);
std::string trim(const std::string& s);
bool readFile(const std::string& path, std::string& out);
bool writeFileAtomic(const std::string& path, const std::string& data);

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
  // Copy src (file or directory) into WingmanQOL/snapshots/ before a
  // risky write. Returns snapshot path, or nullopt on failure. Callers
  // must abort the risky write when this fails.
  std::optional<std::string> snapshotBeforeRiskyWrite(const std::string& srcAbsPath,
                                                      const std::string& label);
  // Protect a temp project: copy it into WingmanQOL/temp-protection/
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
struct TrackState {
  int id = 0;
  std::string name;
  double volume = 0.8;
  double pan = 0;          // -1..+1
  bool mute = false;
  bool solo = false;
  std::string color;       // hex, e.g. "#e74c3c"
  std::string sample;      // track-level sample path, may be empty
  std::vector<NoteState> notes;
};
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
  void setBadge(bool on) { badge_ = on; }
  bool badge() const { return badge_; }
  void setConnected(bool c) { connected_ = c; }

  SaveProjectAssessment assessStockSave() const;

  // .wmqol sidecar persistence of the Phase 2 model. Writing touches
  // only doc["phase2"], so unknown sidecar fields survive verbatim;
  // unknown fields inside "phase2" are also preserved on re-write.
  Json phase2ToJson() const;
  bool loadPhase2Json(const Json& phase2, std::string* error = nullptr);
  void writeToSidecar(Sidecar& sidecar) const;
  bool readFromSidecar(const Sidecar& sidecar, std::string* error = nullptr);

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
  int nextTrackId_ = kDefaultTrackCount + 1;
  int nextNoteId_ = 1;
  std::vector<TrackState> tracks_;
  std::vector<PadState> pads_;
  Json routing_ = Json::makeObject();
  Json knobFx_ = Json::makeObject();
  Json phase2Unknown_ = Json::makeObject();  // preserved unknown fields
  mutable std::mutex mutex_;

  TrackState* findTrack(int id);
  const TrackState* findTrack(int id) const;
  bool trackHasSample(const TrackState& track) const;
  SaveProjectAssessment assessStockSaveUnlocked() const;
  Json phase2ToJsonUnlocked() const;
};

// ---------------------------------------------------------------- service
struct ServiceConfig {
  std::string cardRoot;       // writes guarded under here
  std::string bindAddress = "0.0.0.0";
  int port = 7411;
  std::string firmware = kTargetFirmware;
};

class Service {
 public:
  Service(ServiceConfig config, Logger* logger = nullptr);
  bool start();               // binds and serves on a background thread
  void stop();
  int port() const { return boundPort_; }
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
  StateModel state_;
  std::atomic<bool> running_{false};
  int listenFd_ = -1;
  int boundPort_ = 0;
  void* threadImpl_ = nullptr;
  std::mutex clientsMutex_;
  std::vector<int> wsClients_;
  std::string route(const std::string& method, const std::string& path,
                    const std::map<std::string, std::string>& query,
                    const std::map<std::string, std::string>& headers,
                    const std::string& body, bool* upgrade, std::string* wsKey);
  void serveLoop();
  friend struct ServiceThreadHelper;
};

std::string urlDecode(const std::string& s);
std::map<std::string, std::string> parseQuery(const std::string& qs);

}  // namespace wingman
