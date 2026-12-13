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
//      This skeleton has no IPC yet, so nothing queues bytes in
//      production; queueSyntheticB2 is exercised by host tests.
//   4. Never throw, never block stock: any doubt = real call.
//   5. Capture (0.7.0): surface read/write bytes are logged hex
//      and passed through byte-for-byte unchanged. Logging uses
//      the real open/write, is size-capped, and any log failure
//      silently stops logging; stock I/O is never affected.
#define _GNU_SOURCE
#include "wingman/helper.hpp"
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <mutex>
#include <set>
#include <string>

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
// Capture log state. Separate mutex from g_mu so logging never
// contends with fd tracking. Log fd opened once via the real
// open; writes via the real write. Capped: after captureMaxBytes
// a single truncated marker is written and logging stops.
std::mutex g_captureMu;
int g_captureFd = -1;
size_t g_captureWritten = 0;
bool g_captureStopped = false;
void captureLog(const char* dir, int fd, const uint8_t* data, size_t len) {
  try {
    static const wingman::helper::Config cfg =
        wingman::helper::configFromEnv();
    if (!cfg.capture || cfg.captureLogPath.empty()) return;
    std::lock_guard<std::mutex> lock(g_captureMu);
    if (g_captureStopped) return;
    if (g_captureFd < 0) {
      auto realOpen = realFn<OpenFn>("open");
      g_captureFd = realOpen(cfg.captureLogPath.c_str(),
                             O_WRONLY | O_CREAT | O_APPEND, 0644);
      if (g_captureFd < 0) { g_captureStopped = true; return; }
      struct stat st;
      if (fstat(g_captureFd, &st) == 0 && st.st_size > 0)
        g_captureWritten = static_cast<size_t>(st.st_size);
    }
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
}  // namespace

extern "C" {

// Test/IPC hook: queue synthetic B2 through the same gates.
// Returns 1 queued, 0 refused. No production caller yet.
int wingman_helper_queue_b2() {
  try {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    int64_t now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    auto& h = helper();
    h.heartbeat(now);  // caller presence = heartbeat for skeleton
    return h.queueSyntheticB2(now).applied ? 1 : 0;
  } catch (...) {
    return 0;
  }
}

int open(const char* path, int flags, ...) {
  mode_t mode = 0;
  if (flags & (O_CREAT | O_TMPFILE)) {
    va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap);
  }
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
  auto real = realFn<OpenatFn>("openat64");
  int fd = (flags & (O_CREAT | O_TMPFILE)) ? real(dirfd, path, flags, mode)
                                           : real(dirfd, path, flags);
  trackSurface(fd, path);
  return fd;
}
int __open_2(const char* path, int flags) {
  int fd = realFn<OpenFn>("__open_2")(path, flags);
  trackSurface(fd, path);
  return fd;
}
int __open64_2(const char* path, int flags) {
  int fd = realFn<OpenFn>("__open64_2")(path, flags);
  trackSurface(fd, path);
  return fd;
}
int __openat_2(int dirfd, const char* path, int flags) {
  int fd = realFn<OpenatFn>("__openat_2")(dirfd, path, flags);
  trackSurface(fd, path);
  return fd;
}
int __openat64_2(int dirfd, const char* path, int flags) {
  int fd = realFn<OpenatFn>("__openat64_2")(dirfd, path, flags);
  trackSurface(fd, path);
  return fd;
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
      g_inHook = true;
      auto bytes = helper().drain(count);
      g_inHook = false;
      if (!bytes.empty()) {
        memcpy(buf, bytes.data(), bytes.size());
        captureLog("synthetic", fd, bytes.data(), bytes.size());
        return static_cast<ssize_t>(bytes.size());
      }
    }
  } catch (...) { g_inHook = false; }
  ssize_t n = real(fd, buf, count);
  if (surface && n > 0)
    captureLog("rx", fd, static_cast<const uint8_t*>(buf),
               static_cast<size_t>(n));
  return n;
}

ssize_t write(int fd, const void* buf, size_t count) {
  auto real = realFn<WriteFn>("write");
  if (g_inHook || count == 0) return real(fd, buf, count);
  bool surface = false;
  try { surface = isSurface(fd); } catch (...) {}
  ssize_t n = real(fd, buf, count);
  if (surface && n > 0)
    captureLog("tx", fd, static_cast<const uint8_t*>(buf),
               static_cast<size_t>(n));
  return n;
}

int poll(struct pollfd* fds, nfds_t nfds, int timeout) {
  auto real = realFn<PollFn>("poll");
  try {
    if (fds && helper().hasQueued()) {
      for (nfds_t i = 0; i < nfds; ++i) {
        if (isSurface(fds[i].fd) && (fds[i].events & POLLIN)) {
          fds[i].revents |= POLLIN;
          return 1;
        }
      }
    }
  } catch (...) {}
  return real(fds, nfds, timeout);
}

int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* tmo,
          const sigset_t* sigmask) {
  auto real = realFn<PpollFn>("ppoll");
  try {
    if (fds && helper().hasQueued()) {
      for (nfds_t i = 0; i < nfds; ++i) {
        if (isSurface(fds[i].fd) && (fds[i].events & POLLIN)) {
          fds[i].revents |= POLLIN;
          return 1;
        }
      }
    }
  } catch (...) {}
  return real(fds, nfds, tmo, sigmask);
}
}  // extern "C"
