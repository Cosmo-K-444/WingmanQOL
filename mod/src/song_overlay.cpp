#include "wingman/song_overlay.hpp"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <linux/fb.h>
#include <sstream>
#include <sys/ioctl.h>
#include <sys/mman.h>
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

void drawText(uint8_t* buf, int x, int y, const std::string& s, Rgba c, int scale = 1) {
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

int textWidth(const std::string& s, int scale = 1) {
  if (s.empty()) return 0;
  return static_cast<int>(s.size()) * 4 * scale - scale;
}

const Rgba kRowColors[8] = {
    {132, 46, 46, 255},   // T01 red
    {166, 76, 18, 255},   // T02 orange
    {125, 91, 24, 255},   // T03 amber
    {112, 108, 24, 255},  // T04 olive
    {76, 112, 34, 255},   // T05 green
    {32, 86, 44, 255},    // T06 forest
    {22, 108, 94, 255},   // T07 teal
    {24, 96, 124, 255},   // T08 blue
};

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

  std::string b1 = (st.viewMode == "arrange") ? "SONG" : "ARRANGE";
  std::string b2 = st.loopEnabled ? "LOOP ON" : "LOOP OFF";
  std::string b3 = "BACK";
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
    for (const auto& sp : st.steps) totalBars += std::max(1, sp.bars) * std::max(1, sp.repeats);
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
  status += " BAR " + std::to_string(curBar) + " OF " + std::to_string(totalBars);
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
    return;
  }

  // Arrange Grid view (matches screenshot)
  const int gx = 36;
  const int gw = kWidth - gx - 4;
  const int barsAcross = std::max(4, st.barsAcross);

  // Compute step bar spans
  struct Span { int startBar; int bars; };
  std::vector<Span> spans;
  spans.reserve(st.steps.size());
  int acc = 0;
  for (const auto& sp : st.steps) {
    int b = std::max(1, sp.bars) * std::max(1, sp.repeats);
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

  // Step headers & vertical dividers
  for (int i = 0; i < stepCount; ++i) {
    int sb = spans[i].startBar;
    int eb = sb + spans[i].bars;
    if (eb <= winStartBar || sb >= winStartBar + barsAcross) continue;
    int visS = std::max(sb, winStartBar);
    int visE = std::min(eb, winStartBar + barsAcross);
    int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
    int x1 = gx + ((visE - winStartBar) * gw) / barsAcross;
    fillRect(rgbaOut, x0, 38, 1, 145, gridLine);
    std::string hdr = st.steps[i].name.empty()
                          ? ("S" + std::to_string(st.steps[i].sequence))
                          : st.steps[i].name;
    if (hdr.size() > 7) hdr = hdr.substr(0, 7);
    drawText(rgbaOut, x0 + 3, 39, hdr, white, 1);
    drawText(rgbaOut, x0 + 3, 48, std::to_string(sb + 1), muted, 1);
  }

  // Yellow loop brace spanning braceStartStep .. braceStartStep + braceSteps
  if (stepCount > 0) {
    int bStart = std::max(0, std::min(st.braceStartStep, stepCount - 1));
    int bEnd = std::max(bStart + 1, std::min(stepCount, bStart + std::max(1, st.braceSteps)));
    int lb = spans[bStart].startBar;
    int rb = spans[bEnd - 1].startBar + spans[bEnd - 1].bars;
    int visS = std::max(lb, winStartBar);
    int visE = std::min(rb, winStartBar + barsAcross);
    if (visE > visS) {
      int x0 = gx + ((visS - winStartBar) * gw) / barsAcross;
      int x1 = gx + ((visE - winStartBar) * gw) / barsAcross;
      fillRect(rgbaOut, x0, 58, std::max(2, x1 - x0), 2, yellow);
    }
  }

  // 8 Track rows (T01..T08 or scrolled T09..T16)
  int scroll = std::max(0, std::min(8, st.scrollTrack));
  if (st.selectedTrack - 1 < scroll) scroll = st.selectedTrack - 1;
  if (st.selectedTrack - 1 >= scroll + 8) scroll = st.selectedTrack - 8;
  scroll = std::max(0, std::min(8, scroll));

  for (int r = 0; r < 8; ++r) {
    int tid = scroll + r + 1;
    int y = 62 + r * 15;
    Rgba rowCol = kRowColors[(tid - 1) % 8];
    bool isSelTrack = (tid == st.selectedTrack);
    fillRect(rgbaOut, 2, y + 1, 31, 13, isSelTrack ? yellow : Rgba{static_cast<uint8_t>(rowCol.r / 2), static_cast<uint8_t>(rowCol.g / 2), static_cast<uint8_t>(rowCol.b / 2), 255});
    char tbuf[8];
    std::snprintf(tbuf, sizeof(tbuf), "T%02d", tid);
    drawText(rgbaOut, 6, y + 5, tbuf, isSelTrack ? black : white, 1);

    bool trackMuted = false;
    bool hasNotes = true;
    for (const auto& tr : st.tracks) {
      if (tr.id == tid) {
        trackMuted = tr.mute;
        hasNotes = tr.hasNotes;
        break;
      }
    }

    for (int i = 0; i < stepCount; ++i) {
      int sb = spans[i].startBar;
      int eb = sb + spans[i].bars;
      if (eb <= winStartBar || sb >= winStartBar + barsAcross) continue;
      int visS = std::max(sb, winStartBar);
      int visE = std::min(eb, winStartBar + barsAcross);
      int x0 = gx + ((visS - winStartBar) * gw) / barsAcross + 1;
      int x1 = gx + ((visE - winStartBar) * gw) / barsAcross - 1;
      int bw = x1 - x0;
      if (bw < 4) continue;
      if (!hasNotes) continue;

      bool cellMuted = trackMuted ||
                       (std::find(st.steps[i].cellMutes.begin(), st.steps[i].cellMutes.end(), tid) !=
                        st.steps[i].cellMutes.end());
      if (cellMuted) {
        fillRect(rgbaOut, x0, y + 1, bw, 13, {22, 24, 30, 255});
        strokeRect(rgbaOut, x0, y + 1, bw, 13, {105, 110, 122, 255});
      } else {
        fillRect(rgbaOut, x0, y + 1, bw, 13, rowCol);
      }

      char sbuf[8];
      std::snprintf(sbuf, sizeof(sbuf), "S%02d", st.steps[i].sequence);
      if (bw >= 18) drawText(rgbaOut, x0 + 3, y + 5, sbuf, cellMuted ? muted : white, 1);
      // Mini activity ticks
      for (int tx = x0 + 20; tx < x1 - 3; tx += 4) {
        fillRect(rgbaOut, tx, y + 6, 1, 3, cellMuted ? muted : white);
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
}

std::string serializeOverlayState(const SongOverlayState& st) {
  std::ostringstream os;
  os << "open=" << (st.open ? 1 : 0) << "\n"
     << "viewMode=" << st.viewMode << "\n"
     << "selectedStepIdx=" << st.selectedStepIdx << "\n"
     << "selectedTrack=" << st.selectedTrack << "\n"
     << "scrollTrack=" << st.scrollTrack << "\n"
     << "barsAcross=" << st.barsAcross << "\n"
     << "loopEnabled=" << (st.loopEnabled ? 1 : 0) << "\n"
     << "braceStartStep=" << st.braceStartStep << "\n"
     << "braceSteps=" << st.braceSteps << "\n"
     << "playheadPos=" << st.playheadPos << "\n"
     << "totalBars=" << st.totalBars << "\n"
     << "editField=" << st.editField << "\n";
  for (const auto& sp : st.steps) {
    os << "step=" << sp.id << "|" << sp.sequence << "|" << sp.bars << "|"
       << sp.repeats << "|" << sp.tempoBpm << "|" << sp.name << "|";
    for (size_t i = 0; i < sp.cellMutes.size(); ++i) {
      if (i > 0) os << ",";
      os << sp.cellMutes[i];
    }
    os << "\n";
  }
  for (const auto& tr : st.tracks) {
    os << "track=" << tr.id << "|" << (tr.mute ? 1 : 0) << "|"
       << (tr.solo ? 1 : 0) << "|" << (tr.hasNotes ? 1 : 0) << "|" << tr.name << "\n";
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
    else if (k == "loopEnabled") next.loopEnabled = (std::atoi(v.c_str()) != 0);
    else if (k == "braceStartStep") next.braceStartStep = std::atoi(v.c_str());
    else if (k == "braceSteps") next.braceSteps = std::atoi(v.c_str());
    else if (k == "playheadPos") next.playheadPos = std::atof(v.c_str());
    else if (k == "totalBars") next.totalBars = std::atoi(v.c_str());
    else if (k == "editField") next.editField = std::atoi(v.c_str());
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

void writeDisplayStatus(const DisplayBlitResult& res) {
  std::ostringstream os;
  os << "time=" << utcTimestamp() << "\n"
     << "ok=" << (res.ok ? "yes" : "no") << "\n"
     << "tried=" << res.tried << "\n"
     << "errno=" << res.errNo << "\n"
     << "error=" << res.error << "\n"
     << "stockLcdVisible=" << (res.stockLcdVisible ? "yes" : "no") << "\n"
     << "buttonsWorking=" << (res.buttonsWorking ? "yes" : "no") << "\n";
  const std::string body = os.str();

  const char* statusEnv = std::getenv("WINGMAN_DISPLAY_STATUS_PATH");
  std::string statusPath = (statusEnv && *statusEnv) ? statusEnv : "/tmp/wingman-display-status";
  if (std::ofstream ofs(statusPath, std::ios::trunc); ofs.is_open()) {
    ofs << body;
  }

  const char* probeEnv = std::getenv("WINGMAN_DISPLAY_PROBE_PATH");
  if (probeEnv && *probeEnv) {
    if (std::ofstream pfs(probeEnv, std::ios::app); pfs.is_open()) {
      pfs << "--- overlay-attempt ---\n" << body;
    }
  } else if (const char* modDir = std::getenv("WINGMAN_MOD_DIR"); modDir && *modDir) {
    std::string p = std::string(modDir) + "/display-probe.txt";
    if (std::ofstream pfs(p, std::ios::app); pfs.is_open()) {
      pfs << "--- overlay-attempt ---\n" << body;
    }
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

using DrmGetResFn = WqDrmRes* (*)(int);
using DrmFreeResFn = void (*)(WqDrmRes*);
using DrmGetConnFn = WqDrmConnector* (*)(int, uint32_t);
using DrmFreeConnFn = void (*)(WqDrmConnector*);
using DrmGetEncFn = WqDrmEncoder* (*)(int, uint32_t);
using DrmFreeEncFn = void (*)(WqDrmEncoder*);
using DrmAddFbFn = int (*)(int, uint32_t, uint32_t, uint8_t, uint8_t, uint32_t, uint32_t, uint32_t*);
using DrmRmFbFn = int (*)(int, uint32_t);
using DrmSetCrtcFn = int (*)(int, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t*, int, WqDrmModeInfo*);

bool tryBlitDrm(const uint8_t* rgba, const char* drmPath, DisplayBlitResult& res) {
  res.tried = drmPath;
  int fd = ::open(drmPath, O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    res.errNo = errno;
    res.error = std::string("open failed: ") + std::strerror(errno);
    return false;
  }
  void* lib = ::dlopen("libdrm.so.2", RTLD_LAZY);
  if (!lib) {
    const char* dlerr = ::dlerror();
    res.errNo = 0;
    res.error = std::string("dlopen libdrm.so.2 failed: ") + (dlerr ? dlerr : "unknown");
    ::close(fd);
    return false;
  }
  auto getRes = reinterpret_cast<DrmGetResFn>(::dlsym(lib, "drmModeGetResources"));
  auto freeRes = reinterpret_cast<DrmFreeResFn>(::dlsym(lib, "drmModeFreeResources"));
  auto getConn = reinterpret_cast<DrmGetConnFn>(::dlsym(lib, "drmModeGetConnector"));
  auto freeConn = reinterpret_cast<DrmFreeConnFn>(::dlsym(lib, "drmModeFreeConnector"));
  auto getEnc = reinterpret_cast<DrmGetEncFn>(::dlsym(lib, "drmModeGetEncoder"));
  auto freeEnc = reinterpret_cast<DrmFreeEncFn>(::dlsym(lib, "drmModeFreeEncoder"));
  auto addFb = reinterpret_cast<DrmAddFbFn>(::dlsym(lib, "drmModeAddFB"));
  auto rmFb = reinterpret_cast<DrmRmFbFn>(::dlsym(lib, "drmModeRmFB"));
  auto setCrtc = reinterpret_cast<DrmSetCrtcFn>(::dlsym(lib, "drmModeSetCrtc"));
  if (!getRes || !freeRes || !getConn || !freeConn || !getEnc || !freeEnc || !addFb || !rmFb || !setCrtc) {
    res.error = "libdrm.so.2 missing required drmMode symbols";
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
  WqDrmRes* dr = getRes(fd);
  if (!dr) {
    res.errNo = errno;
    res.error = std::string("drmModeGetResources failed: ") + std::strerror(errno);
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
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
    freeRes(dr);
    ::dlclose(lib);
    ::close(fd);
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

  if (crtcId == 0 || mode.hdisplay == 0 || mode.vdisplay == 0) {
    res.error = "invalid DRM CRTC or display mode";
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
  WqDrmModeCreateDumb creq{};
  creq.width = mode.hdisplay;
  creq.height = mode.vdisplay;
  creq.bpp = 32;
  if (::ioctl(fd, kDrmIoctlCreateDumb, &creq) < 0) {
    res.errNo = errno;
    res.error = std::string("DRM_IOCTL_MODE_CREATE_DUMB failed: ") + std::strerror(errno);
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
  uint32_t fbId = 0;
  if (addFb(fd, creq.width, creq.height, 24, 32, creq.pitch, creq.handle, &fbId) != 0) {
    res.errNo = errno;
    res.error = std::string("drmModeAddFB failed: ") + std::strerror(errno);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
  WqDrmModeMapDumb mreq{};
  mreq.handle = creq.handle;
  if (::ioctl(fd, kDrmIoctlMapDumb, &mreq) < 0) {
    res.errNo = errno;
    res.error = std::string("DRM_IOCTL_MODE_MAP_DUMB failed: ") + std::strerror(errno);
    rmFb(fd, fbId);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
  void* mem = ::mmap(nullptr, creq.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, static_cast<off_t>(mreq.offset));
  if (mem == MAP_FAILED) {
    res.errNo = errno;
    res.error = std::string("DRM dumb mmap failed: ") + std::strerror(errno);
    rmFb(fd, fbId);
    WqDrmModeDestroyDumb dreq{creq.handle};
    ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
    ::dlclose(lib);
    ::close(fd);
    return false;
  }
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
  ::munmap(mem, creq.size);
  rmFb(fd, fbId);
  WqDrmModeDestroyDumb dreq{creq.handle};
  ::ioctl(fd, kDrmIoctlDestroyDumb, &dreq);
  ::dlclose(lib);
  ::close(fd);
  if (sc != 0) {
    res.errNo = scErr;
    res.error = std::string("drmModeSetCrtc failed: ") + std::strerror(scErr);
    return false;
  }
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
    writeDisplayStatus(res);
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

}  // namespace wingman::overlay
