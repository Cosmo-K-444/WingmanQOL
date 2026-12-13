// LD_PRELOAD entry for the WingmanQOL helper. Skeleton rules:
//   1. Pass-through: every intercepted call forwards to the real
//      libc function unchanged unless synthetic bytes are queued
//      for the tracked control-surface fd.
//   2. Tracking: only fds opened on the surface path
//      (WINGMAN_HELPER_SURFACE_PATH, default /dev/snd/midiC0D0)
//      are candidates. Everything else is untouched.
//   3. Injection is off unless helper gates pass (see helper.hpp):
//      fingerprint + enable flag + measured ID + fresh heartbeat.
//      This skeleton has no IPC yet, so nothing queues bytes in
//      production; queueSyntheticB2 is exercised by host tests.
//   4. Never throw, never block stock: any doubt = real call.
#define _GNU_SOURCE
#include "wingman/helper.hpp"
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <mutex>
#include <set>
#include <string>

namespace {
using ReadFn = ssize_t (*)(int, void*, size_t);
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
std::string surfacePath() {
  const char* v = getenv("WINGMAN_HELPER_SURFACE_PATH");
  return (v && *v) ? v : "/dev/snd/midiC0D0";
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
  try {
    if (fd >= 0 && path && surfacePath() == path) {
      std::lock_guard<std::mutex> lock(g_mu);
      g_surfaceFds.insert(fd);
    }
  } catch (...) {}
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
  try {
    if (fd >= 0 && path && surfacePath() == path) {
      std::lock_guard<std::mutex> lock(g_mu);
      g_surfaceFds.insert(fd);
    }
  } catch (...) {}
  return fd;
}

int close(int fd) {
  try {
    std::lock_guard<std::mutex> lock(g_mu);
    g_surfaceFds.erase(fd);
  } catch (...) {}
  return realFn<CloseFn>("close")(fd);
}

ssize_t read(int fd, void* buf, size_t count) {
  auto real = realFn<ReadFn>("read");
  if (g_inHook || count == 0) return real(fd, buf, count);
  try {
    if (isSurface(fd)) {
      g_inHook = true;
      auto bytes = helper().drain(count);
      g_inHook = false;
      if (!bytes.empty()) {
        memcpy(buf, bytes.data(), bytes.size());
        return static_cast<ssize_t>(bytes.size());
      }
    }
  } catch (...) { g_inHook = false; }
  return real(fd, buf, count);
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
