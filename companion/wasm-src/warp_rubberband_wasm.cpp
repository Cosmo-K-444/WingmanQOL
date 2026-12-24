// WingmanQOL Companion WASM wrapper: Rubber Band R3 (single-threaded, -fno-exceptions).
// Modes: 0=Standard, 1=Formant (0..100%), 2=Re-Pitch (cubic Hermite resample).
#include "rubberband/rubberband/RubberBandStretcher.h"
#include "repitch.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <vector>

extern "C" {

// WASI musl reactor builds omit libc++abi exception runtime. Provide minimal
// abort stubs so RubberBandSingle.cpp's unreachable error throws link cleanly.
void* __cxa_allocate_exception(size_t) { std::abort(); }
void __cxa_throw(void*, void*, void (*)(void*)) { std::abort(); }
void* __cxa_begin_catch(void*) { std::abort(); }
void __cxa_end_catch() {}

__attribute__((export_name("wasm_malloc")))
void* wasm_malloc(size_t bytes) {
  return std::malloc(bytes > 0 ? bytes : 1);
}

__attribute__((export_name("wasm_free")))
void wasm_free(void* ptr) {
  std::free(ptr);
}

__attribute__((export_name("warp_rubberband_pcm")))
int warp_rubberband_pcm(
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

  using namespace RubberBand;
  const double pitchScale = std::pow(2.0, semitones / 12.0);
  const bool formantMode = (mode == 1);
  RubberBandStretcher::Options opts =
      RubberBandStretcher::OptionProcessOffline |
      RubberBandStretcher::OptionEngineFiner |
      RubberBandStretcher::OptionWindowStandard |
      RubberBandStretcher::OptionTransientsCrisp |
      RubberBandStretcher::OptionDetectorCompound |
      RubberBandStretcher::OptionPhaseLaminar |
      RubberBandStretcher::OptionThreadingNever |
      RubberBandStretcher::OptionSmoothingOff |
      RubberBandStretcher::OptionPitchHighQuality |
      RubberBandStretcher::OptionChannelsApart |
      (formantMode ? RubberBandStretcher::OptionFormantPreserved
                   : RubberBandStretcher::OptionFormantShifted);

  std::map<size_t, size_t> keyMap;
  if (timeMapPairs && numPairs >= 2) {
    size_t lastSrc = 0, lastDst = 0;
    bool first = true;
    for (int i = 0; i < numPairs; ++i) {
      int32_t sRaw = timeMapPairs[i * 2];
      int32_t dRaw = timeMapPairs[i * 2 + 1];
      if (sRaw < 0 || dRaw < 0) continue;
      size_t s = std::min<size_t>(static_cast<size_t>(sRaw), static_cast<size_t>(inFrames));
      size_t d = std::min<size_t>(static_cast<size_t>(dRaw), static_cast<size_t>(outFrames));
      if (!first && (s <= lastSrc || d <= lastDst)) continue;
      keyMap[s] = d;
      lastSrc = s;
      lastDst = d;
      first = false;
    }
    if (!keyMap.empty() && keyMap.find(0) == keyMap.end() &&
        keyMap.begin()->first > 0 && keyMap.begin()->second > 0) {
      keyMap[0] = 0;
    }
    if (!keyMap.empty() && keyMap.rbegin()->first < static_cast<size_t>(inFrames)) {
      keyMap[static_cast<size_t>(inFrames)] = static_cast<size_t>(outFrames);
    }
  }
  const double effectiveRatio =
      (keyMap.size() >= 2)
          ? (static_cast<double>(outFrames) / static_cast<double>(std::max(1, inFrames)))
          : timeFactor;

  RubberBandStretcher rb(static_cast<size_t>(sampleRate),
                         static_cast<size_t>(channels), opts);
  rb.setTimeRatio(effectiveRatio);
  rb.setPitchScale(pitchScale);
  if (formantMode) {
    double f = std::max(0.0, std::min(1.0, formantPct / 100.0));
    rb.setFormantScale(std::pow(pitchScale, -f));
  }
  rb.setExpectedInputDuration(static_cast<size_t>(inFrames));
  if (keyMap.size() >= 2) rb.setKeyFrameMap(keyMap);

  std::vector<std::vector<float>> inBuf(static_cast<size_t>(channels),
                                        std::vector<float>(static_cast<size_t>(inFrames)));
  for (int i = 0; i < inFrames; ++i) {
    for (int c = 0; c < channels; ++c) {
      inBuf[static_cast<size_t>(c)][static_cast<size_t>(i)] =
          inInterleaved[static_cast<size_t>(i) * channels + c];
    }
  }
  std::vector<const float*> inPtr(static_cast<size_t>(channels));
  for (int c = 0; c < channels; ++c) inPtr[static_cast<size_t>(c)] = inBuf[static_cast<size_t>(c)].data();

  rb.study(inPtr.data(), static_cast<size_t>(inFrames), true);
  rb.process(inPtr.data(), static_cast<size_t>(inFrames), true);

  std::vector<std::vector<float>> outBuf(static_cast<size_t>(channels),
                                         std::vector<float>(static_cast<size_t>(outFrames) + 8192, 0.0f));
  size_t got = 0;
  const size_t wantTotal = static_cast<size_t>(outFrames);
  while (got < wantTotal) {
    int avail = rb.available();
    if (avail <= 0) break;
    size_t want = std::min<size_t>(static_cast<size_t>(avail), wantTotal - got);
    std::vector<float*> p(static_cast<size_t>(channels));
    for (int c = 0; c < channels; ++c) p[static_cast<size_t>(c)] = outBuf[static_cast<size_t>(c)].data() + got;
    got += rb.retrieve(p.data(), want);
  }
  for (int i = 0; i < outFrames; ++i) {
    for (int c = 0; c < channels; ++c) {
      outInterleaved[static_cast<size_t>(i) * channels + c] =
          outBuf[static_cast<size_t>(c)][static_cast<size_t>(i)];
    }
  }
  return static_cast<int>(std::min<size_t>(got, wantTotal));
}

}  // extern "C"
