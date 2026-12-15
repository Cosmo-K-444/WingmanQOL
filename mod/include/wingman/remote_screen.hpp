// WingmanQOL Remote Screen auto-login mirror (0.3.14: latest-frame
// relay pacing, honest stale state; tile formats from 0.12.2).
//
// The companion mirror uses Akai's stock Remote Screen service on
// TCP 7447. Protocol facts (framing, mutual password proof, tile
// formats) follow the MIT-licensed SampleScope protocol
// documentation (bmarcinb/SampleScope, docs/PROTOCOL.md); this is an
// independent implementation, no code copied.
//
// Deviation from the Reference-mod method, flagged for every build
// report: Reference-mod captures the framebuffer inside its mod and needs
// no Akai password. This route depends on Akai's beta Dev
// Enhancements, Remote Screen being turned on, firmware 1.4.0.8
// behaviour, and the undocumented stock settings file/key that
// holds the Remote Screen password. The mirror is companion-only;
// standalone device use is unaffected when the companion is closed
// or Remote Screen is off.
//
// Security rules enforced here:
// - The password and derived key live only in memory and are
//   cleared immediately after login and on every failure path.
// - Nothing secret is logged, printed, stored, or echoed. Status
//   reporting carries source type and success/failure only.
// - The relay is view-only: no Remote Screen control or
//   audio-sharing messages are ever sent.
// - The upstream Akai connection opens only while at least one
//   companion mirror viewer lease is fresh, one shared connection
//   for all viewers, and every failure fails closed to an honest
//   status with the labelled placeholder in the companion.
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "wingman/json.hpp"

namespace wingman {

class Logger;

// ------------------------------------------------------------ crypto
// Small self-contained SHA-256 / HMAC / PBKDF2 so the service needs
// no crypto library on the unit. Verified against published test
// vectors in tests/mod/test_main.cpp.
void sha256(const uint8_t* data, size_t len, uint8_t out[32]);
void hmacSha256(const uint8_t* key, size_t keyLen, const uint8_t* data,
                size_t dataLen, uint8_t out[32]);
void pbkdf2Sha256(const uint8_t* password, size_t passwordLen,
                  const uint8_t* salt, size_t saltLen, int iterations,
                  uint8_t* out, size_t outLen);
bool constantTimeEqual(const uint8_t* a, const uint8_t* b, size_t len);
void secureClear(void* p, size_t len);

// ------------------------------------------------- settings credential
// Proven on hardware (read-only probe, 14 Dec 2026): the stock
// settings file exists and holds the password under this key; one
// in-memory login from it succeeded. The value is never printed.
inline const char* kRemoteScreenSettingsPath =
    "/data/Settings/MPC Sample/MPC Sample.settings";
inline const char* kRemoteScreenPasswordKey =
    "Enhancements.RemoteScreenPassword";

// Extract one value from stock settings content. Supports the JUCE
// XML property-set shape (<VALUE name="key" val="..."/>) and a
// plain key=value line shape. Returns nullopt when absent. The
// caller owns clearing the returned secret and the content buffer.
std::optional<std::string> parseStockSettingsValue(
    const std::string& content, const std::string& key);

// Read the settings file (bounded size) and extract the password
// key. Path overridable via WINGMAN_REMOTE_SCREEN_SETTINGS for
// host tests. Returns nullopt when the file/key is missing or the
// value is empty; `errorClass` receives a secret-free reason.
std::optional<std::string> readRemoteScreenPassword(
    std::string* errorClass = nullptr);

// Sibling on/off state from the same file, when present:
// Enhancements.Enabled and Enhancements.RemoteScreen. Returns
// nullopt when the file or keys cannot be read (caller may still
// attempt login; the server simply will not answer when off).
std::optional<bool> readRemoteScreenEnabled();

// ------------------------------------------------------------- decoders
// LZ4 block decompression, bounded: output must fill exactly
// dstCapacity bytes. Implemented here (format is a public spec).
bool lz4BlockDecompress(const uint8_t* src, size_t srcLen, uint8_t* dst,
                        size_t dstCapacity);
// zstd decompression via the unit's libzstd when present (dlopen,
// lazy). Returns false when the library or symbol is unavailable
// or the data is invalid; caller fails closed and labels it.
bool zstdDecompress(const uint8_t* src, size_t srcLen, uint8_t* dst,
                    size_t dstCapacity);
bool zstdDecompressBounded(const uint8_t* src, size_t srcLen,
                           size_t maxOutput, std::vector<uint8_t>* out);
bool zstdDecoderAvailable();
// Bounded baseline JPEG decoder (sequential Huffman, 1 or 3
// components) implemented here so kind-2 tiles do not depend on
// an undocumented shared library. Output is BGRA, exact w*h*4.
bool jpegDecodeToBgra(const uint8_t* src, size_t srcLen, uint16_t width,
                      uint16_t height, std::vector<uint8_t>* out);

// ------------------------------------------------------------ framebuffer
struct MirrorTile {
  uint16_t x = 0, y = 0, w = 0, h = 0;
  std::vector<uint8_t> bgra;  // w*h*4
};
struct MirrorFrame {
  uint16_t width = 0, height = 0;
  uint32_t seq = 0;
  bool hasFrame = false;
  uint8_t bytesPerPixel = 4;
  uint8_t pixelFormatCode = 0x20;
  std::vector<uint8_t> bgra;  // width*height*4, always BGRA relay
};
struct MirrorTileDiagnostic {
  int kind = -1;
  int flags = 0;
  uint16_t x = 0, y = 0, w = 0, h = 0;
  uint32_t length = 0;
};
// Parse type-4 screen description. Offset 4 is bits per pixel
// (0x10 RGB565, 0x18 RGB888, 0x20 32-bit); absent/short legacy
// descriptions keep the proven 320x240 32-bit default.
bool parseMirrorGeometry(const uint8_t* payload, size_t len,
                         uint16_t* width, uint16_t* height,
                         uint8_t* bytesPerPixel,
                         uint8_t* pixelFormatCode);

// Apply one type-5 frame payload. Every length and rectangle is
// checked before copying; on any malformed tile the frame is left
// untouched (last good frame kept) and false is returned with a
// secret-free error class. Decoded tiles are appended to
// `appliedTiles` for relay when non-null.
bool applyMirrorFramePayload(const uint8_t* payload, size_t len,
                             MirrorFrame& frame,
                             std::vector<MirrorTile>* appliedTiles,
                             std::string* errorClass,
                             MirrorTileDiagnostic* diagnostic = nullptr);

// ------------------------------------------------------------- login
struct RemoteScreenLogin {
  uint8_t key[32] = {0};
  bool hasKey = false;
  void clear() {
    secureClear(key, sizeof(key));
    hasKey = false;
  }
};
// Parse the type-1 greeting payload ("RSCR" + 4 version bytes +
// 16-byte server nonce). Returns false on malformed input.
bool parseRemoteScreenGreeting(const uint8_t* payload, size_t len,
                               uint8_t serverNonce[16]);
// Build the type-2 login payload (client nonce + client proof +
// 1F 01) from the password. The password buffer is cleared by the
// caller; the derived key is kept in `login` only until the server
// proof is verified, then cleared.
std::vector<uint8_t> buildRemoteScreenLogin(const std::string& password,
                                            const uint8_t serverNonce[16],
                                            const uint8_t clientNonce[16],
                                            RemoteScreenLogin& login);
// Verify the type-3 result payload against the derived key.
bool verifyRemoteScreenServerProof(const uint8_t* payload, size_t len,
                                   const uint8_t serverNonce[16],
                                   const uint8_t clientNonce[16],
                                   const RemoteScreenLogin& login);

// ------------------------------------------------------- diagnostics
// Secret-free reconnect diagnostics. The last stream-end reason is
// retained across later logins/live frames so an early-boot loop can
// be investigated after the fact instead of being overwritten.
struct MirrorDiagnostics {
  uint64_t loginAttempts = 0;
  uint64_t loginSuccesses = 0;
  uint64_t disconnects = 0;
  uint64_t framesLastConnection = 0;
  uint64_t unknownMessagesSkipped = 0;
  int lastMessageType = -1;
  uint32_t lastMessageLength = 0;
  int lastUnknownMessageType = -1;
  uint32_t lastUnknownMessageLength = 0;
  bool geometrySeenLastConnection = false;
  MirrorTileDiagnostic lastTile;
  int64_t lastConnectionDurationMs = -1;
  int64_t reconnectDelayMs = 0;
  std::string lastStreamEndReason;
  // Relay pacing counters (0.3.14). The relay is latest-frame-wins:
  // a tile for a rectangle replaces any older pending tile for the
  // same rectangle (coalesced), retained tiles are bounded by count,
  // bytes and generation window (dropped past the bound, forcing a
  // full frame for viewers that lagged past it), and a poll only
  // ever receives tiles newer than the generation it last drew.
  uint64_t tilesCoalesced = 0;
  uint64_t tilesDropped = 0;
  uint64_t fullFramesServed = 0;
  uint64_t tileBatchesServed = 0;
};

// Bounded reconnect backoff: 0.5s, 1s, 2s, then 5s cap. Reset only
// after a stable live connection (frames for at least 10 seconds).
struct MirrorReconnectBackoff {
  int step = 0;
  int64_t nextDelayMs(bool stableLive) {
    if (stableLive) { step = 0; return 500; }
    static const int64_t kDelays[] = {500, 1000, 2000, 5000};
    int64_t delay = kDelays[step < 3 ? step : 3];
    if (step < 3) ++step;
    return delay;
  }
  void reset() { step = 0; }
};
inline bool mirrorConnectionWasStable(int64_t durationMs,
                                      uint64_t framesOnConnection) {
  return durationMs >= 10000 && framesOnConnection > 0;
}
// Unknown server messages are not guessed at semantically. A bounded
// unknown payload is skipped (view-only frame state is unaffected),
// counted, and recorded by type/length only; floods fail closed.
inline bool mirrorUnknownMessageSkippable(uint8_t type, uint32_t len,
                                          uint64_t alreadySkipped) {
  if (type == 4 || type == 5 || type == 10) return false;
  return len <= 1024 * 1024 && alreadySkipped < 100;
}

// ------------------------------------------------------------- manager
// Owns the single upstream Akai connection and the relay state.
// Viewer leases: the companion polls /api/mirror/frame with a
// viewer id; a lease is fresh for a few seconds after each poll.
// Upstream connects only while at least one lease is fresh.
class MirrorManager {
 public:
  explicit MirrorManager(Logger* logger = nullptr) : logger_(logger) {}
  ~MirrorManager() { stop(); }
  MirrorManager(const MirrorManager&) = delete;
  MirrorManager& operator=(const MirrorManager&) = delete;

  void stop();
  // Register/refresh a viewer lease; starts upstream if needed.
  void touchViewer(const std::string& viewerId);
  // Honest status JSON. Never contains secrets or screen content.
  Json statusJson();
  // Binary relay batch for a viewer that last saw `since`
  // generation. Latest-frame-wins: full frame when since is
  // 0/future/older than the retained tile window, otherwise only
  // the coalesced tiles newer than `since`, empty when nothing is
  // new or no live frame exists. Every viewer polling at the same
  // moment is served from the same generation snapshot, so main
  // and inspector cannot drift apart by replaying different
  // backlogs. `generationOut` receives the current generation.
  std::string relayBatch(uint64_t since, uint64_t* generationOut);
  // Frame/geometry/stream-end entry points used by the upstream
  // loop; public so host tests can drive pacing and stale-state
  // behaviour without a fake Akai server. ingestFramePayload
  // decodes outside the relay mutex so a slow tile decode never
  // blocks a companion poll.
  bool ingestFramePayload(const uint8_t* payload, size_t len,
                          std::string* errorClass);
  void setMirrorGeometry(uint16_t width, uint16_t height,
                         uint8_t bytesPerPixel, uint8_t pixelFormatCode);
  // The stream ended (shutdown, disconnect, viewer lease expiry,
  // failure): clear the live frame so no stale screen can be
  // relayed or reported as live, and bump the generation so
  // pollers observe the change with an empty batch.
  void noteStreamEnded(const std::string& state,
                       const std::string& detail);

 private:
  struct PendingTile {
    uint64_t generation = 0;  // generation that produced this tile
    MirrorTile tile;
  };
  void runLoop();
  bool anyViewerFreshLocked() const;
  void setStatus(const std::string& state, const std::string& detail);
  void noteStreamEndedLocked(const std::string& state,
                             const std::string& detail);

  Logger* logger_ = nullptr;
  std::mutex mutex_;
  std::map<std::string, int64_t> viewers_;  // id -> last poll ms
  MirrorFrame frame_;
  std::vector<PendingTile> pendingTiles_;  // coalesced, bounded
  uint64_t generation_ = 0;
  // Viewers with since < fullRequiredThrough_ have missed tiles
  // that were dropped past the retention bound and must take a
  // full frame (the latest one) instead of a partial tile batch.
  uint64_t fullRequiredThrough_ = 0;
  uint64_t framesReceived_ = 0;
  std::string state_ = "idle";
  std::string detail_ = "mirror not opened yet";
  bool upstreamConnected_ = false;
  MirrorDiagnostics diagnostics_;
  MirrorReconnectBackoff backoff_;
  int64_t nextAttemptAtMs_ = 0;
  int64_t currentConnectionStartedMs_ = 0;
  uint64_t currentConnectionFrames_ = 0;
  int64_t lastFrameAtMs_ = 0;
  int64_t lastMessageAtMs_ = 0;   // any upstream message incl. pong
  int64_t streamEndedAtMs_ = 0;   // last noteStreamEnded, 0 = never
  std::atomic<bool> running_{false};
  std::thread thread_;
};

}  // namespace wingman
