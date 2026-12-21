#include "wingman/peak_cache.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace wingman {
namespace {

uint16_t readLe16(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) |
         (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readLe32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

int64_t fileMtimeNs(const std::filesystem::path& p, std::error_code& ec) {
  auto ft = std::filesystem::last_write_time(p, ec);
  if (ec) return 0;
  return static_cast<int64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          ft.time_since_epoch()).count());
}

bool statSample(const std::string& absPath, uint64_t& sizeOut, int64_t& mtimeOut) {
  namespace fs = std::filesystem;
  std::error_code ec;
  fs::path p(absPath);
  if (!fs::is_regular_file(p, ec) || ec) return false;
  sizeOut = static_cast<uint64_t>(fs::file_size(p, ec));
  if (ec) return false;
  mtimeOut = fileMtimeNs(p, ec);
  return true;
}

float decodeSample(const uint8_t* p, uint16_t audioFormat, uint16_t bitsPerSample) {
  if (audioFormat == 1) {  // PCM
    if (bitsPerSample == 8) {
      return (static_cast<int>(p[0]) - 128) / 128.0f;
    }
    if (bitsPerSample == 16) {
      int16_t s = static_cast<int16_t>(readLe16(p));
      return s / 32768.0f;
    }
    if (bitsPerSample == 24) {
      int32_t s = (static_cast<int32_t>(p[0])) |
                  (static_cast<int32_t>(p[1]) << 8) |
                  (static_cast<int32_t>(p[2]) << 16);
      if (s & 0x800000) s |= ~0xFFFFFF;
      return s / 8388608.0f;
    }
    if (bitsPerSample == 32) {
      int32_t s = static_cast<int32_t>(readLe32(p));
      return static_cast<float>(s / 2147483648.0);
    }
  } else if (audioFormat == 3 && bitsPerSample == 32) {  // IEEE float
    float f = 0.0f;
    std::memcpy(&f, p, 4);
    if (!std::isfinite(f)) return 0.0f;
    return std::max(-1.0f, std::min(1.0f, f));
  }
  return 0.0f;
}

}  // namespace

bool extractWavPeaksStreaming(const std::string& absPath,
                              PeakEntry& out,
                              std::atomic<uint64_t>* cancelGen,
                              uint64_t expectedGen) {
  out.peaks.clear();
  std::FILE* f = std::fopen(absPath.c_str(), "rb");
  if (!f) {
    out.status = "missing";
    return false;
  }
  uint8_t hdr[12] = {};
  if (std::fread(hdr, 1, 12, f) != 12 ||
      std::memcmp(hdr, "RIFF", 4) != 0 ||
      std::memcmp(hdr + 8, "WAVE", 4) != 0) {
    std::fclose(f);
    out.status = "unreadable";
    return false;
  }

  uint16_t audioFormat = 0;
  uint16_t channels = 0;
  uint32_t sampleRate = 0;
  uint16_t blockAlign = 0;
  uint16_t bitsPerSample = 0;
  bool haveFmt = false;
  bool haveData = false;
  uint32_t dataSize = 0;
  long dataOffset = 0;

  while (true) {
    uint8_t ch[8] = {};
    if (std::fread(ch, 1, 8, f) != 8) break;
    uint32_t chunkSize = readLe32(ch + 4);
    if (std::memcmp(ch, "fmt ", 4) == 0 && chunkSize >= 16) {
      std::vector<uint8_t> fmt(chunkSize);
      if (std::fread(fmt.data(), 1, chunkSize, f) != chunkSize) break;
      audioFormat = readLe16(fmt.data() + 0);
      channels = readLe16(fmt.data() + 2);
      sampleRate = readLe32(fmt.data() + 4);
      blockAlign = readLe16(fmt.data() + 12);
      bitsPerSample = readLe16(fmt.data() + 14);
      // WAVE_FORMAT_EXTENSIBLE (0xFFFE): read SubFormat GUID first 2 bytes if present
      if (audioFormat == 0xFFFE && chunkSize >= 40) {
        audioFormat = readLe16(fmt.data() + 24);
      }
      haveFmt = true;
      if (chunkSize & 1) std::fseek(f, 1, SEEK_CUR);
    } else if (std::memcmp(ch, "data", 4) == 0) {
      dataOffset = std::ftell(f);
      dataSize = chunkSize;
      haveData = true;
      break;
    } else {
      long skip = static_cast<long>(chunkSize + (chunkSize & 1));
      if (std::fseek(f, skip, SEEK_CUR) != 0) break;
    }
  }

  bool supportedFmt =
      haveFmt && haveData && channels > 0 && blockAlign > 0 && sampleRate > 0 &&
      ((audioFormat == 1 && (bitsPerSample == 8 || bitsPerSample == 16 ||
                             bitsPerSample == 24 || bitsPerSample == 32)) ||
       (audioFormat == 3 && bitsPerSample == 32));
  if (!supportedFmt || dataOffset < 0) {
    std::fclose(f);
    out.status = "unreadable";
    return false;
  }

  const uint64_t totalFrames = dataSize / blockAlign;
  out.sampleRate = sampleRate;
  out.channels = channels;
  out.frames = totalFrames;
  out.peaks.assign(kArrangePeaksPerSample, 0);
  if (totalFrames == 0) {
    std::fclose(f);
    out.status = "ready";
    return true;
  }

  const size_t bytesPerSample = bitsPerSample / 8;
  const size_t framesPerChunk = std::max<size_t>(1, kArrangeStreamChunkBytes / blockAlign);
  std::vector<uint8_t> buf(framesPerChunk * blockAlign);
  std::vector<float> bucketMax(kArrangePeaksPerSample, 0.0f);

  std::fseek(f, dataOffset, SEEK_SET);
  uint64_t frameIdx = 0;
  uint64_t bytesLeft = dataSize;
  while (bytesLeft >= blockAlign && frameIdx < totalFrames) {
    if (cancelGen && cancelGen->load(std::memory_order_acquire) != expectedGen) {
      std::fclose(f);
      out.status = "pending";
      out.peaks.clear();
      return false;
    }
    size_t wantBytes = static_cast<size_t>(std::min<uint64_t>(bytesLeft, buf.size()));
    wantBytes = (wantBytes / blockAlign) * blockAlign;
    size_t got = std::fread(buf.data(), 1, wantBytes, f);
    if (got < blockAlign) break;
    size_t frames = got / blockAlign;
    for (size_t i = 0; i < frames && frameIdx < totalFrames; ++i, ++frameIdx) {
      const uint8_t* fp = buf.data() + i * blockAlign;
      float amp = 0.0f;
      for (uint16_t c = 0; c < channels; ++c) {
        size_t off = static_cast<size_t>(c) * bytesPerSample;
        if (off + bytesPerSample <= blockAlign) {
          amp = std::max(amp, std::fabs(decodeSample(fp + off, audioFormat, bitsPerSample)));
        }
      }
      size_t bucket = static_cast<size_t>((frameIdx * kArrangePeaksPerSample) / totalFrames);
      if (bucket >= kArrangePeaksPerSample) bucket = kArrangePeaksPerSample - 1;
      if (amp > bucketMax[bucket]) bucketMax[bucket] = amp;
    }
    bytesLeft -= static_cast<uint64_t>(frames * blockAlign);
  }
  std::fclose(f);

  for (size_t i = 0; i < kArrangePeaksPerSample; ++i) {
    float v = std::max(0.0f, std::min(1.0f, bucketMax[i]));
    out.peaks[i] = static_cast<uint8_t>(std::lround(v * 255.0f));
  }
  out.status = "ready";
  return true;
}

ArrangePeakCache::ArrangePeakCache() = default;

ArrangePeakCache::~ArrangePeakCache() {
  stop();
}

void ArrangePeakCache::stop() {
  {
    std::lock_guard<std::mutex> lk(mu_);
    stopping_.store(true, std::memory_order_release);
    queue_.clear();
    inFlight_.clear();
  }
  cv_.notify_all();
  if (worker_.joinable()) worker_.join();
  workerStarted_ = false;
}

void ArrangePeakCache::setProjectGeneration(uint64_t gen) {
  projectGen_.store(gen, std::memory_order_release);
  std::lock_guard<std::mutex> lk(mu_);
  queue_.clear();
  inFlight_.clear();
}

void ArrangePeakCache::startWorkerLocked() {
  if (workerStarted_ || stopping_.load(std::memory_order_acquire)) return;
  workerStarted_ = true;
  worker_ = std::thread([this] { workerLoop(); });
}

void ArrangePeakCache::putCacheLocked(const std::string& key, const PeakEntry& entry) {
  auto it = cacheIdx_.find(key);
  if (it != cacheIdx_.end()) {
    it->second->second = entry;
    lru_.splice(lru_.begin(), lru_, it->second);
    return;
  }
  while (lru_.size() >= kArrangeMaxCachedSamples) {
    auto last = lru_.end();
    --last;
    cacheIdx_.erase(last->first);
    lru_.pop_back();
  }
  lru_.emplace_front(key, entry);
  cacheIdx_[key] = lru_.begin();
}

PeakEntry ArrangePeakCache::lookupOrQueue(const std::string& absPath,
                                          const std::string& relPath) {
  PeakEntry res;
  res.path = relPath;
  uint64_t sz = 0;
  int64_t mt = 0;
  if (!statSample(absPath, sz, mt)) {
    res.status = "missing";
    return res;
  }
  res.size = sz;
  res.mtimeNs = mt;
  std::string key = absPath + "|" + std::to_string(sz) + "|" + std::to_string(mt);
  res.cacheKey = key;

  std::lock_guard<std::mutex> lk(mu_);
  auto it = cacheIdx_.find(key);
  if (it != cacheIdx_.end()) {
    lru_.splice(lru_.begin(), lru_, it->second);
    PeakEntry hit = it->second->second;
    hit.path = relPath;
    return hit;
  }
  if (inFlight_.count(key) == 0) {
    if (queue_.size() >= kArrangeMaxQueueDepth) {
      Job dropped = std::move(queue_.front());
      queue_.pop_front();
      inFlight_.erase(dropped.cacheKey);
    }
    Job j;
    j.absPath = absPath;
    j.relPath = relPath;
    j.cacheKey = key;
    j.size = sz;
    j.mtimeNs = mt;
    j.projectGen = projectGen_.load(std::memory_order_acquire);
    inFlight_[key] = true;
    queue_.push_back(std::move(j));
    startWorkerLocked();
    cv_.notify_one();
  }
  res.status = "pending";
  return res;
}

void ArrangePeakCache::workerLoop() {
  for (;;) {
    Job job;
    {
      std::unique_lock<std::mutex> lk(mu_);
      cv_.wait(lk, [&] {
        return stopping_.load(std::memory_order_acquire) || !queue_.empty();
      });
      if (stopping_.load(std::memory_order_acquire)) return;
      job = std::move(queue_.front());
      queue_.pop_front();
    }
    if (job.projectGen != projectGen_.load(std::memory_order_acquire)) {
      std::lock_guard<std::mutex> lk(mu_);
      inFlight_.erase(job.cacheKey);
      continue;
    }
    PeakEntry entry;
    entry.path = job.relPath;
    entry.cacheKey = job.cacheKey;
    entry.size = job.size;
    entry.mtimeNs = job.mtimeNs;
    bool ok = extractWavPeaksStreaming(job.absPath, entry, &projectGen_, job.projectGen);
    std::lock_guard<std::mutex> lk(mu_);
    inFlight_.erase(job.cacheKey);
    if (job.projectGen == projectGen_.load(std::memory_order_acquire)) {
      if (ok || entry.status == "missing" || entry.status == "unreadable") {
        putCacheLocked(job.cacheKey, entry);
      }
    }
  }
}

}  // namespace wingman
