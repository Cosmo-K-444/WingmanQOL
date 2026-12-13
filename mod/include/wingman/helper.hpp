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
//      swallows a byte.
//   6. Synthetic B2 (0.8.0): B2 measured on Kramer's unit 13 Dec
//      2026 via capture log: channel 1, note 13, press velocity
//      127, release velocity 0, held about 119 ms, inside a
//      32-byte panel record (see makeSurfaceRecord). One pretend
//      press only, triggered by a fresh trigger file from the
//      companion service; every gate above still applies and the
//      supervisor only arms it when settings explicitly enable
//      helper + synthetic B2 with the measured note.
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

// Measured B2 identity (capture log, 13 Dec 2026, Kramer press
// reached Tune): channel 1 (0-based 0), note 13.
inline constexpr int kMeasuredB2Note = 13;
inline constexpr int kMeasuredB2Channel = 0;
inline constexpr int64_t kB2HoldMs = 120;  // measured about 119 ms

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
  std::string triggerPath;       // WINGMAN_HELPER_TRIGGER_PATH
};

// One 32-byte panel record, exact shape captured 13 Dec 2026:
//   bytes 0-1   00 03        (payload length 3, big-endian)
//   bytes 2-3   00 00
//   bytes 4-11  monotonic timestamp, nanoseconds, little-endian
//               (press/release timestamps differed by 119 ms,
//               matching the physical hold)
//   bytes 12-15 00 00 00 00
//   bytes 16-18 MIDI status, note, velocity
//               (press 90 0d 7f, release 80 0d 00 for B2)
//   bytes 19-31 zero padding
inline std::vector<uint8_t> makeSurfaceRecord(uint8_t status,
                                              uint8_t note,
                                              uint8_t velocity,
                                              int64_t timestampNs) {
  std::vector<uint8_t> rec(32, 0);
  rec[1] = 3;
  uint64_t ts = static_cast<uint64_t>(timestampNs);
  for (int i = 0; i < 8; ++i)
    rec[4 + i] = static_cast<uint8_t>((ts >> (8 * i)) & 0xFF);
  rec[16] = status;
  rec[17] = note;
  rec[18] = velocity;
  return rec;
}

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

  // Single synthetic B2 pretend press: queue the press record
  // now, release record after the measured hold (tick), or
  // immediately on watchdog expiry. Refused honestly until every
  // gate passes; a second press while one is held is refused.
  Result queueSyntheticB2(int64_t nowMs, int64_t nowNs = 0) {
    if (!cfg_.enabled) return {false, "helper disabled (flag off)"};
    if (!fingerprintOk())
      return {false, "firmware fingerprint mismatch; helper fail-closed"};
    if (!cfg_.syntheticB2)
      return {false, "synthetic B2 behind flag, flag off"};
    if (cfg_.b2Note != kMeasuredB2Note ||
        cfg_.b2Channel != kMeasuredB2Channel)
      return {false,
              "B2 identity mismatch: measured channel 1 note 13; "
              "refusing to guess"};
    if (!heartbeatFresh(nowMs))
      return {false, "watchdog: no fresh companion heartbeat"};
    if (!held_.empty())
      return {false, "synthetic B2 already held; single press only"};
    uint8_t ch = static_cast<uint8_t>(cfg_.b2Channel & 0x0F);
    auto press = makeSurfaceRecord(static_cast<uint8_t>(0x90 | ch),
                                   static_cast<uint8_t>(cfg_.b2Note),
                                   127, nowNs);
    queue_.insert(queue_.end(), press.begin(), press.end());
    held_.push_back(static_cast<uint8_t>(cfg_.b2Note));
    releaseDueMs_ = nowMs + kB2HoldMs;
    return {true,
            "synthetic B2 press queued via helper "
            "(hardware verify pending)"};
  }

  // Advance time: queue the release record when the measured
  // hold elapsed, or immediately when the watchdog heartbeat
  // expired, so a synthetic press can never stay stuck down.
  // Returns true when bytes were queued.
  bool tick(int64_t nowMs, int64_t nowNs = 0) {
    if (held_.empty()) return false;
    if (nowMs < releaseDueMs_ && heartbeatFresh(nowMs)) return false;
    uint8_t ch = static_cast<uint8_t>(cfg_.b2Channel & 0x0F);
    for (uint8_t note : held_) {
      auto rel = makeSurfaceRecord(static_cast<uint8_t>(0x80 | ch),
                                   note, 0, nowNs);
      queue_.insert(queue_.end(), rel.begin(), rel.end());
    }
    held_.clear();
    releaseDueMs_ = -1;
    return true;
  }
  bool syntheticHeld() const { return !held_.empty(); }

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

  // Watchdog tick (kept for callers/tests): on heartbeat expiry
  // queue the release record and report queued bytes count via
  // tick(); physical input is never touched.
  bool watchdogTick(int64_t nowMs, int64_t nowNs = 0) {
    if (heartbeatFresh(nowMs)) return false;
    return tick(nowMs, nowNs);
  }

  // Drain whole 32-byte records only (read() path): a partial
  // record could corrupt stock parsing, so a read buffer smaller
  // than one record gets no synthetic bytes.
  std::vector<uint8_t> drain(size_t maxBytes) {
    size_t whole = (queue_.size() / 32) * 32;
    size_t cap = (maxBytes / 32) * 32;
    size_t n = whole < cap ? whole : cap;
    std::vector<uint8_t> out(queue_.begin(), queue_.begin() + n);
    queue_.erase(queue_.begin(), queue_.begin() + n);
    return out;
  }
  bool hasQueued() const { return !queue_.empty(); }
  const Config& config() const { return cfg_; }

 private:
  Config cfg_;
  std::vector<uint8_t> queue_;
  std::vector<uint8_t> held_;
  int64_t lastHeartbeatMs_ = -1;
  int64_t releaseDueMs_ = -1;
};

// Config from environment (set by supervisor only when installing;
// skeleton ships with every flag off).
Config configFromEnv();

}  // namespace wingman::helper
