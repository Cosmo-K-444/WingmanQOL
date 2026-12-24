// WingmanQOL core: paths, logging, settings, sidecar, hooks, safety, auth.
#include "wingman/wingman.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <atomic>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace wingman {

bool endsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}
std::string trim(const std::string& s) {
  size_t b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return "";
  size_t e = s.find_last_not_of(" \t\r\n");
  return s.substr(b, e - b + 1);
}
bool readFile(const std::string& path, std::string& out) {
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || ec) return false;
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  in.exceptions(std::ios::goodbit);
  out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return !in.bad();
}
bool writeFileAtomic(const std::string& path, const std::string& data) {
  // 0.3.56 Decision 4: shared power-loss safe write. Write a unique
  // temporary file in the destination folder, force its contents to
  // storage, rename over the destination, then force the folder entry.
  // tmpfs has no power-loss persistence to force; skipping fsync there
  // keeps /tmp overlay-state writes off the encoder response path.
  std::error_code ec;
  fs::path p(path);
  fs::path parent = p.has_parent_path() ? p.parent_path() : fs::path(".");
  fs::create_directories(parent, ec);
  if (ec) return false;
  static std::atomic<uint64_t> counter{0};
  std::string tmp = path + ".tmp-wingman-" +
      std::to_string(static_cast<long long>(::getpid())) + "-" +
      std::to_string(counter.fetch_add(1));
  auto isTmpfs = [&]() {
    struct statfs st {};
    return ::statfs(parent.c_str(), &st) == 0 &&
           static_cast<unsigned long>(st.f_type) == 0x01021994UL;
  };
  const bool forceToStorage = !isTmpfs();
  int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) return false;
  size_t done = 0;
  while (done < data.size()) {
    ssize_t n = ::write(fd, data.data() + done, data.size() - done);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) { ::close(fd); fs::remove(tmp, ec); return false; }
    done += static_cast<size_t>(n);
  }
  if (forceToStorage && ::fsync(fd) != 0) {
    ::close(fd); fs::remove(tmp, ec); return false;
  }
  if (::close(fd) != 0) { fs::remove(tmp, ec); return false; }
  fs::rename(tmp, p, ec);
  if (ec) { fs::remove(tmp, ec); return false; }
  if (forceToStorage) {
    int dirFd = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dirFd < 0) return false;
    bool ok = ::fsync(dirFd) == 0;
    ::close(dirFd);
    if (!ok) return false;
  }
  return true;
}

namespace fileops {
int64_t fileModifiedEpoch(const std::string& absPath) {
  struct stat st {};
  if (::stat(absPath.c_str(), &st) != 0) return 0;
  return static_cast<int64_t>(st.st_mtime);
}
Json fileEntryJson(const std::string& name, bool isDir, uint64_t size,
                   int64_t modifiedEpoch) {
  Json item = Json::makeObject();
  item.set("name", Json::makeString(name));
  item.set("type", Json::makeString(isDir ? "dir" : "file"));
  item.set("size", Json::makeNumber(static_cast<double>(size)));
  if (modifiedEpoch > 0)
    item.set("modified", Json::makeNumber(static_cast<double>(modifiedEpoch)));
  return item;
}
}  // namespace fileops

// ---------------------------------------------------------------- PathGuard
PathGuard::PathGuard(std::string root, std::string modDir)
    : root_(std::move(root)) {
  while (root_.size() > 1 && root_.back() == '/') root_.pop_back();
  while (modDir.size() > 1 && modDir.back() == '/') modDir.pop_back();
  std::string rel;
  if (!modDir.empty()) {
    if (modDir == root_) {
      rel = "";
    } else if (modDir.size() > root_.size() &&
               modDir.compare(0, root_.size(), root_) == 0 &&
               modDir[root_.size()] == '/') {
      rel = modDir.substr(root_.size() + 1);
    } else if (modDir[0] != '/' && modDir[0] != '\\') {
      rel = modDir;
    }
  }
  auto norm = rel.empty() ? std::nullopt : normaliseRelative(rel);
  if (norm && !norm->empty()) {
    modRel_ = *norm;
  } else {
    modRel_ = kModFolderName;
  }
  modDir_ = root_ + "/" + modRel_;
}
std::optional<std::string> PathGuard::normaliseRelative(const std::string& rel) const {
  if (rel.find('\0') != std::string::npos) return std::nullopt;
  if (!rel.empty() && (rel[0] == '/' || rel[0] == '\\')) return std::nullopt;
  std::vector<std::string> parts;
  size_t i = 0;
  while (i <= rel.size()) {
    size_t j = rel.find_first_of("/\\", i);
    std::string part = rel.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (part == "..") {
      if (parts.empty()) return std::nullopt;  // escapes root
      parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    if (j == std::string::npos) break;
    i = j + 1;
  }
  std::string out;
  for (size_t k = 0; k < parts.size(); ++k) { if (k) out += "/"; out += parts[k]; }
  return out;
}
bool PathGuard::underRootCanonical(const std::string& absPath) const {
  std::error_code ec;
  fs::path canonRoot = fs::canonical(root_, ec);
  if (ec) canonRoot = fs::absolute(root_, ec);
  // Canonicalise the deepest existing ancestor, then re-attach the rest,
  // so symlinks inside the card cannot smuggle writes outside it.
  fs::path p(absPath), suffix;
  while (!p.empty() && !fs::exists(p)) { suffix = p.filename() / suffix; p = p.parent_path(); }
  fs::path canon = p.empty() ? suffix : fs::canonical(p, ec) / suffix;
  if (ec) return false;
  std::string c = canon.lexically_normal().string();
  std::string r = canonRoot.lexically_normal().string();
  return c == r || (c.size() > r.size() && c.compare(0, r.size(), r) == 0 && c[r.size()] == '/');
}
std::optional<std::string> PathGuard::resolveRead(const std::string& rel) const {
  auto norm = normaliseRelative(rel);
  if (!norm) return std::nullopt;
  std::string abs = norm->empty() ? root_ : root_ + "/" + *norm;
  if (!underRootCanonical(abs)) return std::nullopt;
  return abs;
}
bool PathGuard::writeAllowedRelative(const std::string& n) const {
  if (n.empty()) return false;
  // Only the actual mod directory (0.3.16): when the mod lives in
  // autorun/WingmanQOL, a stray root WingmanQOL/ is not writable.
  std::string prefix = modRel_ + "/";
  if (n.compare(0, prefix.size(), prefix) == 0) return true;
  if (endsWith(n, kSidecarExtension)) return true;  // project sidecar
  return false;
}
std::string PathGuard::deleteRefusalReason(
    const std::string& rel, const std::string& loadedProjectRel) const {
  auto norm = normaliseRelative(rel);
  if (!norm || norm->empty())
    return "delete refused: invalid or root path cannot be deleted";
  const std::string& n = *norm;
  if (n == modRel_ || n.rfind(modRel_ + "/", 0) == 0)
    return "delete refused: active WingmanQOL mod folder cannot be deleted";
  std::string firstSeg = n.substr(0, n.find('/'));
  if (!firstSeg.empty() && firstSeg[0] == '.')
    return "delete refused: system/hidden entries are protected";
  if (firstSeg == "System" || firstSeg == "system" ||
      firstSeg == "System Volume Information" || firstSeg == "Factory")
    return "delete refused: stock system paths are protected";
  if (!loadedProjectRel.empty()) {
    auto lp = normaliseRelative(loadedProjectRel);
    if (lp && !lp->empty()) {
      std::string lpDir = *lp;
      size_t slash = lpDir.find_last_of('/');
      if (slash != std::string::npos) lpDir = lpDir.substr(0, slash);
      if (n == *lp || n == lpDir ||
          (!lpDir.empty() && lpDir.rfind(n + "/", 0) == 0) ||
          n.rfind(lpDir + "/", 0) == 0) {
        return "delete refused: loaded project folder or parent cannot be deleted";
      }
    }
  }
  return "";
}
std::optional<std::string> PathGuard::resolveWrite(const std::string& rel) const {
  auto norm = normaliseRelative(rel);
  if (!norm || !writeAllowedRelative(*norm)) return std::nullopt;
  std::string abs = root_ + "/" + *norm;
  if (!underRootCanonical(abs)) return std::nullopt;
  return abs;
}

// ---------------------------------------------------------------- InternalGuard
// 0.3.35: /data user-area allow-list. Same fail-closed shape as
// PathGuard: normalise first, resolve .. and . before the check,
// reject traversal, canonicalise symlinks so an escape outside the
// root is refused (an unresolvable symlink target blocks the write).
std::vector<std::string> InternalGuard::allowList() {
  return {"MPC Documents", "UserContent"};
}
InternalGuard::InternalGuard(std::string root) {
  if (root.empty()) {
    const char* env = std::getenv("WINGMAN_INTERNAL_ROOT");
    root = (env && *env) ? env : "/data";
  }
  while (root.size() > 1 && root.back() == '/') root.pop_back();
  root_ = root;
}
std::optional<std::string> InternalGuard::normalise(const std::string& rel) const {
  if (rel.find('\0') != std::string::npos) return std::nullopt;
  if (!rel.empty() && (rel[0] == '/' || rel[0] == '\\')) return std::nullopt;
  std::vector<std::string> parts;
  size_t i = 0;
  while (i <= rel.size()) {
    size_t j = rel.find_first_of("/\\", i);
    std::string part = rel.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (part == "..") {
      if (parts.empty()) return std::nullopt;  // escapes root
      parts.pop_back();
    } else if (!part.empty() && part != ".") {
      parts.push_back(part);
    }
    if (j == std::string::npos) break;
    i = j + 1;
  }
  std::string out;
  for (size_t k = 0; k < parts.size(); ++k) { if (k) out += "/"; out += parts[k]; }
  return out;
}
namespace {
bool underInternalRoot(const std::string& root, const std::string& absPath) {
  std::error_code ec;
  fs::path p(absPath), suffix;
  while (!p.empty() && !fs::exists(p, ec)) { suffix = p.filename() / suffix; p = p.parent_path(); }
  fs::path canon = fs::canonical(p, ec);
  if (ec) return false;  // unresolvable: block, report by caller
  canon = canon / suffix;
  std::string c = canon.lexically_normal().string();
  std::string r = fs::path(root).lexically_normal().string();
  return c == r || (c.size() > r.size() && c.compare(0, r.size(), r) == 0 && c[r.size()] == '/');
}
bool startsWithFolder(const std::string& n, const std::string& folder) {
  return n == folder || (n.size() > folder.size() &&
                         n.compare(0, folder.size(), folder) == 0 &&
                         n[folder.size()] == '/');
}
}  // namespace
bool InternalGuard::allowedReadFolder(const std::string& n) const {
  if (n.empty()) return false;
  for (const std::string& f : allowList())
    if (startsWithFolder(n, f)) return true;
  return false;  // TempProjects handled separately (read-only evidence)
}
bool InternalGuard::allowedWriteFolder(const std::string& n) const {
  if (n.empty()) return false;
  // Writes only inside the WingmanQOL folder (sidecars are checked
  // by the caller via the .wmqol extension inside allowed Projects).
  return startsWithFolder(n, "WingmanQOL");
}
InternalGuard::Discovery InternalGuard::discover() const {
  Discovery d;
  std::error_code ec;
  if (!fs::is_directory(root_, ec)) { d.status = "unavailable"; return d; }
  d.rootReadable = true;
  int dirs = 0;
  for (auto& e : fs::directory_iterator(root_, ec)) {
    if (ec) break;
    if (!e.is_directory(ec)) continue;
    ++dirs;
    std::string name = e.path().filename().string();
    d.topLevel.push_back(name);
    bool allowed = false;
    for (const std::string& f : allowList())
      if (f.find('/') == std::string::npos && f == name) allowed = true;
    if (allowed) d.allowedFound.push_back(name);
    else ++d.blockedSkipped;  // includes TempProjects: read-only evidence
  }
  std::sort(d.topLevel.begin(), d.topLevel.end());
  std::sort(d.allowedFound.begin(), d.allowedFound.end());
  d.status = d.allowedFound.empty() ? "no-user-area" : "ok";
  (void)dirs;
  return d;
}
const char* InternalGuard::unavailableMessage() {
  return "Internal memory unavailable: /data not readable";
}
const char* InternalGuard::noUserAreaMessage() {
  return "Internal memory user area not found. No MPC Documents or UserContent folder under /data.";
}
bool InternalGuard::listableName(const std::string& name) const {
  if (name == "TempProjects" || name == "WingmanQOLTemps" ||
      name == "qol-snap" || name == "System" ||
      name == "System Volume Information")
    return false;
  if (!name.empty() && name[0] == '.') return false;
  return true;
}
bool InternalGuard::topLevelAllowedName(const std::string& name) const {
  for (const std::string& f : allowList())
    if (f.find('/') == std::string::npos && f == name) return true;
  return false;
}
std::optional<std::string> InternalGuard::resolveRead(const std::string& rel) const {
  auto norm = normalise(rel);
  if (!norm) return std::nullopt;
  if (norm->empty()) return root_;  // root listing itself
  bool allowed = allowedReadFolder(*norm) ||
                 startsWithFolder(*norm, "TempProjects");
  if (!allowed) return std::nullopt;
  std::string abs = root_ + "/" + *norm;
  if (!underInternalRoot(root_, abs)) return std::nullopt;
  return abs;
}
bool InternalGuard::importFolderAllowed(const std::string& rel) const {
  auto norm = normalise(rel);
  if (!norm || norm->empty()) return false;
  if (startsWithFolder(*norm, "TempProjects")) return false;
  return allowedReadFolder(*norm);
}
std::string InternalGuard::deleteRefusalReason(
    const std::string& rel, const std::string& loadedProjectRel) const {
  auto norm = normalise(rel);
  if (!norm || norm->empty())
    return "internal delete refused: /data root cannot be deleted";
  const std::string& n = *norm;
  if (!allowedReadFolder(n))
    return "internal delete refused: system/TempProjects/unlisted /data paths are protected";
  if (n == "MPC Documents" || n == "UserContent")
    return "internal delete refused: top-level user-area folder is protected";
  if (!loadedProjectRel.empty()) {
    auto lp = normalise(loadedProjectRel);
    if (lp && !lp->empty()) {
      std::string lpDir = *lp;
      size_t slash = lpDir.find_last_of('/');
      if (slash != std::string::npos) lpDir = lpDir.substr(0, slash);
      if (n == *lp || n == lpDir ||
          (!lpDir.empty() && lpDir.rfind(n + "/", 0) == 0) ||
          n.rfind(lpDir + "/", 0) == 0) {
        return "internal delete refused: loaded project folder or parent cannot be deleted";
      }
    }
  }
  return "";
}
std::optional<std::string> InternalGuard::resolveWrite(const std::string& rel) const {
  auto norm = normalise(rel);
  if (!norm) return std::nullopt;
  // Write rules: WingmanQOL folder anywhere in the allow-list area,
  // or a .wmqol project sidecar inside an allowed Projects folder.
  // Never the /data root directly, never TempProjects/factory/system.
  bool ok = allowedWriteFolder(*norm);
  if (!ok && endsWith(*norm, kSidecarExtension)) {
    // Sidecar allowed beside the project file inside an allowed
    // Projects folder only (approved rule 8).
    std::string dir = *norm;
    size_t slash = dir.find_last_of('/');
    if (slash != std::string::npos) dir = dir.substr(0, slash);
    ok = startsWithFolder(dir, "MPC Documents") ||
         startsWithFolder(dir, "UserContent");
  }
  if (!ok) return std::nullopt;
  std::string abs = root_ + "/" + *norm;
  if (!underInternalRoot(root_, abs)) return std::nullopt;
  return abs;
}
Json InternalGuard::statusJson(const std::string& cardMount) const {
  Discovery d = discover();
  Json out = Json::makeObject();
  out.set("cardMount", Json::makeString(cardMount));
  out.set("internalRoot", Json::makeString(root_));
  Json top = Json::makeArray();
  for (const std::string& n : d.topLevel) top.arr.push_back(Json::makeString(n));
  out.set("topLevelFolders", top);
  Json allowed = Json::makeArray();
  for (const std::string& n : d.allowedFound) allowed.arr.push_back(Json::makeString(n));
  out.set("allowedFoldersFound", allowed);
  out.set("blockedFoldersSkipped", Json::makeNumber(static_cast<double>(d.blockedSkipped)));
  out.set("status", Json::makeString(d.status));
  if (d.status == "unavailable")
    out.set("message", Json::makeString(unavailableMessage()));
  else if (d.status == "no-user-area")
    out.set("message", Json::makeString(noUserAreaMessage()));
  return out;
}

// ---------------------------------------------------------------- Logger
Logger::Logger(std::string logFile) : file_(std::move(logFile)) {}
void Logger::log(const std::string& level, const std::string& message) {
  std::lock_guard<std::mutex> lock(mutex_);
  std::error_code ec;
  fs::path p(file_);
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  auto now = std::chrono::system_clock::now();
  std::time_t t = std::chrono::system_clock::to_time_t(now);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%S", std::localtime(&t));
  std::ofstream out(file_, std::ios::app);
  if (out) out << stamp << " " << level << " " << message << "\n";
}

// ---------------------------------------------------------------- Settings
static bool parseSettingLine(const std::string& raw, std::string& key, std::string& value) {
  std::string t = trim(raw);
  if (t.empty() || t[0] == '#' || t[0] == ';') return false;
  size_t eq = t.find('=');
  if (eq == std::string::npos) return false;
  key = trim(t.substr(0, eq));
  value = trim(t.substr(eq + 1));
  return !key.empty();
}
bool Settings::load(const std::string& path) {
  lines_.clear();
  std::string data;
  if (!readFile(path, data)) {
    // Missing file = defaults (ok). Existing-but-unreadable = report
    // false so the caller can default-on and log a warning (0.3.34
    // item 36).
    std::error_code ec;
    if (fs::exists(path, ec)) return false;
    return true;
  }
  size_t i = 0;
  while (i < data.size()) {
    size_t j = data.find('\n', i);
    std::string raw = data.substr(i, j == std::string::npos ? std::string::npos : j - i);
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    std::string key, value;
    Line line; line.raw = raw;
    if (parseSettingLine(raw, key, value)) line.key = key;
    lines_.push_back(line);
    if (j == std::string::npos) break;
    i = j + 1;
  }
  return true;
}
bool Settings::save(const std::string& path) const {
  std::string out;
  for (auto& l : lines_) { out += l.raw; out += "\n"; }
  return writeFileAtomic(path, out);
}
bool Settings::has(const std::string& key) const {
  for (auto& l : lines_) if (l.key == key) return true;
  return false;
}
std::string Settings::get(const std::string& key, const std::string& dflt) const {
  // Last occurrence wins, matching supervisor-lib.sh: arming edits
  // may append corrected lines below earlier false/empty ones.
  std::string result = dflt;
  for (auto& l : lines_) {
    if (l.key == key) { std::string k, v; if (parseSettingLine(l.raw, k, v)) result = v; }
  }
  return result;
}
bool Settings::getBool(const std::string& key, bool dflt) const {
  std::string v = get(key, "");
  if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
  if (v == "false" || v == "0" || v == "no" || v == "off") return false;
  return dflt;
}
void Settings::set(const std::string& key, const std::string& value) {
  bool found = false;
  for (auto& l : lines_) {
    // Update every duplicate so no stale line can win anywhere.
    if (l.key == key) { l.raw = key + "=" + value; found = true; }
  }
  if (found) return;
  Line line; line.raw = key + "=" + value; line.key = key;
  lines_.push_back(line);
}
void Settings::setBool(const std::string& key, bool value) { set(key, value ? "true" : "false"); }
std::vector<std::string> Settings::keys() const {
  std::vector<std::string> out;
  for (auto& l : lines_) {
    if (l.key.empty()) continue;
    if (std::find(out.begin(), out.end(), l.key) == out.end())
      out.push_back(l.key);
  }
  return out;
}
void Settings::erase(const std::string& key) {
  lines_.erase(std::remove_if(lines_.begin(), lines_.end(),
                               [&](const Line& l) { return l.key == key; }),
               lines_.end());
}
size_t Settings::unknownKeyCount(const std::vector<std::string>& known) const {
  size_t n = 0;
  for (auto& l : lines_) {
    if (l.key.empty()) continue;
    bool isKnown = false;
    for (auto& k : known) if (k == l.key) isKnown = true;
    if (!isKnown) ++n;
  }
  return n;
}

// ---------------------------------------------------------------- Sidecar
bool Sidecar::load(const std::string& path, std::string* error) {
  bool exists = false;
  return loadWithStatus(path, exists, error);
}
bool Sidecar::loadWithStatus(const std::string& path, bool& exists,
                             std::string* error) {
  std::error_code ec;
  exists = fs::exists(path, ec);
  std::string data;
  if (!exists) {  // no sidecar yet: fresh document, clean none result
    doc_ = Json::makeObject();
    doc_.set("version", Json::makeNumber(kCurrentVersion));
    doc_.set("modVersion", Json::makeString(kModVersion));
    return true;
  }
  if (!readFile(path, data)) {
    if (error) *error = "sidecar exists but cannot be read";
    return false;
  }
  Json parsed;
  if (!jsonParse(data, parsed, error)) return false;
  if (!parsed.isObject()) { if (error) *error = "sidecar root is not an object"; return false; }
  doc_ = std::move(parsed);
  if (!doc_.has("version")) doc_.set("version", Json::makeNumber(kCurrentVersion));
  return true;
}
bool Sidecar::save(const std::string& path) const {
  Json out = doc_;
  out.set("version", Json::makeNumber(kCurrentVersion));
  out.set("modVersion", Json::makeString(kModVersion));
  return writeFileAtomic(path, jsonSerialize(out) + "\n");
}

// ---------------------------------------------------------------- build id
bool buildMatches(const BuildIdentity& expected, const BuildIdentity& actual,
                  std::string* reason) {
  auto fail = [&](const std::string& r) { if (reason) *reason = r; return false; };
  if (expected.firmware.empty() || expected.stockBuildId.empty() ||
      expected.stockBinaryHash.empty())
    return fail("expected build identity is unpinned (capture it on the unit first)");
  if (actual.firmware != expected.firmware)
    return fail("firmware mismatch: expected " + expected.firmware + ", saw " + actual.firmware);
  if (actual.stockBuildId != expected.stockBuildId)
    return fail("stock build-id mismatch");
  if (actual.stockBinaryHash != expected.stockBinaryHash)
    return fail("stock binary hash mismatch");
  if (reason) *reason = "build identity ok";
  return true;
}

// ---------------------------------------------------------------- hooks
std::vector<HookPoint> defaultHookTable() {
  // One entry per stock-facing surface the skeleton knows about.
  // All unpinned: no offsets, no expected words, features off.
  // Pin a point only from evidence captured on the target unit,
  // then rebuild with the values in mod/config/hook-points.conf.
  return {
      {"overlay", "frame-present", false, 0, 0},
      {"input", "event-dispatch", false, 0, 0},
      {"led", "led-update", false, 0, 0},
      {"transport", "play-stop", false, 0, 0},
      {"pads", "trigger-pad", false, 0, 0},
      {"project", "save-load", false, 0, 0},
      {"song", "arrange-state", false, 0, 0},
      {"song", "dfos-overlay", false, 0, 0},
      {"tracks", "timeline-edit", false, 0, 0},
      {"sequence", "transform-write", false, 0, 0},
      {"sample", "engine-edit", false, 0, 0},
      {"chop", "assign-extract", false, 0, 0},
      {"sample-select", "kit-assign", false, 0, 0},
      {"mixer", "engine-control", false, 0, 0},
      {"padfx", "engine-control", false, 0, 0},
      {"sample-record", "audio-engine", false, 0, 0},
      {"seq-record", "overdub-overlay", false, 0, 0},
      {"feedback", "audio-tap", false, 0, 0},
      {"feedback", "route-stop", false, 0, 0},
  };
}
void FeatureRegistry::addHook(const HookPoint& hook) {
  Entry e; e.hook = hook;
  e.reason = hook.pinned ? "pinned, not yet verified" : "unpinned: no hardware evidence yet";
  byFeature_[hook.feature].push_back(e);
}
bool FeatureRegistry::verifyHook(const std::string& feature, const std::string& name,
                                 uint32_t actualWord, std::string* reason) {
  auto it = byFeature_.find(feature);
  if (it == byFeature_.end()) { if (reason) *reason = "unknown feature"; return false; }
  for (auto& e : it->second) {
    if (e.hook.name != name) continue;
    if (!e.hook.pinned) {
      e.verified = false;
      e.reason = "unpinned: no hardware evidence yet";
    } else if (actualWord != e.hook.expectedWord) {
      e.verified = false;
      e.reason = "instruction word mismatch at hook site";
    } else {
      e.verified = true;
      e.reason = "verified";
    }
    if (reason) *reason = e.reason;
    return e.verified;
  }
  if (reason) *reason = "unknown hook point";
  return false;
}
bool FeatureRegistry::featureEnabled(const std::string& feature) const {
  auto it = byFeature_.find(feature);
  if (it == byFeature_.end() || it->second.empty()) return false;
  for (auto& e : it->second) if (!e.verified) return false;  // all hooks or none
  return true;
}
std::string FeatureRegistry::featureReason(const std::string& feature) const {
  auto it = byFeature_.find(feature);
  if (it == byFeature_.end()) return "unknown feature";
  for (auto& e : it->second) if (!e.verified) return e.hook.name + ": " + e.reason;
  return "verified";
}
Json FeatureRegistry::toJson() const {
  Json out = Json::makeObject();
  for (auto& kv : byFeature_) {
    Json f = Json::makeObject();
    f.set("enabled", Json::makeBool(featureEnabled(kv.first)));
    f.set("reason", Json::makeString(featureReason(kv.first)));
    out.set(kv.first, f);
  }
  return out;
}

// ---------------------------------------------------------------- safety net
SafetyNet::SafetyNet(PathGuard guard, Logger* logger)
    : guard_(std::move(guard)), logger_(logger) {}

std::optional<std::string> SafetyNet::copyInto(const std::string& srcAbsPath,
                                               const std::string& destRelDir,
                                               const std::string& label) {
  std::error_code ec;
  if (!fs::exists(srcAbsPath)) {
    if (logger_) logger_->warn("safety: source missing, nothing copied: " + srcAbsPath);
    return std::nullopt;
  }
  std::string safeLabel;
  for (char c : label)
    safeLabel += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') ? c : '-';
  if (safeLabel.empty()) safeLabel = "snapshot";
  std::string rel = destRelDir + "/" + safeLabel + "-" +
                    std::to_string(++counter_) + "/" +
                    fs::path(srcAbsPath).filename().string();
  auto dest = guard_.resolveWrite(rel);
  if (!dest) {
    if (logger_) logger_->error("safety: destination refused by path guard: " + rel);
    return std::nullopt;
  }
  fs::create_directories(fs::path(*dest).parent_path(), ec);
  if (fs::is_directory(srcAbsPath)) {
    fs::copy(srcAbsPath, *dest, fs::copy_options::recursive, ec);
  } else {
    fs::copy_file(srcAbsPath, *dest, fs::copy_options::overwrite_existing, ec);
  }
  if (ec) {
    if (logger_) logger_->error("safety: copy failed: " + ec.message());
    return std::nullopt;
  }
  if (logger_) logger_->info("safety: copied " + srcAbsPath + " -> " + *dest);
  return dest;
}
std::optional<std::string> SafetyNet::snapshotBeforeRiskyWrite(
    const std::string& srcAbsPath, const std::string& label) {
  return copyInto(srcAbsPath, guard_.modRel() + "/snapshots", label);
}
std::optional<std::string> SafetyNet::protectTempProject(const std::string& tempAbsPath) {
  // Copy only. The original temp project is never moved or deleted here:
  // first boot stays read-only outside the mod folder.
  return copyInto(tempAbsPath, guard_.modRel() + "/temp-protection", "temp");
}
bool SafetyNet::writeCrashLog(const std::string& detail) {
  auto dest = guard_.resolveWrite(guard_.modRel() + "/logs/crash.log");
  if (!dest) return false;
  std::error_code ec;
  fs::create_directories(fs::path(*dest).parent_path(), ec);
  std::ofstream out(*dest, std::ios::app);
  if (!out) return false;
  out << detail << "\n";
  return true;
}

// ---------------------------------------------------------------- autosave
AutosaveQueue::AutosaveQueue(Logger* logger) : logger_(logger) {}
AutosaveQueue::~AutosaveQueue() { stopWorker(); }
void AutosaveQueue::enqueue(Job job) {
  std::lock_guard<std::mutex> lock(mutex_);
  queue_.push_back(std::move(job));
}
size_t AutosaveQueue::pending() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return queue_.size();
}
bool AutosaveQueue::processOne(bool force) {
  Job job;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.empty()) return false;
    if (!force && !idle_()) return false;  // wait for idle, never stall playback
    job = queue_.front();
    queue_.erase(queue_.begin());
  }
  std::error_code ec;
  fs::create_directories(fs::path(job.dstAbsPath).parent_path(), ec);
  if (fs::is_directory(job.srcAbsPath))
    fs::copy(job.srcAbsPath, job.dstAbsPath,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
  else
    fs::copy_file(job.srcAbsPath, job.dstAbsPath, fs::copy_options::overwrite_existing, ec);
  if (logger_)
    logger_->log(ec ? "ERROR" : "INFO",
                 "autosave " + job.label + (ec ? " failed: " + ec.message() : " done"));
  return true;
}
void AutosaveQueue::startWorker() {
  if (workerRun_.exchange(true)) return;
  auto* t = new std::thread([this] {
    while (workerRun_) {
      if (!processOne(false))
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  });
  threadImpl_ = t;
}
void AutosaveQueue::stopWorker() {
  if (!workerRun_.exchange(false)) return;
  if (threadImpl_) {
    auto* t = static_cast<std::thread*>(threadImpl_);
    t->join();
    delete t;
    threadImpl_ = nullptr;
  }
}

// ---------------------------------------------------------------- hashes
namespace {
struct Sha1 {
  uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  static uint32_t rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
  void block(const unsigned char* p) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i)
      w[i] = (p[i * 4] << 24) | (p[i * 4 + 1] << 16) | (p[i * 4 + 2] << 8) | p[i * 4 + 3];
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6; }
      uint32_t tmp = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = tmp;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
  }
  std::string digest(const std::string& input) {
    std::string msg = input;
    uint64_t bits = static_cast<uint64_t>(input.size()) * 8;
    msg += static_cast<char>(0x80);
    while (msg.size() % 64 != 56) msg += '\0';
    for (int i = 7; i >= 0; --i) msg += static_cast<char>((bits >> (i * 8)) & 0xff);
    for (size_t i = 0; i < msg.size(); i += 64)
      block(reinterpret_cast<const unsigned char*>(msg.data() + i));
    std::string out;
    for (uint32_t v : h)
      for (int i = 3; i >= 0; --i) out += static_cast<char>((v >> (i * 8)) & 0xff);
    return out;
  }
};
}  // namespace

std::string sha1Hex(const std::string& input) {
  Sha1 s;
  std::string d = s.digest(input);
  const char* hex = "0123456789abcdef";
  std::string out;
  for (unsigned char c : d) { out += hex[c >> 4]; out += hex[c & 15]; }
  return out;
}
std::string base64Encode(const std::string& input) {
  static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (size_t i = 0; i < input.size(); i += 3) {
    unsigned a = static_cast<unsigned char>(input[i]);
    unsigned b = i + 1 < input.size() ? static_cast<unsigned char>(input[i + 1]) : 0;
    unsigned c = i + 2 < input.size() ? static_cast<unsigned char>(input[i + 2]) : 0;
    out += tbl[a >> 2];
    out += tbl[((a & 3) << 4) | (b >> 4)];
    out += i + 1 < input.size() ? tbl[((b & 15) << 2) | (c >> 6)] : '=';
    out += i + 2 < input.size() ? tbl[c & 63] : '=';
  }
  return out;
}
std::string webSocketAcceptKey(const std::string& clientKey) {
  Sha1 s;
  return base64Encode(s.digest(clientKey + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
}

std::string urlDecode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size()) {
      auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      int hi = hexVal(s[i + 1]), lo = hexVal(s[i + 2]);
      if (hi >= 0 && lo >= 0) { out += static_cast<char>(hi * 16 + lo); i += 2; continue; }
    }
    out += s[i] == '+' ? ' ' : s[i];
  }
  return out;
}
std::map<std::string, std::string> parseQuery(const std::string& qs) {
  std::map<std::string, std::string> out;
  size_t i = 0;
  while (i < qs.size()) {
    size_t amp = qs.find('&', i);
    std::string pair = qs.substr(i, amp == std::string::npos ? std::string::npos : amp - i);
    size_t eq = pair.find('=');
    if (eq != std::string::npos)
      out[urlDecode(pair.substr(0, eq))] = urlDecode(pair.substr(eq + 1));
    else if (!pair.empty())
      out[urlDecode(pair)] = "";
    if (amp == std::string::npos) break;
    i = amp + 1;
  }
  return out;
}

}  // namespace wingman
