// WingmanQOL Companion WASM wrapper: Signalsmith Stretch (single-threaded, -fno-exceptions).
// Modes: 0=Standard, 1=Formant (0..100%), 2=Re-Pitch (cubic Hermite resample).
#include "signalsmith-stretch/signalsmith-stretch.h"
#include "repitch.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace {
struct Wrap {
  std::vector<std::vector<float>>* ch;
  float* operator[](int c) { return (*ch)[static_cast<size_t>(c)].data(); }
};
}  // namespace

extern "C" {

__attribute__((export_name("wasm_malloc")))
void* wasm_malloc(size_t bytes) {
  return std::malloc(bytes > 0 ? bytes : 1);
}

__attribute__((export_name("wasm_free")))
void wasm_free(void* ptr) {
  std::free(ptr);
}

__attribute__((export_name("warp_signalsmith_pcm")))
int warp_signalsmith_pcm(
    const float* inInterleaved,
    int inFrames,
    int channels,
    int sampleRate,
    double timeFactor,
    double semitones,
    int mode,
    double formantPct,
    const int32_t* timeMapPairs,
    int numPairs,
    float* outInterleaved,
    int outFrames) {
  if (!inInterleaved || !outInterleaved || inFrames < 1 || channels < 1 ||
      channels > 8 || sampleRate < 8000 || outFrames < 1 || !(timeFactor > 0.0)) {
    return -1;
  }
  if (mode == 2) {
    return repitchInterleaved(inInterleaved, inFrames, channels,
                              timeMapPairs, numPairs, outInterleaved, outFrames);
  }

  std::vector<std::vector<float>> inBuf(static_cast<size_t>(channels),
                                        std::vector<float>(static_cast<size_t>(inFrames)));
  for (int i = 0; i < inFrames; ++i) {
    for (int c = 0; c < channels; ++c) {
      inBuf[static_cast<size_t>(c)][static_cast<size_t>(i)] =
          inInterleaved[static_cast<size_t>(i) * channels + c];
    }
  }
  std::vector<std::vector<float>> outBuf(static_cast<size_t>(channels),
                                         std::vector<float>(static_cast<size_t>(outFrames), 0.0f));

  auto configure = [&](signalsmith::stretch::SignalsmithStretch<float>& st) {
    st.presetDefault(channels, static_cast<float>(sampleRate));
    st.setTransposeSemitones(static_cast<float>(semitones));
    if (mode == 1) {
      double f = std::max(0.0, std::min(1.0, formantPct / 100.0));
      float factor = static_cast<float>(std::pow(2.0, (-semitones * f) / 12.0));
      st.setFormantFactor(factor, false);
    } else {
      st.setFormantFactor(1.0f, false);
    }
  };

  std::vector<std::pair<size_t, size_t>> pts;
  if (timeMapPairs && numPairs >= 2) {
    for (int i = 0; i < numPairs; ++i) {
      int32_t sRaw = timeMapPairs[i * 2];
      int32_t dRaw = timeMapPairs[i * 2 + 1];
      if (sRaw < 0 || dRaw < 0) continue;
      size_t s = std::min<size_t>(static_cast<size_t>(sRaw), static_cast<size_t>(inFrames));
      size_t d = std::min<size_t>(static_cast<size_t>(dRaw), static_cast<size_t>(outFrames));
      if (!pts.empty() && (s <= pts.back().first || d <= pts.back().second)) continue;
      pts.emplace_back(s, d);
    }
    if (!pts.empty() && pts.front().first > 0 && pts.front().second > 0) {
      pts.insert(pts.begin(), {0, 0});
    }
    if (!pts.empty() && pts.back().first < static_cast<size_t>(inFrames)) {
      pts.emplace_back(static_cast<size_t>(inFrames), static_cast<size_t>(outFrames));
    }
  }

  if (pts.size() < 2) {
    signalsmith::stretch::SignalsmithStretch<float> st;
    configure(st);
    Wrap iw{&inBuf}, ow{&outBuf};
    st.exact(iw, inFrames, ow, outFrames);
  } else {
    constexpr size_t kMaxFade = 64;
    for (size_t seg = 0; seg + 1 < pts.size(); ++seg) {
      size_t s0 = pts[seg].first;
      size_t s1 = pts[seg + 1].first;
      size_t d0 = pts[seg].second;
      size_t d1 = pts[seg + 1].second;
      if (s1 <= s0 || d1 <= d0) continue;
      size_t srcLen = s1 - s0;
      size_t dstLen = d1 - d0;
      size_t pre = (seg > 0) ? std::min({kMaxFade, s0, d0, dstLen / 4}) : 0;
      size_t extS0 = s0 - pre;
      size_t extSrcLen = srcLen + pre;
      size_t extDstLen = dstLen + pre;

      std::vector<std::vector<float>> segIn(static_cast<size_t>(channels),
                                            std::vector<float>(extSrcLen, 0.0f));
      std::vector<std::vector<float>> segOut(static_cast<size_t>(channels),
                                             std::vector<float>(extDstLen, 0.0f));
      for (int c = 0; c < channels; ++c) {
        std::copy(inBuf[static_cast<size_t>(c)].begin() + static_cast<std::ptrdiff_t>(extS0),
                  inBuf[static_cast<size_t>(c)].begin() + static_cast<std::ptrdiff_t>(extS0 + extSrcLen),
                  segIn[static_cast<size_t>(c)].begin());
      }
      signalsmith::stretch::SignalsmithStretch<float> st;
      configure(st);
      Wrap iw{&segIn}, ow{&segOut};
      st.exact(iw, static_cast<int>(extSrcLen), ow, static_cast<int>(extDstLen));

      size_t outStart = d0 - pre;
      for (size_t i = 0; i < extDstLen; ++i) {
        size_t o = outStart + i;
        if (o >= static_cast<size_t>(outFrames)) break;
        if (i < pre) {
          float w = static_cast<float>(i + 1) / static_cast<float>(pre + 1);
          for (int c = 0; c < channels; ++c) {
            outBuf[static_cast<size_t>(c)][o] =
                outBuf[static_cast<size_t>(c)][o] * (1.0f - w) +
                segOut[static_cast<size_t>(c)][i] * w;
          }
        } else {
          for (int c = 0; c < channels; ++c) {
            outBuf[static_cast<size_t>(c)][o] = segOut[static_cast<size_t>(c)][i];
          }
        }
      }
    }
  }

  for (int i = 0; i < outFrames; ++i) {
    for (int c = 0; c < channels; ++c) {
      outInterleaved[static_cast<size_t>(i) * channels + c] =
          outBuf[static_cast<size_t>(c)][static_cast<size_t>(i)];
    }
  }
  return outFrames;
}

}  // extern "C"
