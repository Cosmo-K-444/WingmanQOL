// WingmanQOL in-process helper (LD_PRELOAD shim) — skeleton.
//
// Plain terms: a small helper inside the stock app that can pretend
// to be a finger on the physical controls. This skeleton is
// pass-through only by default:
//   1. Physical control bytes are never altered, delayed or swallowed.
//   2. Synthetic injection needs ALL of: firmware fingerprint match,
//      explicit enable flag, a measured control ID (never guessed),
//      and a fresh companion heartbeat (watchdog).
//   3. Watchdog expiry releases every synthetic press (note-offs)
//      and clears the queue, so nothing can stay stuck down.
//   4. Double-stop and device sequence flash are interfaces only,
//      honestly not pinned, until measured on hardware.
//   5. Capture increment (0.7.0): when capture is on, surface bytes
//      are logged (hex, timestamped) and passed through unchanged
//      in both directions. Capture never alters, delays or
//      swallows a byte; synthetic injection stays forced off in
//      the supervisor environment for this build.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace wingman::helper {

// Firmware identity captured on Kramer's unit (12 Dec 2026):
// stock binary first-4096-bytes SHA-256. Fingerprint must match
// exactly or injection stays off (pass-through still works).
inline const char* kExpectedFirmware = "1.4.0.8";
inline const char* kExpectedStockHashPrefix =
    "2b1ce171e951c90bf08cf375d7db9065f1782745b07a436bb2d22fdaabba0af0";

struct Config {
  bool enabled = false;          // WINGMAN_HELPER_ENABLE=1
  bool syntheticB2 = false;      // WINGMAN_HELPER_SYNTH_B2=1
  bool capture = false;          // WINGMAN_HELPER_CAPTURE=1
  std::string captureLogPath;    // WINGMAN_HELPER_CAPTURE_LOG
  size_t captureMaxBytes = 4 * 1024 * 1024;
  int b2Note = -1;               // measured B2 note ID; -1 = unmeasured
  int b2Channel = 0;             // 0-based; panel buttons are ch1
  std::string firmware;          // WINGMAN_FIRMWARE
  std::string stockHash;         // WINGMAN_STOCK_BINARY_HASH
  int64_t heartbeatTimeoutMs = 3000;
};

struct Result {
  bool applied = false;
  std::string reason;
};

// One capture log line, plain and greppable:
//   t=<monotonic ms> dir=<rx|tx|open|close|synthetic> fd=<n>
//   len=<bytes> hex=<space-separated hex, capped at 256 bytes>
// rx = panel to stock (read), tx = stock to panel (write, LED
// repaint). len is the true byte count even when hex is capped.
inline std::string formatCaptureLine(int64_t nowMs, const char* dir,
                                     int fd, const uint8_t* data,
                                     size_t len) {
  char head[128];
  std::snprintf(head, sizeof(head), "t=%lld dir=%s fd=%d len=%zu hex=",
                static_cast<long long>(nowMs), dir, fd, len);
  std::string out(head);
  size_t shown = len < 256 ? len : 256;
  char byte[4];
  for (size_t i = 0; i < shown; ++i) {
    std::snprintf(byte, sizeof(byte), "%s%02x", i ? " " : "", data[i]);
    out += byte;
  }
  if (len > shown) out += " truncated";
  out += "\n";
  return out;
}

class Helper {
 public:
  explicit Helper(Config cfg) : cfg_(cfg) {}

  bool fingerprintOk() const {
    return cfg_.firmware == kExpectedFirmware &&
           cfg_.stockHash == kExpectedStockHashPrefix;
  }
  bool injectionArmed(int64_t nowMs) const {
    return cfg_.enabled && fingerprintOk() && heartbeatFresh(nowMs);
  }
  void heartbeat(int64_t nowMs) { lastHeartbeatMs_ = nowMs; }
  bool heartbeatFresh(int64_t nowMs) const {
    return lastHeartbeatMs_ >= 0 &&
           nowMs - lastHeartbeatMs_ <= cfg_.heartbeatTimeoutMs;
  }

  // Synthetic B2 press+release, queued as panel bytes
  // (note-on then note-off). Refused honestly until every gate passes.
  Result queueSyntheticB2(int64_t nowMs) {
    if (!cfg_.enabled) return {false, "helper disabled (flag off)"};
    if (!fingerprintOk())
      return {false, "firmware fingerprint mismatch; helper fail-closed"};
    if (!cfg_.syntheticB2)
      return {false, "synthetic B2 behind flag, flag off"};
    if (cfg_.b2Note < 0 || cfg_.b2Note > 127)
      return {false, "B2 note ID not measured yet; refusing to guess"};
    if (!heartbeatFresh(nowMs))
      return {false, "watchdog: no fresh companion heartbeat"};
    uint8_t ch = static_cast<uint8_t>(cfg_.b2Channel & 0x0F);
    queue_.push_back(static_cast<uint8_t>(0x90 | ch));
    queue_.push_back(static_cast<uint8_t>(cfg_.b2Note));
    queue_.push_back(127);
    held_.push_back(static_cast<uint8_t>(cfg_.b2Note));
    queue_.push_back(static_cast<uint8_t>(0x80 | ch));
    queue_.push_back(static_cast<uint8_t>(cfg_.b2Note));
    queue_.push_back(0);
    return {true, "synthetic B2 queued via helper (hardware verify pending)"};
  }

  // Interfaces only. Not pinned: no bytes queued, applied:false.
  Result queueDoubleStop(int64_t /*nowMs*/) {
    return {false,
            "double-stop not pinned: STOP note ID and stock timing "
            "window unmeasured; external MIDI stop-all proven ignored "
            "for long samples"};
  }
  Result queueSequenceFlash(const std::string& /*name*/) {
    return {false,
            "device sequence flash not pinned: display takeover "
            "route unmeasured on this unit; companion flash is interim"};
  }

  // Watchdog tick: on heartbeat expiry, release held synthetic
  // presses and clear pending bytes. Returns bytes to inject
  // (note-offs) or empty. Physical input is never touched.
  std::vector<uint8_t> watchdogTick(int64_t nowMs) {
    if (heartbeatFresh(nowMs) || (queue_.empty() && held_.empty()))
      return {};
    std::vector<uint8_t> release;
    uint8_t ch = static_cast<uint8_t>(cfg_.b2Channel & 0x0F);
    for (uint8_t note : held_) {
      release.push_back(static_cast<uint8_t>(0x80 | ch));
      release.push_back(note);
      release.push_back(0);
    }
    queue_.clear();
    held_.clear();
    return release;
  }

  // Drain up to maxBytes of queued synthetic bytes (read() path).
  std::vector<uint8_t> drain(size_t maxBytes) {
    size_t n = queue_.size() < maxBytes ? queue_.size() : maxBytes;
    std::vector<uint8_t> out(queue_.begin(), queue_.begin() + n);
    queue_.erase(queue_.begin(), queue_.begin() + n);
    if (queue_.empty()) held_.clear();
    return out;
  }
  bool hasQueued() const { return !queue_.empty(); }
  const Config& config() const { return cfg_; }

 private:
  Config cfg_;
  std::vector<uint8_t> queue_;
  std::vector<uint8_t> held_;
  int64_t lastHeartbeatMs_ = -1;
};

// Config from environment (set by supervisor only when installing;
// skeleton ships with every flag off).
Config configFromEnv();

}  // namespace wingman::helper
