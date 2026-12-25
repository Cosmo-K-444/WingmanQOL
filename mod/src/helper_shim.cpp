// LD_PRELOAD entry for the WingmanQOL helper. Skeleton rules:
//   1. Pass-through: every intercepted call forwards to the real
//      libc function unchanged unless synthetic bytes are queued
//      for the tracked control-surface fd.
//   2. Tracking: only fds opened on the control-surface device
//      are candidates. The surface is found BY NAME ("Control
//      Surface" in /proc/asound/cards), never by assumed card
//      number: numbers flip between boots (13 Dec 2026: surface
//      was card 1, External MIDI card 0, and a hard-coded
//      midiC0D0 captured nothing). WINGMAN_HELPER_SURFACE_PATH
//      may pin an exact path (tests, supervisor-resolved); the
//      value "auto" (or unset) resolves by name at open time.
//      Everything else is untouched.
//   3. Injection is off unless helper gates pass (see helper.hpp):
//      fingerprint + enable flag + measured ID + fresh heartbeat.
//      Synthetic surface control (0.10.0): the companion service
//      writes a trigger file ("surface <seq> button <key> [shift]",
//      "surface <seq> cc <key> <0-127>", "surface <seq> encoder
//      <steps>", legacy "b2 <seq>"); a fresh (under 3 s) unseen
//      trigger is the heartbeat and queues one pretend action.
//      Stale or repeated triggers are ignored. Poll calls check
//      the trigger in capped slices so stock never blocks on us.
//   4. Never throw, never block stock: any doubt = real call.
//   5. Capture (0.7.0): surface read/write bytes are logged hex
//      and passed through byte-for-byte unchanged. Logging uses
//      the real open/write, is size-capped, and any log failure
//      silently stops logging; stock I/O is never affected.
//   6. Ask-once (0.3.18): only this relaunched stock process
//      (the one the supervisor launched with the preload) is
//      told the exact card-root autorun.sh does not exist:
//      open/stat/access-family calls for that one path answer
//      ENOENT, so stock does not ask the autorun question a
//      second time. The file is never renamed, hidden, moved
//      or touched; the boot stock process has no preload and
//      still asks first, and after a crash/improper shutdown
//      the next boot asks again. Fast path: any path whose
//      basename is not exactly "autorun.sh" forwards untouched.
//      Gated by env flag + fingerprint + known card root
//      (helper.hpp askOnceArmed); any doubt = real call.
//   7. Surface telemetry (observation only): surface bytes are
//      observed (never altered/delayed/swallowed) and published
//      to the wingman state files (bank letter, surface snapshot,
//      committed popup). The bank-letter LED truth drives the
//      pad-bank indicator; a stale/missing surface fails the
//      watchdog so held controls release on disconnect.
#define _GNU_SOURCE
#include "wingman/helper.hpp"
#include "wingman/song_overlay.hpp"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <set>
#include <map>
#include <string>
#include <vector>
#if defined(__linux__)
#include <linux/input.h>
#endif

namespace {
using ReadFn = ssize_t (*)(int, void*, size_t);
using WriteFn = ssize_t (*)(int, const void*, size_t);
using PollFn = int (*)(struct pollfd*, nfds_t, int);
using PpollFn = int (*)(struct pollfd*, nfds_t, const struct timespec*,
                        const sigset_t*);
using OpenFn = int (*)(const char*, int, ...);
using OpenatFn = int (*)(int, const char*, int, ...);
using CloseFn = int (*)(int);

std::mutex g_mu;
std::set<int> g_surfaceFds;
std::mutex g_evdevMu;
std::set<int> g_evdevFds;
std::atomic<bool> g_evdevHookSeen{false};
wingman::helper::Helper* g_helper = nullptr;
thread_local bool g_inHook = false;

template <typename T>
T realFn(const char* name) {
  return reinterpret_cast<T>(dlsym(RTLD_NEXT, name));
}
// Card numbers whose /proc/asound/cards line names the panel
// "Control Surface". Read with the real open/read/close so the
// hooks never recurse. Empty on any failure: fail closed, log
// nothing, rather than watch the wrong device (External MIDI).
std::set<int> controlSurfaceCards() {
  std::set<int> cards;
  const char* cardsPath = getenv("WINGMAN_HELPER_ASOUND_CARDS");
  if (!cardsPath || !*cardsPath) cardsPath = "/proc/asound/cards";
  auto realOpen = realFn<OpenFn>("open");
  auto realRead = realFn<ReadFn>("read");
  auto realClose = realFn<CloseFn>("close");
  int fd = realOpen(cardsPath, O_RDONLY);
  if (fd < 0) return cards;
  std::string text;
  char buf[1024];
  ssize_t n;
  while ((n = realRead(fd, buf, sizeof(buf))) > 0)
    text.append(buf, static_cast<size_t>(n));
  realClose(fd);
  size_t pos = 0;
  while (pos < text.size()) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string::npos) eol = text.size();
    std::string line = text.substr(pos, eol - pos);
    if (line.find("Control Surface") != std::string::npos) {
      const char* p = line.c_str();
      while (*p == ' ' || *p == '\t') ++p;
      if (*p >= '0' && *p <= '9') cards.insert(atoi(p));
    }
    pos = eol + 1;
  }
  return cards;
}
// True when path is the raw MIDI device of a Control Surface
// card: <dev-prefix>/midiC<card>D<device>. The prefix defaults
// to /dev/snd; WINGMAN_HELPER_SURFACE_DEV_PREFIX overrides it
// for host tests with a fake device tree.
bool isSurfacePath(const char* path) {
  if (!path) return false;
  const char* pinned = getenv("WINGMAN_HELPER_SURFACE_PATH");
  if (pinned && *pinned && strcmp(pinned, "auto") != 0)
    return strcmp(pinned, path) == 0;
  const char* prefix = getenv("WINGMAN_HELPER_SURFACE_DEV_PREFIX");
  std::string want = (prefix && *prefix) ? prefix : "/dev/snd";
  want += "/midiC";
  std::string p(path);
  if (p.compare(0, want.size(), want) != 0) return false;
  size_t i = want.size();
  if (i >= p.size() || p[i] < '0' || p[i] > '9') return false;
  int card = 0;
  while (i < p.size() && p[i] >= '0' && p[i] <= '9')
    card = card * 10 + (p[i++] - '0');
  if (i >= p.size() || p[i] != 'D') return false;
  ++i;
  if (i >= p.size() || p[i] < '0' || p[i] > '9') return false;
  while (i < p.size() && p[i] >= '0' && p[i] <= '9') ++i;
  if (i != p.size()) return false;
  return controlSurfaceCards().count(card) != 0;
}
bool isSurface(int fd) {
  std::lock_guard<std::mutex> lock(g_mu);
  return g_surfaceFds.count(fd) != 0;
}
wingman::helper::Helper& helper() {
  std::lock_guard<std::mutex> lock(g_mu);
  if (!g_helper)
    g_helper = new wingman::helper::Helper(wingman::helper::configFromEnv());
  return *g_helper;
}
int64_t nowMs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
int64_t nowNs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}
// Trigger queue state (0.3.25): append-only lines, consumed once
// in order. Rapid confirmation markers can no longer overwrite
// each other in a single-slot file before the helper polls.
void plainLog(const std::string& msg);
void logPowerTag(const std::string& tag);
std::mutex g_powerMu;
std::mutex g_overlayIoMu;
std::mutex g_overlayCmdMu;
std::mutex g_overlayCvMu;
std::condition_variable g_overlayCv;
std::atomic<bool> g_overlayWatcherStarted{false};
uint64_t g_overlaySessionGen = 0;
std::string g_lastRenderedOverlayText;
bool g_overlaySawOpenInSession = false;
void appendOverlayCommands(const std::vector<std::string>& cmds);
void restoreOverlayDisplayLocked(const char* reason);
void ensureOverlayWatcherStarted();
bool refreshOverlayDisplayLocked(uint64_t expectedGen, bool forceRedraw, std::string* errOut);
void notifyOverlayWatcher();
int64_t g_lastTriggerSeq = 0;
off_t g_triggerOffset = 0;
bool g_triggerOffsetKnown = false;
void checkTrigger() {
  try {
    auto& h = helper();
    const std::string& path = h.config().triggerPath;
    if (path.empty()) return;
    auto realOpen = realFn<OpenFn>("open");
    auto realRead = realFn<ReadFn>("read");
    auto realClose = realFn<CloseFn>("close");
    int fd = realOpen(path.c_str(), O_RDONLY);
    if (fd < 0) return;
    struct stat st;
    if (fstat(fd, &st) != 0) { realClose(fd); return; }
    if (!g_triggerOffsetKnown || st.st_size < g_triggerOffset) {
      // First sight or truncation/rotation: scan from start, but
      // per-line sequence timestamps below reject stale replay.
      g_triggerOffset = 0;
      g_triggerOffsetKnown = true;
    }
    if (st.st_size == g_triggerOffset) { realClose(fd); return; }
    if (lseek(fd, g_triggerOffset, SEEK_SET) < 0) { realClose(fd); return; }
    std::string text;
    char buf[4096];
    ssize_t n;
    while ((n = realRead(fd, buf, sizeof(buf))) > 0) {
      text.append(buf, static_cast<size_t>(n));
      if (text.size() > 65536) break;
    }
    realClose(fd);
    size_t consumed = 0;
    while (true) {
      size_t nl = text.find('\n', consumed);
      if (nl == std::string::npos) break;  // partial line: retry later
      std::string line = text.substr(consumed, nl - consumed);
      consumed = nl + 1;
      std::vector<std::string> words;
      size_t pos = 0;
      while (pos < line.size()) {
        size_t sp = line.find_first_of(" \t\r", pos);
        if (sp == std::string::npos) sp = line.size();
        if (sp > pos) words.push_back(line.substr(pos, sp - pos));
        pos = sp + 1;
      }
      if (words.size() < 2) continue;
      int64_t seq = atoll(words[1].c_str());
      if (seq <= 0 || seq <= g_lastTriggerSeq) continue;
      g_lastTriggerSeq = seq;  // consume even when stale/refused
      struct timespec wall;
      clock_gettime(CLOCK_REALTIME, &wall);
      int64_t wallMs = wall.tv_sec * 1000 + wall.tv_nsec / 1000000;
      // Service queue seq is epoch-ms*1000+counter. Legacy/test
      // small seq values use file mtime freshness instead.
      int64_t ageMs = seq >= 1000000000000LL
          ? wallMs - seq / 1000
          : wallMs - (static_cast<int64_t>(st.st_mtime) * 1000);
      if (ageMs < -1000 || ageMs > h.config().heartbeatTimeoutMs) continue;
      int64_t now = nowMs();
      h.heartbeat(now);  // fresh trigger = companion heartbeat
      if (words[0] == "b2") {
        h.queueSyntheticB2(now, nowNs());
      } else if (words[0] == "surface" && words.size() >= 4 &&
                 words[2] == "button") {
        bool shift = words.size() >= 5 && words[4] == "shift";
        h.queueButton(words[3], shift, now, nowNs());
      } else if (words[0] == "surface" && words.size() >= 5 &&
                 words[2] == "cc") {
        h.queueControl(words[3], atoi(words[4].c_str()), now, nowNs());
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "double_stop") {
        h.queueDoubleStop(now, nowNs());
      } else if (words[0] == "surface" && words.size() >= 4 &&
                 words[2] == "encoder") {
        h.queueEncoder(atoi(words[3].c_str()), now, nowNs());
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "shift_down") {
        auto r = h.queueShiftDown(now, nowNs());
        plainLog(std::string("shift-down ") +
                 (r.applied ? "queued" : "refused: " + r.reason));
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "shift_up") {
        auto r = h.queueShiftUp(now, nowNs());
        plainLog("shift-up " + r.reason);
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "shift_heartbeat") {
        h.queueShiftHeartbeat(now);  // lease renew, no log spam
      } else if (words[0]=="surface" && words.size()>=3 && words[2]=="pad_bank_down") {
        auto r=h.queuePadBankDown(now,nowNs()); plainLog(std::string("pad-bank-down ")+(r.applied?"queued":"refused: "+r.reason));
      } else if (words[0]=="surface" && words.size()>=3 && words[2]=="pad_bank_up") {
        auto r=h.queuePadBankUp(now,nowNs()); plainLog("pad-bank-up "+r.reason);
      } else if (words[0]=="surface" && words.size()>=3 && words[2]=="pad_bank_heartbeat") {
        h.queuePadBankHeartbeat(now);
      } else if (words[0] == "surface" && words.size() >= 4 &&
                 words[2] == "capture_marker") {
        // 0.3.24 PAD BANK measurement: marker only, no injection.
        // Label is service-fixed (pad_bank); log it so the physical
        // press that follows is identifiable in the capture log.
        plainLog("capture-marker " + words[3] +
                 " (press/release the physical control once now)");
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "overlay_open") {
        // Item 14: allow Companion Song Arrange to open device Arrange overlay
        // and send explicit ack (or overlay_error) back to service.
        std::string reason = words.size() >= 4 ? words[3] : "companion";
        uint64_t sessionGen = 0;
        {
          std::lock_guard<std::mutex> lock(g_powerMu);
          h.setSongOverlayOpen(true);
          h.setPowerShutdownPromptPending(false);
          ++g_overlaySessionGen;
          sessionGen = g_overlaySessionGen;
        }
        ensureOverlayWatcherStarted();
        std::string dispErr;
        bool blitOk = false;
        {
          std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
          g_lastRenderedOverlayText.clear();
          g_overlaySawOpenInSession = false;
          blitOk = refreshOverlayDisplayLocked(sessionGen, true, &dispErr);
        }
        if (blitOk) {
          appendOverlayCommands({"overlay_open " + reason});
          plainLog("overlay open reason=" + reason + " ack=ok");
          notifyOverlayWatcher();
        } else {
          {
            std::lock_guard<std::mutex> lock(g_powerMu);
            h.setSongOverlayOpen(false);
            ++g_overlaySessionGen;
          }
          {
            std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
            restoreOverlayDisplayLocked("display-error");
          }
          appendOverlayCommands({"overlay_error " + dispErr});
          plainLog("overlay open reason=" + reason + " failed: " + dispErr);
          notifyOverlayWatcher();
        }
      } else if (words[0] == "surface" && words.size() >= 3 &&
                 words[2] == "overlay_exit") {
        std::string reason = words.size() >= 4 ? words[3] : "follow";
        {
          std::lock_guard<std::mutex> lock(g_powerMu);
          h.setSongOverlayOpen(false);
          h.setPowerShutdownPromptPending(false);
          ++g_overlaySessionGen;
        }
        {
          std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
          restoreOverlayDisplayLocked(reason.c_str());
        }
        plainLog("overlay exit reason=" + reason + " suppression=off");
      } else if (words[0] == "surface" && words.size() >= 4 &&
                 words[2] == "mute_tracks") {
        // 0.3.70 Item 1: support atomic multi-bank payloads
        // ("mute_tracks A 9,10;B 1") and legacy single-bank ("mute_tracks A 3").
        std::string tail;
        for (size_t wi = 3; wi < words.size(); ++wi) {
          if (wi > 3) tail += " ";
          tail += words[wi];
        }
        std::vector<std::string> segments;
        std::string seg;
        for (char c : tail + ";") {
          if (c == ';') { if (!seg.empty()) segments.push_back(seg); seg.clear(); }
          else seg += c;
        }
        for (const std::string& rawSeg : segments) {
          std::istringstream ss(rawSeg);
          std::string tok1, tok2;
          ss >> tok1 >> tok2;
          char bankLetter = 0;
          std::string padsArg = tok1;
          if (tok1.size() == 1 && tok1[0] >= 'A' && tok1[0] <= 'H' && !tok2.empty()) {
            bankLetter = tok1[0];
            padsArg = tok2;
          }
          std::vector<int> pads; std::string cur;
          for (char c : padsArg + ",") {
            if (c == ',') { if (!cur.empty()) pads.push_back(atoi(cur.c_str())); cur.clear(); }
            else cur += c;
          }
          if (pads.empty()) continue;
          auto r = h.queueMuteTracks(pads, now, nowNs(), bankLetter);
          plainLog(std::string("mute-tracks ") +
                   (bankLetter ? (std::string(1, bankLetter) + " ") : "") +
                   padsArg + " " +
                   (r.applied ? "queued" : "refused: " + r.reason));
        }
      } else if (words[0] == "surface" && words.size() >= 5 &&
                 words[2] == "pad") {
        auto r = h.queuePad(atoi(words[3].c_str()),
                            atoi(words[4].c_str()), now, nowNs());
        plainLog(std::string("pad ") + words[3] + " " +
                 (r.applied ? "queued" : "refused: " + r.reason));
      }
    }
    g_triggerOffset += static_cast<off_t>(consumed);
  } catch (...) {}
}
// Advance helper time and look for a trigger. Returns true when
// synthetic bytes are queued for the surface read path.
bool syntheticArmed() {
  try {
    const auto& c = helper().config();
    return c.enabled && (c.syntheticSurface || c.syntheticB2) &&
           !c.triggerPath.empty();
  } catch (...) {
    return false;
  }
}
bool syntheticReady() {
  try {
    checkTrigger();
    auto& h = helper();
    bool shiftWas = h.shiftHeld(); bool bankWas=h.padBankHeld();
    h.tick(nowMs(), nowNs());
    if(bankWas && !h.padBankHeld() && h.padBankWatchdogReleased()) plainLog("pad-bank watchdog released PAD BANK (lease/heartbeat expiry; disconnect safety)");
    if (shiftWas && !h.shiftHeld() && h.shiftWatchdogReleased())
      plainLog("shift watchdog released SHIFT (lease/heartbeat "
               "expiry; disconnect safety)");
    return h.hasQueued();
  } catch (...) {
    return false;
  }
}
// Capture log state. Separate mutex from g_mu so logging never
// contends with fd tracking. Log fd opened once via the real
// open; writes via the real write. Capped: after captureMaxBytes
// a single truncated marker is written and logging stops.
std::mutex g_captureMu;
int g_captureFd = -1;
size_t g_captureWritten = 0;
bool g_captureStopped = false;
// Caller holds g_captureMu. Opens the capture log once via the
// real open; false when capture is off or the log is unusable.
bool openCaptureLocked(const wingman::helper::Config& cfg,
                       bool force = false) {
  if (!cfg.capture || cfg.captureLogPath.empty()) return false;
  if (g_captureStopped && !force) return false;
  if (g_captureFd < 0) {
    auto realOpen = realFn<OpenFn>("open");
    g_captureFd = realOpen(cfg.captureLogPath.c_str(),
                           O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (g_captureFd < 0) { g_captureStopped = true; return false; }
    struct stat st;
    if (fstat(g_captureFd, &st) == 0 && st.st_size > 0)
      g_captureWritten = static_cast<size_t>(st.st_size);
  }
  return true;
}
// Plain diagnostic line in the capture log (ask-once hides,
// pad-bank telemetry): readable on the card without hex
// decoding, same size cap as capture lines.
void plainLog(const std::string& msg) {
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    std::lock_guard<std::mutex> lock(g_captureMu);
    if (!openCaptureLocked(cfg)) return;
    char head[64];
    std::snprintf(head, sizeof(head), "t=%lld dir=wingman msg=",
                  static_cast<long long>(nowMs()));
    std::string line = std::string(head) + msg + "\n";
    if (g_captureWritten + line.size() > cfg.captureMaxBytes) {
      g_captureStopped = true;
      return;
    }
    auto realWrite = realFn<WriteFn>("write");
    size_t off = 0;
    while (off < line.size()) {
      ssize_t n = realWrite(g_captureFd, line.data() + off,
                            line.size() - off);
      if (n <= 0) { g_captureStopped = true; return; }
      off += static_cast<size_t>(n);
    }
    g_captureWritten += line.size();
  } catch (...) {
    g_captureStopped = true;
  }
}
void captureLog(const char* dir, int fd, const uint8_t* data, size_t len) {
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    std::lock_guard<std::mutex> lock(g_captureMu);
    if (!openCaptureLocked(cfg)) return;
    std::string line =
        wingman::helper::formatCaptureLine(nowMs(), dir, fd, data, len);
    if (g_captureWritten + line.size() > cfg.captureMaxBytes) {
      const char* marker = "t=0 dir=truncated fd=-1 len=0 hex=\n";
      auto realWrite = realFn<WriteFn>("write");
      realWrite(g_captureFd, marker, strlen(marker));
      g_captureStopped = true;
      return;
    }
    auto realWrite = realFn<WriteFn>("write");
    size_t off = 0;
    while (off < line.size()) {
      ssize_t n = realWrite(g_captureFd, line.data() + off,
                            line.size() - off);
      if (n <= 0) { g_captureStopped = true; return; }
      off += static_cast<size_t>(n);
    }
    g_captureWritten += line.size();
  } catch (...) {
    g_captureStopped = true;
  }
}
void trackSurface(int fd, const char* path) {
  try {
    if (fd >= 0 && isSurfacePath(path)) {
      {
        std::lock_guard<std::mutex> lock(g_mu);
        g_surfaceFds.insert(fd);
      }
      captureLog("open", fd, nullptr, 0);
    }
  } catch (...) {}
}

// ---- Ask-once (0.3.18) ----
// Base directory for a possibly-relative path: cwd for plain
// calls / AT_FDCWD, the dirfd's own path for *at calls.
std::string baseDirFor(int dirfd) {
  char buf[PATH_MAX];
  if (dirfd == AT_FDCWD) {
    return getcwd(buf, sizeof(buf)) ? buf : "";
  }
  char linkPath[64];
  std::snprintf(linkPath, sizeof(linkPath), "/proc/self/fd/%d", dirfd);
  ssize_t n = readlink(linkPath, buf, sizeof(buf) - 1);
  if (n <= 0) return "";
  buf[n] = '\0';
  return buf;
}
// True only when this exact call targets <card-root>/autorun.sh
// and ask-once is armed. Lexical match first; canonical parent
// match second, so a symlinked mount spelling of the card root
// is still recognised -- and only that directory, never a
// same-named file elsewhere. The file is never touched.
bool askOnceHide(const char* path, int dirfd) {
  if (g_inHook || !path) return false;
  // Fast path: basename must be exactly autorun.sh.
  const char* slash = strrchr(path, '/');
  const char* base = slash ? slash + 1 : path;
  if (strcmp(base, "autorun.sh") != 0) return false;
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    if (!wingman::helper::askOnceArmed(cfg)) return false;
    int savedErrno = errno;
    std::string joined = path;
    if (joined.empty() || joined[0] != '/') {
      std::string baseDir = baseDirFor(dirfd);
      if (baseDir.empty()) { errno = savedErrno; return false; }
      joined = baseDir + "/" + joined;
    }
    bool hide = wingman::helper::isCardRootAutorunPath(
        joined, "", cfg.cardRoot);
    if (!hide) {
      g_inHook = true;
      static const std::string canonRoot = [] {
        char buf[PATH_MAX];
        const char* root = getenv("WINGMAN_CARD_ROOT");
        if (root && realpath(root, buf)) return std::string(buf);
        return std::string();
      }();
      std::string parent =
          wingman::helper::pathDirname(joined);
      char buf[PATH_MAX];
      if (!canonRoot.empty() && realpath(parent.c_str(), buf) &&
          canonRoot == buf)
        hide = true;
      g_inHook = false;
    }
    errno = savedErrno;
    if (hide) {
      static int logged = 0;
      if (logged < 20) {
        ++logged;
        plainLog("ask-once: hid card-root autorun.sh existence "
                 "from relaunched stock (file untouched) path=" +
                 joined);
      }
    }
    return hide;
  } catch (...) {
    g_inHook = false;
    return false;
  }
}

// ---- Helper popup-read opt-in route (0.3.31) ----
// Read-only committed-popup following, claimed popups only.
// DEFAULT OFF in the supervisor until hardware proof passes:
// the 0.3.28 armed route crashed stock at startup twice
// (plain-stock fallback, double prompt) and the
// popup_read=false isolation boot was clean, isolating this
// patch/capture route as the cause; the exact faulting
// instruction is unknown. One call-site redirect at a
// start-up call captures the stock screen-state object
// pointer; the trampoline restores every argument register
// and calls the original target with unchanged arguments,
// so stock behaviour is identical. A helper thread then
// polls the committed popup identity read-only and
// publishes claimed names (or unknown) to the state file
// the service already reads. Every gate fails closed:
// fingerprint, expected instruction word, pointer and field
// sanity. 0.3.29 hardening (safe reads, executable patch
// window, bti c pads) did not fix the crash: the proof
// boot still faulted twice (rc=135 vs 0.3.28 rc=139).
// 0.3.31 removes the two trampoline hazards left: (1) no
// indirect branch into stock -- exit is through a veneer
// that direct-branches to the original target, so a
// BTI-enforced stock entry is never an indirect target;
// (2) no stack shift -- SP and x30 are restored exactly
// and the trampoline tail-exits, preserving any stack-
// passed argument offsets. Safe reads and the executable
// patch window from 0.3.29 are kept.
// Any failure leaves stock untouched (or the original word
// restored) and popup state unknown. No stock function is
// called by the poll thread; nothing is written to stock
// memory after the one redirect word.
std::atomic<uintptr_t> g_popupObject{0};
std::atomic<bool> g_popupRouteLive{false};

void publishPopupState(const char* name) {
  try {
    const char* env = getenv("WINGMAN_POPUP_STATE_PATH");
    std::string path =
        (env && *env) ? env : "/tmp/wingman-committed-popup";
    std::string tmp = path + ".tmp";
    struct timespec wall;
    clock_gettime(CLOCK_REALTIME, &wall);
    int64_t epochMs =
        wall.tv_sec * 1000 + wall.tv_nsec / 1000000;
    char line[128];
    int len = std::snprintf(line, sizeof(line),
                            "%lld %s helper-committed-popup\n",
                            static_cast<long long>(epochMs), name);
    auto realOpen = realFn<OpenFn>("open");
    auto realWrite = realFn<WriteFn>("write");
    auto realClose = realFn<CloseFn>("close");
    int fd = realOpen(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t off = 0;
    while (off < static_cast<size_t>(len)) {
      ssize_t n = realWrite(fd, line + off, len - off);
      if (n <= 0) break;
      off += static_cast<size_t>(n);
    }
    realClose(fd);
    if (off == static_cast<size_t>(len))
      rename(tmp.c_str(), path.c_str());
  } catch (...) {}
}

void publishScreenState(const char* claimedPopup,
                        const std::string& rawPopup,
                        uint32_t popupId,
                        const char* modeName,
                        uint32_t modeId,
                        const char* modePage,
                        const char* overlayName,
                        uint32_t overlayId) {
  try {
    const char* env = getenv("WINGMAN_SCREEN_STATE_PATH");
    std::string path =
        (env && *env) ? env : "/tmp/wingman-screen-state";
    std::string tmp = path + ".tmp";
    struct timespec wall;
    clock_gettime(CLOCK_REALTIME, &wall);
    int64_t epochMs =
        wall.tv_sec * 1000 + wall.tv_nsec / 1000000;
    char body[512];
    int len = std::snprintf(
        body, sizeof(body),
        "ts=%lld\n"
        "source=helper-screen-state\n"
        "claimedPopup=%s\n"
        "rawPopup=%s\n"
        "popupId=0x%04x\n"
        "mode=%s\n"
        "modeId=0x%04x\n"
        "modePage=%s\n"
        "overlay=%s\n"
        "overlayId=%u\n",
        static_cast<long long>(epochMs),
        claimedPopup ? claimedPopup : "unknown",
        rawPopup.c_str(),
        popupId,
        modeName ? modeName : "unknown",
        modeId,
        (modePage && *modePage) ? modePage : "",
        overlayName ? overlayName : "unknown",
        overlayId);
    if (len <= 0 || len >= static_cast<int>(sizeof(body))) return;
    auto realOpen = realFn<OpenFn>("open");
    auto realWrite = realFn<WriteFn>("write");
    auto realClose = realFn<CloseFn>("close");
    int fd = realOpen(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t off = 0;
    while (off < static_cast<size_t>(len)) {
      ssize_t n = realWrite(fd, body + off, len - off);
      if (n <= 0) break;
      off += static_cast<size_t>(n);
    }
    realClose(fd);
    if (off == static_cast<size_t>(len))
      rename(tmp.c_str(), path.c_str());
  } catch (...) {}
}

// Safe read of this process's own memory (0.3.29):
// process_vm_readv reports an error for unmapped or
// unreadable ranges instead of raising SIGSEGV, so a stale
// captured pointer or a wrong load base degrades to
// fail-closed unknown, never a stock crash. Returns false
// on any short or failed read; callers must not fall back
// to a direct dereference.
bool popupSafeRead(uintptr_t addr, void* out, size_t len) {
  if (addr == 0 || !out || len == 0) return false;
  struct iovec local {out, len};
  struct iovec remote {reinterpret_cast<void*>(addr), len};
  ssize_t n = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
  return n == static_cast<ssize_t>(len);
}
template <typename T>
bool popupSafeReadValue(uintptr_t addr, T& out) {
  return popupSafeRead(addr, &out, sizeof(T));
}

#if defined(__aarch64__)
// Exit veneer address storage, set before the redirect word
// is written. The trampoline tail-exits through this pointer
// to the exit veneer, which direct-branches to stock.
extern "C" __attribute__((visibility("hidden"))) void* wingman_popup_exit_ptr = nullptr;
extern "C" __attribute__((visibility("hidden"))) void wingman_popup_record(void* object) {
  // Hook path: pointer store only. No allocation, no I/O, no
  // logging here; the poll thread validates and publishes.
  uintptr_t p = reinterpret_cast<uintptr_t>(object);
  if (p != 0 && (p & 0xf) == 0)
    g_popupObject.store(p, std::memory_order_release);
}
extern "C" __attribute__((visibility("hidden"))) void wingman_popup_trampoline();
// 0.3.31: bti c landing pad first (valid indirect-branch
// target; nop when BTI is not enforced). Record, restore
// every argument register, restore the frame so SP and x30
// are exactly as the caller left them, then tail-exit via
// the exit veneer. No indirect branch into stock and no
// stack shift at the moment stock resumes.
__asm__(
    ".text\n"
    ".globl wingman_popup_trampoline\n"
    ".hidden wingman_popup_trampoline\n"
    ".type wingman_popup_trampoline, %function\n"
    "wingman_popup_trampoline:\n"
    "  bti c\n"
    "  stp x29, x30, [sp, #-96]!\n"
    "  stp x0, x1, [sp, #16]\n"
    "  stp x2, x3, [sp, #32]\n"
    "  stp x4, x5, [sp, #48]\n"
    "  stp x6, x7, [sp, #64]\n"
    "  str x8, [sp, #80]\n"
    "  bl wingman_popup_record\n"
    "  ldr x8, [sp, #80]\n"
    "  ldp x6, x7, [sp, #64]\n"
    "  ldp x4, x5, [sp, #48]\n"
    "  ldp x2, x3, [sp, #32]\n"
    "  ldp x0, x1, [sp, #16]\n"
    "  ldp x29, x30, [sp], #96\n"
    "  adrp x16, :got:wingman_popup_exit_ptr\n"
    "  ldr x16, [x16, #:got_lo12:wingman_popup_exit_ptr]\n"
    "  ldr x16, [x16]\n"
    "  br x16\n"
    ".size wingman_popup_trampoline, .-wingman_popup_trampoline\n");

uintptr_t mainExecutableBase() {
  struct Ctx { uintptr_t base; };
  Ctx ctx{0};
  dl_iterate_phdr(
      [](struct dl_phdr_info* info, size_t, void* data) {
        auto* c = static_cast<Ctx*>(data);
        // Main executable: empty name (or its path, never a
        // .so). First such entry is the stock binary.
        if (!info->dlpi_name || info->dlpi_name[0] == '\0') {
          c->base = static_cast<uintptr_t>(info->dlpi_addr);
          return 1;
        }
        return 0;
      },
      &ctx);
  return ctx.base;
}

// Veneer near the site when the trampoline itself is out of
// BL range: bti c; ldr x16, literal; br x16; nop;
// .quad trampoline at +16 (helper.hpp kPopupVeneerWords).
// Returns 0 on any failure (feature disarms, stock untouched).
uintptr_t makePopupVeneer(uintptr_t site, uintptr_t target) {
  const long page = sysconf(_SC_PAGESIZE);
  if (page <= 0) return 0;
  for (int step = 0; step <= 7; ++step) {
    for (int sign = 0; sign < 2; ++sign) {
      if (step == 0 && sign == 1) continue;
      int64_t hint = static_cast<int64_t>(site) +
                     (sign ? -1 : 1) * step * (16LL << 20);
      if (hint < 0) continue;
      void* mem = mmap(reinterpret_cast<void*>(
                           static_cast<uintptr_t>(hint) &
                           ~static_cast<uintptr_t>(page - 1)),
                       static_cast<size_t>(page),
                       PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (mem == MAP_FAILED) continue;
      uintptr_t veneer = reinterpret_cast<uintptr_t>(mem);
      if (wingman::helper::blInstructionWord(site, veneer) == 0) {
        munmap(mem, static_cast<size_t>(page));
        continue;
      }
      auto* words = reinterpret_cast<uint32_t*>(mem);
      for (int i = 0; i < 4; ++i)
        words[i] = wingman::helper::kPopupVeneerWords[i];
      *reinterpret_cast<uint64_t*>(
          reinterpret_cast<char*>(mem) +
          wingman::helper::kPopupVeneerLiteralOffset) = target;
      __builtin___clear_cache(static_cast<char*>(mem),
                              static_cast<char*>(mem) + 24);
      if (mprotect(mem, static_cast<size_t>(page),
                   PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, static_cast<size_t>(page));
        continue;
      }
      return veneer;
    }
  }
  return 0;
}

// Exit veneer near the original target (0.3.31): bti c;
// b <target>. Allocated within direct-branch range of the
// target; the branch word is encoded from runtime addresses
// and verified before the page goes RX. Returns 0 on any
// failure (feature disarms, stock untouched).
uintptr_t makePopupExitVeneer(uintptr_t target) {
  const long page = sysconf(_SC_PAGESIZE);
  if (page <= 0) return 0;
  for (int step = 0; step <= 7; ++step) {
    for (int sign = 0; sign < 2; ++sign) {
      if (step == 0 && sign == 1) continue;
      int64_t hint = static_cast<int64_t>(target) +
                     (sign ? -1 : 1) * step * (16LL << 20);
      if (hint < 0) continue;
      void* mem = mmap(reinterpret_cast<void*>(
                           static_cast<uintptr_t>(hint) &
                           ~static_cast<uintptr_t>(page - 1)),
                       static_cast<size_t>(page),
                       PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
      if (mem == MAP_FAILED) continue;
      uintptr_t veneer = reinterpret_cast<uintptr_t>(mem);
      uint32_t branch = wingman::helper::bInstructionWord(
          veneer + 4, target);
      if (branch == 0) {
        munmap(mem, static_cast<size_t>(page));
        continue;
      }
      auto* words = reinterpret_cast<uint32_t*>(mem);
      words[0] = wingman::helper::kPopupExitVeneerBtiWord;
      words[1] = branch;
      __builtin___clear_cache(static_cast<char*>(mem),
                              static_cast<char*>(mem) + 8);
      if (mprotect(mem, static_cast<size_t>(page),
                   PROT_READ | PROT_EXEC) != 0) {
        munmap(mem, static_cast<size_t>(page));
        continue;
      }
      return veneer;
    }
  }
  return 0;
}

bool installPopupRedirect(uintptr_t base) {
  using namespace wingman::helper;
  uintptr_t site = base + kPopupCaptureSiteOffset;
  uintptr_t wrapper = base + kPopupWrapperOffset;
  auto* siteWord = reinterpret_cast<uint32_t*>(site);
  uint32_t seenWord = 0;
  if (!popupSafeReadValue(site, seenWord) ||
      seenWord != kPopupCaptureSiteWord) {
    plainLog("popup-read disarmed: capture site word mismatch "
             "(stock untouched, state unknown)");
    return false;
  }
  uintptr_t trampoline =
      reinterpret_cast<uintptr_t>(&wingman_popup_trampoline);
  uintptr_t dest = trampoline;
  uint32_t redirect = blInstructionWord(site, dest);
  if (redirect == 0) {
    dest = makePopupVeneer(site, trampoline);
    if (dest == 0) {
      plainLog("popup-read disarmed: veneer allocation failed "
               "(stock untouched, state unknown)");
      return false;
    }
    redirect = blInstructionWord(site, dest);
    if (redirect == 0) return false;
  }
  uintptr_t exitVeneer = makePopupExitVeneer(wrapper);
  if (exitVeneer == 0) {
    plainLog("popup-read disarmed: exit veneer allocation "
             "failed (stock untouched, state unknown)");
    return false;
  }
  wingman_popup_exit_ptr = reinterpret_cast<void*>(exitVeneer);
  const long page = sysconf(_SC_PAGESIZE);
  if (page <= 0) return false;
  uintptr_t pageBase = site & ~static_cast<uintptr_t>(page - 1);
  // 0.3.29: keep the page executable during the patch
  // window (RWX first, RW fallback) so a concurrent thread
  // executing this text page cannot fault on a non-exec
  // window; restore RX immediately after the one-word write.
  if (mprotect(reinterpret_cast<void*>(pageBase),
               static_cast<size_t>(page),
               PROT_READ | PROT_WRITE | PROT_EXEC) != 0 &&
      mprotect(reinterpret_cast<void*>(pageBase),
               static_cast<size_t>(page),
               PROT_READ | PROT_WRITE) != 0) {
    plainLog("popup-read disarmed: text page not writable "
             "(stock untouched, state unknown)");
    return false;
  }
  uint32_t original = seenWord;
  *siteWord = redirect;
  __builtin___clear_cache(reinterpret_cast<char*>(site),
                          reinterpret_cast<char*>(site) + 4);
  uint32_t verifyWord = 0;
  bool verified = popupSafeReadValue(site, verifyWord) &&
                  verifyWord == redirect;
  if (!verified ||
      mprotect(reinterpret_cast<void*>(pageBase),
               static_cast<size_t>(page),
               PROT_READ | PROT_EXEC) != 0) {
    // Restore the original word before giving up, best effort
    // while the page is still writable.
    *siteWord = original;
    __builtin___clear_cache(reinterpret_cast<char*>(site),
                            reinterpret_cast<char*>(site) + 4);
    mprotect(reinterpret_cast<void*>(pageBase),
             static_cast<size_t>(page), PROT_READ | PROT_EXEC);
    plainLog("popup-read disarmed: redirect verify or text "
             "page restore failed, original word restored "
             "(state unknown)");
    return false;
  }
  return true;
}
#endif  // __aarch64__

void popupPollThread() {
  using namespace wingman::helper;
  std::string lastPublished;
  std::string lastScreenKey;
  int64_t lastPublishMs = 0;
  int invalidStreak = 0;
  bool captureValidated = false;
  for (;;) {
    struct timespec pause {0, 150 * 1000 * 1000};
    nanosleep(&pause, nullptr);
    uintptr_t object = g_popupObject.load(std::memory_order_acquire);
    if (object == 0) continue;
    const char* name = "unknown";
    std::string rawPopupName = "unknown";
    const char* modeName = "unknown";
    const char* modePage = "";
    const char* overlayName = "unknown";
    bool sane = false;
    uint32_t popupId = 0;
    uint32_t modeId = 0;
    uint32_t overlayId = 0xffffffffu;
    uintptr_t regBegin = 0, regEnd = 0;
    sane = popupSafeReadValue(object + kPopupCommittedOffset,
                              popupId) &&
           popupSafeReadValue(object + kModeCommittedOffset,
                              modeId) &&
           popupSafeReadValue(object + kPopupRegistryOffset,
                              regBegin) &&
           popupSafeReadValue(
               object + kPopupRegistryOffset + sizeof(uintptr_t),
               regEnd) &&
           popupCaptureSane(object, popupId, modeId, regBegin,
                            regEnd);
    if (sane) {
      invalidStreak = 0;
      if (!captureValidated) {
        captureValidated = true;
        plainLog("popup-read capture validated (read-only poll "
                 "live, claimed popups only)");
      }
      name = mapPopupIdentity(popupId);
      rawPopupName = mapRawPopupIdentity(popupId);
      modeName = mapModeIdentity(modeId);
      modePage = mapModeToCompanionPage(modeId);
      uint32_t ov = 0;
      if (popupSafeReadValue(object + kOverlayCommittedOffset, ov)) {
        overlayId = ov;
        overlayName = mapOverlayIdentity(ov);
      }
    } else {
      // Out-of-range or inconsistent read: publish unknown,
      // and stop trusting the pointer after a short streak
      // (torn read tolerance) until a fresh capture.
      if (++invalidStreak >= 3) {
        g_popupObject.store(0, std::memory_order_release);
        captureValidated = false;
        invalidStreak = 0;
        plainLog("popup-read capture rejected: field sanity "
                 "failed (state unknown, fail-closed)");
      }
    }
    std::string screenKey =
        std::string(name) + "|" + rawPopupName + "|" + modeName + "|" +
        overlayName;
    int64_t now = nowMs();
    if (name != lastPublished || screenKey != lastScreenKey ||
        now - lastPublishMs >= 1000) {
      publishPopupState(name);
      publishScreenState(name, rawPopupName, popupId, modeName, modeId,
                         modePage, overlayName, overlayId);
      lastPublished = name;
      lastScreenKey = screenKey;
      lastPublishMs = now;
    }
  }
}

__attribute__((constructor)) void popupReadInit() {
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    if (!wingman::helper::popupReadArmed(cfg)) return;
#if defined(__aarch64__)
    uintptr_t base = mainExecutableBase();
    if (base == 0) {
      plainLog("popup-read disarmed: stock load base not found "
               "(stock untouched, state unknown)");
      return;
    }
    if (!installPopupRedirect(base)) return;
    g_popupRouteLive.store(true);
    try {
      std::thread(popupPollThread).detach();
    } catch (...) {
      plainLog("popup-read disarmed: poll thread failed to "
               "start (capture inert, state unknown)");
      return;
    }
    plainLog("popup-read opt-in armed: capture redirect "
             "installed, safe-read poll starting (claimed "
             "popups only, fail-closed unknown)");
#else
    plainLog("popup-read disarmed: non-ARM64 build (state unknown)");
#endif
  } catch (...) {}
}

// ---- Live surface snapshot telemetry ----
// Serialises surface state access (read/write threads).
std::mutex g_surfaceFlushMu;
int64_t g_lastSurfaceSeq = -1;
int64_t g_lastSurfaceFlushMs = 0;

void writeSurfaceSnapshot(const wingman::helper::SurfaceSnapshot& snap,
                          bool force) {
  try {
    int64_t now = nowMs();
    std::lock_guard<std::mutex> flushLock(g_surfaceFlushMu);
    if (snap.seq == 0 || snap.seq == g_lastSurfaceSeq) return;
    if (!force && now - g_lastSurfaceFlushMs < 25) return;
    const char* env = getenv("WINGMAN_SURFACE_STATE_PATH");
    std::string path = (env && *env) ? env : "/tmp/wingman-surface-state";
    std::string tmp = path + ".tmp";
    struct timespec wall;
    clock_gettime(CLOCK_REALTIME, &wall);
    int64_t epochMs = wall.tv_sec * 1000 + wall.tv_nsec / 1000000;
    std::string body;
    body.reserve(1024);
    char head[256];
    std::snprintf(
        head, sizeof(head),
        "ts=%lld\nseq=%lld\nselectedPad=%d\nshiftHeld=%d\n"
        "lastRx=%d,%d,%d,%d\nknobs=%d,%d,%d,%d,%d\n"
        "unmeasuredMask=%u\ncc19Seen=%d\n"
        "unknownCc=%d,%d,%d\n"
        "stopPressSeq=%lld\nsongComboSeq=%lld\n",
        static_cast<long long>(epochMs),
        static_cast<long long>(snap.seq),
        snap.selectedPad,
        snap.shiftHeldSurface ? 1 : 0,
        snap.lastRxChannel, snap.lastRxNote, snap.lastRxVelocity,
        snap.lastRxPressed ? 1 : 0,
        snap.ccValues[16], snap.ccValues[17], snap.ccValues[18],
        snap.ccValues[19], snap.ccValues[20],
        snap.unmeasuredNoteMask,
        snap.cc19Seen ? 1 : 0,
        snap.lastUnknownCc, snap.lastUnknownCcValue,
        snap.unknownCcCount,
        static_cast<long long>(snap.stopPressSeq),
        static_cast<long long>(snap.songComboSeq));
    body += head;
    body += "leds=";
    bool firstLed = true;
    char buf[32];
    for (int cc = 0; cc < 128; ++cc) {
      if (snap.txLeds[cc] >= 0) {
        std::snprintf(buf, sizeof(buf), "%s%d:%d", firstLed ? "" : ",", cc,
                      snap.txLeds[cc]);
        body += buf;
        firstLed = false;
      }
    }
    body += "\npads=";
    bool firstPad = true;
    for (int p = 0; p < 16; ++p) {
      if (snap.padRgbSeen[p]) {
        std::snprintf(buf, sizeof(buf), "%s%d:%d:%d:%d",
                      firstPad ? "" : ",", p + 1,
                      snap.padRgb[p][0], snap.padRgb[p][1], snap.padRgb[p][2]);
        body += buf;
        firstPad = false;
      }
    }
    body += "\n";
    auto realOpen = realFn<OpenFn>("open");
    auto realWrite = realFn<WriteFn>("write");
    auto realClose = realFn<CloseFn>("close");
    int fd = realOpen(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    size_t off = 0;
    while (off < body.size()) {
      ssize_t n = realWrite(fd, body.data() + off, body.size() - off);
      if (n <= 0) break;
      off += static_cast<size_t>(n);
    }
    realClose(fd);
    if (off == body.size() && rename(tmp.c_str(), path.c_str()) == 0) {
      g_lastSurfaceSeq = snap.seq;
      g_lastSurfaceFlushMs = now;
    }
  } catch (...) {}
}

void writeBankState(char letter){
  try{auto realOpen=realFn<OpenFn>("open");auto realWrite=realFn<WriteFn>("write");auto realClose=realFn<CloseFn>("close");
  const char* env=getenv("WINGMAN_PAD_BANK_STATE_PATH"); std::string path=(env&&*env)?env:"/tmp/wingman-pad-bank"; std::string tmp=path+".tmp";
  int fd=realOpen(tmp.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd<0)return; char buf[2]={letter,'\n'}; realWrite(fd,buf,2); realClose(fd); rename(tmp.c_str(),path.c_str());}catch(...){}
}
void logPowerTag(const std::string& tag) {
  if (tag.empty()) return;
  if(tag.rfind("bank=",0)==0 && tag.size()>=6){writeBankState(tag[5]);plainLog("pad-bank "+tag+" (stock bank-letter LED truth)");return;}
}
void feedPowerRx(const uint8_t* data, size_t len) {
  if (g_inHook || !data || len == 0) return;
  try {
    std::string tag;
    wingman::helper::SurfaceSnapshot snap;
    bool flushNow = false;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      int prevNote = helper().surface().lastRxNote;
      bool prevPressed = helper().surface().lastRxPressed;
      int64_t prevStopSeq = helper().surface().stopPressSeq;
      int64_t prevSongSeq = helper().surface().songComboSeq;
      tag = helper().feedSurfaceRx(data, len, nowMs());
      snap = helper().surface();
      flushNow = (snap.lastRxNote != prevNote ||
                  snap.lastRxPressed != prevPressed ||
                  snap.stopPressSeq != prevStopSeq ||
                  snap.songComboSeq != prevSongSeq);
    }
    logPowerTag(tag);
    writeSurfaceSnapshot(snap, flushNow);
  } catch (...) {}
}
void feedPowerTx(const uint8_t* data, size_t len) {
  if (g_inHook || !data || len == 0) return;
  try {
    std::string tag;
    wingman::helper::SurfaceSnapshot snap;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      tag = helper().feedSurfaceTx(data, len, nowMs());
      snap = helper().surface();
    }
    logPowerTag(tag);
    writeSurfaceSnapshot(snap, true);
  } catch (...) {}
}

int64_t g_overlayCmdSeq = 0;
int64_t g_projectEventSeq = 0;
struct ProjectFdInfo { std::string path; bool write = false; };
std::map<int, ProjectFdInfo> g_projectFds;
std::mutex g_projectMu;

bool projectPathWanted(const std::string& p) {
  if (p.size() < 5) return false;
  std::string low = p;
  for (char& ch : low) if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
  auto endsWith = [&](const char* ext) {
    size_t el = strlen(ext);
    return low.size() >= el && low.compare(low.size() - el, el, ext) == 0;
  };
  if (!endsWith(".xpj") && !endsWith(".mpcsample")) return false;
  return low.find("wingman-decoy.xpj") == std::string::npos &&
         low.find("tempprojects") == std::string::npos &&
         low.find(".wmqol") == std::string::npos;
}
std::string resolveProjectPath(int dirfd, const char* path) {
  std::string p(path ? path : "");
  if (p.empty() || p[0] == '/') return p;
  char buf[PATH_MAX];
  if (dirfd != AT_FDCWD) {
    std::string link = "/proc/self/fd/" + std::to_string(dirfd);
    ssize_t n = readlink(link.c_str(), buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = 0; return std::string(buf) + "/" + p; }
  }
  if (getcwd(buf, sizeof(buf))) return std::string(buf) + "/" + p;
  return p;
}
void appendProjectEvent(const std::string& kind, const std::string& detail,
                        const std::string& path) {
  // Append-only queue, consumed by sequence in the service. Binding a
  // save waits for close-write; read-open binds a load.
  std::lock_guard<std::mutex> lock(g_projectMu);
  const char* env = getenv("WINGMAN_LOADED_PROJECT_PATH");
  std::string outPath = (env && *env) ? env : "/tmp/wingman-loaded-project";
  auto realOpen = realFn<OpenFn>("open");
  auto realWrite = realFn<WriteFn>("write");
  auto realClose = realFn<CloseFn>("close");
  int wfd = realOpen(outPath.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (wfd < 0) return;
  std::string line = std::to_string(++g_projectEventSeq) + " " + kind + " " +
                     detail + " " + path + "\n";
  realWrite(wfd, line.data(), line.size());
  realClose(wfd);
}
void noteProjectOpen(int fd, int dirfd, const char* path, bool write,
                     const std::string& detail) {
  if (fd < 0 || !path || g_inHook) return;
  try {
    std::string p = resolveProjectPath(dirfd, path);
    if (!projectPathWanted(p)) return;
    {
      std::lock_guard<std::mutex> lock(g_projectMu);
      g_projectFds[fd] = ProjectFdInfo{p, write};
    }
    appendProjectEvent(write ? "write-open" : "read-open", detail, p);
  } catch (...) {}
}
void noteProjectOpenFlags(int fd, int dirfd, const char* path, int flags) {
  bool write = (flags & O_ACCMODE) != O_RDONLY ||
               (flags & (O_CREAT | O_TRUNC | O_APPEND)) != 0;
  noteProjectOpen(fd, dirfd, path, write,
                  "flags=" + std::to_string(flags));
}
void noteProjectOpenMode(int fd, const char* path, const char* mode) {
  std::string m(mode ? mode : "");
  bool write = m.find_first_of("wa+") != std::string::npos;
  noteProjectOpen(fd, AT_FDCWD, path, write, "mode=" + m);
}
void noteProjectClose(int fd) {
  if (g_inHook) return;
  try {
    ProjectFdInfo info;
    {
      std::lock_guard<std::mutex> lock(g_projectMu);
      auto it = g_projectFds.find(fd);
      if (it == g_projectFds.end()) return;
      info = it->second;
      g_projectFds.erase(it);
    }
    appendProjectEvent(info.write ? "close-write" : "close-read",
                       "fd=" + std::to_string(fd), info.path);
  } catch (...) {}
}

std::string readOverlayStateFile() {
  const char* env = getenv("WINGMAN_SONG_OVERLAY_STATE_PATH");
  std::string statePath = (env && *env) ? env : "/tmp/wingman-song-overlay-state";
  auto realOpen = realFn<OpenFn>("open");
  auto realRead = realFn<ReadFn>("read");
  auto realClose = realFn<CloseFn>("close");
  int sfd = realOpen(statePath.c_str(), O_RDONLY);
  if (sfd < 0) return "";
  std::string text;
  char buf[1024];
  ssize_t n;
  while ((n = realRead(sfd, buf, sizeof(buf))) > 0)
    text.append(buf, static_cast<size_t>(n));
  realClose(sfd);
  return text;
}

void appendOverlayCommands(const std::vector<std::string>& cmds) {
  if (cmds.empty()) return;
  std::lock_guard<std::mutex> cmdLock(g_overlayCmdMu);
  const char* env = getenv("WINGMAN_OVERLAY_CMD_PATH");
  std::string cmdPath = (env && *env) ? env : "/tmp/wingman-overlay-cmd";
  auto realOpen = realFn<OpenFn>("open");
  auto realWrite = realFn<WriteFn>("write");
  auto realClose = realFn<CloseFn>("close");
  int cfd = realOpen(cmdPath.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (cfd < 0) return;
  std::string out;
  for (const auto& c : cmds) {
    ++g_overlayCmdSeq;
    out += std::to_string(g_overlayCmdSeq) + " " + c + "\n";
  }
  realWrite(cfd, out.data(), out.size());
  realClose(cfd);
}

void restoreOverlayDisplayLocked(const char* reason) {
  g_lastRenderedOverlayText.clear();
  g_overlaySawOpenInSession = false;
  wingman::overlay::restoreStockDisplay(reason);
}

bool refreshOverlayDisplayLocked(uint64_t expectedGen,
                                 bool forceRedraw,
                                 std::string* errOut = nullptr) {
  try {
    std::string text = readOverlayStateFile();
    if (text.empty()) {
      if (errOut) *errOut = "overlay state file unreadable";
      return false;
    }
    wingman::overlay::SongOverlayState ost;
    if (!wingman::overlay::parseOverlayState(text, ost)) {
      if (errOut) *errOut = "overlay state parse failed";
      return false;
    }
    bool openNow = false;
    uint64_t curGen = 0;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      openNow = helper().songOverlayOpen();
      ost.shiftHeld = helper().overlayShiftHeld();
      ost.padBank = helper().overlayPadBankLetter();
      ost.padBankHeld = helper().overlayPadBankHeld();
      curGen = g_overlaySessionGen;
    }
    text += ost.shiftHeld ? "\nshiftHeldLocal=1" : "\nshiftHeldLocal=0";
    text += std::string("\npadBankLocal=") + ost.padBank;
    text += ost.padBankHeld ? "\npadBankHeldLocal=1" : "\npadBankHeldLocal=0";
    if (!openNow || curGen != expectedGen) return true;
    if (!forceRedraw &&
        !wingman::overlay::shouldRedrawOverlayState(
            openNow, curGen, expectedGen, ost.open,
            g_overlaySawOpenInSession, text, g_lastRenderedOverlayText)) {
      return true;
    }
    std::vector<uint8_t> rgba(
        static_cast<size_t>(wingman::overlay::kWidth) *
        static_cast<size_t>(wingman::overlay::kHeight) * 4u, 0);
    wingman::overlay::renderSongOverlayRgba(ost, rgba.data());
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      openNow = helper().songOverlayOpen();
      curGen = g_overlaySessionGen;
    }
    if (!openNow || curGen != expectedGen) return true;
    wingman::overlay::DisplayBlitResult dres;
    if (!wingman::overlay::blitRgbaToDisplay(rgba.data(), &dres)) {
      if (errOut) *errOut = dres.error.empty() ? "display blit failed" : dres.error;
      return false;
    }
    g_lastRenderedOverlayText = std::move(text);
    if (ost.open) g_overlaySawOpenInSession = true;
    return true;
  } catch (...) {
    if (errOut) *errOut = "overlay display exception";
    return false;
  }
}

void overlayWatchThread() {
  g_inHook = true;
  for (;;) {
    bool openNow = false;
    uint64_t sessionGen = 0;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      openNow = helper().songOverlayOpen();
      sessionGen = g_overlaySessionGen;
    }
    if (!openNow) {
      std::unique_lock<std::mutex> cvLock(g_overlayCvMu);
      g_overlayCv.wait_for(cvLock, std::chrono::milliseconds(200), [&] {
        std::lock_guard<std::mutex> lock(g_powerMu);
        return helper().songOverlayOpen();
      });
      continue;
    }
    {
      std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
      (void)refreshOverlayDisplayLocked(sessionGen, false, nullptr);
    }
    std::unique_lock<std::mutex> cvLock(g_overlayCvMu);
    g_overlayCv.wait_for(cvLock, std::chrono::milliseconds(20));
  }
}

void ensureOverlayWatcherStarted() {
  bool expected = false;
  if (g_overlayWatcherStarted.compare_exchange_strong(expected, true)) {
    try {
      std::thread(overlayWatchThread).detach();
    } catch (...) {
      g_overlayWatcherStarted.store(false);
    }
  }
}

void notifyOverlayWatcher() {
  g_overlayCv.notify_all();
}

bool handleOverlayRx(const uint8_t* data, size_t len,
                     std::vector<uint8_t>* filteredOut = nullptr) {
  if (g_inHook || !data || len == 0) return false;
  struct InHookGuard {
    InHookGuard() { g_inHook = true; }
    ~InHookGuard() { g_inHook = false; }
  } hookGuard;
  try {
    std::vector<std::string> cmds;
    bool swallow = false;
    bool overlayNowOpen = false;
    bool justOpened = false;
    bool wasOpen = false;
    bool exiting = false;
    bool prevBankHeld = false;
    bool nowBankHeld = false;
    char nowBankLetter = 'A';
    wingman::helper::SurfaceSnapshot restoreSnap;
    uint8_t rgbCh = 0x00;
    uint64_t sessionGen = 0;
    std::string exitReason;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      wasOpen = helper().songOverlayOpen();
      prevBankHeld = helper().overlayPadBankHeld();
      swallow = helper().feedOverlayControl(data, len, cmds, filteredOut, nowMs());
      overlayNowOpen = helper().songOverlayOpen();
      nowBankHeld = helper().overlayPadBankHeld();
      nowBankLetter = helper().overlayPadBankLetter();
      rgbCh = helper().lastPadRgbChannel();
      if (prevBankHeld && !nowBankHeld) restoreSnap = helper().surface();
      justOpened = (!wasOpen && overlayNowOpen);
      for (const auto& c : cmds) {
        if (c.rfind("overlay_exit ", 0) == 0) exitReason = c.substr(13);
        else if (c == "overlay_exit") exitReason = "exit";
      }
      exiting = (!exitReason.empty() || (wasOpen && !overlayNowOpen));
      if (justOpened || exiting) {
        ++g_overlaySessionGen;
      }
      sessionGen = g_overlaySessionGen;
    }
    if (overlayNowOpen && nowBankHeld) {
      int selBankIdx = (nowBankLetter >= 'A' && nowBankLetter <= 'H')
                           ? (nowBankLetter - 'A') : 0;
      std::vector<int> fds;
      {
        std::lock_guard<std::mutex> lock(g_mu);
        for (int sfd : g_surfaceFds) fds.push_back(sfd);
      }
      auto realWrite = realFn<WriteFn>("write");
      if (realWrite) {
        for (int sfd : fds) {
          for (int p = 0; p < 8; ++p) {
            uint8_t frame[32] = {0};
            frame[0] = 0x00;
            frame[1] = 11;
            frame[16] = 0xF0;
            frame[17] = 0x47;
            frame[18] = 0x7F;
            frame[19] = rgbCh;
            frame[20] = 0x65;
            frame[21] = 0x04;
            frame[22] = static_cast<uint8_t>(p);
            uint8_t v = (p == selBankIdx) ? 0x7F : 0x18;
            frame[23] = v;
            frame[24] = v;
            frame[25] = v;
            frame[26] = 0xF7;
            (void)realWrite(sfd, frame, sizeof(frame));
          }
        }
      }
    } else if (prevBankHeld && (!nowBankHeld || exiting)) {
      std::vector<int> fds;
      {
        std::lock_guard<std::mutex> lock(g_mu);
        for (int sfd : g_surfaceFds) fds.push_back(sfd);
      }
      auto realWrite = realFn<WriteFn>("write");
      if (realWrite) {
        for (int sfd : fds) {
          for (int p = 0; p < 8; ++p) {
            uint8_t r = restoreSnap.padRgbSeen[p] ? static_cast<uint8_t>(restoreSnap.padRgb[p][0] >> 1) : 0;
            uint8_t g = restoreSnap.padRgbSeen[p] ? static_cast<uint8_t>(restoreSnap.padRgb[p][1] >> 1) : 0;
            uint8_t b = restoreSnap.padRgbSeen[p] ? static_cast<uint8_t>(restoreSnap.padRgb[p][2] >> 1) : 0;
            uint8_t frame[32] = {0};
            frame[0] = 0x00;
            frame[1] = 11;
            frame[16] = 0xF0;
            frame[17] = 0x47;
            frame[18] = 0x7F;
            frame[19] = rgbCh;
            frame[20] = 0x65;
            frame[21] = 0x04;
            frame[22] = static_cast<uint8_t>(p);
            frame[23] = r;
            frame[24] = g;
            frame[25] = b;
            frame[26] = 0xF7;
            (void)realWrite(sfd, frame, sizeof(frame));
          }
        }
      }
    }
    // Append commands before any redraw so the service receives every input
    // immediately and writes the updated overlay state for the watcher thread.
    appendOverlayCommands(cmds);
    if (exiting) {
      if (exitReason.empty()) exitReason = "exit";
      {
        std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
        restoreOverlayDisplayLocked(exitReason.c_str());
      }
      plainLog("overlay exit reason=" + exitReason + " suppression=off");
      notifyOverlayWatcher();
    } else if (justOpened) {
      ensureOverlayWatcherStarted();
      std::string dispErr;
      bool blitOk = false;
      {
        std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
        g_lastRenderedOverlayText.clear();
        g_overlaySawOpenInSession = false;
        blitOk = refreshOverlayDisplayLocked(sessionGen, true, &dispErr);
      }
      if (!blitOk) {
        // Fail safe: clear suppression, never swallow buttons, no retry loop.
        {
          std::lock_guard<std::mutex> lock(g_powerMu);
          helper().setSongOverlayOpen(false);
          ++g_overlaySessionGen;
        }
        {
          std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
          restoreOverlayDisplayLocked("display-error");
        }
        plainLog("overlay exit reason=display-error suppression=off");
        swallow = false;
        if (filteredOut) filteredOut->assign(data, data + len);
        overlayNowOpen = false;
        std::vector<std::string> errCmds;
        errCmds.push_back("overlay_error " + dispErr);
        appendOverlayCommands(errCmds);
      }
      notifyOverlayWatcher();
    } else if (overlayNowOpen) {
      ensureOverlayWatcherStarted();
      notifyOverlayWatcher();
    }
    return swallow;
  } catch (...) {
    return false;
  }
}

struct PowerEvdevCfg {
  std::string path;
  wingman::helper::PowerEvdevMatch match;
  bool capture = false;
};

const PowerEvdevCfg& powerEvdevCfg() {
  static const PowerEvdevCfg c = [] {
    PowerEvdevCfg out;
    wingman::helper::Config hc = wingman::helper::configFromEnv();
    out.path = hc.powerEvdevPath.empty() ? "/dev/input/event0" : hc.powerEvdevPath;
    out.match = wingman::helper::parsePowerEvdevMatch(hc.powerEvdevMatch);
    out.capture = hc.capture;
    return out;
  }();
  return c;
}

bool isEvdevPath(const char* path) {
  if (!path || !*path) return false;
  return powerEvdevCfg().path == path;
}

bool isEvdev(int fd) {
  std::lock_guard<std::mutex> lock(g_evdevMu);
  return g_evdevFds.count(fd) != 0;
}

void trackEvdev(int fd, const char* path) {
  try {
    if (fd >= 0 && isEvdevPath(path)) {
      {
        std::lock_guard<std::mutex> lock(g_evdevMu);
        g_evdevFds.insert(fd);
      }
      plainLog(std::string("evdev open fd=") + std::to_string(fd) +
               " path=" + path + " grab=never");
    }
  } catch (...) {}
}

void triggerPowerOverlayExit(const wingman::helper::EvdevEventRecord& ev) {
  bool wasOpen = false;
  {
    std::lock_guard<std::mutex> lock(g_powerMu);
    wasOpen = helper().songOverlayOpen();
    if (!wasOpen) return;
    helper().setSongOverlayOpen(false);
    helper().setPowerShutdownPromptPending(true);
    ++g_overlaySessionGen;
  }
  appendOverlayCommands({"overlay_exit power"});
  {
    std::lock_guard<std::mutex> ioLock(g_overlayIoMu);
    restoreOverlayDisplayLocked("power");
  }
  notifyOverlayWatcher();
  char buf[128];
  std::snprintf(buf, sizeof(buf),
                "overlay exit reason=power suppression=off evdev=%u:%u:%d",
                static_cast<unsigned>(ev.type),
                static_cast<unsigned>(ev.code),
                ev.value);
  plainLog(buf);
}

void processEvdevBytes(const char* src, int fd, const uint8_t* data, size_t len) {
  if (!data || len == 0) return;
  try {
#if defined(__linux__)
    const size_t recSize = sizeof(struct input_event);
    const PowerEvdevCfg& pcfg = powerEvdevCfg();
    for (size_t off = 0; off + recSize <= len; off += recSize) {
      struct input_event raw{};
      memcpy(&raw, data + off, recSize);
      wingman::helper::EvdevEventRecord ev;
      ev.tvSec = static_cast<uint64_t>(raw.time.tv_sec);
      ev.tvUsec = static_cast<uint64_t>(raw.time.tv_usec);
      ev.type = static_cast<uint16_t>(raw.type);
      ev.code = static_cast<uint16_t>(raw.code);
      ev.value = static_cast<int32_t>(raw.value);
      bool overlayOpen = false;
      {
        std::lock_guard<std::mutex> lock(g_powerMu);
        overlayOpen = helper().songOverlayOpen();
      }
      plainLog(wingman::helper::formatEvdevCaptureLine(src, fd, ev, overlayOpen));
      if (wingman::helper::evdevMatchesPowerExit(
              pcfg.match, ev.type, ev.code, ev.value)) {
        triggerPowerOverlayExit(ev);
      }
    }
#else
    (void)src; (void)fd; (void)data; (void)len;
#endif
  } catch (...) {}
}

void powerEvdevWatchThread() {
  g_inHook = true;
#if defined(__linux__)
  const PowerEvdevCfg& pcfg = powerEvdevCfg();
  char initMsg[256];
  if (pcfg.match.valid) {
    std::snprintf(initMsg, sizeof(initMsg),
                  "power-evdev init path=%s match=%u:%u:%d mode=armed grab=never",
                  pcfg.path.c_str(),
                  static_cast<unsigned>(pcfg.match.type),
                  static_cast<unsigned>(pcfg.match.code),
                  pcfg.match.value);
  } else {
    std::snprintf(initMsg, sizeof(initMsg),
                  "power-evdev init path=%s match=none mode=capture-only grab=never",
                  pcfg.path.c_str());
  }
  plainLog(initMsg);
  auto realOpen = realFn<OpenFn>("open");
  auto realRead = realFn<ReadFn>("read");
  auto realClose = realFn<CloseFn>("close");
  int fd = -1;
  uint8_t buf[sizeof(struct input_event) * 8];
  for (;;) {
    if (fd < 0) {
      fd = realOpen(pcfg.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        struct timespec pause{0, 500 * 1000 * 1000};
        nanosleep(&pause, nullptr);
        continue;
      }
      plainLog(std::string("evdev ro-open fd=") + std::to_string(fd) +
               " path=" + pcfg.path + " grab=never");
    }
    struct pollfd pfd{};
    pfd.fd = fd;
    pfd.events = POLLIN;
    auto realPoll = realFn<PollFn>("poll");
    int pr = realPoll(&pfd, 1, 200);
    if (pr < 0) {
      if (errno == EINTR) continue;
      realClose(fd);
      fd = -1;
      continue;
    }
    if (pr == 0) continue;
    ssize_t n = realRead(fd, buf, sizeof(buf));
    if (n > 0) {
      if (!g_evdevHookSeen.load(std::memory_order_acquire)) {
        processEvdevBytes("ro", fd, buf, static_cast<size_t>(n));
      }
    } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
      realClose(fd);
      fd = -1;
    }
  }
#endif
}

__attribute__((constructor)) void powerEvdevInit() {
  try {
    const PowerEvdevCfg& pcfg = powerEvdevCfg();
    if (!pcfg.capture && !pcfg.match.valid) return;
    std::thread(powerEvdevWatchThread).detach();
  } catch (...) {}
}

}  // namespace

extern "C" {

// Test hook: queue synthetic B2 through the same gates.
// Returns 1 queued, 0 refused. Production path is the trigger file.
int wingman_helper_queue_b2() {
  try {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    int64_t now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    auto& h = helper();
    h.heartbeat(now);  // caller presence = heartbeat
    return h.queueSyntheticB2(now, nowNs()).applied ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int open(const char* path, int flags, ...) {
  mode_t mode = 0;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap);
  }
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  auto real = realFn<OpenFn>("open");
  int fd = (flags & (O_CREAT | O_TMPFILE)) ? real(path, flags, mode)
                                           : real(path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, AT_FDCWD, path, flags);
  return fd;
}

int openat(int dirfd, const char* path, int flags, ...) {
  mode_t mode = 0;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap);
  }
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  auto real = realFn<OpenatFn>("openat");
  int fd = (flags & (O_CREAT | O_TMPFILE)) ? real(dirfd, path, flags, mode)
                                           : real(dirfd, path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, dirfd, path, flags);
  return fd;
}

// LFS and fortify variants: ALSA/glibc may open the surface
// through open64 or __open_2 instead of open. Same tracking.
int open64(const char* path, int flags, ...) {
  mode_t mode = 0;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap);
  }
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  auto real = realFn<OpenFn>("open64");
  int fd = (flags & (O_CREAT | O_TMPFILE)) ? real(path, flags, mode)
                                           : real(path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, AT_FDCWD, path, flags);
  return fd;
}
int openat64(int dirfd, const char* path, int flags, ...) {
  mode_t mode = 0;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap);
  }
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  auto real = realFn<OpenatFn>("openat64");
  int fd = (flags & (O_CREAT | O_TMPFILE)) ? real(dirfd, path, flags, mode)
                                           : real(dirfd, path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, dirfd, path, flags);
  return fd;
}
int __open_2(const char* path, int flags) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenFn>("__open_2")(path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, AT_FDCWD, path, flags);
  return fd;
}
int __open64_2(const char* path, int flags) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenFn>("__open64_2")(path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, AT_FDCWD, path, flags);
  return fd;
}
int __openat_2(int dirfd, const char* path, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenatFn>("__openat_2")(dirfd, path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, dirfd, path, flags);
  return fd;
}
int __openat64_2(int dirfd, const char* path, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenatFn>("__openat64_2")(dirfd, path, flags);
  trackSurface(fd, path);
  trackEvdev(fd, path);
  noteProjectOpenFlags(fd, dirfd, path, flags);
  return fd;
}

// Ask-once existence checks (0.3.18): stat/access/fopen family
// answers ENOENT for the exact card-root autorun.sh only, in
// this relaunched process only. Everything else forwards to
// the real libc function unchanged. __xstat variants cover
// stock binaries built against older glibc (<2.33), where
// stat() was an inline wrapper over __xstat.
int stat(const char* path, struct stat* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(const char*, struct stat*)>("stat")(path, buf);
}
int lstat(const char* path, struct stat* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(const char*, struct stat*)>("lstat")(path, buf);
}
int stat64(const char* path, struct stat64* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(const char*, struct stat64*)>("stat64")(path, buf);
}
int lstat64(const char* path, struct stat64* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(const char*, struct stat64*)>("lstat64")(path, buf);
}
int fstatat(int dirfd, const char* path, struct stat* buf, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, struct stat*, int)>(
      "fstatat")(dirfd, path, buf, flags);
}
int fstatat64(int dirfd, const char* path, struct stat64* buf,
              int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, struct stat64*, int)>(
      "fstatat64")(dirfd, path, buf, flags);
}
int statx(int dirfd, const char* path, int flags, unsigned int mask,
          struct statx* buf) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, int, unsigned int,
                        struct statx*)>("statx")(dirfd, path, flags,
                                                  mask, buf);
}
int __xstat(int ver, const char* path, void* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, void*)>("__xstat")(ver, path,
                                                             buf);
}
int __lxstat(int ver, const char* path, void* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, void*)>("__lxstat")(ver, path,
                                                              buf);
}
int __xstat64(int ver, const char* path, void* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, void*)>("__xstat64")(ver, path,
                                                               buf);
}
int __lxstat64(int ver, const char* path, void* buf) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, void*)>("__lxstat64")(ver,
                                                                path, buf);
}
int __fxstatat(int ver, int dirfd, const char* path, void* buf,
               int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, int, const char*, void*, int)>(
      "__fxstatat")(ver, dirfd, path, buf, flags);
}
int __fxstatat64(int ver, int dirfd, const char* path, void* buf,
                 int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, int, const char*, void*, int)>(
      "__fxstatat64")(ver, dirfd, path, buf, flags);
}
int access(const char* path, int mode) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  return realFn<int (*)(const char*, int)>("access")(path, mode);
}
int faccessat(int dirfd, const char* path, int mode, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  return realFn<int (*)(int, const char*, int, int)>("faccessat")(
      dirfd, path, mode, flags);
}
FILE* fopen(const char* path, const char* mode) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return nullptr; }
  FILE* f = realFn<FILE* (*)(const char*, const char*)>("fopen")(path, mode);
  if (f) noteProjectOpenMode(fileno(f), path, mode);
  return f;
}
FILE* fopen64(const char* path, const char* mode) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return nullptr; }
  FILE* f = realFn<FILE* (*)(const char*, const char*)>("fopen64")(path, mode);
  if (f) noteProjectOpenMode(fileno(f), path, mode);
  return f;
}

int fclose(FILE* f) {
  int fd = f ? fileno(f) : -1;
  int rc = realFn<int (*)(FILE*)>("fclose")(f);
  if (rc == 0 && fd >= 0) noteProjectClose(fd);
  return rc;
}
int fclose64(FILE* f) {
  int fd = f ? fileno(f) : -1;
  auto real = realFn<int (*)(FILE*)>("fclose64");
  int rc = real ? real(f) : realFn<int (*)(FILE*)>("fclose")(f);
  if (rc == 0 && fd >= 0) noteProjectClose(fd);
  return rc;
}

int close(int fd) {
  try {
    bool wasSurface = false;
    bool wasEvdev = false;
    {
      std::lock_guard<std::mutex> lock(g_mu);
      wasSurface = g_surfaceFds.erase(fd) != 0;
    }
    {
      std::lock_guard<std::mutex> lock(g_evdevMu);
      wasEvdev = g_evdevFds.erase(fd) != 0;
    }
    if (wasEvdev) {
      plainLog(std::string("evdev close fd=") + std::to_string(fd));
    }
    if (wasSurface) {
      wingman::helper::SurfaceSnapshot snap;
      {
        std::lock_guard<std::mutex> lock(g_powerMu);
        snap = helper().surface();
      }
      writeSurfaceSnapshot(snap, true);
      captureLog("close", fd, nullptr, 0);
    }
  } catch (...) {}
  int rc = realFn<CloseFn>("close")(fd);
  if (rc == 0) noteProjectClose(fd);
  else {
    // Failed close: drop tracking so a reused fd cannot bind wrongly.
    std::lock_guard<std::mutex> lock(g_projectMu);
    g_projectFds.erase(fd);
  }
  return rc;
}

ssize_t read(int fd, void* buf, size_t count) {
  auto real = realFn<ReadFn>("read");
  if (g_inHook || count == 0) return real(fd, buf, count);
  bool surface = false;
  bool evdev = false;
  try {
    surface = isSurface(fd);
    evdev = !surface && isEvdev(fd);
    if (surface) {
      syntheticReady();
      g_inHook = true;
      auto bytes = helper().drain(count);
      g_inHook = false;
      if (!bytes.empty()) {
        memcpy(buf, bytes.data(), bytes.size());
        captureLog("synthetic", fd, bytes.data(), bytes.size());
        // Synthetic Mirror press updates the surface telemetry
        // snapshot like a physical press would.
        feedPowerRx(bytes.data(), bytes.size());
        return static_cast<ssize_t>(bytes.size());
      }
    }
  } catch (...) { g_inHook = false; }
  ssize_t n = real(fd, buf, count);
  if (evdev && n > 0) {
    g_evdevHookSeen.store(true, std::memory_order_release);
    struct InHookGuard {
      InHookGuard() { g_inHook = true; }
      ~InHookGuard() { g_inHook = false; }
    } guard;
    processEvdevBytes("hook", fd, static_cast<const uint8_t*>(buf),
                      static_cast<size_t>(n));
  }
  if (surface && n > 0) {
    captureLog("rx", fd, static_cast<const uint8_t*>(buf),
               static_cast<size_t>(n));
    feedPowerRx(static_cast<const uint8_t*>(buf),
                static_cast<size_t>(n));
    std::vector<uint8_t> filtered;
    if (handleOverlayRx(static_cast<const uint8_t*>(buf),
                        static_cast<size_t>(n), &filtered)) {
      errno = EAGAIN;
      return -1;
    }
    if (filtered.size() != static_cast<size_t>(n)) {
      if (filtered.empty()) { errno = EAGAIN; return -1; }
      memcpy(buf, filtered.data(), filtered.size());
      return static_cast<ssize_t>(filtered.size());
    }
  }
  return n;
}

ssize_t write(int fd, const void* buf, size_t count) {
  auto real = realFn<WriteFn>("write");
  if (g_inHook || count == 0) return real(fd, buf, count);
  bool surface = false;
  try { surface = isSurface(fd); } catch (...) {}
  ssize_t n = real(fd, buf, count);
  if (surface && n > 0) {
    captureLog("tx", fd, static_cast<const uint8_t*>(buf),
               static_cast<size_t>(n));
    feedPowerTx(static_cast<const uint8_t*>(buf),
                static_cast<size_t>(n));
  }
  return n;
}

int poll(struct pollfd* fds, nfds_t nfds, int timeout) {
  auto real = realFn<PollFn>("poll");
  // Only slice the wait when a surface fd is being polled for
  // input; everything else forwards untouched. Slices cap at
  // 20 ms so a fresh trigger or the release timer wakes stock
  // promptly, while the total wait still honours the caller's
  // timeout (negative = wait until a real event, sliced).
  bool surfaceIn = false;
  try {
    if (fds)
      for (nfds_t i = 0; i < nfds; ++i)
        if ((fds[i].events & POLLIN) && isSurface(fds[i].fd))
          surfaceIn = true;
  } catch (...) {}
  if (!surfaceIn || !syntheticArmed())
    return real(fds, nfds, timeout);
  int64_t deadline = timeout < 0 ? -1 : nowMs() + timeout;
  for (;;) {
    if (syntheticReady()) {
      for (nfds_t i = 0; i < nfds; ++i)
        if ((fds[i].events & POLLIN) && isSurface(fds[i].fd)) {
          fds[i].revents |= POLLIN;
          return 1;
        }
    }
    int slice = 20;
    if (deadline >= 0) {
      int64_t remain = deadline - nowMs();
      if (remain <= 0) return real(fds, nfds, 0);
      if (remain < slice) slice = static_cast<int>(remain);
    }
    int rc = real(fds, nfds, slice);
    if (rc != 0) return rc;
    if (deadline >= 0 && nowMs() >= deadline) return 0;
  }
}

int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* tmo,
          const sigset_t* sigmask) {
  auto real = realFn<PpollFn>("ppoll");
  bool surfaceIn = false;
  try {
    if (fds)
      for (nfds_t i = 0; i < nfds; ++i)
        if ((fds[i].events & POLLIN) && isSurface(fds[i].fd))
          surfaceIn = true;
  } catch (...) {}
  if (!surfaceIn || !syntheticArmed())
    return real(fds, nfds, tmo, sigmask);
  int64_t timeoutMs = -1;
  if (tmo) timeoutMs = tmo->tv_sec * 1000 + tmo->tv_nsec / 1000000;
  int64_t deadline = timeoutMs < 0 ? -1 : nowMs() + timeoutMs;
  for (;;) {
    if (syntheticReady()) {
      for (nfds_t i = 0; i < nfds; ++i)
        if ((fds[i].events & POLLIN) && isSurface(fds[i].fd)) {
          fds[i].revents |= POLLIN;
          return 1;
        }
    }
    int64_t sliceMs = 20;
    if (deadline >= 0) {
      int64_t remain = deadline - nowMs();
      if (remain <= 0) {
        struct timespec zero {0, 0};
        return real(fds, nfds, &zero, sigmask);
      }
      if (remain < sliceMs) sliceMs = remain;
    }
    struct timespec slice {sliceMs / 1000,
                           (sliceMs % 1000) * 1000000};
    int rc = real(fds, nfds, &slice, sigmask);
    if (rc != 0) return rc;
    if (deadline >= 0 && nowMs() >= deadline) return 0;
  }
}

// Non-suppressing DRM FB_ID redirect while Song Arranger overlay is active:
// every stock SETCRTC/PAGE_FLIP/DIRTYFB/ATOMIC commit executes in the kernel
// so PAGE_FLIP_EVENT and OUT_FENCE_PTR complete normally and stock's display
// thread never stalls. Only nonzero FB_ID is redirected to the overlay FB
// (with unmodified fallback on error).
int ioctl(int fd, unsigned long request, ...) {
  using IoctlFn = int (*)(int, unsigned long, unsigned long);
  va_list ap;
  va_start(ap, request);
  unsigned long arg = va_arg(ap, unsigned long);
  va_end(ap);

  auto real = realFn<IoctlFn>("ioctl");
  if (!g_inHook &&
      wingman::overlay::isOverlayDisplayActive() &&
      fd == wingman::overlay::overlayMasterFd()) {
    unsigned int type = static_cast<unsigned int>((request >> 8) & 0xffu);
    unsigned int nr = static_cast<unsigned int>(request & 0xffu);
    if (type == 'd' && (nr == 0xA2 || nr == 0xB0 || nr == 0xB1 || nr == 0xBC)) {
      struct InHookGuard {
        InHookGuard() { g_inHook = true; }
        ~InHookGuard() { g_inHook = false; }
      } guard;
      return wingman::overlay::forwardDisplayIoctl(
          fd, request, static_cast<uint64_t>(arg), real);
    }
  }
  return real(fd, request, arg);
}

// Item 17: observe atomic rename() / renameat() saves of .xpj/.mpcsample files.
int rename(const char* oldpath, const char* newpath) {
  using RenameFn = int (*)(const char*, const char*);
  auto real = realFn<RenameFn>("rename");
  int rc = real(oldpath, newpath);
  if (rc == 0 && !g_inHook && newpath) {
    try {
      g_inHook = true;
      std::string p = resolveProjectPath(AT_FDCWD, newpath);
      if (projectPathWanted(p)) appendProjectEvent("close-write", "rename", p);
      g_inHook = false;
    } catch (...) { g_inHook = false; }
  }
  return rc;
}

int renameat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath) {
  using RenameAtFn = int (*)(int, const char*, int, const char*);
  auto real = realFn<RenameAtFn>("renameat");
  int rc = real(olddirfd, oldpath, newdirfd, newpath);
  if (rc == 0 && !g_inHook && newpath) {
    try {
      g_inHook = true;
      std::string p = resolveProjectPath(newdirfd, newpath);
      if (projectPathWanted(p)) appendProjectEvent("close-write", "renameat", p);
      g_inHook = false;
    } catch (...) { g_inHook = false; }
  }
  return rc;
}
}  // extern "C"
