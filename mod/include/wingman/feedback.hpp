// WingmanQOL feedback loop detection (0.3.35, approved spec 18 Dec
// 2026). Pure, deterministic, host-testable: no stock addresses, no
// unit IO. Callers supply routing settings, level frames and
// spectrum frames; the detectors never invent data. When a data
// source is missing the detectors report missing plainly -- they
// never silently pass as safe.
//
// Three layers:
//   1. route graph cycle check before a route starts
//   2. level growth / sustained overload while the route is active
//   3. narrowband howl while the route is active
// Stop rule: 2 of 3 signs agree, or sustained clipping while the
// cycle route is active. Narrowband alone never stops; level rise
// alone never stops unless cycle active or howl agrees.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "wingman/json.hpp"

namespace wingman {

// ------------------------------------------------------------ layer 1
struct RouteGraph {
  // false = route graph data missing: UI says missing plainly, log
  // says missing. Never guess cycle state from missing data.
  bool valid = false;
  std::vector<std::string> nodes;
  // Edge A -> B: audio can flow from A to B.
  std::vector<std::pair<std::string, std::string>> edges;
  std::vector<std::string> missingNodes;  // known-shaped but absent
  // Detect a cycle where output can feed back into the same input
  // path. Returns the cycle node path (>= 2 nodes, first == last
  // shape: a -> b -> ... -> a) or nullopt when there is no cycle.
  std::optional<std::vector<std::string>> findCycle() const;
};
// Build the route graph from current routing settings JSON. Nodes
// are audio sources, destinations, monitor/record/USB paths, rear
// input/output, headphone/browser outputs, Audinaut path and
// WingmanQOL routing helper path when present. Missing graph data
// marks the graph invalid and lists what is missing; nothing is
// invented.
RouteGraph routeGraphFromSettings(const Json& routing);

// ------------------------------------------------------------ layer 2
struct LevelFrame {
  int64_t tMs = 0;
  double inRmsDb = -120;    // input RMS dB, -120 = floor/silence
  double outRmsDb = -120;   // output RMS dB
  double inPeakDbfs = -120; // input peak dBFS
  double outPeakDbfs = -120;// output peak dBFS
  long clipCount = 0;       // cumulative clipping count
};
struct LevelGrowthDetector {
  // Approved starting thresholds (spec 4):
  int risingFramesNeeded = 6;     // consecutive rising frames
  double riseDbNeeded = 12;       // total rise across those frames
  double peakDbfsThreshold = -1;  // peak reaches -1 dBFS or higher
  int sustainedOverloadMs = 150;  // peak >= threshold for this long
  int clipFramesNeeded = 3;       // clipping increases 3 consecutive
  // Frame interval to report (25 ms preferred; nearest available
  // reported by the caller via frame timestamps).
  int frameIntervalMs = 25;
  bool hasData = false;           // false = no level data at all

  // Feed one frame. Returns true when the level-growth sign is
  // detected (rising frames + rise amount or peak, or sustained
  // overload). Missing data keeps hasData false and never detects.
  bool feed(const LevelFrame& f);
  void reset();
  // Last values for the Debug Black Box log.
  double lastInRmsDb = -120, lastOutRmsDb = -120;
  double lastInPeakDbfs = -120, lastOutPeakDbfs = -120;
  long lastClipCount = 0;
  int risingStreak = 0;
  bool signDetected = false;
  std::string signDetail;

 private:
  bool seeded_ = false;
  double prevRms_ = -120;
  double streakStartRms_ = -120;
  long prevClip_ = 0;
  int clipStreak_ = 0;
  int64_t overloadStartMs_ = 0;
  bool overloadActive_ = false;
};

// ------------------------------------------------------------ layer 3
struct SpectrumFrame {
  int64_t tMs = 0;
  // Magnitude spectrum in dB (arbitrary consistent reference),
  // bin i centred at i * binHz.
  std::vector<double> magDb;
  double binHz = 0;
};
struct PeakInfo {
  double freqHz = 0;
  double magDb = 0;
  double prominenceDb = 0;  // above surrounding spectrum
  double q = 0;             // peak Q (centre / bandwidth estimate)
};
// Small FFT (iterative radix-2, zero-padded to a power of two) plus
// peak/prominence/Q extraction. Pure and deterministic.
std::vector<double> fftMagnitudeDb(const std::vector<float>& samples,
                                   int sampleRate, int* binCountOut);
PeakInfo findHowlPeak(const SpectrumFrame& f);
struct HowlDetector {
  // Approved starting thresholds (spec 3):
  double minQ = 10;
  double minProminenceDb = 15;
  int risingFramesNeeded = 3;    // consecutive rising frames
  double freqTolerancePct = 2;   // +-2 percent across those frames
  bool hasData = false;          // false = no audio sample data
  bool feed(const SpectrumFrame& f);
  void reset();
  double lastPeakHz = 0;
  double lastProminenceDb = 0;
  int risingStreak = 0;
  bool signDetected = false;
  std::string signDetail;

 private:
  double prevPeakHz_ = -1;
  double prevPeakMag_ = -1e9;
};
// Convert monitored audio samples to a SpectrumFrame using the
// approved spectrum interval (50 ms preferred, nearest available
// reported). Returns false when samples are missing/too short; the
// caller must then report the detector unavailable, never pretend.
bool spectrumFromSamples(const std::vector<float>& samples,
                         int sampleRate, SpectrumFrame* out);

// ------------------------------------------------------------ stop rule
struct FeedbackSigns {
  bool cycleRouteActive = false;  // a. cycle route active
  bool levelGrowthOrOverload = false; // b. level sign
  bool narrowbandHowl = false;    // c. howl sign
  bool sustainedClipping = false; // clipping while cycle active
};
// 2 of 3 signs agree -> stop. Never narrowband alone. Level rise
// alone only when cycle active or howl agrees (the 2-of-3 rule
// already covers it; kept explicit for the unit tests).
bool shouldStopRoute(const FeedbackSigns& signs);
// Immediate stop: sustained clipping while the cycle route is
// active.
bool immediateStopFromClipping(const FeedbackSigns& signs);

// ------------------------------------------------------------ UI status
// Status values per approved spec:
//   Feedback detector active.
//   Feedback detector partial: level data missing.
//   Feedback detector partial: audio sample data missing.
//   Feedback detector unavailable: no level or audio sample data.
//   Feedback loop detected. Route stopped.
// Never show active when a detector is not active; never hide the
// unavailable reason; never mock detector state.
std::string feedbackDetectorStatusText(bool levelDataAvailable,
                                       bool sampleDataAvailable);
inline const char* kFeedbackStoppedText =
    "Feedback loop detected. Route stopped.";

}  // namespace wingman
