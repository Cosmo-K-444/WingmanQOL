// WingmanQOL 0.3.36: Real audio probe/WAV DSP, Expansion/Kit/Keygroup/XPN/SXQ
// inspection, and DFOS-style Trash / File / Snapshot / CrashDump operations.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace fs = std::filesystem;
namespace wingman {
namespace {

std::string lowerStr(std::string s) {
  for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

uint16_t u16le(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}
uint32_t u32le(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
uint32_t u32be(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}
void put16le(std::vector<uint8_t>& b, uint16_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xff));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}
void put32le(std::vector<uint8_t>& b, uint32_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xff));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  b.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  b.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

struct WavData {
  int sampleRate = 44100;
  int channels = 1;
  int bitsPerSample = 16;
  std::vector<float> monoOrInterleaved;  // interleaved frames * channels
  size_t frames = 0;
  std::string error;
};

bool decodeWavBytes(const std::string& bytes, WavData& out) {
  if (bytes.size() < 44) { out.error = "WAV file shorter than 44 bytes"; return false; }
  const auto* p = reinterpret_cast<const uint8_t*>(bytes.data());
  if (std::memcmp(p, "RIFF", 4) != 0 || std::memcmp(p + 8, "WAVE", 4) != 0) {
    out.error = "not a RIFF/WAVE file";
    return false;
  }
  uint16_t audioFmt = 0;
  uint16_t channels = 0;
  uint32_t sampleRate = 0;
  uint16_t bitsPerSample = 0;
  size_t dataOffset = 0;
  uint32_t dataSize = 0;
  size_t pos = 12;
  while (pos + 8 <= bytes.size()) {
    const uint8_t* ch = p + pos;
    uint32_t sz = u32le(ch + 4);
    if (pos + 8 + sz > bytes.size()) sz = static_cast<uint32_t>(bytes.size() - (pos + 8));
    if (std::memcmp(ch, "fmt ", 4) == 0 && sz >= 16) {
      audioFmt = u16le(ch + 8);
      channels = u16le(ch + 10);
      sampleRate = u32le(ch + 12);
      bitsPerSample = u16le(ch + 22);
    } else if (std::memcmp(ch, "data", 4) == 0) {
      dataOffset = pos + 8;
      dataSize = sz;
    }
    pos += 8 + sz + (sz & 1u);
  }
  if (channels == 0 || sampleRate == 0 || dataOffset == 0) {
    out.error = "missing WAV fmt or data chunk";
    return false;
  }
  if (audioFmt != 1 && audioFmt != 3) {
    out.error = "unsupported WAV encoding (PCM=1 or IEEE float=3 only)";
    return false;
  }
  size_t bytesPerSample = bitsPerSample / 8;
  if (bytesPerSample == 0 || (audioFmt == 1 && bitsPerSample != 8 && bitsPerSample != 16 && bitsPerSample != 24 && bitsPerSample != 32) ||
      (audioFmt == 3 && bitsPerSample != 32)) {
    out.error = "unsupported WAV bit depth";
    return false;
  }
  size_t totalSamples = dataSize / bytesPerSample;
  out.sampleRate = static_cast<int>(sampleRate);
  out.channels = static_cast<int>(channels);
  out.bitsPerSample = static_cast<int>(bitsPerSample);
  out.frames = totalSamples / channels;
  out.monoOrInterleaved.resize(out.frames * channels);
  const uint8_t* dp = p + dataOffset;
  for (size_t i = 0; i < out.frames * channels; ++i) {
    const uint8_t* sp = dp + i * bytesPerSample;
    float v = 0.0f;
    if (audioFmt == 3) {
      std::memcpy(&v, sp, 4);
    } else if (bitsPerSample == 8) {
      v = (static_cast<int>(sp[0]) - 128) / 128.0f;
    } else if (bitsPerSample == 16) {
      int16_t s = static_cast<int16_t>(u16le(sp));
      v = s / 32768.0f;
    } else if (bitsPerSample == 24) {
      int32_t s = static_cast<int32_t>(sp[0]) | (static_cast<int32_t>(sp[1]) << 8) |
                  (static_cast<int32_t>(static_cast<int8_t>(sp[2])) << 16);
      v = s / 8388608.0f;
    } else if (bitsPerSample == 32) {
      int32_t s = static_cast<int32_t>(u32le(sp));
      v = static_cast<float>(s / 2147483648.0);
    }
    out.monoOrInterleaved[i] = v;
  }
  return true;
}

std::string encodeWav16(int sampleRate, int channels, const std::vector<float>& interleaved) {
  std::vector<uint8_t> out;
  uint32_t dataBytes = static_cast<uint32_t>(interleaved.size() * 2);
  out.reserve(44 + dataBytes);
  const char* riff = "RIFF";
  out.insert(out.end(), riff, riff + 4);
  put32le(out, 36 + dataBytes);
  const char* wave = "WAVEfmt ";
  out.insert(out.end(), wave, wave + 8);
  put32le(out, 16);
  put16le(out, 1);
  put16le(out, static_cast<uint16_t>(channels));
  put32le(out, static_cast<uint32_t>(sampleRate));
  put32le(out, static_cast<uint32_t>(sampleRate * channels * 2));
  put16le(out, static_cast<uint16_t>(channels * 2));
  put16le(out, 16);
  const char* dataTag = "data";
  out.insert(out.end(), dataTag, dataTag + 4);
  put32le(out, dataBytes);
  for (float s : interleaved) {
    float c = std::max(-1.0f, std::min(1.0f, s));
    int16_t pcm = static_cast<int16_t>(std::lrint(c * 32767.0f));
    put16le(out, static_cast<uint16_t>(pcm));
  }
  return std::string(reinterpret_cast<const char*>(out.data()), out.size());
}

std::string xmlTagValue(const std::string& xml, const std::string& tag) {
  std::string open = "<" + tag;
  size_t p = xml.find(open);
  if (p == std::string::npos) return "";
  size_t gt = xml.find('>', p + open.size());
  if (gt == std::string::npos) return "";
  std::string close = "</" + tag + ">";
  size_t end = xml.find(close, gt + 1);
  if (end == std::string::npos) return "";
  return trim(xml.substr(gt + 1, end - (gt + 1)));
}

std::string xmlAttrValue(const std::string& tagHead, const std::string& attr) {
  std::string pat = attr + "=\"";
  size_t p = tagHead.find(pat);
  if (p == std::string::npos) {
    pat = attr + "='";
    p = tagHead.find(pat);
    if (p == std::string::npos) return "";
    size_t e = tagHead.find('\'', p + pat.size());
    return e == std::string::npos ? "" : tagHead.substr(p + pat.size(), e - (p + pat.size()));
  }
  size_t e = tagHead.find('"', p + pat.size());
  return e == std::string::npos ? "" : tagHead.substr(p + pat.size(), e - (p + pat.size()));
}

int noteNameToMidi(const std::string& name) {
  static const char* kNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  std::string clean = trim(name);
  for (int i = 0; i < 12; ++i) {
    if (clean == kNames[i]) return 60 + i;
  }
  return 60;
}

// Runtime dlopen zlib inflate for .xpn DEFLATE unpacking.
struct ZStream {
  const uint8_t* next_in;
  unsigned int avail_in;
  unsigned long total_in;
  uint8_t* next_out;
  unsigned int avail_out;
  unsigned long total_out;
  const char* msg;
  void* state;
  void* zalloc;
  void* zfree;
  void* opaque;
  int data_type;
  unsigned long adler;
  unsigned long reserved;
};

bool inflateRawBytes(const uint8_t* src, size_t srcLen, uint32_t expectedLen,
                     std::string& out, std::string& error) {
  void* z = dlopen("libz.so.1", RTLD_NOW);
  if (!z) z = dlopen("libz.so", RTLD_NOW);
  if (!z) {
    error = "libz.so.1 not available for DEFLATE .xpn extraction";
    return false;
  }
  using InitFn = int (*)(ZStream*, int, const char*, int);
  using InflateFn = int (*)(ZStream*, int);
  using EndFn = int (*)(ZStream*);
  using VerFn = const char* (*)();
  auto init2 = reinterpret_cast<InitFn>(dlsym(z, "inflateInit2_"));
  auto inf = reinterpret_cast<InflateFn>(dlsym(z, "inflate"));
  auto end = reinterpret_cast<EndFn>(dlsym(z, "inflateEnd"));
  auto ver = reinterpret_cast<VerFn>(dlsym(z, "zlibVersion"));
  if (!init2 || !inf || !end || !ver) {
    dlclose(z);
    error = "zlib inflate symbols missing";
    return false;
  }
  ZStream st{};
  st.next_in = src;
  st.avail_in = static_cast<unsigned int>(srcLen);
  if (init2(&st, -15, ver(), static_cast<int>(sizeof(ZStream))) != 0) {
    dlclose(z);
    error = "zlib inflateInit2 failed";
    return false;
  }
  out.resize(expectedLen ? expectedLen : 65536);
  while (true) {
    if (st.total_out >= out.size()) out.resize(out.size() * 2);
    st.next_out = reinterpret_cast<uint8_t*>(&out[0] + st.total_out);
    st.avail_out = static_cast<unsigned int>(out.size() - st.total_out);
    int rc = inf(&st, 0);
    if (rc == 1) break;  // Z_STREAM_END
    if (rc != 0) {
      end(&st);
      dlclose(z);
      error = "zlib inflate failed rc=" + std::to_string(rc);
      return false;
    }
  }
  out.resize(st.total_out);
  end(&st);
  dlclose(z);
  return true;
}

bool safeRelJoin(const std::string& baseDir, const std::string& rel, std::string& outAbs) {
  if (rel.empty() || rel[0] == '/' || rel[0] == '\\' || rel.find('\0') != std::string::npos)
    return false;
  fs::path p;
  size_t i = 0;
  while (i <= rel.size()) {
    size_t j = rel.find_first_of("/\\", i);
    std::string seg = rel.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (seg == "..") return false;
    if (!seg.empty() && seg != ".") p /= seg;
    if (j == std::string::npos) break;
    i = j + 1;
  }
  outAbs = (fs::path(baseDir) / p).lexically_normal().string();
  return true;
}

struct ZipEntry {
  std::string name;
  uint16_t method = 0;
  uint32_t compSize = 0;
  uint32_t uncompSize = 0;
  uint32_t localHeaderOffset = 0;
  int64_t modified = 0;  // DOS date/time from central directory, epoch s
};

bool parseZipCentralDir(const std::string& bytes, std::vector<ZipEntry>& entries, std::string& error) {
  if (bytes.size() < 22) { error = "archive too small for ZIP"; return false; }
  const auto* p = reinterpret_cast<const uint8_t*>(bytes.data());
  size_t eocd = std::string::npos;
  size_t minSearch = bytes.size() > 65558 ? bytes.size() - 65558 : 0;
  for (size_t i = bytes.size() - 22; ; --i) {
    if (p[i] == 'P' && p[i + 1] == 'K' && p[i + 2] == 5 && p[i + 3] == 6) {
      eocd = i;
      break;
    }
    if (i == minSearch) break;
  }
  if (eocd == std::string::npos) { error = "ZIP end-of-central-directory missing"; return false; }
  uint16_t count = u16le(p + eocd + 10);
  uint32_t cdOffset = u32le(p + eocd + 16);
  size_t pos = cdOffset;
  for (uint16_t idx = 0; idx < count; ++idx) {
    if (pos + 46 > bytes.size() || std::memcmp(p + pos, "PK\x01\x02", 4) != 0) {
      error = "invalid ZIP central directory header";
      return false;
    }
    ZipEntry ze;
    ze.method = u16le(p + pos + 10);
    {
      uint16_t dosTime = u16le(p + pos + 12);
      uint16_t dosDate = u16le(p + pos + 14);
      struct tm tmv {};
      tmv.tm_year = ((dosDate >> 9) & 0x7f) + 80;
      tmv.tm_mon = ((dosDate >> 5) & 0x0f) - 1;
      tmv.tm_mday = dosDate & 0x1f;
      tmv.tm_hour = (dosTime >> 11) & 0x1f;
      tmv.tm_min = (dosTime >> 5) & 0x3f;
      tmv.tm_sec = (dosTime & 0x1f) * 2;
      if (tmv.tm_mon >= 0 && tmv.tm_mday >= 1)
        ze.modified = static_cast<int64_t>(timegm(&tmv));
    }
    ze.compSize = u32le(p + pos + 20);
    ze.uncompSize = u32le(p + pos + 24);
    uint16_t nameLen = u16le(p + pos + 28);
    uint16_t extraLen = u16le(p + pos + 30);
    uint16_t commentLen = u16le(p + pos + 32);
    ze.localHeaderOffset = u32le(p + pos + 42);
    if (pos + 46 + nameLen > bytes.size()) { error = "truncated ZIP entry name"; return false; }
    ze.name = bytes.substr(pos + 46, nameLen);
    entries.push_back(ze);
    pos += 46 + nameLen + extraLen + commentLen;
  }
  return true;
}

std::string makeTrashRootForRel(const PathGuard& card, const InternalGuard& internal,
                                const std::string& rootKind,
                                const std::string& rel) {
  if (rootKind == "internal") {
    size_t slash = rel.find('/');
    std::string top = slash == std::string::npos ? rel : rel.substr(0, slash);
    if (top == "MPC Documents" || top == "UserContent") {
      return internal.root() + "/" + top + "/.Trash";
    }
    return "";
  }
  return card.modDir() + "/Trash";
}

std::string makeTrashRoot(const PathGuard& card, const InternalGuard& internal,
                          const std::string& rootKind) {
  if (rootKind == "internal") return "";
  return card.modDir() + "/Trash";
}

uint64_t dirCountAndBytes(const fs::path& p, int& count) {
  std::error_code ec;
  if (fs::is_regular_file(p, ec)) {
    count = 1;
    return static_cast<uint64_t>(fs::file_size(p, ec));
  }
  uint64_t bytes = 0;
  count = 0;
  if (fs::is_directory(p, ec)) {
    for (auto& e : fs::recursive_directory_iterator(p, ec)) {
      if (ec) break;
      ++count;
      if (e.is_regular_file(ec)) bytes += static_cast<uint64_t>(e.file_size(ec));
    }
    if (count == 0) count = 1;
  }
  return bytes;
}

void updateSidecarRefsOnRename(const std::string& oldAbs, const std::string& newAbs) {
  std::error_code ec;
  std::string oldSidecar = oldAbs + ".wmqol";
  std::string newSidecar = newAbs + ".wmqol";
  if (fs::exists(oldSidecar, ec) && !fs::exists(newSidecar, ec)) {
    fs::rename(oldSidecar, newSidecar, ec);
  }
}

}  // namespace

namespace media {

Json probeAudioFile(const std::string& absPath, const std::string& relPath) {
  Json out = Json::makeObject();
  out.set("path", Json::makeString(relPath));
  std::string ext = lowerStr(fs::path(absPath).extension().string());
  out.set("extension", Json::makeString(ext));
  std::string bytes;
  if (!readFile(absPath, bytes)) {
    out.set("ok", Json::makeBool(false));
    out.set("decodeStatus", Json::makeString("failed"));
    out.set("error", Json::makeString("file unreadable or not found"));
    return out;
  }
  if (ext == ".wav") {
    WavData wav;
    if (!decodeWavBytes(bytes, wav)) {
      out.set("ok", Json::makeBool(false));
      out.set("decodeStatus", Json::makeString("failed"));
      out.set("error", Json::makeString(wav.error));
      return out;
    }
    std::vector<float> mono(wav.frames, 0.0f);
    for (size_t i = 0; i < wav.frames; ++i) {
      double sum = 0;
      for (int c = 0; c < wav.channels; ++c)
        sum += wav.monoOrInterleaved[i * static_cast<size_t>(wav.channels) + c];
      mono[i] = static_cast<float>(sum / std::max(1, wav.channels));
    }
    KeyResult key = detectKey(mono, wav.sampleRate);
    double peak = 0;
    for (float s : mono) peak = std::max(peak, static_cast<double>(std::fabs(s)));
    Json peaks = Json::makeArray();
    const size_t bins = 64;
    if (!mono.empty()) {
      for (size_t b = 0; b < bins; ++b) {
        size_t s0 = (b * mono.size()) / bins;
        size_t s1 = std::max(s0 + 1, ((b + 1) * mono.size()) / bins);
        double pk = 0;
        for (size_t i = s0; i < s1 && i < mono.size(); ++i)
          pk = std::max(pk, static_cast<double>(std::fabs(mono[i])));
        peaks.arr.push_back(Json::makeNumber(pk));
      }
    }
    out.set("ok", Json::makeBool(true));
    out.set("decodeStatus", Json::makeString("native-loaded"));
    out.set("sampleRate", Json::makeNumber(wav.sampleRate));
    out.set("channels", Json::makeNumber(wav.channels));
    out.set("bitsPerSample", Json::makeNumber(wav.bitsPerSample));
    out.set("frames", Json::makeNumber(static_cast<double>(wav.frames)));
    out.set("durationSec", Json::makeNumber(wav.sampleRate > 0
        ? static_cast<double>(wav.frames) / wav.sampleRate : 0.0));
    out.set("peak", Json::makeNumber(peak));
    out.set("peaks", peaks);
    out.set("keyValid", Json::makeBool(key.valid));
    out.set("detectedKey", Json::makeString(key.valid ? (key.tonic + " " + key.mode) : "unknown"));
    out.set("detectedMidi", Json::makeNumber(key.valid ? noteNameToMidi(key.tonic) : -1));
    return out;
  }
  if (ext == ".flac") {
    if (bytes.size() >= 42 && std::memcmp(bytes.data(), "fLaC", 4) == 0) {
      const uint8_t* m = reinterpret_cast<const uint8_t*>(bytes.data() + 8);
      uint32_t sr = (static_cast<uint32_t>(m[10]) << 12) |
                    (static_cast<uint32_t>(m[11]) << 4) |
                    ((static_cast<uint32_t>(m[12]) >> 4) & 0x0f);
      int ch = ((m[12] >> 1) & 0x07) + 1;
      uint64_t total = (static_cast<uint64_t>(m[13] & 0x0f) << 32) | u32be(m + 14);
      out.set("ok", Json::makeBool(true));
      out.set("decodeStatus", Json::makeString("preview-only"));
      out.set("sampleRate", Json::makeNumber(static_cast<double>(sr)));
      out.set("channels", Json::makeNumber(ch));
      out.set("frames", Json::makeNumber(static_cast<double>(total)));
      out.set("durationSec", Json::makeNumber(sr > 0 ? static_cast<double>(total) / sr : 0.0));
      out.set("detail", Json::makeString(
          "FLAC header parsed on unit; dr_flac native PCM decode not bundled "
          "(Companion browser AudioContext decodes preview and transcodes WAV to ProjectData)"));
      return out;
    }
    out.set("ok", Json::makeBool(false));
    out.set("decodeStatus", Json::makeString("failed"));
    out.set("error", Json::makeString("invalid FLAC header (missing fLaC magic)"));
    return out;
  }
  if (ext == ".mp3") {
    out.set("ok", Json::makeBool(true));
    out.set("decodeStatus", Json::makeString("preview-only"));
    out.set("bytes", Json::makeNumber(static_cast<double>(bytes.size())));
    out.set("detail", Json::makeString(
        "MP3 file probed on unit; dr_mp3 native PCM decode not bundled "
        "(Companion browser AudioContext decodes preview and transcodes WAV to ProjectData)"));
    return out;
  }
  out.set("ok", Json::makeBool(false));
  out.set("decodeStatus", Json::makeString("unavailable"));
  out.set("error", Json::makeString("format decoder unavailable on unit: " + ext));
  return out;
}

Json processWavFile(const std::string& srcAbs, const std::string& dstAbs,
                    const Json& options) {
  Json out = Json::makeObject();
  std::string engine = options.getString("engine", "wingman-dsp");
  if (engine == "rubberband-r2") {
    out.set("ok", Json::makeBool(false));
    out.set("status", Json::makeString("unavailable"));
    out.set("engine", Json::makeString(engine));
    out.set("error", Json::makeString(
        "rubberband-r2 is not bundled; select rubberband-r3, signalsmith, or wingman-dsp"));
    return out;
  }
  if (engine == "rubberband-r3" || engine == "signalsmith") {
    const char* envMod = std::getenv("WINGMAN_MOD_DIR");
    std::string modDir = (envMod && *envMod) ? envMod : "";
    std::string helperName = (engine == "rubberband-r3") ? "warp-rubberband" : "warp-signalsmith";
    std::string helperPath;
    if (!modDir.empty()) {
      std::string cand = modDir + "/bin/" + helperName;
      if (fs::exists(cand)) helperPath = cand;
    }
    if (helperPath.empty()) {
      std::error_code ec;
      std::string exe = fs::read_symlink("/proc/self/exe", ec).parent_path().string();
      if (!ec && !exe.empty()) {
        std::string cand = exe + "/bin/" + helperName;
        if (fs::exists(cand)) helperPath = cand;
      }
    }
    if (helperPath.empty()) {
      out.set("ok", Json::makeBool(false));
      out.set("status", Json::makeString("unavailable"));
      out.set("engine", Json::makeString(engine));
      out.set("error", Json::makeString(helperName + " helper not found in WingmanQOL/bin/"));
      return out;
    }
    double timeFactor = options.getNumber("timeFactor", 1.0);
    double semitones = options.getNumber("semitones", 0.0);
    if (timeFactor <= 0.1 || timeFactor >= 10.0) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("timeFactor must be between 0.1 and 10.0"));
      return out;
    }
    if (semitones < -24.0 || semitones > 24.0) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("semitones must be between -24 and 24"));
      return out;
    }
    std::string tfStr = std::to_string(timeFactor);
    std::string stStr = std::to_string(semitones);
    std::string timeMapPath = options.getString("timeMapPath", "");
    std::error_code ec;
    fs::create_directories(fs::path(dstAbs).parent_path(), ec);
    char* argv[8];
    int argc = 0;
    argv[argc++] = const_cast<char*>(helperPath.c_str());
    argv[argc++] = const_cast<char*>(srcAbs.c_str());
    argv[argc++] = const_cast<char*>(dstAbs.c_str());
    argv[argc++] = const_cast<char*>(tfStr.c_str());
    argv[argc++] = const_cast<char*>(stStr.c_str());
    if (!timeMapPath.empty()) {
      argv[argc++] = const_cast<char*>("--timemap");
      argv[argc++] = const_cast<char*>(timeMapPath.c_str());
    }
    argv[argc] = nullptr;
    pid_t pid = -1;
    int spRc = ::posix_spawn(&pid, helperPath.c_str(), nullptr, nullptr, argv, environ);
    if (spRc != 0) {
      out.set("ok", Json::makeBool(false));
      out.set("engine", Json::makeString(engine));
      out.set("error", Json::makeString(helperName + " spawn failed: " + std::strerror(spRc)));
      return out;
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
      out.set("ok", Json::makeBool(false));
      out.set("engine", Json::makeString(engine));
      out.set("error", Json::makeString(helperName + " exited with code " +
          std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1)));
      return out;
    }
    out.set("ok", Json::makeBool(true));
    out.set("status", Json::makeString("ok"));
    out.set("engine", Json::makeString(engine));
    out.set("helper", Json::makeString(helperName));
    out.set("dst", Json::makeString(dstAbs));
    out.set("timeFactor", Json::makeNumber(timeFactor));
    out.set("semitones", Json::makeNumber(semitones));
    return out;
  }
  std::string bytes;
  if (!readFile(srcAbs, bytes)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("source WAV not readable"));
    return out;
  }
  WavData wav;
  if (!decodeWavBytes(bytes, wav)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(wav.error));
    return out;
  }
  size_t s0 = static_cast<size_t>(std::max<int64_t>(0, static_cast<int64_t>(options.getNumber("startFrame", 0))));
  size_t s1 = static_cast<size_t>(static_cast<int64_t>(options.getNumber("endFrame", 0)));
  if (s1 == 0 || s1 > wav.frames) s1 = wav.frames;
  if (s0 >= s1) s0 = 0;

  std::vector<float> buf;
  buf.reserve((s1 - s0) * static_cast<size_t>(wav.channels));
  for (size_t f = s0; f < s1; ++f) {
    for (int c = 0; c < wav.channels; ++c)
      buf.push_back(wav.monoOrInterleaved[f * static_cast<size_t>(wav.channels) + c]);
  }
  size_t outFrames = s1 - s0;
  if (options.getBool("reverse", false) && outFrames > 1) {
    for (size_t f = 0; f < outFrames / 2; ++f) {
      size_t opp = outFrames - 1 - f;
      for (int c = 0; c < wav.channels; ++c)
        std::swap(buf[f * wav.channels + c], buf[opp * wav.channels + c]);
    }
  }
  double pitchSemi = options.getNumber("pitchSemitones", 0.0);
  double tempoRatio = options.getNumber("tempoRatio", 1.0);
  if (tempoRatio <= 0.1 || tempoRatio > 8.0) tempoRatio = 1.0;
  double rateScale = std::pow(2.0, pitchSemi / 12.0) * tempoRatio;
  if (std::fabs(rateScale - 1.0) > 1e-4 && outFrames > 4) {
    size_t newFrames = std::max<size_t>(4, static_cast<size_t>(std::llround(outFrames / rateScale)));
    std::vector<float> resampled(newFrames * static_cast<size_t>(wav.channels));
    for (size_t f = 0; f < newFrames; ++f) {
      double pos = static_cast<double>(f) * rateScale;
      size_t i0 = std::min(outFrames - 1, static_cast<size_t>(pos));
      size_t i1 = std::min(outFrames - 1, i0 + 1);
      float frac = static_cast<float>(pos - static_cast<double>(i0));
      for (int c = 0; c < wav.channels; ++c) {
        float a = buf[i0 * wav.channels + c];
        float b = buf[i1 * wav.channels + c];
        resampled[f * wav.channels + c] = a + (b - a) * frac;
      }
    }
    buf = std::move(resampled);
    outFrames = newFrames;
  }
  double fadeInMs = std::max(0.0, options.getNumber("fadeInMs", 0.0));
  double fadeOutMs = std::max(0.0, options.getNumber("fadeOutMs", 0.0));
  size_t fadeInF = static_cast<size_t>((fadeInMs / 1000.0) * wav.sampleRate);
  size_t fadeOutF = static_cast<size_t>((fadeOutMs / 1000.0) * wav.sampleRate);
  for (size_t f = 0; f < fadeInF && f < outFrames; ++f) {
    float g = static_cast<float>(f) / static_cast<float>(fadeInF);
    for (int c = 0; c < wav.channels; ++c) buf[f * wav.channels + c] *= g;
  }
  for (size_t f = 0; f < fadeOutF && f < outFrames; ++f) {
    size_t idx = outFrames - 1 - f;
    float g = static_cast<float>(f) / static_cast<float>(fadeOutF);
    for (int c = 0; c < wav.channels; ++c) buf[idx * wav.channels + c] *= g;
  }
  double gainDb = options.getNumber("gainDb", 0.0);
  if (std::fabs(gainDb) > 1e-4) {
    float mul = static_cast<float>(std::pow(10.0, gainDb / 20.0));
    for (float& s : buf) s *= mul;
  }
  if (options.getBool("normalize", false)) {
    float pk = 0.0f;
    for (float s : buf) pk = std::max(pk, std::fabs(s));
    if (pk > 1e-6f) {
      float scale = 0.98f / pk;
      for (float& s : buf) s *= scale;
    }
  }
  std::string wavOut = encodeWav16(wav.sampleRate, wav.channels, buf);
  if (!writeFileAtomic(dstAbs, wavOut)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("failed to write processed WAV"));
    return out;
  }
  out.set("ok", Json::makeBool(true));
  out.set("engine", Json::makeString("wingman-dsp"));
  out.set("frames", Json::makeNumber(static_cast<double>(outFrames)));
  out.set("sampleRate", Json::makeNumber(wav.sampleRate));
  out.set("channels", Json::makeNumber(wav.channels));
  out.set("bytes", Json::makeNumber(static_cast<double>(wavOut.size())));
  return out;
}

Json scanExpansions(const std::string& cardRoot,
                    const std::string& internalRoot,
                    const std::string& currentFolderRel,
                    const std::string& kitHomeRel) {
  Json out = Json::makeObject();
  Json items = Json::makeArray();
  Json expansions = Json::makeArray();
  std::map<std::string, int> nameCounts;

  auto scanDir = [&](const std::string& baseRoot, const std::string& relDir,
                     const std::string& sourceKind, int maxDepth) {
    std::error_code ec;
    fs::path rootPath = relDir.empty() ? fs::path(baseRoot) : fs::path(baseRoot) / relDir;
    if (!fs::is_directory(rootPath, ec)) return;
    for (auto it = fs::recursive_directory_iterator(rootPath, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
      if (ec) break;
      if (it.depth() > maxDepth) { it.disable_recursion_pending(); continue; }
      std::string fname = it->path().filename().string();
      if (!fname.empty() && fname[0] == '.') {
        if (it->is_directory(ec)) it.disable_recursion_pending();
        continue;
      }
      if (it->is_regular_file(ec)) {
        std::string lf = lowerStr(fname);
        if (lf == "expansion.xml") {
          std::string xml;
          if (readFile(it->path().string(), xml)) {
            Json ex = Json::makeObject();
            ex.set("source", Json::makeString(sourceKind));
            ex.set("folder", Json::makeString(
                fs::relative(it->path().parent_path(), fs::path(baseRoot), ec).generic_string()));
            ex.set("title", Json::makeString(xmlTagValue(xml, "Title")));
            ex.set("manufacturer", Json::makeString(xmlTagValue(xml, "Manufacturer")));
            ex.set("description", Json::makeString(xmlTagValue(xml, "Description")));
            ex.set("cover", Json::makeString(xmlTagValue(xml, "Image")));
            expansions.arr.push_back(ex);
          }
          continue;
        }
        std::string ext = lowerStr(it->path().extension().string());
        if (ext == ".xpj" || ext == ".xpm" || ext == ".xtd" || ext == ".xpn" ||
            ext == ".mpcsample" || ext == ".sxq" || ext == ".wav" ||
            ext == ".flac" || ext == ".mp3") {
          std::string rel = fs::relative(it->path(), fs::path(baseRoot), ec).generic_string();
          nameCounts[lf]++;
          Json entry = Json::makeObject();
          entry.set("name", Json::makeString(fname));
          entry.set("ext", Json::makeString(ext));
          entry.set("source", Json::makeString(sourceKind));
          entry.set("path", Json::makeString(rel));
          entry.set("size", Json::makeNumber(static_cast<double>(it->file_size(ec))));
          items.arr.push_back(entry);
        }
      }
    }
  };

  scanDir(cardRoot, "EXPANSIONS", "card:EXPANSIONS", 4);
  scanDir(cardRoot, "Expansions", "card:Expansions", 4);
  if (!kitHomeRel.empty()) scanDir(cardRoot, kitHomeRel, "card:KitHome", 4);
  if (!currentFolderRel.empty()) scanDir(cardRoot, currentFolderRel, "card:Current", 3);
  if (!internalRoot.empty()) {
    scanDir(internalRoot, "Kits", "internal:Kits", 3);
    scanDir(internalRoot, "MPC-Sample/Kits", "internal:Kits", 3);
    scanDir(internalRoot, "Samples", "internal:Samples", 3);
    scanDir(internalRoot, "Projects", "internal:Projects", 3);
  }

  for (auto& item : items.arr) {
    std::string lf = lowerStr(item.getString("name"));
    item.set("duplicate", Json::makeBool(nameCounts[lf] > 1));
  }
  out.set("ok", Json::makeBool(true));
  out.set("expansions", expansions);
  out.set("items", items);
  return out;
}

Json inspectKitOrKeygroup(const std::string& absPath,
                          const std::string& relPath,
                          const std::string& cardRoot,
                          const std::string& internalRoot) {
  Json out = Json::makeObject();
  std::string xml;
  if (!readFile(absPath, xml)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("kit/keygroup file unreadable"));
    return out;
  }
  fs::path parentDir = fs::path(absPath).parent_path();
  bool isKeygroup = xml.find("type=\"Keygroup\"") != std::string::npos ||
                    xml.find("<Keygroup") != std::string::npos;
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(relPath));
  out.set("kind", Json::makeString(isKeygroup ? "keygroup" : "kit"));
  out.set("programName", Json::makeString(xmlTagValue(xml, "ProgramName")));

  Json pads = Json::makeArray();
  Json missingFiles = Json::makeArray();
  std::set<std::string> missingUnique;
  size_t instPos = 0;
  int padIdx = 0;
  while ((instPos = xml.find("<Instrument", instPos)) != std::string::npos && padIdx < 128) {
    size_t instEnd = xml.find("</Instrument>", instPos);
    if (instEnd == std::string::npos) break;
    std::string block = xml.substr(instPos, instEnd - instPos);
    std::string tagHead = xml.substr(instPos, block.find('>') != std::string::npos ? block.find('>') : 80);
    std::string numStr = xmlAttrValue(tagHead, "number");
    int num = numStr.empty() ? (padIdx + 1) : std::atoi(numStr.c_str());
    int lowNote = std::atoi(xmlTagValue(block, "LowNote").empty() ? "60" : xmlTagValue(block, "LowNote").c_str());
    int highNote = std::atoi(xmlTagValue(block, "HighNote").empty() ? "60" : xmlTagValue(block, "HighNote").c_str());
    std::string layerPlayStr = xmlTagValue(block, "ZonePlay");
    std::string layerMode = "velocity";
    if (layerPlayStr == "2") layerMode = "cycle";
    else if (layerPlayStr == "3") layerMode = "random";
    else if (layerPlayStr == "0") layerMode = "simultaneous";

    Json layers = Json::makeArray();
    size_t layerPos = 0;
    int missingInPad = 0;
    while ((layerPos = block.find("<Layer", layerPos)) != std::string::npos) {
      size_t layerEnd = block.find("</Layer>", layerPos);
      if (layerEnd == std::string::npos) break;
      std::string lb = block.substr(layerPos, layerEnd - layerPos);
      std::string sampleFile = xmlTagValue(lb, "SampleFile");
      std::string sampleName = xmlTagValue(lb, "SampleName");
      if (sampleFile.empty() && !sampleName.empty()) sampleFile = sampleName + ".wav";
      bool exists = false;
      if (!sampleFile.empty()) {
        std::error_code ec;
        if (fs::exists(parentDir / sampleFile, ec)) exists = true;
        else if (fs::exists(fs::path(cardRoot) / sampleFile, ec)) exists = true;
        else if (!internalRoot.empty() && fs::exists(fs::path(internalRoot) / sampleFile, ec)) exists = true;
        else {
          ++missingInPad;
          if (missingUnique.insert(sampleFile).second)
            missingFiles.arr.push_back(Json::makeString(sampleFile));
        }
      }
      int rootNote = std::atoi(xmlTagValue(lb, "RootNote").empty() ? "60" : xmlTagValue(lb, "RootNote").c_str());
      int targetPad = (padIdx % 16) + 1;
      int targetMidi = 35 + targetPad;
      Json lj = Json::makeObject();
      lj.set("sampleFile", Json::makeString(sampleFile));
      lj.set("sampleName", Json::makeString(sampleName));
      lj.set("exists", Json::makeBool(exists));
      lj.set("velStart", Json::makeNumber(std::atoi(xmlTagValue(lb, "VelStart").empty() ? "0" : xmlTagValue(lb, "VelStart").c_str())));
      lj.set("velEnd", Json::makeNumber(std::atoi(xmlTagValue(lb, "VelEnd").empty() ? "127" : xmlTagValue(lb, "VelEnd").c_str())));
      lj.set("rootNote", Json::makeNumber(rootNote));
      lj.set("semitoneDeltaToPad", Json::makeNumber(targetMidi - rootNote));
      lj.set("volume", Json::makeNumber(std::atof(xmlTagValue(lb, "Volume").empty() ? "1.0" : xmlTagValue(lb, "Volume").c_str())));
      lj.set("pan", Json::makeNumber(std::atof(xmlTagValue(lb, "Pan").empty() ? "0.5" : xmlTagValue(lb, "Pan").c_str())));
      lj.set("tuneCoarse", Json::makeNumber(std::atoi(xmlTagValue(lb, "TuneCoarse").empty() ? "0" : xmlTagValue(lb, "TuneCoarse").c_str())));
      lj.set("tuneFine", Json::makeNumber(std::atoi(xmlTagValue(lb, "TuneFine").empty() ? "0" : xmlTagValue(lb, "TuneFine").c_str())));
      layers.arr.push_back(lj);
      layerPos = layerEnd + 8;
    }
    Json pj = Json::makeObject();
    pj.set("instrument", Json::makeNumber(num));
    pj.set("pad", Json::makeNumber((padIdx % 16) + 1));
    pj.set("bank", Json::makeString(std::string(1, static_cast<char>('A' + std::min(7, padIdx / 16)))));
    pj.set("lowNote", Json::makeNumber(lowNote));
    pj.set("highNote", Json::makeNumber(highNote));
    pj.set("layerMode", Json::makeString(layerMode));
    pj.set("missing", Json::makeBool(missingInPad > 0 || layers.arr.empty()));
    pj.set("layers", layers);
    pads.arr.push_back(pj);
    ++padIdx;
    instPos = instEnd + 13;
  }
  out.set("pads", pads);
  out.set("missingCount", Json::makeNumber(static_cast<double>(missingFiles.arr.size())));
  out.set("missingFiles", missingFiles);
  out.set("effectsStatus", Json::makeString("unit-route-unpinned: effects metadata recorded in sidecar; stock engine FX apply requires mixer/padfx pin"));
  return out;
}

Json inspectSxqFile(const std::string& absPath, const std::string& relPath) {
  Json out = Json::makeObject();
  std::string data;
  if (!readFile(absPath, data)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(".sxq file unreadable"));
    return out;
  }
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(relPath));
  out.set("bytes", Json::makeNumber(static_cast<double>(data.size())));
  std::string name = fs::path(absPath).stem().string();
  double bpm = 120.0;
  int bars = 4;
  Json parsed;
  if (jsonParse(data, parsed, nullptr) && parsed.isObject()) {
    name = parsed.getString("name", name);
    bpm = parsed.getNumber("bpm", 120.0);
    bars = static_cast<int>(parsed.getNumber("bars", 4));
  }
  out.set("name", Json::makeString(name));
  out.set("bpm", Json::makeNumber(bpm));
  out.set("bars", Json::makeNumber(bars));
  return out;
}

Json listXpnEntries(const std::string& absPath, const std::string& relPath) {
  Json out = Json::makeObject();
  std::string data;
  if (!readFile(absPath, data)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(".xpn file unreadable"));
    return out;
  }
  std::vector<ZipEntry> entries;
  std::string err;
  if (!parseZipCentralDir(data, entries, err)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(err));
    return out;
  }
  Json arr = Json::makeArray();
  for (const auto& ze : entries) {
    Json e = Json::makeObject();
    e.set("name", Json::makeString(ze.name));
    e.set("size", Json::makeNumber(static_cast<double>(ze.uncompSize)));
    e.set("method", Json::makeNumber(ze.method));
    e.set("directory", Json::makeBool(!ze.name.empty() && ze.name.back() == '/'));
    e.set("modified", Json::makeNumber(static_cast<double>(ze.modified)));
    arr.arr.push_back(e);
  }
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(relPath));
  out.set("entries", arr);
  return out;
}

Json unpackXpn(const std::string& xpnAbs, const std::string& destDirAbs, bool overwrite) {
  Json out = Json::makeObject();
  std::string data;
  if (!readFile(xpnAbs, data)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(".xpn unreadable"));
    return out;
  }
  std::vector<ZipEntry> entries;
  std::string err;
  if (!parseZipCentralDir(data, entries, err)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(err));
    return out;
  }
  const auto* p = reinterpret_cast<const uint8_t*>(data.data());
  std::error_code ec;
  fs::create_directories(destDirAbs, ec);
  int unpacked = 0;
  int skipped = 0;
  for (const auto& ze : entries) {
    if (ze.name.empty() || ze.name.back() == '/') continue;
    std::string target;
    if (!safeRelJoin(destDirAbs, ze.name, target)) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("refused .xpn entry path traversal: " + ze.name));
      return out;
    }
    if (fs::exists(target, ec) && !overwrite) {
      ++skipped;
      continue;
    }
    size_t lh = ze.localHeaderOffset;
    if (lh + 30 > data.size() || std::memcmp(p + lh, "PK\x03\x04", 4) != 0) continue;
    uint16_t fnLen = u16le(p + lh + 26);
    uint16_t exLen = u16le(p + lh + 28);
    size_t dataOff = lh + 30 + fnLen + exLen;
    if (dataOff + ze.compSize > data.size()) continue;
    std::string decoded;
    if (ze.method == 0) {
      decoded = data.substr(dataOff, ze.compSize);
    } else if (ze.method == 8) {
      std::string infErr;
      if (!inflateRawBytes(p + dataOff, ze.compSize, ze.uncompSize, decoded, infErr)) {
        out.set("ok", Json::makeBool(false));
        out.set("error", Json::makeString(infErr));
        return out;
      }
    } else {
      continue;
    }
    fs::create_directories(fs::path(target).parent_path(), ec);
    if (writeFileAtomic(target, decoded)) ++unpacked;
  }
  out.set("ok", Json::makeBool(true));
  out.set("unpacked", Json::makeNumber(unpacked));
  out.set("skipped", Json::makeNumber(skipped));
  return out;
}

}  // namespace media

namespace fileops {

Json trashList(const PathGuard& card, const InternalGuard& internal) {
  Json items = Json::makeArray();
  auto scanTrashDir = [&](const std::string& tDir, const std::string& rootKind) {
    std::error_code ec;
    if (!fs::is_directory(tDir, ec)) return;
    for (auto& e : fs::directory_iterator(tDir, ec)) {
      if (!e.is_directory(ec)) continue;
      std::string manifestText;
      Json m;
      if (readFile((e.path() / ".manifest.json").string(), manifestText) &&
          jsonParse(manifestText, m, nullptr) && m.isObject()) {
        m.set("id", Json::makeString(rootKind + ":" + e.path().filename().string()));
        items.arr.push_back(m);
      }
    }
  };
  scanTrashDir(makeTrashRoot(card, internal, "card"), "card");
  if (!internal.root().empty()) {
    scanTrashDir(internal.root() + "/MPC Documents/.Trash", "internal");
    scanTrashDir(internal.root() + "/UserContent/.Trash", "internal");
  }
  Json out = Json::makeObject();
  out.set("ok", Json::makeBool(true));
  out.set("items", items);
  return out;
}

Json deleteToTrash(const PathGuard& card, const InternalGuard& internal,
                   const std::string& rootKind, const std::string& rel,
                   const std::string& loadedProjectRel, bool confirm) {
  Json out = Json::makeObject();
  if (!confirm) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("delete requires confirm:true (moves item to DFOS Trash)"));
    return out;
  }
  std::string refusal = rootKind == "internal"
      ? internal.deleteRefusalReason(rel, loadedProjectRel)
      : card.deleteRefusalReason(rel, loadedProjectRel);
  if (!refusal.empty()) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(refusal));
    return out;
  }
  auto srcOpt = rootKind == "internal" ? internal.resolveRead(rel) : card.resolveRead(rel);
  if (!srcOpt) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("path refused"));
    return out;
  }
  std::error_code ec;
  if (!fs::exists(*srcOpt, ec)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("path not found: " + rel));
    return out;
  }
  int itemCount = 0;
  uint64_t bytes = dirCountAndBytes(*srcOpt, itemCount);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  std::string trashFolderName = "trash-" + std::to_string(ms);
  std::string trashRoot = makeTrashRootForRel(card, internal, rootKind, rel);
  if (trashRoot.empty()) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("internal trash is only allowed inside MPC Documents or UserContent"));
    return out;
  }
  std::string trashBase = trashRoot + "/" + trashFolderName;
  fs::create_directories(trashBase, ec);
  std::string payloadAbs = trashBase + "/payload";
  fs::rename(*srcOpt, payloadAbs, ec);
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("move to Trash failed: " + ec.message()));
    return out;
  }
  Json manifest = Json::makeObject();
  manifest.set("root", Json::makeString(rootKind));
  manifest.set("originalPath", Json::makeString(rel));
  manifest.set("trashPath", Json::makeString(trashBase));
  manifest.set("itemCount", Json::makeNumber(itemCount));
  manifest.set("size", Json::makeNumber(static_cast<double>(bytes)));
  manifest.set("deletedAtMs", Json::makeNumber(static_cast<double>(ms)));
  writeFileAtomic(trashBase + "/.manifest.json", jsonSerialize(manifest) + "\n");

  out.set("ok", Json::makeBool(true));
  out.set("id", Json::makeString(rootKind + ":" + trashFolderName));
  out.set("originalPath", Json::makeString(rel));
  out.set("trashPath", Json::makeString(trashBase));
  out.set("itemCount", Json::makeNumber(itemCount));
  out.set("size", Json::makeNumber(static_cast<double>(bytes)));
  return out;
}

Json restoreFromTrash(const PathGuard& card, const InternalGuard& internal,
                      const std::string& trashId, bool confirm, bool overwrite) {
  Json out = Json::makeObject();
  if (!confirm) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("restore requires confirm:true"));
    return out;
  }
  size_t colon = trashId.find(':');
  if (colon == std::string::npos) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("invalid trash id"));
    return out;
  }
  std::string rootKind = trashId.substr(0, colon);
  std::string folder = trashId.substr(colon + 1);
  if (folder.find('/') != std::string::npos || folder.find("..") != std::string::npos) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("invalid trash folder name"));
    return out;
  }
  std::string trashBase;
  if (rootKind == "internal") {
    std::error_code tec;
    for (const char* top : {"MPC Documents", "UserContent"}) {
      std::string cand = internal.root() + "/" + top + "/.Trash/" + folder;
      if (fs::exists(cand + "/.manifest.json", tec)) { trashBase = cand; break; }
    }
    if (trashBase.empty()) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("trash item not found"));
      return out;
    }
  } else {
    trashBase = makeTrashRoot(card, internal, rootKind) + "/" + folder;
  }
  std::string manifestText;
  Json manifest;
  if (!readFile(trashBase + "/.manifest.json", manifestText) ||
      !jsonParse(manifestText, manifest, nullptr)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("trash item not found"));
    return out;
  }
  std::string origRel = manifest.getString("originalPath");
  auto dstOpt = rootKind == "internal" ? internal.resolveRead(origRel) : card.resolveRead(origRel);
  if (!dstOpt) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("restore destination refused by path guard"));
    return out;
  }
  std::error_code ec;
  if (fs::exists(*dstOpt, ec)) {
    if (!overwrite) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("restore destination already exists; pass overwrite:true to replace"));
      return out;
    }
    fs::remove_all(*dstOpt, ec);
  }
  fs::create_directories(fs::path(*dstOpt).parent_path(), ec);
  fs::rename(trashBase + "/payload", *dstOpt, ec);
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("restore failed: " + ec.message()));
    return out;
  }
  fs::remove_all(trashBase, ec);
  out.set("ok", Json::makeBool(true));
  out.set("restoredPath", Json::makeString(origRel));
  return out;
}

Json renamePath(const PathGuard& card, const InternalGuard& internal,
                const std::string& rootKind, const std::string& rel,
                const std::string& newName,
                const std::string& loadedProjectRel) {
  Json out = Json::makeObject();
  if (newName.empty() || newName.find('/') != std::string::npos ||
      newName.find('\\') != std::string::npos || newName == ".." || newName == ".") {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("invalid new filename"));
    return out;
  }
  std::string refusal = rootKind == "internal"
      ? internal.deleteRefusalReason(rel, loadedProjectRel)
      : card.deleteRefusalReason(rel, loadedProjectRel);
  if (!refusal.empty()) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("rename refused: " + refusal));
    return out;
  }
  auto srcOpt = rootKind == "internal" ? internal.resolveRead(rel) : card.resolveRead(rel);
  if (!srcOpt || !fs::exists(*srcOpt)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("source not found"));
    return out;
  }
  std::string dstRel = fs::path(rel).has_parent_path()
      ? (fs::path(rel).parent_path() / newName).generic_string() : newName;
  auto dstOpt = rootKind == "internal" ? internal.resolveRead(dstRel) : card.resolveRead(dstRel);
  if (!dstOpt) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("destination path refused"));
    return out;
  }
  std::error_code ec;
  if (fs::exists(*dstOpt, ec)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("destination already exists"));
    return out;
  }
  fs::rename(*srcOpt, *dstOpt, ec);
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("rename failed: " + ec.message()));
    return out;
  }
  updateSidecarRefsOnRename(*srcOpt, *dstOpt);
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(dstRel));
  return out;
}

Json moveOrCopyPath(const PathGuard& card, const InternalGuard& internal,
                    const std::string& rootKind, const std::string& srcRel,
                    const std::string& dstRel, bool isMove, bool confirm,
                    bool overwrite, const std::string& loadedProjectRel) {
  Json out = Json::makeObject();
  if (isMove && !confirm) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("move requires confirm:true"));
    return out;
  }
  if (isMove) {
    std::string refusal = rootKind == "internal"
        ? internal.deleteRefusalReason(srcRel, loadedProjectRel)
        : card.deleteRefusalReason(srcRel, loadedProjectRel);
    if (!refusal.empty()) {
      out.set("ok", Json::makeBool(false));
      out.set("error", Json::makeString("move refused: " + refusal));
      return out;
    }
  }
  auto srcOpt = rootKind == "internal" ? internal.resolveRead(srcRel) : card.resolveRead(srcRel);
  auto dstOpt = rootKind == "internal" ? internal.resolveRead(dstRel) : card.resolveRead(dstRel);
  if (!srcOpt || !dstOpt || !fs::exists(*srcOpt)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("source or destination invalid"));
    return out;
  }
  std::error_code ec;
  if (fs::exists(*dstOpt, ec) && !overwrite) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("destination exists; pass overwrite:true with confirm"));
    return out;
  }
  fs::create_directories(fs::path(*dstOpt).parent_path(), ec);
  if (isMove) {
    fs::rename(*srcOpt, *dstOpt, ec);
    if (!ec) updateSidecarRefsOnRename(*srcOpt, *dstOpt);
  } else {
    fs::copy(*srcOpt, *dstOpt,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
  }
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString(ec.message()));
    return out;
  }
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(dstRel));
  return out;
}

Json makeDirectory(const PathGuard& card, const InternalGuard& internal,
                   const std::string& rootKind, const std::string& rel) {
  Json out = Json::makeObject();
  auto dstOpt = rootKind == "internal" ? internal.resolveRead(rel) : card.resolveRead(rel);
  if (!dstOpt) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("folder path refused"));
    return out;
  }
  std::error_code ec;
  fs::create_directories(*dstOpt, ec);
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("mkdir failed: " + ec.message()));
    return out;
  }
  out.set("ok", Json::makeBool(true));
  out.set("path", Json::makeString(rel));
  return out;
}

Json listSnapshots(const PathGuard& card) {
  Json out = Json::makeObject();
  Json snaps = Json::makeArray();
  std::string dir = card.modDir() + "/snapshots";
  std::error_code ec;
  if (fs::is_directory(dir, ec)) {
    for (auto& e : fs::directory_iterator(dir, ec)) {
      snaps.arr.push_back(fileops::fileEntryJson(
          e.path().filename().string(), e.is_directory(ec),
          e.is_regular_file(ec) ? e.file_size(ec) : 0,
          fileops::fileModifiedEpoch(e.path().string())));
    }
  }
  out.set("ok", Json::makeBool(true));
  out.set("snapshots", snaps);
  return out;
}

Json restoreSnapshot(const PathGuard& card, const std::string& snapshotName, bool confirm) {
  Json out = Json::makeObject();
  if (!confirm) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("snapshot restore requires confirm:true"));
    return out;
  }
  if (snapshotName.empty() || snapshotName.find('/') != std::string::npos ||
      snapshotName.find("..") != std::string::npos) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("invalid snapshot name"));
    return out;
  }
  std::string snapPath = card.modDir() + "/snapshots/" + snapshotName;
  std::error_code ec;
  if (!fs::exists(snapPath, ec)) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("snapshot not found"));
    return out;
  }
  std::string restoredTo = card.modRel() + "/restored/" + snapshotName;
  auto dstAbs = card.resolveWrite(restoredTo);
  if (!dstAbs) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("snapshot restore destination refused"));
    return out;
  }
  fs::create_directories(fs::path(*dstAbs).parent_path(), ec);
  fs::copy(snapPath, *dstAbs, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
  if (ec) {
    out.set("ok", Json::makeBool(false));
    out.set("error", Json::makeString("snapshot restore copy failed: " + ec.message()));
    return out;
  }
  out.set("ok", Json::makeBool(true));
  out.set("restoredPath", Json::makeString(restoredTo));
  return out;
}

Json listCrashDumps(const PathGuard& card) {
  Json out = Json::makeObject();
  Json dumps = Json::makeArray();
  std::string dir = card.modDir() + "/logs/crashes";
  std::error_code ec;
  if (fs::is_directory(dir, ec)) {
    std::vector<fs::directory_entry> files;
    for (auto& e : fs::directory_iterator(dir, ec)) {
      if (e.is_regular_file(ec)) files.push_back(e);
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
      return a.path().filename().string() > b.path().filename().string();
    });
    // Retain only the last 5 crash dumps/traces on card; remove older ones.
    for (size_t i = 5; i < files.size(); ++i) fs::remove(files[i].path(), ec);
    for (size_t i = 0; i < std::min<size_t>(5, files.size()); ++i) {
      Json d = Json::makeObject();
      d.set("name", Json::makeString(files[i].path().filename().string()));
      d.set("size", Json::makeNumber(static_cast<double>(files[i].file_size(ec))));
      dumps.arr.push_back(d);
    }
  }
  bool stockCrashMarker = fs::exists(card.modDir() + "/logs/stock-crash.marker", ec);
  out.set("ok", Json::makeBool(true));
  out.set("maxRetained", Json::makeNumber(5));
  out.set("stockAppCrashMarker", Json::makeBool(stockCrashMarker));
  out.set("dumps", dumps);
  return out;
}

}  // namespace fileops
}  // namespace wingman
