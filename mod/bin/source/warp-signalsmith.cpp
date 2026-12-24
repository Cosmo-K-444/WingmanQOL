// Usage: warp-signalsmith input.wav output.wav timeFactor semitones [--timemap file.txt]
// timemap file: lines of "<sourceFrame> <targetFrame>" (strictly monotonic).
#include "signalsmith-stretch/signalsmith-stretch.h"
#include "wav16.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

struct Wrap {
  std::vector<std::vector<float>>* ch;
  float* operator[](int c) { return (*ch)[c].data(); }
};

static bool loadTimeMap(const char* path, size_t inLen, size_t& outLen,
                        std::vector<std::pair<size_t, size_t>>& pts) {
  std::ifstream f(path);
  if (!f) {
    std::cerr << "failed to open timemap file: " << path << "\n";
    return false;
  }
  pts.clear();
  std::string line;
  while (std::getline(f, line)) {
    auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    std::istringstream iss(line);
    size_t s = 0, d = 0;
    if (!(iss >> s >> d)) continue;
    if (s > inLen) s = inLen;
    if (!pts.empty() && (s <= pts.back().first || d <= pts.back().second)) continue;
    pts.emplace_back(s, d);
  }
  if (pts.empty()) {
    std::cerr << "timemap file has no valid pairs\n";
    return false;
  }
  if (pts.front().first > 0 && pts.front().second > 0) {
    pts.insert(pts.begin(), {0, 0});
  }
  if (pts.back().first < inLen) {
    size_t rem = inLen - pts.back().first;
    pts.emplace_back(inLen, pts.back().second + rem);
  }
  outLen = pts.back().second;
  return outLen > 0 && pts.size() >= 2;
}

int main(int argc, char** argv) {
  if (argc != 5 && argc != 7) {
    std::cerr << "usage: warp-signalsmith input.wav output.wav timeFactor semitones [--timemap file.txt]\n";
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
  std::vector<std::pair<size_t, size_t>> pts;
  if (timeMapPath) {
    if (!loadTimeMap(timeMapPath, in.length(), outLen, pts)) return 2;
  }

  Wav16 out;
  out.channels = in.channels;
  out.sampleRate = in.sampleRate;
  out.ch.assign(in.channels, std::vector<float>(outLen, 0.0f));

  if (!timeMapPath) {
    signalsmith::stretch::SignalsmithStretch<float> st;
    st.presetDefault(in.channels, static_cast<float>(in.sampleRate));
    st.setTransposeSemitones(static_cast<float>(semis));
    Wrap iw{&in.ch}, ow{&out.ch};
    st.exact(iw, static_cast<int>(in.length()), ow, static_cast<int>(outLen));
  } else {
    // Piecewise variable stretch with short boundary crossfade overlap.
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

      std::vector<std::vector<float>> segIn(in.channels, std::vector<float>(extSrcLen, 0.0f));
      std::vector<std::vector<float>> segOut(in.channels, std::vector<float>(extDstLen, 0.0f));
      for (int c = 0; c < in.channels; ++c) {
        std::copy(in.ch[c].begin() + static_cast<std::ptrdiff_t>(extS0),
                  in.ch[c].begin() + static_cast<std::ptrdiff_t>(extS0 + extSrcLen),
                  segIn[c].begin());
      }
      signalsmith::stretch::SignalsmithStretch<float> st;
      st.presetDefault(in.channels, static_cast<float>(in.sampleRate));
      st.setTransposeSemitones(static_cast<float>(semis));
      Wrap iw{&segIn}, ow{&segOut};
      st.exact(iw, static_cast<int>(extSrcLen), ow, static_cast<int>(extDstLen));

      size_t outStart = d0 - pre;
      for (size_t i = 0; i < extDstLen; ++i) {
        size_t o = outStart + i;
        if (o >= outLen) break;
        if (i < pre) {
          float w = static_cast<float>(i + 1) / static_cast<float>(pre + 1);
          for (int c = 0; c < in.channels; ++c) {
            out.ch[c][o] = out.ch[c][o] * (1.0f - w) + segOut[c][i] * w;
          }
        } else {
          for (int c = 0; c < in.channels; ++c) {
            out.ch[c][o] = segOut[c][i];
          }
        }
      }
    }
  }

  if (!out.write(argv[2])) {
    std::cerr << "failed to write WAV\n";
    return 1;
  }
  std::cout << "signalsmith " << in.length() << " -> " << outLen << " samples"
            << (timeMapPath ? (" timemap=" + std::to_string(pts.size())) : "")
            << "\n";
  return 0;
}
