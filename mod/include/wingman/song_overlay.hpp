#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace wingman::overlay {

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 240;

struct OverlayStep {
  int id = 0;
  int sequence = 1;
  std::string name;
  int bars = 4;
  int repeats = 1;
  int tempoBpm = 0;
  std::vector<int> cellMutes;
};

struct OverlayTrack {
  int id = 1;
  std::string name;
  bool mute = false;
  bool solo = false;
  bool hasNotes = true;
};

struct SongOverlayState {
  bool open = false;
  std::string viewMode = "arrange";  // arrange | list | edit
  int selectedStepIdx = 0;
  int selectedTrack = 1;             // 1..16
  int scrollTrack = 0;               // 0..8
  int barsAcross = 16;               // 4, 8, 16, 32
  bool loopEnabled = false;
  int braceStartStep = 0;            // 0-based step index
  int braceSteps = 1;                // step count in loop
  double playheadPos = 0.0;          // 0-based bar + fraction
  int totalBars = 0;
  int editField = 0;                 // 0=sequence, 1=repeats, 2=tempoBpm
  std::vector<OverlayStep> steps;
  std::vector<OverlayTrack> tracks;
};

// Render the 320x240 RGBA8888 Song Arrange / Step List / Editor view.
void renderSongOverlayRgba(const SongOverlayState& st, uint8_t* rgbaOut);

// Serialize / parse compact key=value file (/tmp/wingman-song-overlay-state).
std::string serializeOverlayState(const SongOverlayState& st);
bool parseOverlayState(const std::string& text, SongOverlayState& out);

struct DisplayBlitResult {
  bool ok = false;
  bool reused = false;
  int errNo = 0;
  std::string tried;
  std::string error;
  std::string diag;
  bool stockLcdVisible = true;
  bool buttonsWorking = true;
};

// Safely blit 320x240 RGBA8888 to /dev/dri/card0 (libdrm.so.2) or /dev/fb0
// (or WINGMAN_DRM_PATH / WINGMAN_FB_PATH). Fails closed without freezing buttons.
bool blitRgbaToFb0(const uint8_t* rgba);
bool blitRgbaToDisplay(const uint8_t* rgba, DisplayBlitResult* outResult = nullptr);
void restoreStockDisplay(const char* reason = "exit");
void noteSuppressedIoctl(unsigned int nr);

// Lock-free state queries used by helper_shim ioctl hook while overlay owns scanout.
bool isOverlayDisplayActive();
int overlayMasterFd();
void recordStockFbId(uint32_t fbId);

}  // namespace wingman::overlay
