// WingmanQOL feedback loop detection implementation (0.3.35).
// Pure math and graph logic only; no stock addresses, no unit IO.
#include "wingman/feedback.hpp"
#include <algorithm>
#include <cmath>
#include <functional>

namespace wingman {

namespace {
const char* kNodeSource = "source";
const char* kNodeDest = "destination";
const char* kNodeMonitor = "monitor";
const char* kNodeRecord = "record";
const char* kNodeUsb = "usb";
const char* kNodeRearIn = "rear-in";
const char* kNodeRearOut = "rear-out";
const char* kNodeHeadphone = "headphone";
const char* kNodeBrowser = "browser";
const char* kNodeAudinaut = "audinaut";
const char* kNodeHelper = "routing-helper";
}  // namespace

// ------------------------------------------------------------ layer 1
std::optional<std::vector<std::string>> RouteGraph::findCycle() const {
  if (!valid) return std::nullopt;
  // Adjacency list.
  auto nodeIndex = [&](const std::string& n) -> int {
    for (size_t i = 0; i < nodes.size(); ++i)
      if (nodes[i] == n) return static_cast<int>(i);
    return -1;
  };
  std::vector<std::vector<int>> adj(nodes.size());
  for (const auto& e : edges) {
    int a = nodeIndex(e.first), b = nodeIndex(e.second);
    if (a >= 0 && b >= 0) adj[a].push_back(b);
  }
  // DFS with colours: 0 white, 1 grey (on stack), 2 black (done).
  std::vector<int> colour(nodes.size(), 0);
  std::function<bool(int, std::vector<std::string>&)> dfs =
      [&](int u, std::vector<std::string>& path) -> bool {
    colour[u] = 1;
    path.push_back(nodes[u]);
    for (int v : adj[u]) {
      if (colour[v] == 1) {
        // Found a cycle: trim path to the first occurrence of v so
        // the cycle reads a -> ... -> a.
        auto it = std::find(path.begin(), path.end(), nodes[v]);
        path.assign(it, path.end());
        path.push_back(nodes[v]);
        return true;
      }
      if (colour[v] == 0 && dfs(v, path)) return true;
    }
    path.pop_back();
    colour[u] = 2;
    return false;
  };
  for (size_t i = 0; i < nodes.size(); ++i) {
    if (colour[i] == 0) {
      std::vector<std::string> path;
      if (dfs(static_cast<int>(i), path)) return path;
    }
  }
  return std::nullopt;
}

RouteGraph routeGraphFromSettings(const Json& routing) {
  RouteGraph g;
  g.missingNodes.clear();
  // Known node roles. A node is present when the routing settings
  // carry the matching field; otherwise it is listed missing and no
  // edge is invented for it.
  struct Spec { const char* name; const char* field; };
  const Spec specs[] = {
      {kNodeSource, "source"}, {kNodeDest, "destination"},
      {kNodeMonitor, "monitorPath"}, {kNodeRecord, "recordPath"},
      {kNodeUsb, "usbPath"}, {kNodeRearIn, "rearInput"},
      {kNodeRearOut, "rearOutput"}, {kNodeHeadphone, "headphoneOutput"},
      {kNodeBrowser, "browserOutput"}, {kNodeAudinaut, "audinautPath"},
      {kNodeHelper, "routingHelperPath"},
  };
  bool directionKnown = routing.find("direction") != nullptr &&
                        routing.getString("direction", "").size() > 0;
  if (!directionKnown) {
    g.valid = false;
    g.missingNodes.push_back("direction");
    return g;
  }
  std::string direction = routing.getString("direction", "");
  for (const Spec& s : specs) {
    if (routing.find(s.field) != nullptr) g.nodes.push_back(s.name);
    else g.missingNodes.push_back(s.name);
  }
  // Edges express where audio can flow for the chosen direction.
  // Both-ways and loopback open the feedback edges the spec names.
  auto addEdge = [&](const char* a, const char* b) {
    if (std::find(g.nodes.begin(), g.nodes.end(), a) != g.nodes.end() &&
        std::find(g.nodes.begin(), g.nodes.end(), b) != g.nodes.end())
      g.edges.emplace_back(a, b);
  };
  if (direction == "mpc_to_pc" || direction == "both" ||
      direction == "loopback") {
    addEdge(kNodeSource, kNodeDest);
    addEdge(kNodeSource, kNodeMonitor);
    addEdge(kNodeSource, kNodeRecord);
    addEdge(kNodeSource, kNodeUsb);
    addEdge(kNodeSource, kNodeRearOut);
    addEdge(kNodeSource, kNodeHeadphone);
    addEdge(kNodeSource, kNodeBrowser);
    addEdge(kNodeSource, kNodeAudinaut);
    addEdge(kNodeSource, kNodeHelper);
  }
  if (direction == "pc_to_mpc" || direction == "both" ||
      direction == "loopback") {
    addEdge(kNodeRearIn, kNodeSource);
    addEdge(kNodeUsb, kNodeSource);
    addEdge(kNodeBrowser, kNodeSource);
  }
  // A monitor path open in a both-ways/loopback route is exactly the
  // example cycle: source out -> monitor -> back into source.
  if (direction == "both" || direction == "loopback") {
    addEdge(kNodeMonitor, kNodeSource);
    addEdge(kNodeDest, kNodeSource);
  }
  g.valid = true;
  return g;
}

// ------------------------------------------------------------ layer 2
bool LevelGrowthDetector::feed(const LevelFrame& f) {
  hasData = true;
  lastInRmsDb = f.inRmsDb;
  lastOutRmsDb = f.outRmsDb;
  lastInPeakDbfs = f.inPeakDbfs;
  lastOutPeakDbfs = f.outPeakDbfs;
  lastClipCount = f.clipCount;
  signDetected = false;
  signDetail.clear();
  // Rising streak on the louder of the two channels' RMS.
  double rms = std::max(f.inRmsDb, f.outRmsDb);
  double peak = std::max(f.inPeakDbfs, f.outPeakDbfs);
  if (!seeded_) {
    // First frame establishes baseline only (no false jump from -120 dB floor).
    seeded_ = true;
    prevRms_ = rms;
    streakStartRms_ = rms;
    prevClip_ = f.clipCount;
    risingStreak = 0;
    clipStreak_ = 0;
    if (peak >= peakDbfsThreshold) {
      overloadActive_ = true;
      overloadStartMs_ = f.tMs;
    } else {
      overloadActive_ = false;
    }
    return false;
  }
  if (rms > prevRms_) {
    if (risingStreak == 0) streakStartRms_ = prevRms_;
    ++risingStreak;
  } else {
    risingStreak = 0;
  }
  // Clipping increase streak.
  if (f.clipCount > prevClip_) ++clipStreak_; else clipStreak_ = 0;
  // Sustained overload: peak at/above threshold for sustainedOverloadMs.
  if (peak >= peakDbfsThreshold) {
    if (!overloadActive_) { overloadActive_ = true; overloadStartMs_ = f.tMs; }
    if (f.tMs - overloadStartMs_ >= sustainedOverloadMs) {
      signDetected = true;
      signDetail = "sustained overload: peak " + std::to_string(peak) +
                   " dBFS for " + std::to_string(f.tMs - overloadStartMs_) +
                   " ms";
      prevRms_ = rms; prevClip_ = f.clipCount;
      return true;
    }
  } else {
    overloadActive_ = false;
  }
  // Clipping count increases in clipFramesNeeded consecutive frames.
  if (clipStreak_ >= clipFramesNeeded) {
    signDetected = true;
    signDetail = "clipping increased in " + std::to_string(clipStreak_) +
                 " consecutive frames";
    prevRms_ = rms; prevClip_ = f.clipCount;
    return true;
  }
  // Rising frames: risingFramesNeeded consecutive frames with at
  // least riseDbNeeded total rise across them, or peak reaching the
  // -1 dBFS threshold within the streak.
  if (risingStreak >= risingFramesNeeded) {
    double totalRise = rms - streakStartRms_;
    if (totalRise >= riseDbNeeded || peak >= peakDbfsThreshold) {
      signDetected = true;
      signDetail = "level rise: " + std::to_string(totalRise) +
                   " dB over " + std::to_string(risingStreak) +
                   " frames, peak " + std::to_string(peak) + " dBFS";
      prevRms_ = rms; prevClip_ = f.clipCount;
      return true;
    }
  }
  prevRms_ = rms;
  prevClip_ = f.clipCount;
  return false;
}

void LevelGrowthDetector::reset() {
  seeded_ = false;
  risingStreak = 0;
  signDetected = false;
  signDetail.clear();
  lastInRmsDb = lastOutRmsDb = lastInPeakDbfs = lastOutPeakDbfs = -120;
  lastClipCount = 0;
  prevRms_ = -120;
  streakStartRms_ = -120;
  prevClip_ = 0;
  clipStreak_ = 0;
  overloadActive_ = false;
  overloadStartMs_ = 0;
}

// ------------------------------------------------------------ layer 3
std::vector<double> fftMagnitudeDb(const std::vector<float>& samples,
                                   int sampleRate, int* binCountOut) {
  // Zero-pad to the next power of two.
  size_t n = 1;
  while (n < samples.size()) n <<= 1;
  if (n == 0) n = 1;
  std::vector<double> re(n, 0.0), im(n, 0.0);
  for (size_t i = 0; i < samples.size(); ++i) re[i] = samples[i];
  // Iterative radix-2.
  for (size_t i = 1, j = 0; i < n; ++i) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(re[i], re[j]), std::swap(im[i], im[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    double ang = -2 * M_PI / static_cast<double>(len);
    for (size_t i = 0; i < n; i += len) {
      for (size_t k = 0; k < len / 2; ++k) {
        double wr = std::cos(ang * k), wi = std::sin(ang * k);
        size_t a = i + k, b = i + k + len / 2;
        double tr = wr * re[b] - wi * im[b];
        double ti = wr * im[b] + wi * re[b];
        re[b] = re[a] - tr; im[b] = im[a] - ti;
        re[a] += tr; im[a] += ti;
      }
    }
  }
  int bins = static_cast<int>(n / 2);
  if (binCountOut) *binCountOut = bins;
  std::vector<double> mag(bins, 0.0);
  for (int i = 0; i < bins; ++i) {
    double m = std::sqrt(re[i] * re[i] + im[i] * im[i]);
    mag[i] = 20.0 * std::log10(std::max(m, 1e-9));
  }
  (void)sampleRate;
  return mag;
}

PeakInfo findHowlPeak(const SpectrumFrame& f) {
  PeakInfo p;
  if (f.magDb.empty() || f.binHz <= 0) return p;
  size_t best = 0;
  for (size_t i = 1; i + 1 < f.magDb.size(); ++i)
    if (f.magDb[i] > f.magDb[best]) best = i;
  // Prominence: above the surrounding spectrum (edges of a window).
  size_t win = std::min<size_t>(f.magDb.size() / 4, 64);
  if (win < 1) win = 1;
  size_t lo = best > win ? best - win : 0;
  size_t hi = std::min(f.magDb.size() - 1, best + win);
  double surround = 0; int cnt = 0;
  for (size_t i = lo; i <= hi; ++i)
    if (i != best) { surround += f.magDb[i]; ++cnt; }
  if (cnt > 0) surround /= static_cast<double>(cnt);
  p.freqHz = static_cast<double>(best) * f.binHz;
  p.magDb = f.magDb[best];
  p.prominenceDb = p.magDb - surround;
  // Q estimate: centre / bandwidth, bandwidth from half-power width.
  double half = p.magDb - 3.0;
  size_t l = best, r = best;
  while (l > 0 && f.magDb[l] >= half) --l;
  while (r + 1 < f.magDb.size() && f.magDb[r] >= half) ++r;
  double bwHz = static_cast<double>(r - l) * f.binHz;
  p.q = bwHz > 0 ? p.freqHz / bwHz : 0;
  return p;
}

bool HowlDetector::feed(const SpectrumFrame& f) {
  hasData = true;
  PeakInfo p = findHowlPeak(f);
  lastPeakHz = p.freqHz;
  lastProminenceDb = p.prominenceDb;
  signDetected = false;
  signDetail.clear();
  bool narrow = p.q > minQ && p.prominenceDb > minProminenceDb;
  if (narrow && p.magDb > prevPeakMag_ && prevPeakHz_ > 0 &&
      std::abs(p.freqHz - prevPeakHz_) <=
          prevPeakHz_ * freqTolerancePct / 100.0) {
    // Narrow peak keeps rising over consecutive frames at a stable
    // frequency (within +-freqTolerancePct).
    ++risingStreak;
  } else if (narrow) {
    risingStreak = 1;
  } else {
    risingStreak = 0;
  }
  if (narrow) { prevPeakHz_ = p.freqHz; prevPeakMag_ = p.magDb; }
  else { prevPeakHz_ = -1; prevPeakMag_ = -1e9; }
  if (risingStreak >= risingFramesNeeded) {
    signDetected = true;
    signDetail = "narrowband howl: " + std::to_string(p.freqHz) +
                 " Hz, Q " + std::to_string(p.q) + ", prominence " +
                 std::to_string(p.prominenceDb) + " dB, rising " +
                 std::to_string(risingStreak) + " frames";
    return true;
  }
  return false;
}

void HowlDetector::reset() {
  risingStreak = 0;
  signDetected = false;
  signDetail.clear();
  lastPeakHz = 0;
  lastProminenceDb = 0;
  prevPeakHz_ = -1;
  prevPeakMag_ = -1e9;
}

bool spectrumFromSamples(const std::vector<float>& samples,
                         int sampleRate, SpectrumFrame* out) {
  if (samples.empty() || sampleRate <= 0) return false;
  // Spectrum interval 50 ms preferred; use what the samples cover.
  int wanted = static_cast<int>(sampleRate * 0.05);
  size_t n = std::min(samples.size(), static_cast<size_t>(wanted));
  std::vector<float> window(samples.begin(), samples.begin() + n);
  int bins = 0;
  out->magDb = fftMagnitudeDb(window, sampleRate, &bins);
  out->binHz = n > 0 ? static_cast<double>(sampleRate) / n : 0;
  out->tMs = 0;
  return bins > 0;
}

// ------------------------------------------------------------ stop rule
bool shouldStopRoute(const FeedbackSigns& signs) {
  int agreeing = (signs.cycleRouteActive ? 1 : 0) +
                 (signs.levelGrowthOrOverload ? 1 : 0) +
                 (signs.narrowbandHowl ? 1 : 0);
  return agreeing >= 2;
}
bool immediateStopFromClipping(const FeedbackSigns& signs) {
  return signs.cycleRouteActive && signs.sustainedClipping;
}

// ------------------------------------------------------------ UI status
std::string feedbackDetectorStatusText(bool levelDataAvailable,
                                       bool sampleDataAvailable) {
  if (levelDataAvailable && sampleDataAvailable)
    return "Feedback detector active.";
  if (levelDataAvailable && !sampleDataAvailable)
    return "Feedback detector partial: audio sample data missing.";
  if (!levelDataAvailable && sampleDataAvailable)
    return "Feedback detector partial: level data missing.";
  return "Feedback detector unavailable: no level or audio sample data.";
}

}  // namespace wingman
