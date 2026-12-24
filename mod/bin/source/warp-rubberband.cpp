// Usage: warp-rubberband input.wav output.wav timeFactor semitones [--timemap file.txt]
// timemap file: lines of "<sourceFrame> <targetFrame>" (strictly monotonic).
#include "rubberband/rubberband/RubberBandStretcher.h"
#include "wav16.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static bool loadTimeMap(const char* path, size_t inLen, size_t& outLen,
                        std::map<size_t, size_t>& km) {
  std::ifstream f(path);
  if (!f) {
    std::cerr << "failed to open timemap file: " << path << "\n";
    return false;
  }
  km.clear();
  std::string line;
  size_t lastSrc = 0, lastDst = 0;
  bool first = true;
  while (std::getline(f, line)) {
    auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream iss(line);
    size_t s = 0, d = 0;
    if (!(iss >> s >> d)) continue;
    if (s > inLen) s = inLen;
    if (!first && (s <= lastSrc || d <= lastDst)) continue;
    km[s] = d;
    lastSrc = s;
    lastDst = d;
    first = false;
  }
  if (km.empty()) {
    std::cerr << "timemap file has no valid pairs\n";
    return false;
  }
  if (km.find(0) == km.end() && km.begin()->first > 0 && km.begin()->second > 0) {
    km[0] = 0;
  }
  auto last = km.rbegin();
  if (last->first < inLen) {
    size_t rem = inLen - last->first;
    km[inLen] = last->second + rem;
  }
  outLen = km.rbegin()->second;
  return outLen > 0;
}

int main(int argc, char** argv) {
  if (argc != 5 && argc != 7) {
    std::cerr << "usage: warp-rubberband input.wav output.wav timeFactor semitones [--timemap file.txt]\n";
    return 2;
  }
  const char* timeMapPath = nullptr;
  if (argc == 7) {
    if (std::strcmp(argv[5], "--timemap") != 0) {
      std::cerr << "unknown option: " << argv[5] << "\n";
      return 2;
    }
    timeMapPath = argv[6];
  }
  Wav16 in;
  if (!in.read(argv[1])) {
    std::cerr << "failed to read WAV (16-bit PCM or 32-bit float)\n";
    return 1;
  }
  double time = std::atof(argv[3]);
  double semis = std::atof(argv[4]);
  if (!(time > 0)) {
    std::cerr << "timeFactor must be > 0\n";
    return 2;
  }
  size_t outLen = static_cast<size_t>(std::llround(static_cast<double>(in.length()) * time));
  std::map<size_t, size_t> keyMap;
  if (timeMapPath) {
    if (!loadTimeMap(timeMapPath, in.length(), outLen, keyMap)) return 2;
    time = static_cast<double>(outLen) / static_cast<double>(std::max<size_t>(1, in.length()));
  }
  using namespace RubberBand;
  RubberBandStretcher rb(
      static_cast<size_t>(in.sampleRate), static_cast<size_t>(in.channels),
      RubberBandStretcher::OptionProcessOffline |
          RubberBandStretcher::OptionEngineFiner |
          RubberBandStretcher::OptionWindowStandard |
          RubberBandStretcher::OptionTransientsCrisp |
          RubberBandStretcher::OptionDetectorCompound |
          RubberBandStretcher::OptionPhaseLaminar |
          RubberBandStretcher::OptionThreadingNever |
          RubberBandStretcher::OptionSmoothingOff |
          RubberBandStretcher::OptionFormantShifted |
          RubberBandStretcher::OptionPitchHighConsistency |
          RubberBandStretcher::OptionChannelsApart);
  rb.setTimeRatio(time);
  rb.setPitchScale(std::pow(2.0, semis / 12.0));
  rb.setExpectedInputDuration(in.length());
  if (timeMapPath) rb.setKeyFrameMap(keyMap);

  std::vector<const float*> inPtr(in.channels);
  std::vector<std::vector<float>> outBuf(in.channels, std::vector<float>(outLen + 8192, 0.0f));
  for (int c = 0; c < in.channels; ++c) inPtr[c] = in.ch[c].data();
  rb.study(inPtr.data(), in.length(), true);
  rb.process(inPtr.data(), in.length(), true);
  size_t got = 0;
  while (got < outLen) {
    int avail = rb.available();
    if (avail <= 0) break;
    size_t want = std::min<size_t>(static_cast<size_t>(avail), outLen - got);
    std::vector<float*> p(in.channels);
    for (int c = 0; c < in.channels; ++c) p[c] = outBuf[c].data() + got;
    got += rb.retrieve(p.data(), want);
  }
  Wav16 out;
  out.channels = in.channels;
  out.sampleRate = in.sampleRate;
  out.ch.assign(in.channels, std::vector<float>(outLen, 0.0f));
  for (int c = 0; c < in.channels; ++c) {
    for (size_t i = 0; i < outLen; ++i) out.ch[c][i] = outBuf[c][i];
  }
  if (!out.write(argv[2])) {
    std::cerr << "failed to write WAV\n";
    return 1;
  }
  std::cout << "rubberband-r3 " << in.length() << " -> " << outLen
            << " samples retrieved " << got
            << (timeMapPath ? (" timemap=" + std::to_string(keyMap.size())) : "")
            << "\n";
  return 0;
}
