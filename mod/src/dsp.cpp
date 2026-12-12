// WingmanQOL Phase 2 pure DSP + mDNS packet helpers.
// F10 transient detection / chop, F13 tuner + key detection, and the
// wingman.local mDNS A-record builder/parser. Everything here is a
// pure function of its inputs (synthetic-audio host tests cover it);
// nothing touches the unit, sockets, or any stock address. The mDNS
// code is UNTESTED ON UNIT and starts no responder thread.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace wingman {
namespace {

double clampd(double v, double lo, double hi) {
  return std::max(lo, std::min(hi, v));
}
bool usableAudio(const std::vector<float>& s, double sampleRate) {
  return !s.empty() && std::isfinite(sampleRate) && sampleRate >= 1000 &&
         sampleRate <= 384000;
}
double frameRms(const std::vector<float>& s, size_t begin, size_t end) {
  if (begin >= end || begin >= s.size()) return 0;
  end = std::min(end, s.size());
  double sum = 0;
  for (size_t i = begin; i < end; ++i) {
    double v = std::isfinite(s[i]) ? s[i] : 0;
    sum += v * v;
  }
  return std::sqrt(sum / static_cast<double>(end - begin));
}

const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F",
                              "F#", "G", "G#", "A", "A#", "B"};

}  // namespace

Slice measureSlice(const std::vector<float>& samples, int64_t start, int64_t end) {
  Slice slice;
  int64_t n = static_cast<int64_t>(samples.size());
  slice.startSample = std::max<int64_t>(0, std::min(start, n));
  slice.endSample = std::max(slice.startSample, std::min(end, n));
  double sum = 0;
  for (int64_t i = slice.startSample; i < slice.endSample; ++i) {
    double v = std::isfinite(samples[static_cast<size_t>(i)])
                   ? samples[static_cast<size_t>(i)] : 0;
    slice.peak = std::max(slice.peak, std::fabs(v));
    sum += v * v;
  }
  int64_t len = slice.endSample - slice.startSample;
  slice.rms = len > 0 ? std::sqrt(sum / static_cast<double>(len)) : 0;
  return slice;
}

// ------------------------------------------------------------ F10 chop
std::vector<int64_t> detectTransients(const std::vector<float>& samples,
                                      double sampleRate,
                                      const TransientOptions& options) {
  std::vector<int64_t> onsets;
  if (!usableAudio(samples, sampleRate)) return onsets;
  double sensitivity = clampd(options.sensitivity, 0, 1);
  double minSliceMs = clampd(options.minSliceMs, 1, 10000);
  int64_t minGap = std::max<int64_t>(
      1, static_cast<int64_t>(std::llround(minSliceMs * sampleRate / 1000.0)));

  // ~5 ms hop, ~10 ms energy window.
  size_t hop = std::max<size_t>(32, static_cast<size_t>(sampleRate / 200));
  size_t win = hop * 2;
  size_t frames = (samples.size() + hop - 1) / hop;
  std::vector<double> rms(frames);
  double peakRms = 0;
  for (size_t f = 0; f < frames; ++f) {
    rms[f] = frameRms(samples, f * hop, f * hop + win);
    peakRms = std::max(peakRms, rms[f]);
  }
  if (peakRms <= 1e-6) return onsets;  // silence

  // Sensitivity maps to an absolute floor (fraction of the loudest
  // frame) and a rise factor over the previous frame's energy.
  double floorRms = peakRms * (0.30 - 0.28 * sensitivity);   // 0.30 .. 0.02
  double riseFactor = 4.0 - 2.8 * sensitivity;               // 4.0 .. 1.2

  auto refine = [&](size_t frame) -> int64_t {
    // Walk from the frame's peak back to where the attack begins.
    size_t begin = frame * hop;
    size_t end = std::min(samples.size(), begin + win);
    size_t peakAt = begin;
    double peak = 0;
    for (size_t i = begin; i < end; ++i) {
      double v = std::fabs(std::isfinite(samples[i]) ? samples[i] : 0);
      if (v > peak) { peak = v; peakAt = i; }
    }
    size_t at = peakAt;
    double thresh = peak * 0.1;
    while (at > begin &&
           std::fabs(std::isfinite(samples[at - 1]) ? samples[at - 1] : 0) > thresh)
      --at;
    return static_cast<int64_t>(at);
  };

  for (size_t f = 0; f < frames; ++f) {
    if (rms[f] < floorRms) continue;
    bool onset = false;
    if (f == 0) {
      onset = true;  // audio starts hot: first slice starts here
    } else {
      // Compare against the recent past (up to ~30 ms), not just the
      // previous frame, so a decaying tail does not retrigger and a
      // slow swell does not count as a transient.
      double past = 0;
      size_t back = std::min<size_t>(f, 6);
      for (size_t b = 1; b <= back; ++b) past = std::max(past, rms[f - b]);
      // A genuine attack rises well above its immediate predecessor;
      // allow the frame right after a quiet gap even when an older
      // loud frame is still in the look-back window.
      double prev = rms[f - 1];
      onset = rms[f] > prev * riseFactor &&
              (rms[f] > past * (1.0 + 0.5 * (riseFactor - 1.0)) ||
               prev < floorRms);
    }
    if (!onset) continue;
    int64_t at = refine(f);
    if (!onsets.empty() && at - onsets.back() < minGap) continue;
    onsets.push_back(at);
  }
  return onsets;
}

std::vector<Slice> chopSlices(const std::vector<float>& samples,
                              double sampleRate,
                              const TransientOptions& options) {
  std::vector<Slice> slices;
  if (!usableAudio(samples, sampleRate)) return slices;
  std::vector<int64_t> onsets = detectTransients(samples, sampleRate, options);
  int64_t n = static_cast<int64_t>(samples.size());
  if (onsets.empty()) {
    Slice whole = measureSlice(samples, 0, n);
    if (whole.peak > 1e-6) slices.push_back(whole);
    return slices;
  }
  for (size_t i = 0; i < onsets.size(); ++i) {
    int64_t end = (i + 1 < onsets.size()) ? onsets[i + 1] : n;
    if (end > onsets[i]) slices.push_back(measureSlice(samples, onsets[i], end));
  }
  return slices;
}

// ------------------------------------------------------------ F13 tuner
TunerResult estimatePitch(const std::vector<float>& samples, double sampleRate,
                          double minHz, double maxHz) {
  TunerResult result;
  if (!usableAudio(samples, sampleRate) || minHz <= 0 || maxHz <= minHz)
    return result;
  // Analyse at most ~0.5 s from the loudest region start: find the
  // first sample above 10% of peak so leading silence is skipped.
  double peak = 0;
  for (float v : samples)
    if (std::isfinite(v)) peak = std::max(peak, std::fabs(static_cast<double>(v)));
  if (peak <= 1e-4) return result;  // silence
  size_t begin = 0;
  while (begin < samples.size() &&
         std::fabs(std::isfinite(samples[begin]) ? samples[begin] : 0) < peak * 0.1)
    ++begin;
  size_t maxLen = static_cast<size_t>(sampleRate / 2);
  size_t len = std::min(samples.size() - begin, maxLen);
  if (len < 64) return result;

  std::vector<double> x(len);
  double mean = 0;
  for (size_t i = 0; i < len; ++i) {
    x[i] = std::isfinite(samples[begin + i]) ? samples[begin + i] : 0;
    mean += x[i];
  }
  mean /= static_cast<double>(len);
  double energy = 0;
  for (double& v : x) { v -= mean; energy += v * v; }
  if (energy <= 1e-12) return result;

  int minLag = std::max(2, static_cast<int>(std::floor(sampleRate / maxHz)));
  int maxLag = std::min(static_cast<int>(len) - 2,
                        static_cast<int>(std::ceil(sampleRate / minHz)));
  if (maxLag <= minLag) return result;

  std::vector<double> corr(static_cast<size_t>(maxLag) + 2, 0);
  for (int lag = minLag; lag <= maxLag + 1; ++lag) {
    double sum = 0;
    size_t count = len - static_cast<size_t>(lag);
    for (size_t i = 0; i < count; ++i) sum += x[i] * x[i + lag];
    // Normalise by overlap so long lags are not penalised.
    corr[static_cast<size_t>(lag)] = sum / static_cast<double>(count) /
                                     (energy / static_cast<double>(len));
  }
  double best = 0;
  for (int lag = minLag; lag <= maxLag; ++lag)
    best = std::max(best, corr[static_cast<size_t>(lag)]);
  if (best < 0.6) return result;  // no confident periodicity

  // First local peak reaching 90% of the best: the fundamental, not a
  // multiple-period (octave-down) alias.
  int chosen = -1;
  for (int lag = minLag; lag <= maxLag; ++lag) {
    double c = corr[static_cast<size_t>(lag)];
    double prev = lag > minLag ? corr[static_cast<size_t>(lag - 1)] : -1;
    double next = corr[static_cast<size_t>(lag + 1)];
    if (c >= prev && c >= next && c >= 0.9 * best) { chosen = lag; break; }
  }
  if (chosen < 0) return result;

  // Parabolic interpolation for sub-sample period.
  double a = corr[static_cast<size_t>(chosen - 1 < minLag ? chosen : chosen - 1)];
  double b = corr[static_cast<size_t>(chosen)];
  double c = corr[static_cast<size_t>(chosen + 1)];
  double denom = a - 2 * b + c;
  double shift = denom != 0 ? 0.5 * (a - c) / denom : 0;
  shift = clampd(shift, -1, 1);
  double period = chosen + shift;
  if (period <= 0) return result;

  result.frequencyHz = sampleRate / period;
  result.confidence = clampd(b, 0, 1);
  double midiFloat = 69 + 12 * std::log2(result.frequencyHz / 440.0);
  result.midiNote = static_cast<int>(std::llround(midiFloat));
  result.cents = (midiFloat - result.midiNote) * 100;
  int pc = ((result.midiNote % 12) + 12) % 12;
  int octave = result.midiNote / 12 - 1;
  result.noteName = std::string(kNoteNames[pc]) + std::to_string(octave);
  result.voiced = true;
  return result;
}

// ------------------------------------------------------------ F13 key
std::vector<double> chromaHistogram(const std::vector<float>& samples,
                                    double sampleRate) {
  std::vector<double> chroma(12, 0);
  if (!usableAudio(samples, sampleRate)) return chroma;
  const size_t frame = 4096;
  const size_t hop = 2048;
  // Goertzel magnitudes for MIDI 36..84; per frame keep pitch classes
  // within 60% of the frame's strongest note, so a monophonic line
  // gives a clean histogram and a chord contributes all its notes,
  // while harmonics (octave = same class, fifth = weaker) stay out.
  for (size_t start = 0; start + 256 <= samples.size(); start += hop) {
    size_t len = std::min(frame, samples.size() - start);
    double mags[49] = {};
    double best = 0;
    for (int midi = 36; midi <= 84; ++midi) {
      double freq = 440.0 * std::pow(2.0, (midi - 69) / 12.0);
      double omega = 2 * M_PI * freq / sampleRate;
      double coeff = 2 * std::cos(omega);
      double s1 = 0, s2 = 0;
      for (size_t i = 0; i < len; ++i) {
        double window = 0.5 - 0.5 * std::cos(2 * M_PI * i / (len - 1));
        double v = (std::isfinite(samples[start + i]) ? samples[start + i] : 0) *
                   window;
        double s0 = v + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
      }
      double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
      double mag = std::sqrt(std::max(0.0, power)) / static_cast<double>(len);
      mags[midi - 36] = mag;
      best = std::max(best, mag);
    }
    if (best <= 1e-6) continue;  // silent frame
    // Best magnitude per pitch class, then threshold against frame best.
    double perClass[12] = {};
    for (int midi = 36; midi <= 84; ++midi)
      perClass[midi % 12] = std::max(perClass[midi % 12], mags[midi - 36]);
    for (int pc = 0; pc < 12; ++pc)
      if (perClass[pc] >= 0.6 * best) chroma[pc] += perClass[pc];
    if (start + frame >= samples.size()) break;
  }
  return chroma;
}

KeyResult detectKeyFromChroma(const std::vector<double>& chroma) {
  KeyResult result;
  result.chroma.assign(12, 0);
  if (chroma.size() != 12) return result;
  double total = 0;
  for (int i = 0; i < 12; ++i) {
    result.chroma[i] = std::isfinite(chroma[i]) ? std::max(0.0, chroma[i]) : 0;
    total += result.chroma[i];
  }
  if (total <= 0) return result;
  // Krumhansl-Schmuckler key profiles.
  static const double kMajor[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                    2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
  static const double kMinor[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53,
                                    2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
  double mean = total / 12;
  double var = 0;
  for (double v : result.chroma) var += (v - mean) * (v - mean);
  if (var <= 0) return result;

  double bestCorr = -2;
  for (int minor = 0; minor <= 1; ++minor) {
    const double* profile = minor ? kMinor : kMajor;
    double pMean = 0;
    for (int i = 0; i < 12; ++i) pMean += profile[i];
    pMean /= 12;
    double pVar = 0;
    for (int i = 0; i < 12; ++i) pVar += (profile[i] - pMean) * (profile[i] - pMean);
    for (int tonic = 0; tonic < 12; ++tonic) {
      double cov = 0;
      for (int i = 0; i < 12; ++i)
        cov += (result.chroma[(tonic + i) % 12] - mean) * (profile[i] - pMean);
      double corr = cov / std::sqrt(var * pVar);
      if (corr > bestCorr) {
        bestCorr = corr;
        result.tonicPitchClass = tonic;
        result.minor = minor != 0;
      }
    }
  }
  result.valid = true;
  result.tonic = kNoteNames[result.tonicPitchClass];
  result.mode = result.minor ? "minor" : "major";
  result.correlation = bestCorr;
  return result;
}

KeyResult detectKey(const std::vector<float>& samples, double sampleRate) {
  return detectKeyFromChroma(chromaHistogram(samples, sampleRate));
}

// ------------------------------------------------------------ mDNS pure
// UNTESTED ON UNIT. Builder/parser only; no socket, no thread.
namespace {

void put16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>(v >> 8));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}
void put32(std::vector<uint8_t>& out, uint32_t v) {
  put16(out, static_cast<uint16_t>(v >> 16));
  put16(out, static_cast<uint16_t>(v & 0xffff));
}
bool putName(std::vector<uint8_t>& out, const std::string& hostname) {
  std::string name = hostname;
  if (!name.empty() && name.back() == '.') name.pop_back();
  if (name.empty() || name.size() > 253) return false;
  size_t i = 0;
  while (i < name.size()) {
    size_t j = name.find('.', i);
    std::string label = name.substr(i, j == std::string::npos ? j : j - i);
    if (label.empty() || label.size() > 63) return false;
    out.push_back(static_cast<uint8_t>(label.size()));
    out.insert(out.end(), label.begin(), label.end());
    if (j == std::string::npos) break;
    i = j + 1;
  }
  out.push_back(0);
  return true;
}
uint16_t get16(const std::vector<uint8_t>& p, size_t at) {
  return static_cast<uint16_t>((p[at] << 8) | p[at + 1]);
}
uint32_t get32(const std::vector<uint8_t>& p, size_t at) {
  return (static_cast<uint32_t>(get16(p, at)) << 16) | get16(p, at + 2);
}
// Parse a possibly-compressed DNS name at offset. On success, next is
// the offset just past the name in the original stream (past the
// first pointer, if any). Loop-safe.
bool parseName(const std::vector<uint8_t>& p, size_t offset, std::string& name,
               size_t& next) {
  name.clear();
  size_t at = offset;
  next = offset;
  bool jumped = false;
  int hops = 0;
  while (true) {
    if (at >= p.size() || ++hops > 64) return false;
    uint8_t len = p[at];
    if (len == 0) {
      if (!jumped) next = at + 1;
      return true;
    }
    if ((len & 0xc0) == 0xc0) {
      if (at + 1 >= p.size()) return false;
      size_t target = ((len & 0x3f) << 8) | p[at + 1];
      if (!jumped) next = at + 2;
      jumped = true;
      at = target;
      continue;
    }
    if (len & 0xc0) return false;  // reserved label types
    if (at + 1 + len > p.size()) return false;
    if (!name.empty()) name += '.';
    name.append(reinterpret_cast<const char*>(&p[at + 1]), len);
    at += 1 + len;
  }
}
std::string lowerAscii(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

}  // namespace

bool parseIpv4(const std::string& text, std::vector<uint8_t>& out4) {
  out4.clear();
  size_t i = 0;
  for (int part = 0; part < 4; ++part) {
    size_t j = text.find('.', i);
    if (part < 3 && j == std::string::npos) return false;
    if (part == 3 && j != std::string::npos) return false;
    std::string piece = text.substr(i, j == std::string::npos ? j : j - i);
    if (piece.empty() || piece.size() > 3) return false;
    int value = 0;
    for (char c : piece) {
      if (c < '0' || c > '9') return false;
      value = value * 10 + (c - '0');
    }
    if (value > 255) return false;
    out4.push_back(static_cast<uint8_t>(value));
    i = j == std::string::npos ? text.size() : j + 1;
  }
  return out4.size() == 4;
}

std::vector<uint8_t> buildMdnsResponse(const std::string& hostname,
                                       const std::vector<uint8_t>& ipv4,
                                       uint32_t ttlSeconds, uint16_t queryId) {
  std::vector<uint8_t> packet;
  if (ipv4.size() != 4) return packet;
  std::vector<uint8_t> name;
  if (!putName(name, hostname)) return packet;
  put16(packet, queryId);
  put16(packet, 0x8400);  // response + authoritative answer
  put16(packet, 0);       // QDCOUNT (mDNS responses omit the question)
  put16(packet, 1);       // ANCOUNT
  put16(packet, 0);       // NSCOUNT
  put16(packet, 0);       // ARCOUNT
  packet.insert(packet.end(), name.begin(), name.end());
  put16(packet, 1);       // TYPE A
  put16(packet, 0x8001);  // CLASS IN + cache-flush bit
  put32(packet, ttlSeconds);
  put16(packet, 4);       // RDLENGTH
  packet.insert(packet.end(), ipv4.begin(), ipv4.end());
  return packet;
}

bool parseMdnsResponse(const std::vector<uint8_t>& packet, MdnsARecord& out,
                       std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  if (packet.size() < 12) return fail("packet shorter than DNS header");
  uint16_t flags = get16(packet, 2);
  if (!(flags & 0x8000)) return fail("not a response (QR bit clear)");
  uint16_t qd = get16(packet, 4);
  uint16_t an = get16(packet, 6);
  if (an == 0) return fail("no answers");
  size_t at = 12;
  for (int q = 0; q < qd; ++q) {
    std::string name;
    size_t next = at;
    if (!parseName(packet, at, name, next)) return fail("bad question name");
    if (next + 4 > packet.size()) return fail("truncated question");
    at = next + 4;
  }
  for (int a = 0; a < an; ++a) {
    std::string name;
    size_t next = at;
    if (!parseName(packet, at, name, next)) return fail("bad answer name");
    if (next + 10 > packet.size()) return fail("truncated answer");
    uint16_t type = get16(packet, next);
    uint16_t cls = get16(packet, next + 2);
    uint32_t ttl = get32(packet, next + 4);
    uint16_t rdlen = get16(packet, next + 8);
    size_t rdata = next + 10;
    if (rdata + rdlen > packet.size()) return fail("truncated rdata");
    if (type == 1 && rdlen == 4) {
      out.name = name;
      out.type = type;
      out.recordClass = cls & 0x7fff;
      out.cacheFlush = (cls & 0x8000) != 0;
      out.ttlSeconds = ttl;
      out.ipv4.assign(packet.begin() + rdata, packet.begin() + rdata + 4);
      return true;
    }
    at = rdata + rdlen;  // skip non-A answers, keep looking
  }
  return fail("no A record answer");
}

bool mdnsQueryAsksFor(const std::vector<uint8_t>& packet,
                      const std::string& hostname, bool requireA) {
  if (packet.size() < 12) return false;
  uint16_t flags = get16(packet, 2);
  if (flags & 0x8000) return false;  // a response, not a query
  uint16_t qd = get16(packet, 4);
  size_t at = 12;
  std::string want = lowerAscii(hostname);
  for (int q = 0; q < qd; ++q) {
    std::string name;
    size_t next = at;
    if (!parseName(packet, at, name, next)) return false;
    if (next + 4 > packet.size()) return false;
    uint16_t qtype = get16(packet, next);
    if (lowerAscii(name) == want && (!requireA || qtype == 1 || qtype == 255))
      return true;
    at = next + 4;
  }
  return false;
}

}  // namespace wingman
