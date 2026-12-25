#include "wingman/song_overlay.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <linux/fb.h>
#include <mutex>
#include <sstream>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unordered_map>
#include <unistd.h>

namespace wingman::overlay {
namespace {

struct Rgba { uint8_t r, g, b, a; };

void setPx(uint8_t* buf, int x, int y, Rgba c) {
  if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
  size_t off = static_cast<size_t>((y * kWidth + x) * 4);
  buf[off + 0] = c.r;
  buf[off + 1] = c.g;
  buf[off + 2] = c.b;
  buf[off + 3] = c.a;
}

void fillRect(uint8_t* buf, int x, int y, int w, int h, Rgba c) {
  int x0 = std::max(0, x);
  int y0 = std::max(0, y);
  int x1 = std::min(kWidth, x + w);
  int y1 = std::min(kHeight, y + h);
  for (int py = y0; py < y1; ++py) {
    for (int px = x0; px < x1; ++px) setPx(buf, px, py, c);
  }
}

void strokeRect(uint8_t* buf, int x, int y, int w, int h, Rgba c) {
  if (w <= 0 || h <= 0) return;
  fillRect(buf, x, y, w, 1, c);
  fillRect(buf, x, y + h - 1, w, 1, c);
  fillRect(buf, x, y, 1, h, c);
  fillRect(buf, x + w - 1, y, 1, h, c);
}

// Compact 3x5 bitmap font packed into 15 bits (row-major, MSB = top-left).
uint16_t glyphBits(char ch) {
  if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
  switch (ch) {
    case '0': return 0b111'101'101'101'111;
    case '1': return 0b010'110'010'010'111;
    case '2': return 0b111'001'111'100'111;
    case '3': return 0b111'001'111'001'111;
    case '4': return 0b101'101'111'001'001;
    case '5': return 0b111'100'111'001'111;
    case '6': return 0b111'100'111'101'111;
    case '7': return 0b111'001'001'010'010;
    case '8': return 0b111'101'111'101'111;
    case '9': return 0b111'101'111'001'111;
    case 'A': return 0b010'101'111'101'101;
    case 'B': return 0b110'101'110'101'110;
    case 'C': return 0b111'100'100'100'111;
    case 'D': return 0b110'101'101'101'110;
    case 'E': return 0b111'100'110'100'111;
    case 'F': return 0b111'100'110'100'100;
    case 'G': return 0b111'100'101'101'111;
    case 'H': return 0b101'101'111'101'101;
    case 'I': return 0b111'010'010'010'111;
    case 'J': return 0b001'001'001'101'111;
    case 'K': return 0b101'101'110'101'101;
    case 'L': return 0b100'100'100'100'111;
    case 'M': return 0b101'111'111'101'101;
    case 'N': return 0b111'101'101'101'101;
    case 'O': return 0b111'101'101'101'111;
    case 'P': return 0b111'101'111'100'100;
    case 'Q': return 0b111'101'101'111'001;
    case 'R': return 0b111'101'110'101'101;
    case 'S': return 0b111'100'111'001'111;
    case 'T': return 0b111'010'010'010'010;
    case 'U': return 0b101'101'101'101'111;
    case 'V': return 0b101'101'101'101'010;
    case 'W': return 0b101'101'111'111'101;
    case 'X': return 0b101'101'010'101'101;
    case 'Y': return 0b101'101'010'010'010;
    case 'Z': return 0b111'001'010'100'111;
    case '/': return 0b001'001'010'100'100;
    case ':': return 0b000'010'000'010'000;
    case '-': return 0b000'000'111'000'000;
    case '+': return 0b000'010'111'010'000;
    case '.': return 0b000'000'000'000'010;
    default:  return 0;
  }
}

void blendPx(uint8_t* buf, int x, int y, Rgba c, uint8_t alpha) {
  if (x < 0 || x >= kWidth || y < 0 || y >= kHeight || alpha == 0) return;
  if (alpha == 255) { setPx(buf, x, y, c); return; }
  size_t off = static_cast<size_t>((y * kWidth + x) * 4);
  uint32_t a = alpha;
  uint32_t inv = 255u - a;
  buf[off + 0] = static_cast<uint8_t>((buf[off + 0] * inv + c.r * a) / 255u);
  buf[off + 1] = static_cast<uint8_t>((buf[off + 1] * inv + c.g * a) / 255u);
  buf[off + 2] = static_cast<uint8_t>((buf[off + 2] * inv + c.b * a) / 255u);
  buf[off + 3] = 255;
}

void appendFileSync(const std::string& path, const std::string& text) {
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) return;
  ssize_t n = ::write(fd, text.data(), text.size());
  (void)n;
  ::fsync(fd);
  ::close(fd);
}

void writeFileTruncSync(const std::string& path, const std::string& text) {
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return;
  ssize_t n = ::write(fd, text.data(), text.size());
  (void)n;
  ::fsync(fd);
  ::close(fd);
}

void logFontInitOnce(const std::string& status) {
  const char* probeEnv = std::getenv("WINGMAN_DISPLAY_PROBE_PATH");
  std::string msg = "--- font-init ---\n" + status + "\n";
  if (probeEnv && *probeEnv) {
    appendFileSync(probeEnv, msg);
  } else if (const char* modDir = std::getenv("WINGMAN_MOD_DIR"); modDir && *modDir) {
    appendFileSync(std::string(modDir) + "/display-probe.txt", msg);
  }
}

// Runtime FreeType2 loader for stock LiberationSans fonts (/usr/share/fonts/ttf).
struct StockFontEngine {
  std::mutex mu;
  bool initAttempted = false;
  bool available = false;
  void* lib = nullptr;
  void* ftLib = nullptr;
  void* faceRegular = nullptr;
  void* faceBold = nullptr;

  using FtInitFn = int (*)(void**);
  using FtVersionFn = void (*)(void*, int*, int*, int*);
  using FtNewFaceFn = int (*)(void*, const char*, long, void**);
  using FtSetPixelSizesFn = int (*)(void*, unsigned int, unsigned int);
  using FtLoadCharFn = int (*)(void*, unsigned long, int);

  FtSetPixelSizesFn setPixelSizes = nullptr;
  FtLoadCharFn loadChar = nullptr;

  bool ensureInitLocked() {
    if (initAttempted) return available;
    initAttempted = true;
    lib = ::dlopen("libfreetype.so.6", RTLD_LAZY);
    if (!lib) {
      logFontInitOnce("ft_init=fail(dlopen)");
      return false;
    }
    auto ftInit = reinterpret_cast<FtInitFn>(::dlsym(lib, "FT_Init_FreeType"));
    auto ftVer = reinterpret_cast<FtVersionFn>(::dlsym(lib, "FT_Library_Version"));
    auto ftNewFace = reinterpret_cast<FtNewFaceFn>(::dlsym(lib, "FT_New_Face"));
    setPixelSizes = reinterpret_cast<FtSetPixelSizesFn>(::dlsym(lib, "FT_Set_Pixel_Sizes"));
    loadChar = reinterpret_cast<FtLoadCharFn>(::dlsym(lib, "FT_Load_Char"));
    if (!ftInit || !ftNewFace || !setPixelSizes || !loadChar) {
      logFontInitOnce("ft_init=fail(symbols)");
      return false;
    }
    if (ftInit(&ftLib) != 0 || !ftLib) {
      logFontInitOnce("ft_init=fail(FT_Init_FreeType)");
      return false;
    }
    int maj = 0, min = 0, pat = 0;
    if (ftVer) {
      ftVer(ftLib, &maj, &min, &pat);
      if (maj != 2) {
        logFontInitOnce("ft_init=fail(version=" + std::to_string(maj) + ")");
        return false;
      }
    }
    if (ftNewFace(ftLib, "/usr/share/fonts/ttf/LiberationSans-Regular.ttf", 0, &faceRegular) != 0) {
      faceRegular = nullptr;
      logFontInitOnce("ft_init=fail(regular_ttf)");
      return false;
    }
    if (ftNewFace(ftLib, "/usr/share/fonts/ttf/LiberationSans-Bold.ttf", 0, &faceBold) != 0) {
      faceBold = faceRegular;
    }
    available = true;
    logFontInitOnce("ft_init=ok version=" + std::to_string(maj) + "." +
                    std::to_string(min) + "." + std::to_string(pat));
    return true;
  }

  void* faceForLocked(bool bold) {
    if (!ensureInitLocked()) return nullptr;
    return (bold && faceBold) ? faceBold : faceRegular;
  }
};

StockFontEngine g_font;

// FreeType 2 LP64 ABI offsets (frozen in libfreetype.so.6)
static constexpr size_t kFtFaceGlyphOffset = 152;
static constexpr size_t kFtSlotAdvXOffset = 128;
static constexpr size_t kFtSlotBitmapOffset = 152;
static constexpr size_t kFtSlotBitmapLeftOffset = 192;
static constexpr size_t kFtSlotBitmapTopOffset = 196;

struct FtBitmapView {
  unsigned int rows;
  unsigned int width;
  int pitch;
  unsigned int pad;
  const uint8_t* buffer;
};

void drawText(uint8_t* buf, int x, int y, const std::string& s, Rgba c, int scale = 1, bool bold = false) {
  {
    std::lock_guard<std::mutex> lk(g_font.mu);
    void* face = g_font.faceForLocked(bold || scale >= 2);
    if (face) {
      unsigned int pxSize = (scale >= 2) ? 14u : 9u;
      g_font.setPixelSizes(face, 0, pxSize);
      int penX = x;
      int baselineY = y + ((scale >= 2) ? 11 : 7);
      for (unsigned char ch : s) {
        // FT_LOAD_RENDER = 4
        if (g_font.loadChar(face, static_cast<unsigned long>(ch), 4) != 0) continue;
        const uint8_t* slot = *reinterpret_cast<const uint8_t* const*>(
            static_cast<const uint8_t*>(face) + kFtFaceGlyphOffset);
        if (!slot) continue;
        const auto* bm = reinterpret_cast<const FtBitmapView*>(slot + kFtSlotBitmapOffset);
        int bLeft = *reinterpret_cast<const int*>(slot + kFtSlotBitmapLeftOffset);
        int bTop = *reinterpret_cast<const int*>(slot + kFtSlotBitmapTopOffset);
        long advX = *reinterpret_cast<const long*>(slot + kFtSlotAdvXOffset);
        int absPitch = bm->pitch < 0 ? -bm->pitch : bm->pitch;
        if (bm->buffer && bm->width > 0 && bm->rows > 0 &&
            bm->width <= 64 && bm->rows <= 64 && absPitch <= 256) {
          for (unsigned int r = 0; r < bm->rows; ++r) {
            const uint8_t* rowPtr = bm->buffer + static_cast<size_t>(r) * static_cast<size_t>(absPitch);
            for (unsigned int col = 0; col < bm->width; ++col) {
              blendPx(buf, penX + bLeft + static_cast<int>(col),
                      baselineY - bTop + static_cast<int>(r), c, rowPtr[col]);
            }
          }
        }
        long step = advX >> 6;
        if (step >= -32 && step <= 64) penX += static_cast<int>(step);
      }
      return;
    }
  }

  // Fallback bitmap glyphs when libfreetype.so.6 or LiberationSans TTF is unavailable.
  int cx = x;
  for (char ch : s) {
    uint16_t bits = glyphBits(ch);
    for (int row = 0; row < 5; ++row) {
      for (int col = 0; col < 3; ++col) {
        int bitIdx = 14 - (row * 3 + col);
        if (bits & (1u << bitIdx)) {
          fillRect(buf, cx + col * scale, y + row * scale, scale, scale, c);
        }
      }
    }
    cx += 4 * scale;
  }
}

int textWidth(const std::string& s, int scale = 1, bool bold = false) {
  if (s.empty()) return 0;
  {
    std::lock_guard<std::mutex> lk(g_font.mu);
    void* face = g_font.faceForLocked(bold || scale >= 2);
    if (face) {
      unsigned int pxSize = (scale >= 2) ? 14u : 9u;
      g_font.setPixelSizes(face, 0, pxSize);
      int w = 0;
      for (unsigned char ch : s) {
        if (g_font.loadChar(face, static_cast<unsigned long>(ch), 0) != 0) continue;
        const uint8_t* slot = *reinterpret_cast<const uint8_t* const*>(
            static_cast<const uint8_t*>(face) + kFtFaceGlyphOffset);
        if (!slot) continue;
        long advX = *reinterpret_cast<const long*>(slot + kFtSlotAdvXOffset);
        long step = advX >> 6;
        if (step >= 0 && step <= 64) w += static_cast<int>(step);
      }
      return w;
    }
  }
  return static_cast<int>(s.size()) * 4 * scale - scale;
}

Rgba parseHexColor(const std::string& hex, Rgba fallback) {
  if (hex.size() != 7 || hex[0] != '#') return fallback;
  auto hexVal = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
  };
  int r1 = hexVal(hex[1]), r2 = hexVal(hex[2]);
  int g1 = hexVal(hex[3]), g2 = hexVal(hex[4]);
  int b1 = hexVal(hex[5]), b2 = hexVal(hex[6]);
  if (r1 < 0 || r2 < 0 || g1 < 0 || g2 < 0 || b1 < 0 || b2 < 0) return fallback;
  return {static_cast<uint8_t>((r1 << 4) | r2),
          static_cast<uint8_t>((g1 << 4) | g2),
          static_cast<uint8_t>((b1 << 4) | b2), 255};
}

// Default red base (#FF3636 from fixed 70-colour palette) when no saved track colour exists.
constexpr Rgba kDefaultTrackBase{255, 54, 54, 255};

Rgba applyTrackGradient(Rgba base, int trackId) {
  double f = trackBrightnessFactor(trackId);
  return {static_cast<uint8_t>(std::max(0, std::min(255, static_cast<int>(std::lround(base.r * f))))),
          static_cast<uint8_t>(std::max(0, std::min(255, static_cast<int>(std::lround(base.g * f))))),
          static_cast<uint8_t>(std::max(0, std::min(255, static_cast<int>(std::lround(base.b * f))))),
          255};
}

void renderTopAndBottomBars(const SongOverlayState& st, uint8_t* buf) {
  const Rgba barBg{34, 36, 43, 255};
  const Rgba sep{14, 15, 19, 255};
  const Rgba white{240, 238, 232, 255};
  const Rgba muted{168, 168, 174, 255};
  const Rgba green{63, 185, 111, 255};

  // Top bar (B1 | B2 | B3)
  fillRect(buf, 0, 0, kWidth, 23, barBg);
  fillRect(buf, 106, 0, 1, 23, sep);
  fillRect(buf, 213, 0, 1, 23, sep);
  fillRect(buf, 0, 0, 106, 2, green);
  if (st.loopEnabled) fillRect(buf, 107, 0, 106, 2, green);

  std::string b1 = st.shiftHeld ? "ADD SEQ" : ((st.viewMode == "arrange") ? "SONG" : "ARRANGE");
  std::string b2 = st.shiftHeld ? "DUP STEP" : (st.loopEnabled ? "LOOP ON" : "LOOP OFF");
  std::string b3 = st.shiftHeld ? "DEL STEP" : "BACK";
  drawText(buf, (106 - textWidth(b1, 2)) / 2, 7, b1, white, 2);
  drawText(buf, 107 + (106 - textWidth(b2, 2)) / 2, 7, b2, white, 2);
  drawText(buf, 214 + (106 - textWidth(b3, 2)) / 2, 7, b3, white, 2);

  // Bottom bar (K1 | K2 | K3)
  fillRect(buf, 0, 194, kWidth, 46, barBg);
  fillRect(buf, 106, 194, 1, 46, sep);
  fillRect(buf, 213, 194, 1, 46, sep);
  drawText(buf, 8, 199, "LOOP FROM", muted, 1);
  drawText(buf, 115, 199, "LOOP STEPS", muted, 1);
  drawText(buf, 222, 199, "BARS ACROSS", muted, 1);

  std::string k1Val = "STEP " + std::to_string(st.braceStartStep + 1);
  std::string k2Val = std::to_string(std::max(1, st.braceSteps));
  std::string k3Val = std::to_string(std::max(4, st.barsAcross));
  drawText(buf, 8, 212, k1Val, white, 2);
  drawText(buf, 115, 212, k2Val, white, 2);
  drawText(buf, 222, 212, k3Val, white, 2);

  // Bottom encoder indicator strips
  fillRect(buf, 6, 234, 48, 3, white);
  fillRect(buf, 113, 234, 48, 3, white);
  fillRect(buf, 220, 234, 62, 3, white);
}

}  // namespace

void renderSongOverlayRgba(const SongOverlayState& st, uint8_t* rgbaOut) {
  if (!rgbaOut) return;
  const Rgba bg{16, 17, 22, 255};
  const Rgba white{242, 240, 234, 255};
  const Rgba muted{165, 166, 172, 255};
  const Rgba yellow{245, 184, 29, 255};
  const Rgba black{12, 12, 14, 255};
  const Rgba gridLine{34, 36, 44, 255};

  fillRect(rgbaOut, 0, 0, kWidth, kHeight, bg);
  renderTopAndBottomBars(st, rgbaOut);

  int stepCount = static_cast<int>(st.steps.size());
  int selIdx = stepCount > 0 ? std::max(0, std::min(st.selectedStepIdx, stepCount - 1)) : -1;
  int totalBars = st.totalBars;
  if (totalBars <= 0) {
    for (const auto& sp : st.steps) {
      int eff = (sp.bars > 0 && sp.overrideBars > 0 && sp.overrideBars < sp.bars)
                    ? sp.overrideBars : std::max(0, sp.bars);
      totalBars += (eff > 0 ? eff : 1) * std::max(1, sp.repeats);
    }
  }
  int curBar = totalBars > 0 ? std::max(1, std::min(totalBars, static_cast<int>(std::floor(st.playheadPos)) + 1)) : 0;

  std::string status = "STEP " + std::to_string(selIdx >= 0 ? selIdx + 1 : 0) + "/" +
                       std::to_string(stepCount);
  if (selIdx >= 0) {
    const auto& s = st.steps[selIdx];
    std::string nm = s.name.empty() ? ("SEQ " + std::to_string(s.sequence)) : s.name;
    if (nm.size() > 10) nm = nm.substr(0, 10);
    status += " " + nm + " X" + std::to_string(s.repeats);
  }
  status += " BAR " + std::to_string(curBar) + "/" + std::to_string(totalBars);
  int dispBpm = (selIdx >= 0 && st.steps[selIdx].tempoBpm > 0)
                    ? st.steps[selIdx].tempoBpm
                    : static_cast<int>(std::llround(st.bpm > 0 ? st.bpm : 120.0));
  status += " " + std::to_string(dispBpm) + "BPM";
  if (st.shiftHeld) status += " MUTE TRACK";
  drawText(rgbaOut, 6, 27, status, white, 1);

  if (st.viewMode == "list" || st.viewMode == "edit") {
    // Step List / Step Editor view
    int startIdx = std::max(0, selIdx - 3);
    for (int row = 0; row < 7; ++row) {
      int idx = startIdx + row;
      if (idx >= stepCount) break;
      int y = 42 + row * 20;
      bool isSel = (idx == selIdx);
      if (isSel) fillRect(rgbaOut, 6, y, 308, 18, {36, 48, 60, 255});
      const auto& sp = st.steps[idx];
      std::string line = std::to_string(idx + 1) + ". " +
                         (sp.name.empty() ? ("SEQ " + std::to_string(sp.sequence)) : sp.name) +
                         " X" + std::to_string(sp.repeats) +
                         (sp.tempoBpm > 0 ? (" " + std::to_string(sp.tempoBpm) + "BPM") : "");
      if (line.size() > 36) line = line.substr(0, 36);
      drawText(rgbaOut, 12, y + 5, line, isSel ? yellow : white, 1);
      if (isSel) strokeRect(rgbaOut, 6, y, 308, 18, white);
    }
    if (st.viewMode == "edit" && selIdx >= 0) {
      fillRect(rgbaOut, 6, 174, 308, 16, {28, 30, 36, 255});
      const char* fieldNames[3] = {"SEQ", "REPEATS", "BPM"};
      std::string eTxt = std::string("EDIT ") + fieldNames[std::max(0, std::min(2, st.editField))] +
                         " (MINUS/PLUS OR K1-K3)";
      drawText(rgbaOut, 12, 179, eTxt, yellow, 1);
    }
    if (st.helpOpen) {
      fillRect(rgbaOut, 18, 22, 284, 196, {16, 18, 24, 248});
      strokeRect(rgbaOut, 18, 22, 284, 196, {242, 140, 40, 255});
      fillRect(rgbaOut, 19, 23, 282, 16, {34, 38, 48, 255});
      drawText(rgbaOut, 26, 27, "HELP - SONG LIST / EDIT", yellow, 1, true);
      int hy = 46;
      const char* lines[] = {
        "B1: ARRANGE   B2: LOOP   B3: BACK",
        "SHIFT+B1: ADD  +B2: DUP  +B3: DEL",
        "MINUS/PLUS: MOVE STEP L/R",
        "SHIFT+MINUS/PLUS: UNDO / REDO",
        "ENC: STEP/EDIT  PUSH: FIELD",
        "K1: START  K2: STEPS  K3: ZOOM",
        "MUTE: CELL  SHIFT+MUTE: TRACK",
        "PLAY/STOP (2X STOP): ALL OFF",
      };
      for (const char* ln : lines) { drawText(rgbaOut, 26, hy, ln, white, 1); hy += 14; }
      fillRect(rgbaOut, 19, 198, 282, 19, {28, 32, 40, 255});
      drawText(rgbaOut, 82, 204, "Press any button to close", yellow, 1);
    }
    return;
  }

  // Arrange Grid view (matches screenshot)
  const int gx = 36;
  const int gw = kWidth - gx - 4;
  const int barsAcross = std::max(4, st.barsAcross);

  // Compute step bar spans (missing-sequence steps count 0 bars).
  struct Span { int startBar; int bars; };
  std::vector<Span> spans;
  spans.reserve(st.steps.size());
  int acc = 0;
  for (const auto& sp : st.steps) {
    int eff = (sp.bars > 0 && sp.overrideBars > 0 && sp.overrideBars < sp.bars)
                  ? sp.overrideBars : std::max(0, sp.bars);
    int b = sp.missingSequence ? 0 : (eff * std::max(1, sp.repeats));
    spans.push_back({acc, b});
    acc += b;
  }

  // Keep selected step visible in horizontal window
  int winStartBar = 0;
  if (selIdx >= 0 && spans[selIdx].startBar + spans[selIdx].bars > barsAcross) {
    winStartBar = spans[selIdx].startBar + spans[selIdx].bars - barsAcross;
  }

  // Bar subdivision vertical lines (1 vertical line per bar on device)
  for (int b = winStartBar; b <= winStartBar + barsAcross; ++b) {
    int bx = gx + ((b - winStartBar) * gw) / barsAcross;
    fillRect(rgbaOut, bx, 56, 1, 127, Rgba{32, 35, 42, 255});
  }

  // Step headers & vertical dividers (thinned at 32 and 64 bars across to prevent overlap)
  int lastHdrEndX = -1000;
  int lastBarNumEndX = -1000;
  for (int i = 0; i < stepCount; ++i) {
    int sb = spans[i].startBar;
    int eb = sb + spans[i].bars;
    if (eb <= winStartBar || sb >= winStartBar + barsAcross) continue;
    int visS = std::max(sb, winStartBar);
    int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
    fillRect(rgbaOut, x0, 38, 1, 145, gridLine);
    std::string hdr = st.steps[i].name.empty()
                          ? ("S" + std::to_string(st.steps[i].sequence))
                          : st.steps[i].name;
    int maxHdrChars = barsAcross >= 64 ? 4 : (barsAcross >= 32 ? 5 : 7);
    if (static_cast<int>(hdr.size()) > maxHdrChars) hdr = hdr.substr(0, maxHdrChars);
    int hdrW = textWidth(hdr, 1);
    if (barsAcross < 32 || x0 >= lastHdrEndX + 4) {
      drawText(rgbaOut, x0 + 3, 39, hdr, white, 1);
      lastHdrEndX = x0 + 3 + hdrW;
    }
    std::string barTxt = std::to_string(sb + 1);
    int barW = textWidth(barTxt, 1);
    if (barsAcross < 32 || x0 >= lastBarNumEndX + 6) {
      drawText(rgbaOut, x0 + 3, 48, barTxt, muted, 1);
      lastBarNumEndX = x0 + 3 + barW;
    }
  }

  // Loop brace: green when Loop on, grey when Loop off (editable while off).
  if (stepCount > 0 && acc > 0) {
    int bStart = std::max(0, std::min(st.braceStartStep, stepCount - 1));
    int bEnd = std::max(bStart + 1, std::min(stepCount, bStart + std::max(1, st.braceSteps)));
    int lb = spans[bStart].startBar;
    int rb = spans[bEnd - 1].startBar + spans[bEnd - 1].bars;
    int visS = std::max(lb, winStartBar);
    int visE = std::min(rb, winStartBar + barsAcross);
    if (visE > visS) {
      int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
      int x1 = gx + ((visE - winStartBar) * gw) / barsAcross;
      Rgba braceCol = st.loopEnabled ? Rgba{46, 204, 113, 255} : Rgba{120, 126, 138, 255};
      fillRect(rgbaOut, x0, 58, std::max(2, x1 - x0), 2, braceCol);
    }
  }

  // All 16 pad rows of the current pad bank (A..H), including empty rows.
  char bankCh = (st.padBank >= 'A' && st.padBank <= 'H') ? st.padBank : 'A';
  bool anySolo = false;
  for (const auto& tr : st.tracks) if (tr.solo) { anySolo = true; break; }
  int rowH = 8;
  int rowY0 = 60;
  for (int r = 0; r < 16; ++r) {
    int tid = r + 1;
    int y = rowY0 + r * rowH;
    bool trackMuted = false;
    bool trackSolo = false;
    bool hasNotes = false;
    std::string trColor;
    for (const auto& tr : st.tracks) {
      if (tr.id == tid) {
        trackMuted = tr.mute;
        trackSolo = tr.solo;
        hasNotes = tr.hasNotes;
        trColor = tr.color;
        break;
      }
    }
    bool rowSilenced = anySolo ? !trackSolo : trackMuted;
    Rgba baseCol = parseHexColor(trColor, kDefaultTrackBase);
    Rgba rowCol = applyTrackGradient(baseCol, tid);
    bool isSelTrack = (tid == st.selectedTrack);
    Rgba hdrBg = isSelTrack
        ? yellow
        : (trackSolo ? Rgba{46, 170, 96, 255}
                     : (rowSilenced ? Rgba{28, 30, 36, 255}
                                    : Rgba{static_cast<uint8_t>(rowCol.r / 2),
                                           static_cast<uint8_t>(rowCol.g / 2),
                                           static_cast<uint8_t>(rowCol.b / 2), 255}));
    fillRect(rgbaOut, 2, y, 31, rowH - 1, hdrBg);
    char tbuf[10];
    if (trackSolo) std::snprintf(tbuf, sizeof(tbuf), "%c%02dS", bankCh, tid);
    else std::snprintf(tbuf, sizeof(tbuf), "%c%02d", bankCh, tid);
    drawText(rgbaOut, 4, y, tbuf, isSelTrack ? black : (rowSilenced ? muted : white), 1);

    for (int i = 0; i < stepCount; ++i) {
      int sb = spans[i].startBar;
      int eb = sb + spans[i].bars;
      if (spans[i].bars <= 0) continue;
      if (eb <= winStartBar || sb >= winStartBar + barsAcross) continue;
      int visS = std::max(sb, winStartBar);
      int visE = std::min(eb, winStartBar + barsAcross);
      int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
      int x1 = gx + ((visE - winStartBar) * gw) / barsAcross;
      int bw = std::max(1, x1 - x0 - (barsAcross >= 64 ? 0 : 1));
      bool stepHasNotes = st.steps[i].hasPadMask
                              ? ((st.steps[i].padMask & (1u << (tid - 1))) != 0)
                              : hasNotes;
      if (!stepHasNotes) continue;

      bool partCellMuted = false;
      std::string cellColHex;
      char suffix[16];
      std::snprintf(suffix, sizeof(suffix), ":%c:%d", bankCh, tid);
      std::string sfx(suffix);
      for (const auto& pk : st.steps[i].cellPartMutes) {
        if (pk.size() >= sfx.size() &&
            pk.compare(pk.size() - sfx.size(), sfx.size(), sfx) == 0) {
          partCellMuted = true;
          break;
        }
      }
      for (const auto& kv : st.steps[i].cellPartColors) {
        if (kv.first.size() >= sfx.size() &&
            kv.first.compare(kv.first.size() - sfx.size(), sfx.size(), sfx) == 0) {
          cellColHex = kv.second;
          break;
        }
      }
      // Decision 5 / Item 13: step column colour is the cell base gradient
      // (Track 1 brightest, Track 16 55%), overridden by Cell colour only.
      Rgba stepBaseCol = st.steps[i].color.empty()
                             ? baseCol
                             : parseHexColor(st.steps[i].color, baseCol);
      Rgba cellBaseCol = cellColHex.empty()
                             ? stepBaseCol
                             : parseHexColor(cellColHex, stepBaseCol);
      Rgba cellCol = applyTrackGradient(cellBaseCol, tid);
      // Solo wins over row/cell mute; legacy bank-ambiguous cellMutes are no
      // longer applied to dimming (0.3.63 exact bank:pad migration).
      bool cellMuted = anySolo ? !trackSolo : (trackMuted || partCellMuted);
      if (cellMuted) {
        fillRect(rgbaOut, x0, y, bw, rowH - 1, {18, 20, 26, 255});
        if (bw >= 3) strokeRect(rgbaOut, x0, y, bw, rowH - 1, {118, 124, 138, 255});
      } else {
        fillRect(rgbaOut, x0, y, bw, rowH - 1, cellCol);
      }
    }
  }

  // White highlight box around selected step
  if (selIdx >= 0) {
    int sb = spans[selIdx].startBar;
    int eb = sb + spans[selIdx].bars;
    int visS = std::max(sb, winStartBar);
    int visE = std::min(eb, winStartBar + barsAcross);
    if (visE > visS) {
      int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
      int x1 = gx + ((visE - winStartBar) * gw) / barsAcross;
      strokeRect(rgbaOut, x0, 60, std::max(4, x1 - x0), 123, white);
    }
  }

  // Yellow playhead line + top triangle
  if (totalBars > 0 && st.playheadPos >= winStartBar && st.playheadPos <= winStartBar + barsAcross) {
    int px = gx + static_cast<int>(std::llround(((st.playheadPos - winStartBar) * gw) / barsAcross));
    px = std::max(gx, std::min(gx + gw - 1, px));
    fillRect(rgbaOut, px - 2, 54, 5, 2, yellow);
    fillRect(rgbaOut, px - 1, 56, 3, 2, yellow);
    fillRect(rgbaOut, px, 58, 2, 125, yellow);
  }

  // Thin horizontal scrollbar
  fillRect(rgbaOut, gx, 187, gw, 3, {42, 44, 52, 255});
  if (totalBars > 0) {
    int thumbW = std::max(16, (std::min(barsAcross, totalBars) * gw) / std::max(totalBars, barsAcross));
    int thumbX = gx + (winStartBar * (gw - thumbW)) / std::max(1, totalBars - barsAcross);
    fillRect(rgbaOut, thumbX, 187, thumbW, 3, muted);
  }

  // 0.3.71 Item 1: centered context help modal on double-SHIFT.
  if (st.helpOpen) {
    fillRect(rgbaOut, 18, 22, 284, 196, {16, 18, 24, 248});
    strokeRect(rgbaOut, 18, 22, 284, 196, {242, 140, 40, 255});
    fillRect(rgbaOut, 19, 23, 282, 16, {34, 38, 48, 255});
    drawText(rgbaOut, 26, 27, "HELP - SONG ARRANGE", yellow, 1, true);
    int hy = 46;
    const char* lines[] = {
      "B1: LIST   B2: LOOP   B3: EXIT",
      "SHIFT+B1: ADD  +B2: DUP  +B3: DEL",
      "MINUS/PLUS: MOVE STEP L/R",
      "SHIFT+MINUS/PLUS: UNDO / REDO",
      "PAD 1-16: TRACK  BANK: A-H",
      "MUTE: CELL  SHIFT+MUTE: TRACK",
      "ENC: STEP  SHIFT+ENC: TRACK",
      "K1: START  K2: STEPS  K3: ZOOM",
      "STOP X2: STOP ALL  2X SHIFT: HELP",
    };
    for (const char* ln : lines) { drawText(rgbaOut, 26, hy, ln, white, 1); hy += 14; }
    fillRect(rgbaOut, 19, 198, 282, 19, {28, 32, 40, 255});
    drawText(rgbaOut, 82, 204, "Press any button to close", yellow, 1);
  }
}

std::string serializeOverlayState(const SongOverlayState& st) {
  std::ostringstream os;
  os << "open=" << (st.open ? 1 : 0) << "\n"
     << "viewMode=" << st.viewMode << "\n"
     << "selectedStepIdx=" << st.selectedStepIdx << "\n"
     << "selectedTrack=" << st.selectedTrack << "\n"
     << "scrollTrack=" << st.scrollTrack << "\n"
     << "barsAcross=" << st.barsAcross << "\n"
     << "padBank=" << ((st.padBank >= 'A' && st.padBank <= 'H') ? st.padBank : 'A') << "\n"
     << "padBankHeld=" << (st.padBankHeld ? 1 : 0) << "\n"
     << "loopEnabled=" << (st.loopEnabled ? 1 : 0) << "\n"
     << "braceStartStep=" << st.braceStartStep << "\n"
     << "braceSteps=" << st.braceSteps << "\n"
     << "playheadPos=" << st.playheadPos << "\n"
     << "totalBars=" << st.totalBars << "\n"
     << "editField=" << st.editField << "\n"
     << "bpm=" << st.bpm << "\n"
     << "shiftHeld=" << (st.shiftHeld ? 1 : 0) << "\n"
     << "helpOpen=" << (st.helpOpen ? 1 : 0) << "\n";
  for (const auto& sp : st.steps) {
    os << "step=" << sp.id << "|" << sp.sequence << "|" << sp.bars << "|"
       << sp.repeats << "|" << sp.tempoBpm << "|" << sp.name << "|";
    for (size_t i = 0; i < sp.cellMutes.size(); ++i) {
      if (i > 0) os << ",";
      os << sp.cellMutes[i];
    }
    os << "|" << sp.color << "|" << (sp.missingSequence ? 1 : 0)
       << "|" << (sp.hasPadMask ? 1 : 0) << "|" << sp.padMask << "|";
    for (size_t i = 0; i < sp.cellPartMutes.size(); ++i) {
      if (i > 0) os << ",";
      os << sp.cellPartMutes[i];
    }
    os << "|";
    bool firstColor = true;
    for (const auto& kv : sp.cellPartColors) {
      if (!firstColor) os << ",";
      firstColor = false;
      os << kv.first << "=" << kv.second;
    }
    os << "|" << sp.overrideBars << "\n";
  }
  for (const auto& tr : st.tracks) {
    os << "track=" << tr.id << "|" << (tr.mute ? 1 : 0) << "|"
       << (tr.solo ? 1 : 0) << "|" << (tr.hasNotes ? 1 : 0) << "|" << tr.name
       << "|" << tr.color << "\n";
  }
  return os.str();
}

bool parseOverlayState(const std::string& text, SongOverlayState& out) {
  SongOverlayState next;
  std::istringstream is(text);
  std::string line;
  while (std::getline(is, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string k = line.substr(0, eq);
    std::string v = line.substr(eq + 1);
    if (k == "open") next.open = (std::atoi(v.c_str()) != 0);
    else if (k == "viewMode") next.viewMode = v;
    else if (k == "selectedStepIdx") next.selectedStepIdx = std::atoi(v.c_str());
    else if (k == "selectedTrack") next.selectedTrack = std::atoi(v.c_str());
    else if (k == "scrollTrack") next.scrollTrack = std::atoi(v.c_str());
    else if (k == "barsAcross") next.barsAcross = std::atoi(v.c_str());
    else if (k == "padBank" && !v.empty() && v[0] >= 'A' && v[0] <= 'H') next.padBank = v[0];
    else if (k == "padBankHeld") next.padBankHeld = (std::atoi(v.c_str()) != 0);
    else if (k == "loopEnabled") next.loopEnabled = (std::atoi(v.c_str()) != 0);
    else if (k == "braceStartStep") next.braceStartStep = std::atoi(v.c_str());
    else if (k == "braceSteps") next.braceSteps = std::atoi(v.c_str());
    else if (k == "playheadPos") next.playheadPos = std::atof(v.c_str());
    else if (k == "totalBars") next.totalBars = std::atoi(v.c_str());
    else if (k == "editField") next.editField = std::atoi(v.c_str());
    else if (k == "bpm") next.bpm = std::atof(v.c_str());
    else if (k == "shiftHeld") next.shiftHeld = (std::atoi(v.c_str()) != 0);
    else if (k == "helpOpen") next.helpOpen = (std::atoi(v.c_str()) != 0);
    else if (k == "step") {
      std::vector<std::string> parts;
      size_t pos = 0;
      while (pos <= v.size()) {
        size_t bar = v.find('|', pos);
        if (bar == std::string::npos) { parts.push_back(v.substr(pos)); break; }
        parts.push_back(v.substr(pos, bar - pos));
        pos = bar + 1;
      }
      if (parts.size() >= 6) {
        OverlayStep sp;
        sp.id = std::atoi(parts[0].c_str());
        sp.sequence = std::atoi(parts[1].c_str());
        sp.bars = std::atoi(parts[2].c_str());
        sp.repeats = std::atoi(parts[3].c_str());
        sp.tempoBpm = std::atoi(parts[4].c_str());
        sp.name = parts[5];
        if (parts.size() >= 7 && !parts[6].empty()) {
          std::istringstream cs(parts[6]);
          std::string tok;
          while (std::getline(cs, tok, ',')) {
            int tid = std::atoi(tok.c_str());
            if (tid >= 1) sp.cellMutes.push_back(tid);
          }
        }
        if (parts.size() >= 8) sp.color = parts[7];
        if (parts.size() >= 9) sp.missingSequence = (std::atoi(parts[8].c_str()) != 0);
        if (parts.size() >= 11) {
          sp.hasPadMask = (std::atoi(parts[9].c_str()) != 0);
          sp.padMask = static_cast<uint32_t>(std::strtoul(parts[10].c_str(), nullptr, 10));
        }
        if (parts.size() >= 12 && !parts[11].empty()) {
          std::istringstream pms(parts[11]);
          std::string tok;
          while (std::getline(pms, tok, ',')) {
            if (!tok.empty()) sp.cellPartMutes.push_back(tok);
          }
        }
        if (parts.size() >= 13 && !parts[12].empty()) {
          std::istringstream pcs(parts[12]);
          std::string tok;
          while (std::getline(pcs, tok, ',')) {
            size_t eqp = tok.find('=');
            if (eqp != std::string::npos && eqp > 0) {
              sp.cellPartColors[tok.substr(0, eqp)] = tok.substr(eqp + 1);
            }
          }
        }
        if (parts.size() >= 14 && !parts[13].empty()) {
          sp.overrideBars = std::max(0, std::atoi(parts[13].c_str()));
        }
        next.steps.push_back(std::move(sp));
      }
    } else if (k == "track") {
      std::vector<std::string> parts;
      size_t pos = 0;
      while (pos <= v.size()) {
        size_t bar = v.find('|', pos);
        if (bar == std::string::npos) { parts.push_back(v.substr(pos)); break; }
        parts.push_back(v.substr(pos, bar - pos));
        pos = bar + 1;
      }
      if (parts.size() >= 5) {
        OverlayTrack tr;
        tr.id = std::atoi(parts[0].c_str());
        tr.mute = (std::atoi(parts[1].c_str()) != 0);
        tr.solo = (std::atoi(parts[2].c_str()) != 0);
        tr.hasNotes = (std::atoi(parts[3].c_str()) != 0);
        tr.name = parts[4];
        if (parts.size() >= 6) tr.color = parts[5];
        next.tracks.push_back(std::move(tr));
      }
    }
  }
  out = std::move(next);
  return true;
}

namespace {

std::string utcTimestamp() {
  std::time_t now = std::time(nullptr);
  struct tm utc {};
  gmtime_r(&now, &utc);
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
                utc.tm_hour, utc.tm_min, utc.tm_sec);
  return buf;
}

void writeDisplayStatus(const DisplayBlitResult& res,
                        const std::string& extra = "") {
  std::ostringstream os;
  os << "time=" << utcTimestamp() << "\n"
     << "ok=" << (res.ok ? "yes" : "no") << "\n"
     << "tried=" << res.tried << "\n"
     << "errno=" << res.errNo << "\n"
     << "error=" << res.error << "\n"
     << "stockLcdVisible=" << (!res.stockLcdVisibleState.empty()
                                   ? res.stockLcdVisibleState
                                   : (res.stockLcdVisible ? "yes" : "no")) << "\n"
     << "buttonsWorking=" << (res.buttonsWorking ? "yes" : "no") << "\n"
     << extra;
  const std::string body = os.str();

  const char* statusEnv = std::getenv("WINGMAN_DISPLAY_STATUS_PATH");
  std::string statusPath = (statusEnv && *statusEnv) ? statusEnv : "/tmp/wingman-display-status";
  writeFileTruncSync(statusPath, body);

  const char* probeEnv = std::getenv("WINGMAN_DISPLAY_PROBE_PATH");
  std::string probeEntry = "--- overlay-attempt ---\n" + body;
  if (!res.diag.empty()) probeEntry += "--- overlay-diagnostic ---\n" + res.diag;
  if (probeEnv && *probeEnv) {
    appendFileSync(probeEnv, probeEntry);
  } else if (const char* modDir = std::getenv("WINGMAN_MOD_DIR"); modDir && *modDir) {
    appendFileSync(std::string(modDir) + "/display-probe.txt", probeEntry);
  }
}

// Minimal Linux DRM structs/ioctls so we do not require libdrm headers at build time.
struct WqDrmModeCreateDumb {
  uint32_t height, width, bpp, flags;
  uint32_t handle, pitch;
  uint64_t size;
};
struct WqDrmModeMapDumb {
  uint32_t handle, pad;
  uint64_t offset;
};
struct WqDrmModeDestroyDumb {
  uint32_t handle;
};
static constexpr unsigned long kDrmIoctlCreateDumb = 0xC02064B2UL;
static constexpr unsigned long kDrmIoctlMapDumb = 0xC01064B3UL;
static constexpr unsigned long kDrmIoctlDestroyDumb = 0xC00464B4UL;

struct WqDrmModeInfo {
  uint32_t clock;
  uint16_t hdisplay, hsync_start, hsync_end, htotal, hskew;
  uint16_t vdisplay, vsync_start, vsync_end, vtotal, vscan;
  uint32_t vrefresh, flags, type;
  char name[32];
};
struct WqDrmRes {
  int count_fbs; uint32_t* fbs;
  int count_crtcs; uint32_t* crtcs;
  int count_connectors; uint32_t* connectors;
  int count_encoders; uint32_t* encoders;
  uint32_t min_width, max_width, min_height, max_height;
};
struct WqDrmConnector {
  uint32_t connector_id, encoder_id, connector_type, connector_type_id;
  int connection; // 1 = DRM_MODE_CONNECTED
  uint32_t mmWidth, mmHeight;
  int subpixel;
  int count_modes; WqDrmModeInfo* modes;
  int count_props; uint32_t* props; uint64_t* prop_values;
  int count_encoders; uint32_t* encoders;
};
struct WqDrmEncoder {
  uint32_t encoder_id, encoder_type, crtc_id, possible_crtcs, possible_clones;
};

struct WqDrmCrtc {
  uint32_t crtc_id, buffer_id;
  uint32_t x, y, width, height;
  int mode_valid;
  WqDrmModeInfo mode;
  int gamma_size;
};
struct WqDrmFb {
  uint32_t fb_id, width, height, pitch, bpp, depth, handle;
};

using DrmGetResFn = WqDrmRes* (*)(int);
using DrmFreeResFn = void (*)(WqDrmRes*);
using DrmGetConnFn = WqDrmConnector* (*)(int, uint32_t);
using DrmFreeConnFn = void (*)(WqDrmConnector*);
using DrmGetEncFn = WqDrmEncoder* (*)(int, uint32_t);
using DrmFreeEncFn = void (*)(WqDrmEncoder*);
using DrmGetCrtcFn = WqDrmCrtc* (*)(int, uint32_t);
using DrmFreeCrtcFn = void (*)(WqDrmCrtc*);
using DrmGetFbFn = WqDrmFb* (*)(int, uint32_t);
using DrmFreeFbFn = void (*)(WqDrmFb*);
using DrmIsMasterFn = int (*)(int);
using DrmAddFbFn = int (*)(int, uint32_t, uint32_t, uint8_t, uint8_t, uint32_t, uint32_t, uint32_t*);
using DrmRmFbFn = int (*)(int, uint32_t);
using DrmSetCrtcFn = int (*)(int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t*, int, WqDrmModeInfo*);

struct DrmSession {
  int fd = -1;
  bool ownsFd = false;
  void* lib = nullptr;
  DrmRmFbFn rmFb = nullptr;
  DrmSetCrtcFn setCrtc = nullptr;
  uint32_t connId = 0;
  uint32_t crtcId = 0;
  WqDrmModeInfo mode{};
  uint32_t stockFbId = 0;
  uint32_t dumbHandle = 0;
  uint32_t fbId = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t pitch = 0;
  uint64_t size = 0;
  uint8_t* mapped = nullptr;
};

DrmSession g_drm;
std::atomic<bool> g_overlayActive{false};
std::atomic<int> g_overlayMasterFd{-1};
std::atomic<uint32_t> g_latestStockFbId{0};
std::atomic<uint64_t> g_suppressedSetCrtc{0};
std::atomic<uint64_t> g_suppressedPageFlip{0};
std::atomic<uint64_t> g_suppressedDirtyFb{0};
std::atomic<uint64_t> g_suppressedAtomic{0};
std::atomic<uint64_t> g_redirectedSetCrtc{0};
std::atomic<uint64_t> g_redirectedPageFlip{0};
std::atomic<uint64_t> g_redirectedDirtyFb{0};
std::atomic<uint64_t> g_redirectedAtomic{0};
std::atomic<uint64_t> g_redirectFallbackCount{0};
std::atomic<int> g_lastRedirectErrno{0};
std::atomic<uint32_t> g_lastAtomicFlags{0};
std::atomic<bool> g_lastAtomicSeen{false};
std::unordered_map<uint32_t, bool> g_damageClipsPropertyCache;

enum class StockFbSource { None, Entry, SetCrtc, PageFlip, DirtyFb, Atomic, Recorded };
std::atomic<int> g_latestStockFbSource{static_cast<int>(StockFbSource::None)};
std::atomic<uint64_t> g_displayFlipSeq{0};
std::atomic<uint64_t> g_latestStockFbSeq{0};
std::atomic<uint64_t> g_unrecordedFlipSeq{0};

const char* stockFbSourceName(StockFbSource source) {
  switch (source) {
    case StockFbSource::Entry: return "entry";
    case StockFbSource::SetCrtc: return "setcrtc";
    case StockFbSource::PageFlip: return "pageflip";
    case StockFbSource::DirtyFb: return "dirtyfb";
    case StockFbSource::Atomic: return "atomic";
    case StockFbSource::Recorded: return "recorded";
    case StockFbSource::None: return "none";
  }
  return "none";
}

bool readProcessMemory(uint64_t address, void* out, size_t bytes) {
  if (address == 0 || !out || bytes == 0) return false;
  iovec local{out, bytes};
  iovec remote{reinterpret_cast<void*>(static_cast<uintptr_t>(address)), bytes};
  ssize_t n = ::process_vm_readv(::getpid(), &local, 1, &remote, 1, 0);
  return n == static_cast<ssize_t>(bytes);
}
template <typename T>
bool readProcessValue(uint64_t address, T& out) {
  return readProcessMemory(address, &out, sizeof(out));
}
template <typename T>
bool readProcessArray(uint64_t address, std::vector<T>& out, size_t count) {
  out.assign(count, T{});
  return count == 0 || readProcessMemory(address, out.data(), count * sizeof(T));
}

struct CopiedAtomic {
  bool valid = false;
  DrmAtomicRequest req{};
  std::vector<uint32_t> objs;
  std::vector<uint32_t> countProps;
  std::vector<uint32_t> props;
  std::vector<uint64_t> propValues;
  bool parseOk = false;
  uint32_t fbId = 0;
  std::string error;
  uint64_t seq = 0;
};

bool copyAtomicRequest(const DrmAtomicRequest& req, CopiedAtomic& out) {
  out = CopiedAtomic{};
  out.req = req;
  if (req.countObjs == 0 || req.countObjs > 256) {
    out.error = "atomic_bad_count_objs";
    return false;
  }
  if (!readProcessArray(req.objsPtr, out.objs, req.countObjs) ||
      !readProcessArray(req.countPropsPtr, out.countProps, req.countObjs)) {
    out.error = "atomic_read_objects_failed";
    return false;
  }
  uint64_t totalProps = 0;
  for (uint32_t count : out.countProps) {
    if (count > 256) {
      out.error = "atomic_bad_count_props";
      return false;
    }
    totalProps += count;
    if (totalProps > 4096) {
      out.error = "atomic_too_many_props";
      return false;
    }
  }
  if (!readProcessArray(req.propsPtr, out.props, static_cast<size_t>(totalProps)) ||
      !readProcessArray(req.propValuesPtr, out.propValues, static_cast<size_t>(totalProps))) {
    out.error = "atomic_read_props_failed";
    return false;
  }
  out.valid = true;
  return true;
}

// Returns 1 for FB_ID, 0 for another property, -1 for lookup failure.
using FbIdPropertyLookup = std::function<int(uint32_t)>;
bool findAtomicFbId(const CopiedAtomic& atomic, const FbIdPropertyLookup& lookup,
                    uint32_t& fbId, std::string& error) {
  fbId = 0;
  error.clear();
  if (!atomic.valid) {
    error = atomic.error.empty() ? "atomic_copy_invalid" : atomic.error;
    return false;
  }
  size_t at = 0;
  for (uint32_t count : atomic.countProps) {
    for (uint32_t i = 0; i < count; ++i, ++at) {
      int isFbId = lookup(atomic.props[at]);
      if (isFbId < 0) {
        error = "atomic_property_lookup_failed";
        return false;
      }
      if (isFbId > 0 && atomic.propValues[at] != 0 &&
          atomic.propValues[at] <= 0xffffffffULL) {
        fbId = static_cast<uint32_t>(atomic.propValues[at]);  // newest plane wins
      }
    }
  }
  if (fbId == 0) {
    error = "atomic_fb_id_missing";
    return false;
  }
  return true;
}

std::mutex g_displayStateMutex;
CopiedAtomic g_savedAtomic;
std::unordered_map<uint32_t, bool> g_fbIdPropertyCache;

struct WqDrmModeGetProperty {
  uint64_t valuesPtr = 0;
  uint64_t enumBlobPtr = 0;
  uint32_t propId = 0;
  uint32_t flags = 0;
  char name[32] = {};
  uint32_t countValues = 0;
  uint32_t countEnumBlobs = 0;
};
static_assert(sizeof(WqDrmModeGetProperty) == 64, "drm_mode_get_property LP64 layout");
static constexpr unsigned long kDrmIoctlModeGetProperty = 0xC04064AAUL;
static constexpr unsigned long kDrmIoctlModeAtomic = 0xC03864BCUL;

int lookupPropertyIsName(int fd, uint32_t propId, const char* targetName,
                         std::unordered_map<uint32_t, bool>& cache) {
  {
    std::lock_guard<std::mutex> lock(g_displayStateMutex);
    auto it = cache.find(propId);
    if (it != cache.end()) return it->second ? 1 : 0;
  }
  WqDrmModeGetProperty prop{};
  prop.propId = propId;
  if (fd < 0 || ::ioctl(fd, kDrmIoctlModeGetProperty, &prop) != 0) return -1;
  prop.name[sizeof(prop.name) - 1] = '\0';
  bool match = std::strcmp(prop.name, targetName) == 0;
  std::lock_guard<std::mutex> lock(g_displayStateMutex);
  cache[propId] = match;
  return match ? 1 : 0;
}

int lookupFbIdProperty(int fd, uint32_t propId) {
  return lookupPropertyIsName(fd, propId, "FB_ID", g_fbIdPropertyCache);
}

int lookupDamageClipsProperty(int fd, uint32_t propId) {
  return lookupPropertyIsName(fd, propId, "FB_DAMAGE_CLIPS", g_damageClipsPropertyCache);
}

void recordStockFbIdWithSource(uint32_t fbId, StockFbSource source, uint64_t seq) {
  if (fbId == 0 || fbId == g_drm.fbId) return;
  g_latestStockFbId.store(fbId, std::memory_order_release);
  g_latestStockFbSource.store(static_cast<int>(source), std::memory_order_release);
  g_latestStockFbSeq.store(seq, std::memory_order_release);
}

void resetOverlayDisplayTracking(uint32_t entryFbId) {
  {
    std::lock_guard<std::mutex> lock(g_displayStateMutex);
    g_savedAtomic = CopiedAtomic{};
  }
  g_suppressedSetCrtc.store(0);
  g_suppressedPageFlip.store(0);
  g_suppressedDirtyFb.store(0);
  g_suppressedAtomic.store(0);
  g_redirectedSetCrtc.store(0);
  g_redirectedPageFlip.store(0);
  g_redirectedDirtyFb.store(0);
  g_redirectedAtomic.store(0);
  g_redirectFallbackCount.store(0);
  g_lastRedirectErrno.store(0);
  g_lastAtomicFlags.store(0);
  g_lastAtomicSeen.store(false);
  g_displayFlipSeq.store(0);
  g_unrecordedFlipSeq.store(0);
  g_latestStockFbId.store(entryFbId);
  g_latestStockFbSource.store(static_cast<int>(entryFbId ? StockFbSource::Entry
                                                           : StockFbSource::None));
  g_latestStockFbSeq.store(0);
}

void releaseDrmDumbResources(DrmSession& s) {
  if (s.mapped && s.size > 0) {
    ::munmap(s.mapped, s.size);
    s.mapped = nullptr;
  }
  if (s.fd >= 0 && s.fbId != 0 && s.rmFb) {
    s.rmFb(s.fd, s.fbId);
    s.fbId = 0;
  }
  if (s.fd >= 0 && s.dumbHandle != 0) {
    WqDrmModeDestroyDumb dreq{s.dumbHandle};
    ::ioctl(s.fd, kDrmIoctlDestroyDumb, &dreq);
    s.dumbHandle = 0;
  }
  if (s.ownsFd && s.fd >= 0) {
    ::close(s.fd);
  }
  s.fd = -1;
  s.ownsFd = false;
  if (s.lib) {
    ::dlclose(s.lib);
    s.lib = nullptr;
  }
  s.rmFb = nullptr;
  s.setCrtc = nullptr;
  s.stockFbId = 0;
  s.width = 0;
  s.height = 0;
  s.pitch = 0;
  s.size = 0;
}

bool tryBlitDrm(const uint8_t* rgba, const char* drmPath, DisplayBlitResult& res) {
  res.tried = drmPath;
  std::ostringstream d;
  d << "pid=" << ::getpid() << "\n";
  {
    std::string comm = "unknown";
    if (std::ifstream cfs("/proc/self/comm"); cfs.is_open()) {
      std::getline(cfs, comm);
    }
    d << "comm=" << comm << "\n";
  }

  // Reuse existing persistent session if still valid.
  if (g_drm.fd >= 0 && g_drm.mapped && g_drm.fbId != 0 && g_drm.setCrtc) {
    const int dstW = static_cast<int>(g_drm.width);
    const int dstH = static_cast<int>(g_drm.height);
    for (int y = 0; y < dstH; ++y) {
      int sy = (y * kHeight) / dstH;
      uint8_t* row = g_drm.mapped + static_cast<size_t>(y) * g_drm.pitch;
      for (int x = 0; x < dstW; ++x) {
        int sx = (x * kWidth) / dstW;
        const uint8_t* sp = rgba + (sy * kWidth + sx) * 4;
        row[x * 4 + 0] = sp[2]; // B
        row[x * 4 + 1] = sp[1]; // G
        row[x * 4 + 2] = sp[0]; // R
        row[x * 4 + 3] = 255;
      }
    }
    int sc = g_drm.setCrtc(g_drm.fd, g_drm.crtcId, g_drm.fbId, 0, 0, &g_drm.connId, 1, &g_drm.mode);
    int scErr = errno;
    if (sc == 0) {
      if (!g_overlayActive.load(std::memory_order_acquire)) {
        resetOverlayDisplayTracking(g_drm.stockFbId);
      }
      g_overlayMasterFd.store(g_drm.fd, std::memory_order_release);
      g_overlayActive.store(true, std::memory_order_release);
      d << "reused_session=1 fd=" << g_drm.fd << " fbId=" << g_drm.fbId << "\n";
      res.diag = d.str();
      res.ok = true;
      res.reused = true;
      res.errNo = 0;
      res.error.clear();
      res.stockLcdVisible = false;
      return true;
    }
    d << "reused_session_set_crtc=fail(" << scErr << ":" << std::strerror(scErr) << ")\n";
    releaseDrmDumbResources(g_drm);
  }

  std::vector<int> selfDriFds;
  if (DIR* dp = ::opendir("/proc/self/fd")) {
    struct dirent* ent = nullptr;
    while ((ent = ::readdir(dp)) != nullptr) {
      if (ent->d_name[0] == '.') continue;
      std::string lp = std::string("/proc/self/fd/") + ent->d_name;
      char target[256] = {};
      ssize_t n = ::readlink(lp.c_str(), target, sizeof(target) - 1);
      if (n > 0) {
        target[n] = '\0';
        if (std::strncmp(target, "/dev/dri/", 9) == 0) {
          int sfd = std::atoi(ent->d_name);
          selfDriFds.push_back(sfd);
          d << "self_dri_fd=" << sfd << " -> " << target << "\n";
        }
      }
    }
    ::closedir(dp);
  }
  if (selfDriFds.empty()) d << "self_dri_fds=none\n";

  void* lib = ::dlopen("libdrm.so.2", RTLD_LAZY);
  if (!lib) {
    const char* dlerr = ::dlerror();
    res.errNo = 0;
    res.error = std::string("dlopen libdrm.so.2 failed: ") + (dlerr ? dlerr : "unknown");
    d << "step_dlopen=fail(" << (dlerr ? dlerr : "unknown") << ")\n";
    res.diag = d.str();
    return false;
  }
  d << "step_dlopen=ok\n";

  auto isMaster = reinterpret_cast<DrmIsMasterFn>(::dlsym(lib, "drmIsMaster"));
  int fd = -1;
  bool ownsFd = false;
  if (isMaster) {
    for (int sfd : selfDriFds) {
      int m = isMaster(sfd);
      d << "drmIsMaster_self_fd_" << sfd << "=" << m << "\n";
      if (m == 1 && fd < 0) {
        fd = sfd;
        ownsFd = false;
      }
    }
  } else {
    d << "drmIsMaster=missing\n";
  }

  if (fd < 0) {
    fd = ::open(drmPath, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      res.errNo = errno;
      res.error = std::string("open failed: ") + std::strerror(errno);
      d << "step_open=fail(" << errno << ":" << std::strerror(errno) << ")\n";
      res.diag = d.str();
      ::dlclose(lib);
      return false;
    }
    ownsFd = true;
    d << "step_open=ok fd=" << fd << "\n";
  } else {
    d << "used_self_master_fd=1 fd=" << fd << "\n";
  }

  auto getRes = reinterpret_cast<DrmGetResFn>(::dlsym(lib, "drmModeGetResources"));
  auto freeRes = reinterpret_cast<DrmFreeResFn>(::dlsym(lib, "drmModeFreeResources"));
  auto getConn = reinterpret_cast<DrmGetConnFn>(::dlsym(lib, "drmModeGetConnector"));
  auto freeConn = reinterpret_cast<DrmFreeConnFn>(::dlsym(lib, "drmModeFreeConnector"));
  auto getEnc = reinterpret_cast<DrmGetEncFn>(::dlsym(lib, "drmModeGetEncoder"));
  auto freeEnc = reinterpret_cast<DrmFreeEncFn>(::dlsym(lib, "drmModeFreeEncoder"));
  auto getCrtc = reinterpret_cast<DrmGetCrtcFn>(::dlsym(lib, "drmModeGetCrtc"));
  auto freeCrtc = reinterpret_cast<DrmFreeCrtcFn>(::dlsym(lib, "drmModeFreeCrtc"));
  auto addFb = reinterpret_cast<DrmAddFbFn>(::dlsym(lib, "drmModeAddFB"));
  auto rmFb = reinterpret_cast<DrmRmFbFn>(::dlsym(lib, "drmModeRmFB"));
  auto setCrtc = reinterpret_cast<DrmSetCrtcFn>(::dlsym(lib, "drmModeSetCrtc"));
  if (!getRes || !freeRes || !getConn || !freeConn || !getEnc || !freeEnc || !addFb || !rmFb || !setCrtc) {
    res.error = "libdrm.so.2 missing required drmMode symbols";
    d << "step_symbols=fail\n";
    res.diag = d.str();
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  WqDrmRes* dr = getRes(fd);
  if (!dr) {
    res.errNo = errno;
    res.error = std::string("drmModeGetResources failed: ") + std::strerror(errno);
    d << "step_get_res=fail(" << errno << ":" << std::strerror(errno) << ")\n";
    res.diag = d.str();
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  d << "step_get_res=ok crtcs=" << dr->count_crtcs << " connectors=" << dr->count_connectors << "\n";

  WqDrmConnector* chosen = nullptr;
  for (int i = 0; i < dr->count_connectors; ++i) {
    WqDrmConnector* c = getConn(fd, dr->connectors[i]);
    if (c && c->connection == 1 && c->count_modes > 0) {
      chosen = c;
      break;
    }
    if (c) freeConn(c);
  }
  if (!chosen) {
    res.error = "no connected DRM connector with modes";
    d << "step_connector=fail\n";
    res.diag = d.str();
    freeRes(dr);
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  uint32_t crtcId = 0;
  if (chosen->encoder_id != 0) {
    if (WqDrmEncoder* enc = getEnc(fd, chosen->encoder_id)) {
      crtcId = enc->crtc_id;
      freeEnc(enc);
    }
  }
  if (crtcId == 0 && dr->count_crtcs > 0) crtcId = dr->crtcs[0];
  WqDrmModeInfo mode = chosen->modes[0];
  uint32_t connId = chosen->connector_id;
  freeConn(chosen);
  freeRes(dr);

  d << "step_connector=ok connId=" << connId << " crtcId=" << crtcId
    << " mode=" << mode.hdisplay << "x" << mode.vdisplay << "\n";

  if (crtcId == 0 || mode.hdisplay == 0 || mode.vdisplay == 0) {
    res.error = "invalid DRM CRTC or display mode";
    res.diag = d.str();
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }

  uint32_t stockFbId = 0;
  if (getCrtc && freeCrtc) {
    if (WqDrmCrtc* curCrtc = getCrtc(fd, crtcId)) {
      stockFbId = curCrtc->buffer_id;
      d << "step_get_crtc=ok stock_fb_id=" << stockFbId << "\n";
      freeCrtc(curCrtc);
    }
  }

  WqDrmModeCreateDumb creq{};
  creq.width = mode.hdisplay;
  creq.height = mode.vdisplay;
  creq.bpp = 32;
  if (::ioctl(fd, kDrmIoctlCreateDumb, &creq) < 0) {
    res.errNo = errno;
    res.error = std::string("DRM_IOCTL_MODE_CREATE_DUMB failed: ") + std::strerror(errno);
    d << "step_create_dumb=fail(" << errno << ":" << std::strerror(errno) << ")\n";
    res.diag = d.str();
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  d << "step_create_dumb=ok pitch=" << creq.pitch << " size=" << creq.size << "\n";

  uint32_t fbId = 0;
  if (addFb(fd, creq.width, creq.height, 24, 32, creq.pitch, creq.handle, &fbId) != 0) {
    res.errNo = errno;
    res.error = std::string("drmModeAddFB failed: ") + std::strerror(errno);
    d << "step_add_fb=fail(" << errno << ":" << std::strerror(errno) << ")\n";
    res.diag = d.str();
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  d << "step_add_fb=ok fbId=" << fbId << "\n";

  WqDrmModeMapDumb mreq{};
  mreq.handle = creq.handle;
  if (::ioctl(fd, kDrmIoctlMapDumb, &mreq) < 0) {
    res.errNo = errno;
    res.error = std::string("DRM_IOCTL_MODE_MAP_DUMB failed: ") + std::strerror(errno);
    d << "step_map_dumb=fail(" << errno << ":" << std::strerror(errno) << ")\n";
    res.diag = d.str();
    rmFb(fd, fbId);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  d << "step_map_dumb=ok\n";

  void* mem = ::mmap(nullptr, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, static_cast<off_t>(mreq.offset));
  if (mem == MAP_FAILED) {
    res.errNo = errno;
    res.error = std::string("DRM dumb mmap failed: ") + std::strerror(errno);
    d << "step_mmap=fail(" << errno << ":" << std::strerror(errno) << ")\n";
    res.diag = d.str();
    rmFb(fd, fbId);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    return false;
  }
  d << "step_mmap=ok\n";

  uint8_t* dst = static_cast<uint8_t*>(mem);
  const int dstW = static_cast<int>(creq.width);
  const int dstH = static_cast<int>(creq.height);
  for (int y = 0; y < dstH; ++y) {
    int sy = (y * kHeight) / dstH;
    uint8_t* row = dst + static_cast<size_t>(y) * creq.pitch;
    for (int x = 0; x < dstW; ++x) {
      int sx = (x * kWidth) / dstW;
      const uint8_t* sp = rgba + (sy * kWidth + sx) * 4;
      row[x * 4 + 0] = sp[2]; // B
      row[x * 4 + 1] = sp[1]; // G
      row[x * 4 + 2] = sp[0]; // R
      row[x * 4 + 3] = 255;
    }
  }
  int sc = setCrtc(fd, crtcId, fbId, 0, 0, &connId, 1, &mode);
  int scErr = errno;
  if (sc != 0) {
    ::munmap(mem, creq.size);
    rmFb(fd, fbId);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    if (ownsFd) ::close(fd);
    res.errNo = scErr;
    res.error = std::string("drmModeSetCrtc failed: ") + std::strerror(scErr);
    d << "step_set_crtc=fail(" << scErr << ":" << std::strerror(scErr) << ")\n";
    res.diag = d.str();
    return false;
  }

  // Keep dumb FB alive in g_drm so scanout remains valid until restoreStockDisplay().
  g_drm.fd = fd;
  g_drm.ownsFd = ownsFd;
  g_drm.lib = lib;
  g_drm.rmFb = rmFb;
  g_drm.setCrtc = setCrtc;
  g_drm.connId = connId;
  g_drm.crtcId = crtcId;
  g_drm.mode = mode;
  g_drm.stockFbId = stockFbId;
  g_drm.dumbHandle = creq.handle;
  g_drm.fbId = fbId;
  g_drm.width = creq.width;
  g_drm.height = creq.height;
  g_drm.pitch = creq.pitch;
  g_drm.size = creq.size;
  g_drm.mapped = dst;

  resetOverlayDisplayTracking(stockFbId != fbId ? stockFbId : 0);
  g_overlayMasterFd.store(fd, std::memory_order_release);
  g_overlayActive.store(true, std::memory_order_release);

  d << "step_set_crtc=ok\n";
  res.diag = d.str();
  res.ok = true;
  res.errNo = 0;
  res.error.clear();
  res.stockLcdVisible = false;
  return true;
}

bool tryBlitFb0(const uint8_t* rgba, const char* fbPath, DisplayBlitResult& res) {
  res.tried = fbPath;
  int fd = ::open(fbPath, O_RDWR);
  if (fd < 0) {
    res.errNo = errno;
    res.error = std::string("open failed: ") + std::strerror(errno);
    return false;
  }
  struct fb_var_screeninfo vinfo {};
  struct fb_fix_screeninfo finfo {};
  if (::ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
      ::ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0 ||
      vinfo.xres == 0 || vinfo.yres == 0 || finfo.smem_len == 0) {
    res.errNo = errno;
    res.error = std::string("fb ioctl failed: ") + std::strerror(errno);
    ::close(fd);
    return false;
  }
  void* mem = ::mmap(nullptr, finfo.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (mem == MAP_FAILED) {
    res.errNo = errno;
    res.error = std::string("fb mmap failed: ") + std::strerror(errno);
    ::close(fd);
    return false;
  }
  uint8_t* dst = static_cast<uint8_t*>(mem);
  const int bpp = static_cast<int>(vinfo.bits_per_pixel);
  const int dstW = static_cast<int>(vinfo.xres);
  const int dstH = static_cast<int>(vinfo.yres);
  const int stride = static_cast<int>(finfo.line_length);
  for (int y = 0; y < dstH; ++y) {
    int sy = (y * kHeight) / dstH;
    uint8_t* row = dst + y * stride;
    for (int x = 0; x < dstW; ++x) {
      int sx = (x * kWidth) / dstW;
      const uint8_t* sp = rgba + (sy * kWidth + sx) * 4;
      if (bpp == 32) {
        row[x * 4 + 0] = sp[2];
        row[x * 4 + 1] = sp[1];
        row[x * 4 + 2] = sp[0];
        row[x * 4 + 3] = 255;
      } else if (bpp == 16) {
        uint16_t rgb565 = static_cast<uint16_t>(
            ((sp[0] >> 3) << 11) | ((sp[1] >> 2) << 5) | (sp[2] >> 3));
        std::memcpy(row + x * 2, &rgb565, 2);
      }
    }
  }
  ::munmap(mem, finfo.smem_len);
  ::close(fd);
  res.ok = true;
  res.errNo = 0;
  res.error.clear();
  res.stockLcdVisible = false;
  return true;
}

}  // namespace

bool blitRgbaToDisplay(const uint8_t* rgba, DisplayBlitResult* outResult) {
  DisplayBlitResult res;
  if (!rgba) {
    res.error = "null RGBA buffer";
    writeDisplayStatus(res);
    if (outResult) *outResult = res;
    return false;
  }
  const char* fbEnv = std::getenv("WINGMAN_FB_PATH");
  if (fbEnv && *fbEnv) {
    bool ok = tryBlitFb0(rgba, fbEnv, res);
    writeDisplayStatus(res);
    if (outResult) *outResult = res;
    return ok;
  }
  const char* drmEnv = std::getenv("WINGMAN_DRM_PATH");
  const char* drmPath = (drmEnv && *drmEnv) ? drmEnv : "/dev/dri/card0";
  if (tryBlitDrm(rgba, drmPath, res)) {
    // Only write/fsync display-probe.txt on initial session open, not every reused button press.
    if (!res.reused) writeDisplayStatus(res);
    if (outResult) *outResult = res;
    return true;
  }
  // Only fall back to /dev/fb0 if it actually exists on disk.
  if (::access("/dev/fb0", F_OK) == 0) {
    DisplayBlitResult fbRes;
    if (tryBlitFb0(rgba, "/dev/fb0", fbRes)) {
      writeDisplayStatus(fbRes);
      if (outResult) *outResult = fbRes;
      return true;
    }
    res.tried += " + /dev/fb0";
    res.error += "; /dev/fb0: " + fbRes.error;
  }
  res.stockLcdVisible = true;
  res.buttonsWorking = true;
  writeDisplayStatus(res);
  if (outResult) *outResult = res;
  return false;
}

bool blitRgbaToFb0(const uint8_t* rgba) {
  return blitRgbaToDisplay(rgba, nullptr);
}

bool parseDrmAtomicFbId(const DrmAtomicRequest& req,
                        const std::function<bool(uint32_t)>& isFbIdProperty,
                        uint32_t& fbId, std::string& error) {
  CopiedAtomic copied;
  if (!copyAtomicRequest(req, copied)) {
    fbId = 0;
    error = copied.error;
    return false;
  }
  return findAtomicFbId(copied,
                        [&](uint32_t propId) { return isFbIdProperty(propId) ? 1 : 0; },
                        fbId, error);
}

bool parseDrmDirtyFbId(uint64_t arg, uint32_t& fbId, std::string& error) {
  fbId = 0;
  error.clear();
  if (!readProcessValue(arg, fbId)) {
    error = "dirtyfb_read_failed";
    return false;
  }
  if (fbId == 0) {
    error = "dirtyfb_fb_id_missing";
    return false;
  }
  return true;
}

bool shouldReplaySuppressedAtomic(uint64_t suppressedAtomic,
                                  bool savedAtomicValid) {
  return suppressedAtomic > 0 && savedAtomicValid;
}

uint32_t atomicReplayFlags(uint32_t originalFlags) {
  return originalFlags &
         ~(kDrmPageFlipAsync | kDrmAtomicTestOnly | kDrmAtomicNonblock);
}

void restoreStockDisplay(const char* reason) {
  // Single exit path: disarm suppression first, replay the latest suppressed
  // ATOMIC commit with its original flip-event flag, then publish honest
  // exit status. Idempotent when already closed so SHIFT+PAD16 can
  // force-clear stale suppression.
  const bool wasActive = g_overlayActive.exchange(false, std::memory_order_acq_rel);
  const uint64_t suppressedSetCrtc = g_suppressedSetCrtc.exchange(0);
  const uint64_t suppressedPageFlip = g_suppressedPageFlip.exchange(0);
  const uint64_t suppressedDirtyFb = g_suppressedDirtyFb.exchange(0);
  const uint64_t suppressedAtomic = g_suppressedAtomic.exchange(0);
  const uint64_t redirectedSetCrtc = g_redirectedSetCrtc.exchange(0);
  const uint64_t redirectedPageFlip = g_redirectedPageFlip.exchange(0);
  const uint64_t redirectedDirtyFb = g_redirectedDirtyFb.exchange(0);
  const uint64_t redirectedAtomic = g_redirectedAtomic.exchange(0);
  const uint64_t redirectFallbackCount = g_redirectFallbackCount.exchange(0);
  const int lastRedirectErrno = g_lastRedirectErrno.exchange(0);
  const uint32_t lastAtomicFlags = g_lastAtomicFlags.exchange(0);
  const bool lastAtomicSeen = g_lastAtomicSeen.exchange(false);
  const uint32_t overlayFbSnapshot = g_drm.fbId;
  const uint32_t stockEntryFbSnapshot = g_drm.stockFbId;
  const int masterFdSnapshot = g_drm.fd;
  const uint64_t unrecordedSeq = g_unrecordedFlipSeq.exchange(0);
  uint32_t latestFbId = g_latestStockFbId.load(std::memory_order_acquire);
  StockFbSource latestSource = static_cast<StockFbSource>(
      g_latestStockFbSource.load(std::memory_order_acquire));
  const uint64_t latestSeq = g_latestStockFbSeq.load(std::memory_order_acquire);
  if (latestFbId == 0) {
    latestFbId = g_drm.stockFbId;
    latestSource = latestFbId ? StockFbSource::Entry : StockFbSource::None;
  }
  CopiedAtomic savedAtomic;
  {
    std::lock_guard<std::mutex> lock(g_displayStateMutex);
    savedAtomic = std::move(g_savedAtomic);
    g_savedAtomic = CopiedAtomic{};
  }

  const bool atomicNeedsReplay = suppressedAtomic > 0;
  const bool unrecordedNewerThanLatest = unrecordedSeq > latestSeq;
  uint32_t restoredFbId = 0;
  std::string restoredSource = "none";
  std::string atomicReplay = "not-needed";
  std::string restoreError;
  int restoreErr = 0;
  bool lcdVisible = false;
  bool lcdUnknown = false;

  auto replayAtomic = [&]() -> bool {
    if (!savedAtomic.valid || g_drm.fd < 0) {
      atomicReplay = savedAtomic.valid ? "no-fd" : "no-saved-atomic";
      return false;
    }
    DrmAtomicRequest req = savedAtomic.req;
    req.objsPtr = reinterpret_cast<uint64_t>(savedAtomic.objs.data());
    req.countPropsPtr = reinterpret_cast<uint64_t>(savedAtomic.countProps.data());
    req.propsPtr = reinterpret_cast<uint64_t>(savedAtomic.props.data());
    req.propValuesPtr = reinterpret_cast<uint64_t>(savedAtomic.propValues.data());
    // Preserve original flags/userData, especially PAGE_FLIP_EVENT: the
    // suppressed commit's done signal is what stock is waiting for. Clear
    // only test-only/async/nonblock so replay really commits and completes
    // before the overlay framebuffer is released below.
    req.flags = atomicReplayFlags(req.flags);
    if (::ioctl(g_drm.fd, kDrmIoctlModeAtomic, &req) != 0) {
      restoreErr = errno;
      atomicReplay = "failed";
      restoreError = std::string("atomic replay failed: ") + std::strerror(restoreErr);
      return false;
    }
    atomicReplay = "ok";
    restoredFbId = savedAtomic.fbId;
    restoredSource = "atomic-replay";
    return true;
  };
  std::string setCrtcResult = "skipped";
  int setCrtcErrno = 0;
  auto restoreBySetCrtc = [&]() -> bool {
    if (g_drm.fd < 0 || latestFbId == 0 || !g_drm.setCrtc) return false;
    if (g_drm.setCrtc(g_drm.fd, g_drm.crtcId, latestFbId, 0, 0,
                      &g_drm.connId, 1, &g_drm.mode) != 0) {
      restoreErr = errno;
      setCrtcErrno = restoreErr;
      setCrtcResult = "failed";
      restoreError = std::string("restore setCrtc failed: ") + std::strerror(restoreErr);
      return false;
    }
    setCrtcResult = "ok";
    restoredFbId = latestFbId;
    restoredSource = stockFbSourceName(latestSource);
    return true;
  };

  if (atomicNeedsReplay) {
    // Replay even when FB_ID parsed and equals the entry frame (same-fb
    // in-place update): setCrtc alone shows a snapshot but never delivers
    // the flip event stock waits for, leaving the LCD frozen.
    lcdVisible = shouldReplaySuppressedAtomic(suppressedAtomic, savedAtomic.valid) &&
                 replayAtomic();
    if (!lcdVisible) {
      if (atomicReplay == "not-needed") atomicReplay = "no-saved-atomic";
      // Last-resort frame keeps a picture on screen, but do not claim the
      // LCD is live: the suppressed ATOMIC event was not delivered.
      (void)restoreBySetCrtc();
      lcdUnknown = true;
      if (restoreError.empty())
        restoreError = "suppressed atomic replay unavailable";
    }
  } else if (restoreBySetCrtc()) {
    lcdVisible = !unrecordedNewerThanLatest;
    lcdUnknown = unrecordedNewerThanLatest;
    if (lcdUnknown) restoreError = "suppressed display update fb not recorded";
  } else if (!wasActive && suppressedAtomic == 0 && suppressedDirtyFb == 0 &&
             g_drm.fd < 0) {
    // Idempotent closed-overlay force-clear with no display session.
    lcdVisible = true;
    restoredSource = "none";
  } else {
    lcdUnknown = unrecordedNewerThanLatest || suppressedAtomic > 0;
    if (restoreError.empty()) restoreError = "stock display restore unavailable";
  }

  g_overlayMasterFd.store(-1, std::memory_order_release);
  releaseDrmDumbResources(g_drm);
  g_latestStockFbId.store(0, std::memory_order_release);
  g_latestStockFbSource.store(static_cast<int>(StockFbSource::None));
  g_latestStockFbSeq.store(0);
  g_displayFlipSeq.store(0);

  DisplayBlitResult res;
  res.ok = lcdVisible;
  res.tried = "/dev/dri/card0";
  res.errNo = lcdVisible ? 0 : restoreErr;
  res.error = lcdVisible ? "" : restoreError;
  res.stockLcdVisible = lcdVisible;
  res.stockLcdVisibleState = lcdVisible ? "yes" : (lcdUnknown ? "unknown" : "no");
  res.buttonsWorking = true;
  std::ostringstream extra;
  const uint32_t reportedAtomicFlags =
      savedAtomic.valid ? savedAtomic.req.flags : (lastAtomicSeen ? lastAtomicFlags : 0);
  extra << "overlayExitReason=" << (reason && *reason ? reason : "exit") << "\n"
        << "overlayWasActive=" << (wasActive ? "yes" : "no") << "\n"
        << "suppression=off\n"
        << "redirectMode=fb-swap\n"
        << "overlayFbId=" << overlayFbSnapshot << "\n"
        << "stockEntryFbId=" << stockEntryFbSnapshot << "\n"
        << "masterFd=" << masterFdSnapshot << "\n"
        << "setCrtcResult=" << setCrtcResult << "\n"
        << "setCrtcErrno=" << setCrtcErrno << "\n"
        << "restoredFbId=" << restoredFbId << "\n"
        << "restoredSource=" << restoredSource << "\n"
        << "latestStockFbId=" << latestFbId << "\n"
        << "latestStockFbSource=" << stockFbSourceName(latestSource) << "\n"
        << "atomicFbId=" << savedAtomic.fbId << "\n"
        << "atomicParse=" << (savedAtomic.valid
                                  ? (savedAtomic.parseOk ? "ok" : savedAtomic.error)
                                  : (savedAtomic.error.empty() ? "none" : savedAtomic.error))
        << "\n"
        << "atomicFlags=0x" << std::hex << reportedAtomicFlags << std::dec << "\n"
        << "atomicEventFlag="
        << ((reportedAtomicFlags & kDrmPageFlipEvent) ? "yes" : "no") << "\n"
        << "atomicReplayFlags=0x" << std::hex
        << atomicReplayFlags(savedAtomic.req.flags) << std::dec << "\n"
        << "atomicReplay=" << atomicReplay << "\n"
        << "atomicReplayErrno=" << (atomicReplay == "failed" ? restoreErr : 0)
        << "\n"
        << "redirectedSetCrtc=" << redirectedSetCrtc << "\n"
        << "redirectedPageFlip=" << redirectedPageFlip << "\n"
        << "redirectedDirtyFb=" << redirectedDirtyFb << "\n"
        << "redirectedAtomic=" << redirectedAtomic << "\n"
        << "redirectFallbackCount=" << redirectFallbackCount << "\n"
        << "lastRedirectErrno=" << lastRedirectErrno << "\n"
        << "suppressedSetCrtc=" << suppressedSetCrtc << "\n"
        << "suppressedPageFlip=" << suppressedPageFlip << "\n"
        << "suppressedDirtyFb=" << suppressedDirtyFb << "\n"
        << "suppressedAtomic=" << suppressedAtomic << "\n";
  writeDisplayStatus(res, extra.str());
}

void noteSuppressedIoctl(unsigned int nr) {
  if (nr == 0xA2) ++g_suppressedSetCrtc;
  else if (nr == 0xB0) ++g_suppressedPageFlip;
  else if (nr == 0xB1) ++g_suppressedDirtyFb;
  else if (nr == 0xBC) ++g_suppressedAtomic;
}

bool isOverlayDisplayActive() {
  return g_overlayActive.load(std::memory_order_acquire);
}

int overlayMasterFd() {
  return g_overlayMasterFd.load(std::memory_order_acquire);
}

uint32_t overlayFbId() {
  return g_drm.fbId;
}

int redirectDrmDisplayIoctl(
    int fd, unsigned long request, uint64_t arg, uint32_t overlayFbId,
    const std::function<int(uint32_t)>& isFbIdProp,
    const std::function<int(uint32_t)>& isDamageClipsProp,
    const std::function<int(int, unsigned long, uint64_t)>& realIoctl,
    uint32_t* stockFbIdOut,
    uint32_t* atomicFlagsOut,
    bool* fallbackUsedOut,
    int* redirectErrnoOut) {
  if (stockFbIdOut) *stockFbIdOut = 0;
  if (atomicFlagsOut) *atomicFlagsOut = 0;
  if (fallbackUsedOut) *fallbackUsedOut = false;
  if (redirectErrnoOut) *redirectErrnoOut = 0;
  if (!realIoctl) {
    errno = EINVAL;
    return -1;
  }
  const unsigned int nr = static_cast<unsigned int>(request & 0xffu);
  if (overlayFbId == 0 || arg == 0) {
    return realIoctl(fd, request, arg);
  }

  // SETCRTC (offset 16), PAGE_FLIP (offset 4), DIRTYFB (offset 0)
  if (nr == 0xA2 || nr == 0xB0 || nr == 0xB1) {
    const size_t off = (nr == 0xA2) ? 16 : (nr == 0xB0 ? 4 : 0);
    auto* fbPtr = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(arg) + off);
    uint32_t origFb = 0;
    std::memcpy(&origFb, fbPtr, sizeof(origFb));
    if (stockFbIdOut && origFb != 0 && origFb != overlayFbId) *stockFbIdOut = origFb;
    if (origFb == 0 || origFb == overlayFbId) {
      return realIoctl(fd, request, arg);
    }
    std::memcpy(fbPtr, &overlayFbId, sizeof(overlayFbId));
    int rc = realIoctl(fd, request, arg);
    int savedErr = errno;
    std::memcpy(fbPtr, &origFb, sizeof(origFb));
    if (rc != 0) {
      if (fallbackUsedOut) *fallbackUsedOut = true;
      if (redirectErrnoOut) *redirectErrnoOut = savedErr;
      return realIoctl(fd, request, arg);
    }
    return 0;
  }

  if (nr != 0xBC) {
    return realIoctl(fd, request, arg);
  }

  DrmAtomicRequest origReq{};
  if (!readProcessValue(arg, origReq)) {
    return realIoctl(fd, request, arg);
  }
  if (atomicFlagsOut) *atomicFlagsOut = origReq.flags;
  if ((origReq.flags & kDrmAtomicTestOnly) != 0) {
    return realIoctl(fd, request, arg);
  }

  CopiedAtomic copied;
  if (!copyAtomicRequest(origReq, copied)) {
    return realIoctl(fd, request, arg);
  }
  std::vector<uint64_t> redirectedValues = copied.propValues;
  bool anySwapped = false;
  uint32_t foundStockFb = 0;
  size_t at = 0;
  for (uint32_t count : copied.countProps) {
    for (uint32_t p = 0; p < count && at < copied.props.size(); ++p, ++at) {
      uint32_t propId = copied.props[at];
      int isFb = isFbIdProp ? isFbIdProp(propId) : 0;
      if (isFb == 1) {
        uint64_t val = redirectedValues[at];
        if (val != 0 && val <= 0xffffffffULL) {
          if (static_cast<uint32_t>(val) != overlayFbId) {
            foundStockFb = static_cast<uint32_t>(val);
            redirectedValues[at] = static_cast<uint64_t>(overlayFbId);
            anySwapped = true;
          }
        }
      } else if (isDamageClipsProp && isDamageClipsProp(propId) == 1) {
        if (redirectedValues[at] != 0) {
          redirectedValues[at] = 0;
          anySwapped = true;
        }
      }
    }
  }
  if (stockFbIdOut && foundStockFb != 0) *stockFbIdOut = foundStockFb;
  if (!anySwapped) {
    return realIoctl(fd, request, arg);
  }

  DrmAtomicRequest redirectedReq = origReq;
  redirectedReq.objsPtr = reinterpret_cast<uint64_t>(copied.objs.data());
  redirectedReq.countPropsPtr = reinterpret_cast<uint64_t>(copied.countProps.data());
  redirectedReq.propsPtr = reinterpret_cast<uint64_t>(copied.props.data());
  redirectedReq.propValuesPtr = reinterpret_cast<uint64_t>(redirectedValues.data());
  // Original flags, userData, OUT_FENCE_PTR, IN_FENCE_FD, and PAGE_FLIP_EVENT
  // are preserved verbatim so the kernel completes and signals stock normally.
  int rc = realIoctl(fd, request, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(&redirectedReq)));
  int savedErr = errno;
  if (rc != 0) {
    if (fallbackUsedOut) *fallbackUsedOut = true;
    if (redirectErrnoOut) *redirectErrnoOut = savedErr;
    return realIoctl(fd, request, arg);
  }
  return 0;
}

int forwardDisplayIoctl(
    int fd, unsigned long request, uint64_t arg,
    int (*realIoctl)(int, unsigned long, unsigned long)) {
  const unsigned int nr = static_cast<unsigned int>(request & 0xffu);
  uint32_t stockFb = 0;
  uint32_t atomicFlags = 0;
  bool fallbackUsed = false;
  int redirectErr = 0;
  int rc = redirectDrmDisplayIoctl(
      fd, request, arg, g_drm.fbId,
      [&](uint32_t propId) { return lookupFbIdProperty(fd, propId); },
      [&](uint32_t propId) { return lookupDamageClipsProperty(fd, propId); },
      [&](int f, unsigned long req, uint64_t a) {
        return realIoctl(f, req, static_cast<unsigned long>(a));
      },
      &stockFb, &atomicFlags, &fallbackUsed, &redirectErr);

  const uint64_t seq = g_displayFlipSeq.fetch_add(1) + 1;
  if (stockFb != 0) {
    StockFbSource src = (nr == 0xA2) ? StockFbSource::SetCrtc
                      : (nr == 0xB0) ? StockFbSource::PageFlip
                      : (nr == 0xB1) ? StockFbSource::DirtyFb
                      : StockFbSource::Atomic;
    recordStockFbIdWithSource(stockFb, src, seq);
  }
  if (nr == 0xA2) ++g_redirectedSetCrtc;
  else if (nr == 0xB0) ++g_redirectedPageFlip;
  else if (nr == 0xB1) ++g_redirectedDirtyFb;
  else if (nr == 0xBC) {
    ++g_redirectedAtomic;
    g_lastAtomicFlags.store(atomicFlags, std::memory_order_release);
    g_lastAtomicSeen.store(true, std::memory_order_release);
  }
  if (fallbackUsed) {
    ++g_redirectFallbackCount;
    g_lastRedirectErrno.store(redirectErr, std::memory_order_release);
  }
  return rc;
}

void recordStockFbId(uint32_t fbId) {
  recordStockFbIdWithSource(fbId, StockFbSource::Recorded,
                            g_displayFlipSeq.fetch_add(1) + 1);
}

void recordSuppressedDisplayIoctl(int fd, unsigned int nr, uint64_t arg) {
  const uint64_t seq = g_displayFlipSeq.fetch_add(1) + 1;
  if (nr == 0xA2 || nr == 0xB0) {  // SETCRTC | PAGE_FLIP
    uint32_t fbId = 0;
    const uint64_t fbAddress = arg + (nr == 0xA2 ? 16 : 4);
    if (readProcessValue(fbAddress, fbId) && fbId != 0) {
      recordStockFbIdWithSource(
          fbId, nr == 0xA2 ? StockFbSource::SetCrtc : StockFbSource::PageFlip, seq);
    } else {
      g_unrecordedFlipSeq.store(seq);
    }
    return;
  }
  if (nr == 0xB1) {  // DIRTYFB
    uint32_t fbId = 0;
    std::string error;
    if (parseDrmDirtyFbId(arg, fbId, error)) {
      recordStockFbIdWithSource(fbId, StockFbSource::DirtyFb, seq);
    } else {
      g_unrecordedFlipSeq.store(seq);
    }
    return;
  }
  if (nr != 0xBC) return;  // ATOMIC

  DrmAtomicRequest req{};
  CopiedAtomic copied;
  copied.seq = seq;
  if (!readProcessValue(arg, req)) {
    copied.error = "atomic_read_request_failed";
  } else if (copyAtomicRequest(req, copied)) {
    copied.seq = seq;
    std::string error;
    copied.parseOk = findAtomicFbId(
        copied, [&](uint32_t propId) { return lookupFbIdProperty(fd, propId); },
        copied.fbId, error);
    copied.error = error;
    if (copied.parseOk) {
      recordStockFbIdWithSource(copied.fbId, StockFbSource::Atomic, seq);
    } else {
      g_unrecordedFlipSeq.store(seq);
    }
  } else {
    copied.seq = seq;
    g_unrecordedFlipSeq.store(seq);
  }
  std::lock_guard<std::mutex> lock(g_displayStateMutex);
  g_savedAtomic = std::move(copied);
}

}  // namespace wingman::overlay
