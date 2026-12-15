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
//   7. Reboot B2 (0.3.18, CC LED fix 0.3.19): surface bytes
//      are observed (never
//      altered/delayed/swallowed) by the combined-evidence
//      state machine in helper.hpp: LED-off burst candidate,
//      B2 with no LED repaint, then B3 Yes arms a one-shot
//      60 s window in which a recognised final poweroff
//      exec/system/popen call is converted to reboot. B1 No,
//      LED restore burst, or any other surface activity clears
//      it; normal B2 Tune is untouched. If stock powers off by
//      a route not intercepted here (D-Bus, exit + systemd),
//      the result is a plain stock shutdown -- fail-safe.
//      Transitions are plain-logged to the capture log because
//      the LED signature is inferred and needs hardware proof.
//      0.3.20: every reboot transition/conversion line is
//      written and fsynced immediately, bypassing the capture
//      size cap, so poweroff cannot lose the prompt-window
//      evidence on the exFAT card.
#define _GNU_SOURCE
#include "wingman/helper.hpp"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <mutex>
#include <set>
#include <string>
#include <vector>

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
// Trigger file state: last sequence consumed, so one companion
// tap can never fire twice. Checked from poll/read hooks only.
void plainLog(const std::string& msg, bool durable = false);
void logPowerTag(const std::string& tag);
std::string g_lastTriggerSeq;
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
    bool fresh = false;
    if (fstat(fd, &st) == 0) {
      struct timespec now;
      clock_gettime(CLOCK_REALTIME, &now);
      int64_t ageMs = (now.tv_sec - st.st_mtime) * 1000;
      fresh = ageMs >= -1000 && ageMs <= h.config().heartbeatTimeoutMs;
    }
    char buf[256];
    ssize_t n = realRead(fd, buf, sizeof(buf) - 1);
    realClose(fd);
    if (n <= 0) return;
    std::string text(buf, static_cast<size_t>(n));
    // Split into words. Legacy: "b2 <seq>". General:
    // "surface <seq> button <key> [shift]" /
    // "surface <seq> cc <key> <value>" /
    // "surface <seq> encoder <steps>".
    std::vector<std::string> words;
    size_t pos = 0;
    while (pos < text.size()) {
      size_t sp = text.find_first_of(" \t\r\n", pos);
      if (sp == std::string::npos) sp = text.size();
      if (sp > pos) words.push_back(text.substr(pos, sp - pos));
      pos = sp + 1;
    }
    if (words.size() < 2) return;
    std::string seq = words[1];
    if (seq.empty() || seq == g_lastTriggerSeq) return;
    g_lastTriggerSeq = seq;  // consume even when stale/refused
    if (!fresh) return;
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
    } else if (words[0] == "surface" && words.size() >= 5 &&
               words[2] == "pad") {
      auto r = h.queuePad(atoi(words[3].c_str()),
                          atoi(words[4].c_str()), now, nowNs());
      plainLog(std::string("pad ") + words[3] + " " +
               (r.applied ? "queued" : "refused: " + r.reason));
    }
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
    bool shiftWas = h.shiftHeld();
    h.tick(nowMs(), nowNs());
    logPowerTag(h.powerTick(nowMs()));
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
// Reboot B2 transitions/conversions): readable on the card
// without hex decoding, same size cap as capture lines.
void plainLog(const std::string& msg, bool durable) {
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    std::lock_guard<std::mutex> lock(g_captureMu);
    // Durable reboot evidence bypasses the capture cap/stop:
    // a full heartbeat log must never swallow the transition
    // lines that explain a shutdown or reboot.
    if (!openCaptureLocked(cfg, durable)) return;
    char head[64];
    std::snprintf(head, sizeof(head), "t=%lld dir=wingman msg=",
                  static_cast<long long>(nowMs()));
    std::string line = std::string(head) + msg + "\n";
    if (!durable &&
        g_captureWritten + line.size() > cfg.captureMaxBytes) {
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
    if (durable) fsync(g_captureFd);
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

// ---- Reboot B2 observation (0.3.18) ----
// Serialises power state machine access (read/write threads).
std::mutex g_powerMu;
void logPowerTag(const std::string& tag) {
  if (tag.empty()) return;
  // Every B2/B3 press is evidence, including normal Tune and
  // plain shutdown presses, so press tags are never capped.
  // Durable: fsync before returning, so the line survives the
  // poweroff it may be explaining.
  plainLog("reboot-b2 " + tag, true);
}
void feedPowerRx(const uint8_t* data, size_t len) {
  if (g_inHook || !data || len == 0) return;
  try {
    std::string tag;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      tag = helper().feedSurfaceRx(data, len, nowMs());
    }
    logPowerTag(tag);
  } catch (...) {}
}
void feedPowerTx(const uint8_t* data, size_t len) {
  if (g_inHook || !data || len == 0) return;
  try {
    std::string tag;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      tag = helper().feedSurfaceTx(data, len, nowMs());
    }
    logPowerTag(tag);
  } catch (...) {}
}

// ---- Reboot B2 final-call conversion (0.3.18) ----
// Only while the one-shot arm is live, and only for a
// recognised poweroff form. The arm is consumed by the
// conversion attempt; a failed converted exec falls back to
// the original poweroff call (plain stock shutdown).
using ExecveFn = int (*)(const char*, char* const*, char* const*);
using ExecvFn = int (*)(const char*, char* const*);
using SystemFn = int (*)(const char*);
using PopenFn = FILE* (*)(const char*, const char*);

// Returns true when a converted exec was attempted and failed
// (caller then runs the original), false when not applicable.
// A successful converted exec never returns.
bool tryConvertExec(const char* program,
                    const std::vector<std::string>& argv,
                    char* const* envp, bool usePath) {
  if (g_inHook || !program) return false;
  try {
    std::vector<std::string> rewritten;
    std::string newProgram;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      if (!helper().rebootArmLive(nowMs())) return false;
      if (!wingman::helper::rewritePowerArgv(argv, rewritten))
        return false;
      if (!helper().consumeRebootArm(nowMs())) return false;
      newProgram = wingman::helper::rewrittenProgramPath(
          program, argv, rewritten);
    }
    std::string joined;
    for (const std::string& a : rewritten)
      joined += (joined.empty() ? "" : " ") + a;
    plainLog("reboot-b2 converting final poweroff exec " +
             std::string(program) + " -> " + newProgram +
             " argv=[" + joined + "]", true);
    std::vector<char*> cargv;
    for (std::string& a : rewritten)
      cargv.push_back(const_cast<char*>(a.c_str()));
    cargv.push_back(nullptr);
    g_inHook = true;
    int rc;
    if (envp && usePath)
      rc = realFn<ExecveFn>("execvpe")(newProgram.c_str(),
                                       cargv.data(), envp);
    else if (envp)
      rc = realFn<ExecveFn>("execve")(newProgram.c_str(),
                                      cargv.data(), envp);
    else if (usePath)
      rc = realFn<ExecvFn>("execvp")(newProgram.c_str(), cargv.data());
    else
      rc = realFn<ExecvFn>("execv")(newProgram.c_str(), cargv.data());
    int savedErrno = errno;
    g_inHook = false;
    plainLog("reboot-b2 converted exec failed rc=" +
             std::to_string(rc) + " errno=" +
             std::to_string(savedErrno) +
             "; falling back to original poweroff", true);
    errno = savedErrno;
    return true;
  } catch (...) {
    g_inHook = false;
    return false;
  }
}
// Rewritten system()/popen() command, or "" when not applicable.
std::string tryConvertCommand(const char* command) {
  if (g_inHook || !command) return "";
  try {
    std::string rewritten;
    {
      std::lock_guard<std::mutex> lock(g_powerMu);
      if (!helper().rebootArmLive(nowMs())) return "";
      if (!wingman::helper::rewritePowerCommandString(command,
                                                      rewritten))
        return "";
      if (!helper().consumeRebootArm(nowMs())) return "";
    }
    plainLog("reboot-b2 converting final poweroff command [" +
             std::string(command) + "] -> [" + rewritten + "]", true);
    return rewritten;
  } catch (...) {
    return "";
  }
}
std::vector<std::string> argvVector(char* const* argv) {
  std::vector<std::string> out;
  if (argv)
    for (size_t i = 0; argv[i]; ++i) out.push_back(argv[i]);
  return out;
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
  return fd;
}
int __open_2(const char* path, int flags) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenFn>("__open_2")(path, flags);
  trackSurface(fd, path);
  return fd;
}
int __open64_2(const char* path, int flags) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenFn>("__open64_2")(path, flags);
  trackSurface(fd, path);
  return fd;
}
int __openat_2(int dirfd, const char* path, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenatFn>("__openat_2")(dirfd, path, flags);
  trackSurface(fd, path);
  return fd;
}
int __openat64_2(int dirfd, const char* path, int flags) {
  if (askOnceHide(path, dirfd)) { errno = ENOENT; return -1; }
  int fd = realFn<OpenatFn>("__openat64_2")(dirfd, path, flags);
  trackSurface(fd, path);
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
  return realFn<FILE* (*)(const char*, const char*)>("fopen")(path, mode);
}
FILE* fopen64(const char* path, const char* mode) {
  if (askOnceHide(path, AT_FDCWD)) { errno = ENOENT; return nullptr; }
  return realFn<FILE* (*)(const char*, const char*)>("fopen64")(path,
                                                                 mode);
}

// Reboot B2 final-call conversion (0.3.18): exec/system/popen
// forward unchanged unless the one-shot arm is live and the
// call is a recognised poweroff form (see helper.hpp).
int execve(const char* path, char* const* argv, char* const* envp) {
  tryConvertExec(path, argvVector(argv), envp, false);
  return realFn<ExecveFn>("execve")(path, argv, envp);
}
int execv(const char* path, char* const* argv) {
  tryConvertExec(path, argvVector(argv), nullptr, false);
  return realFn<ExecvFn>("execv")(path, argv);
}
int execvp(const char* file, char* const* argv) {
  tryConvertExec(file, argvVector(argv), nullptr, true);
  return realFn<ExecvFn>("execvp")(file, argv);
}
int execvpe(const char* file, char* const* argv, char* const* envp) {
  tryConvertExec(file, argvVector(argv), envp, true);
  return realFn<ExecveFn>("execvpe")(file, argv, envp);
}
int execl(const char* path, const char* arg, ...) {
  std::vector<std::string> argv;
  va_list ap;
  va_start(ap, arg);
  for (const char* a = arg; a; a = va_arg(ap, const char*))
    argv.push_back(a);
  va_end(ap);
  tryConvertExec(path, argv, nullptr, false);
  std::vector<char*> cargv;
  for (std::string& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
  cargv.push_back(nullptr);
  return realFn<ExecvFn>("execv")(path, cargv.data());
}
int execlp(const char* file, const char* arg, ...) {
  std::vector<std::string> argv;
  va_list ap;
  va_start(ap, arg);
  for (const char* a = arg; a; a = va_arg(ap, const char*))
    argv.push_back(a);
  va_end(ap);
  tryConvertExec(file, argv, nullptr, true);
  std::vector<char*> cargv;
  for (std::string& a : argv) cargv.push_back(const_cast<char*>(a.c_str()));
  cargv.push_back(nullptr);
  return realFn<ExecvFn>("execvp")(file, cargv.data());
}
int execle(const char* path, const char* arg, ...) {
  std::vector<std::string> argv;
  va_list ap;
  va_start(ap, arg);
  const char* a = arg;
  for (; a; a = va_arg(ap, const char*)) argv.push_back(a);
  char* const* envp = va_arg(ap, char* const*);
  va_end(ap);
  tryConvertExec(path, argv, envp, false);
  std::vector<char*> cargv;
  for (std::string& s : argv) cargv.push_back(const_cast<char*>(s.c_str()));
  cargv.push_back(nullptr);
  return realFn<ExecveFn>("execve")(path, cargv.data(), envp);
}
int system(const char* command) {
  std::string rewritten = tryConvertCommand(command);
  if (!rewritten.empty())
    return realFn<SystemFn>("system")(rewritten.c_str());
  return realFn<SystemFn>("system")(command);
}
FILE* popen(const char* command, const char* type) {
  std::string rewritten = tryConvertCommand(command);
  if (!rewritten.empty()) {
    FILE* f = realFn<PopenFn>("popen")(rewritten.c_str(), type);
    if (f) return f;
    plainLog("reboot-b2 converted popen failed; falling back to "
             "original poweroff", true);
  }
  return realFn<PopenFn>("popen")(command, type);
}

int close(int fd) {
  try {
    bool wasSurface = false;
    {
      std::lock_guard<std::mutex> lock(g_mu);
      wasSurface = g_surfaceFds.erase(fd) != 0;
    }
    if (wasSurface) captureLog("close", fd, nullptr, 0);
  } catch (...) {}
  return realFn<CloseFn>("close")(fd);
}

ssize_t read(int fd, void* buf, size_t count) {
  auto real = realFn<ReadFn>("read");
  if (g_inHook || count == 0) return real(fd, buf, count);
  bool surface = false;
  try {
    surface = isSurface(fd);
    if (surface) {
      syntheticReady();
      g_inHook = true;
      auto bytes = helper().drain(count);
      g_inHook = false;
      if (!bytes.empty()) {
        memcpy(buf, bytes.data(), bytes.size());
        captureLog("synthetic", fd, bytes.data(), bytes.size());
        // Synthetic Mirror press counts as the user's finger
        // for Reboot B2 (B2/B3 clicks in the prompt).
        feedPowerRx(bytes.data(), bytes.size());
        return static_cast<ssize_t>(bytes.size());
      }
    }
  } catch (...) { g_inHook = false; }
  ssize_t n = real(fd, buf, count);
  if (surface && n > 0) {
    captureLog("rx", fd, static_cast<const uint8_t*>(buf),
               static_cast<size_t>(n));
    feedPowerRx(static_cast<const uint8_t*>(buf),
                static_cast<size_t>(n));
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
}  // extern "C"
