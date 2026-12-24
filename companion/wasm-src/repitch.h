#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Clean cubic Hermite resampling for Re-Pitch mode (linked pitch & speed,
// zero phase-vocoder artifacts). Optional monotonic timemap pairs override
// linear position mapping.
inline int repitchInterleaved(
    const float* inInterleaved,
    int inFrames,
    int channels,
    const int32_t* timeMapPairs,
    int numPairs,
    float* outInterleaved,
    int outFrames) {
  if (!inInterleaved || !outInterleaved || inFrames < 2 || channels < 1 || outFrames < 1) {
    return -1;
  }
  auto sampleAt = [&](double srcPos, int ch) -> float {
    if (srcPos <= 0.0) return inInterleaved[ch];
    double maxPos = static_cast<double>(inFrames - 1);
    if (srcPos >= maxPos) return inInterleaved[static_cast<size_t>(inFrames - 1) * channels + ch];
    int i1 = static_cast<int>(std::floor(srcPos));
    double t = srcPos - static_cast<double>(i1);
    int i0 = std::max(0, i1 - 1);
    int i2 = std::min(inFrames - 1, i1 + 1);
    int i3 = std::min(inFrames - 1, i1 + 2);
    float y0 = inInterleaved[static_cast<size_t>(i0) * channels + ch];
    float y1 = inInterleaved[static_cast<size_t>(i1) * channels + ch];
    float y2 = inInterleaved[static_cast<size_t>(i2) * channels + ch];
    float y3 = inInterleaved[static_cast<size_t>(i3) * channels + ch];
    float c0 = y1;
    float c1 = 0.5f * (y2 - y0);
    float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    float tf = static_cast<float>(t);
    return ((c3 * tf + c2) * tf + c1) * tf + c0;
  };

  int seg = 0;
  for (int i = 0; i < outFrames; ++i) {
    double srcPos = 0.0;
    if (timeMapPairs && numPairs >= 2) {
      double d = static_cast<double>(i);
      while (seg + 1 < numPairs - 1 && static_cast<double>(timeMapPairs[(seg + 1) * 2 + 1]) < d) {
        ++seg;
      }
      double s0 = static_cast<double>(timeMapPairs[seg * 2]);
      double d0 = static_cast<double>(timeMapPairs[seg * 2 + 1]);
      double s1 = static_cast<double>(timeMapPairs[(seg + 1) * 2]);
      double d1 = static_cast<double>(timeMapPairs[(seg + 1) * 2 + 1]);
      double span = (d1 > d0) ? (d1 - d0) : 1.0;
      double frac = std::max(0.0, std::min(1.0, (d - d0) / span));
      srcPos = s0 + (s1 - s0) * frac;
    } else {
      double den = static_cast<double>(std::max(1, outFrames - 1));
      srcPos = (static_cast<double>(i) / den) * static_cast<double>(inFrames - 1);
    }
    for (int c = 0; c < channels; ++c) {
      outInterleaved[static_cast<size_t>(i) * channels + c] = sampleAt(srcPos, c);
    }
  }
  return outFrames;
}
