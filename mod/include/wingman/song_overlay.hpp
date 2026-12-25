#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace wingman::overlay {

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 240;

struct OverlayStep {
  int id = 0;
  int sequence = 1;
  std::string name;
  int bars = 0;
  int repeats = 1;
  int tempoBpm = 0;
  std::string color;
  bool missingSequence = false;
  bool hasPadMask = false;
  uint32_t padMask = 0;  // bit (pad-1) set when that pad has notes in this step
  std::vector<int> cellMutes;
  std::vector<std::string> cellPartMutes;
  std::map<std::string, std::string> cellPartColors;
  int overrideBars = 0;  // 0 = full bars, 1..bars = truncated
};

struct OverlayTrack {
  int id = 1;
  std::string name;
  std::string color;
  bool mute = false;
  bool solo = false;
  bool hasNotes = true;
};

// Linear gradient brightness matching Companion exactly:
// Track 1 = 100% (1.00), Track 16 = 55% (0.55), equal steps (3% per track).
inline double trackBrightnessFactor(int trackId) {
  int tid = trackId < 1 ? 1 : (trackId > 16 ? 16 : trackId);
  return 1.0 - 0.03 * static_cast<double>(tid - 1);
}

struct SongOverlayState {
  bool open = false;
  std::string viewMode = "arrange";  // arrange | list | edit
  int selectedStepIdx = 0;
  int selectedTrack = 1;             // 1..16
  int scrollTrack = 0;               // 0..8
  int barsAcross = 16;               // 4, 8, 16, 32, 64
  char padBank = 'A';                // A..H
  bool padBankHeld = false;
  bool loopEnabled = false;
  int braceStartStep = 0;            // 0-based step index
  int braceSteps = 1;                // step count in loop
  double playheadPos = 0.0;          // 0-based bar + fraction
  int totalBars = 0;
  int editField = 0;                 // 0=sequence, 1=repeats, 2=tempoBpm
  double bpm = 120.0;
  bool shiftHeld = false;
  bool helpOpen = false;
  std::vector<OverlayStep> steps;
  std::vector<OverlayTrack> tracks;
};

// Render the 320x240 RGBA8888 Song Arrange / Step List / Editor view.
void renderSongOverlayRgba(const SongOverlayState& st, uint8_t* rgbaOut);

// Serialize / parse compact key=value file (/tmp/wingman-song-overlay-state).
std::string serializeOverlayState(const SongOverlayState& st);
bool parseOverlayState(const std::string& text, SongOverlayState& out);

inline bool shouldRedrawOverlayState(bool overlayOpen,
                                     uint64_t currentGen,
                                     uint64_t observedGen,
                                     bool parsedOpen,
                                     bool sawOpenInSession,
                                     const std::string& content,
                                     const std::string& lastContent) {
  if (!overlayOpen || currentGen != observedGen) return false;
  if (content.empty() || content == lastContent) return false;
  if (sawOpenInSession && !parsedOpen) return false;
  return true;
}

struct DisplayBlitResult {
  bool ok = false;
  bool reused = false;
  int errNo = 0;
  std::string tried;
  std::string error;
  std::string diag;
  bool stockLcdVisible = true;
  std::string stockLcdVisibleState;  // yes | no | unknown; empty derives from bool
  bool buttonsWorking = true;
};

// Safely blit 320x240 RGBA8888 to /dev/dri/card0 (libdrm.so.2) or /dev/fb0
// (or WINGMAN_DRM_PATH / WINGMAN_FB_PATH). Fails closed without freezing buttons.
bool blitRgbaToFb0(const uint8_t* rgba);
bool blitRgbaToDisplay(const uint8_t* rgba, DisplayBlitResult* outResult = nullptr);
void restoreStockDisplay(const char* reason = "exit");
void noteSuppressedIoctl(unsigned int nr);

// Linux struct drm_mode_atomic (LP64). Pointers are process addresses.
struct DrmAtomicRequest {
  uint32_t flags = 0;
  uint32_t countObjs = 0;
  uint64_t objsPtr = 0;
  uint64_t countPropsPtr = 0;
  uint64_t propsPtr = 0;
  uint64_t propValuesPtr = 0;
  uint64_t reserved = 0;
  uint64_t userData = 0;
};
static_assert(sizeof(DrmAtomicRequest) == 56, "drm_mode_atomic LP64 layout");

// Safely copy/read a suppressed ATOMIC request and find a nonzero FB_ID
// property value. isFbIdProperty resolves a DRM property ID by name.
bool parseDrmAtomicFbId(const DrmAtomicRequest& req,
                        const std::function<bool(uint32_t)>& isFbIdProperty,
                        uint32_t& fbId, std::string& error);
bool parseDrmDirtyFbId(uint64_t arg, uint32_t& fbId, std::string& error);

// DRM atomic/page-flip flag bits used on exit replay.
inline constexpr uint32_t kDrmPageFlipEvent = 0x01;
inline constexpr uint32_t kDrmPageFlipAsync = 0x02;
inline constexpr uint32_t kDrmAtomicTestOnly = 0x0100;
inline constexpr uint32_t kDrmAtomicNonblock = 0x0200;

// Any suppressed ATOMIC must be replayed on exit, even when FB_ID parsed
// and equals the entry frame: stock may be waiting for its flip event.
bool shouldReplaySuppressedAtomic(uint64_t suppressedAtomic,
                                  bool savedAtomicValid);
// Preserve the original flip-event bit (and all other bits, including
// allow-modeset); clear only test-only/async/nonblock so replay really
// commits and completes before the overlay framebuffer is released.
uint32_t atomicReplayFlags(uint32_t originalFlags);

// Non-suppressing DRM FB_ID redirect: forwards every stock commit to realIoctl
// so PAGE_FLIP_EVENT, OUT_FENCE_PTR, and stock display threads never stall.
// Swaps only nonzero FB_ID values to overlayFbId (and zeros FB_DAMAGE_CLIPS on
// ATOMIC copies for full overlay push), restoring/retrying unmodified on error.
int redirectDrmDisplayIoctl(
    int fd, unsigned long request, uint64_t arg, uint32_t overlayFbId,
    const std::function<int(uint32_t)>& isFbIdProp,
    const std::function<int(uint32_t)>& isDamageClipsProp,
    const std::function<int(int, unsigned long, uint64_t)>& realIoctl,
    uint32_t* stockFbIdOut = nullptr,
    uint32_t* atomicFlagsOut = nullptr,
    bool* fallbackUsedOut = nullptr,
    int* redirectErrnoOut = nullptr);

// State queries and non-suppressing redirect entry used by helper_shim ioctl
// hook while overlay owns scanout.
bool isOverlayDisplayActive();
int overlayMasterFd();
uint32_t overlayFbId();
void recordStockFbId(uint32_t fbId);
void recordSuppressedDisplayIoctl(int fd, unsigned int nr, uint64_t arg);
int forwardDisplayIoctl(
    int fd, unsigned long request, uint64_t arg,
    int (*realIoctl)(int, unsigned long, unsigned long));

}  // namespace wingman::overlay
