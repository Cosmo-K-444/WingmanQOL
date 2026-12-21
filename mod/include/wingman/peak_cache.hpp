#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace wingman {

// Explicit Arrange peak cache caps (separate from probe_sample).
inline constexpr size_t kArrangePeaksPerSample = 256;
inline constexpr size_t kArrangeMaxCachedSamples = 128;
inline constexpr size_t kArrangeMaxQueueDepth = 64;
inline constexpr size_t kArrangeStreamChunkBytes = 16384;

struct PeakEntry {
  std::string status;  // "ready" | "pending" | "missing" | "unreadable"
  std::string path;
  std::string cacheKey;
  uint64_t size = 0;
  int64_t mtimeNs = 0;
  uint32_t sampleRate = 0;
  uint16_t channels = 0;
  uint64_t frames = 0;
  std::vector<uint8_t> peaks;  // 0..255 quantized amplitude peaks (len = 256 when ready)
};

// Pure streaming WAV peak extractor (no whole-file decode held in memory, no key detection).
bool extractWavPeaksStreaming(const std::string& absPath,
                              PeakEntry& out,
                              std::atomic<uint64_t>* cancelGen = nullptr,
                              uint64_t expectedGen = 0);

// Single background worker + bounded LRU cache keyed by path + size + mtime.
class ArrangePeakCache {
 public:
  ArrangePeakCache();
  ~ArrangePeakCache();

  // Abandons any pending/in-flight queued work when the loaded project changes.
  void setProjectGeneration(uint64_t gen);
  uint64_t projectGeneration() const { return projectGen_.load(std::memory_order_acquire); }

  // Non-blocking lookup. Never blocks on disk decode: returns "ready" on hit,
  // "missing"/"unreadable" on stat error, or queues extraction and returns "pending".
  PeakEntry lookupOrQueue(const std::string& absPath, const std::string& relPath);

  void stop();

 private:
  struct Job {
    std::string absPath;
    std::string relPath;
    std::string cacheKey;
    uint64_t size = 0;
    int64_t mtimeNs = 0;
    uint64_t projectGen = 0;
  };
  using LruList = std::list<std::pair<std::string, PeakEntry>>;

  void startWorkerLocked();
  void workerLoop();
  void putCacheLocked(const std::string& key, const PeakEntry& entry);

  std::atomic<uint64_t> projectGen_{1};
  std::atomic<bool> stopping_{false};
  std::mutex mu_;
  std::condition_variable cv_;
  bool workerStarted_ = false;
  std::thread worker_;
  std::deque<Job> queue_;
  std::unordered_map<std::string, bool> inFlight_;
  LruList lru_;
  std::unordered_map<std::string, LruList::iterator> cacheIdx_;
};

}  // namespace wingman
