// WingmanQOL mod unit tests. Plain asserts, no framework.
// Covers: settings unknown-key preservation, sidecar roundtrip,
// token auth, path guard, hook verification fail-closed, build-id
// check, safety snapshot, autosave queue, state commands, HTTP routes.
#include "wingman/wingman.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace wingman;

static int failures = 0;
static int checks = 0;
#define CHECK(cond, msg)                                        \
  do {                                                          \
    ++checks;                                                   \
    if (!(cond)) {                                              \
      ++failures;                                               \
      std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg);  \
    }                                                           \
  } while (0)

static std::string makeTempRoot() {
  auto dir = fs::temp_directory_path() / "wingman-test-card";
  fs::remove_all(dir);
  fs::create_directories(dir / "WingmanQOL");
  fs::create_directories(dir / "Projects" / "TestProj [ProjectData]");
  return dir.string();
}

int main() {
  std::string root = makeTempRoot();
  PathGuard guard(root);

  // ---- path guard
  CHECK(guard.resolveWrite("WingmanQOL/settings.conf").has_value(), "mod folder write allowed");
  CHECK(guard.resolveWrite("Projects/TestProj [ProjectData]/song.wmqol").has_value(),
        "sidecar write allowed");
  CHECK(!guard.resolveWrite("Projects/TestProj [ProjectData]/song.xpj").has_value(),
        "project file write refused");
  CHECK(!guard.resolveWrite("../outside.txt").has_value(), "traversal refused");
  CHECK(!guard.resolveWrite("WingmanQOL/../../outside.txt").has_value(),
        "nested traversal refused");
  CHECK(!guard.resolveWrite("/etc/passwd").has_value(), "absolute path refused");
  CHECK(!guard.resolveWrite("autorun.sh").has_value(), "card root write refused");
  CHECK(guard.resolveRead("Projects/TestProj [ProjectData]/song.xpj").has_value(),
        "card read allowed");
  CHECK(!guard.resolveRead("../../etc/passwd").has_value(), "read traversal refused");
  // Symlink escape: link inside WingmanQOL pointing outside the card.
  {
    std::error_code ec;
    fs::create_directory_symlink(fs::temp_directory_path(), root + "/WingmanQOL/escape", ec);
    CHECK(!guard.resolveWrite("WingmanQOL/escape/evil.txt").has_value(),
          "symlink escape refused");
    fs::remove(root + "/WingmanQOL/escape", ec);
  }

  // ---- settings: unknown keys preserved
  {
    std::string path = root + "/WingmanQOL/settings.conf";
    writeFileAtomic(path,
                    "# comment\n"
                    "overlay.badge=true\n"
                    "future.feature.level=7\n"
                    "bad line without equals\n"
                    "service.port=7411\n");
    Settings s;
    s.load(path);
    CHECK(s.getBool("overlay.badge", false), "badge reads true");
    CHECK(s.unknownKeyCount({"overlay.badge", "service.port"}) == 1,
          "one unknown key counted");
    s.setBool("overlay.badge", false);
    s.set("service.enabled", "true");
    CHECK(s.save(path), "settings save");
    std::string saved;
    readFile(path, saved);
    CHECK(saved.find("future.feature.level=7") != std::string::npos,
          "unknown key preserved verbatim");
    CHECK(saved.find("# comment") != std::string::npos, "comment preserved");
    CHECK(saved.find("bad line without equals") != std::string::npos,
          "bad line preserved, not fatal");
    CHECK(saved.find("overlay.badge=false") != std::string::npos, "toggle saved");
    Settings again;
    again.load(path);
    CHECK(!again.getBool("overlay.badge", true), "toggle survives reload");
  }

  // ---- sidecar roundtrip with unknown fields
  {
    std::string path = root + "/Projects/TestProj [ProjectData]/song.wmqol";
    Sidecar sidecar;
    CHECK(sidecar.load(path), "missing sidecar loads as fresh");
    sidecar.doc().set("padNames", Json::makeArray());
    sidecar.doc().find("padNames")->arr.push_back(Json::makeString("Kick"));
    sidecar.doc().set("futureField", Json::makeString("keep me"));
    CHECK(sidecar.save(path), "sidecar save");
    Sidecar loaded;
    CHECK(loaded.load(path), "sidecar reload");
    CHECK(loaded.version() == Sidecar::kCurrentVersion, "sidecar versioned");
    CHECK(loaded.doc().getString("futureField") == "keep me",
          "unknown sidecar field preserved");
    CHECK(loaded.doc().find("padNames")->arr[0].str == "Kick", "pad name roundtrip");
    writeFileAtomic(path, "not json");
    std::string err;
    CHECK(!loaded.load(path, &err), "corrupt sidecar refused");
  }

  // ---- token auth
  CHECK(bearerTokenOk("Bearer s3cret-token", "s3cret-token"), "good token accepted");
  CHECK(!bearerTokenOk("Bearer s3cret-tokex", "s3cret-token"), "wrong token refused");
  CHECK(!bearerTokenOk("Bearer short", "s3cret-token"), "short token refused");
  CHECK(!bearerTokenOk("", "s3cret-token"), "missing header refused");
  CHECK(!bearerTokenOk("Bearer anything", ""), "empty configured token never authenticates");
  CHECK(constantTimeEquals("abc", "abc") && !constantTimeEquals("abc", "abd") &&
            !constantTimeEquals("abc", "abcd"),
        "constant-time compare basics");
  CHECK(sha1Hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d", "sha1 vector");
  CHECK(webSocketAcceptKey("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=",
        "websocket accept key vector");

  // ---- build identity: unknown = off
  {
    std::string reason;
    BuildIdentity unpinned{"1.4.0.8", "", ""};
    BuildIdentity actual{"1.4.0.8", "abc", "def"};
    CHECK(!buildMatches(unpinned, actual, &reason), "unpinned build stays off");
    BuildIdentity pinned{"1.4.0.8", "abc", "def"};
    CHECK(buildMatches(pinned, actual), "matching build passes");
    BuildIdentity wrongFw{"1.3.0.12", "abc", "def"};
    CHECK(!buildMatches(pinned, wrongFw), "wrong firmware refused");
  }

  // ---- hook verification: fail closed
  {
    FeatureRegistry registry;
    for (auto& h : defaultHookTable()) registry.addHook(h);
    CHECK(!registry.featureEnabled("transport"), "unpinned feature off");
    std::string reason;
    CHECK(!registry.verifyHook("transport", "play-stop", 0xD65F03C0, &reason),
          "unpinned hook never verifies");
    FeatureRegistry pinned;
    pinned.addHook({"transport", "play-stop", true, 0x1000, 0xAABBCCDD});
    CHECK(!pinned.verifyHook("transport", "play-stop", 0x11223344),
          "word mismatch keeps feature off");
    CHECK(!pinned.featureEnabled("transport"), "mismatch = disabled");
    CHECK(pinned.verifyHook("transport", "play-stop", 0xAABBCCDD),
          "exact word verifies");
    CHECK(pinned.featureEnabled("transport"), "verified = enabled");
    CHECK(!pinned.verifyHook("nope", "nope", 0), "unknown hook refused");
  }

  // ---- safety net snapshot + crash log
  {
    Logger logger(root + "/WingmanQOL/logs/wingman.log");
    SafetyNet safety(guard, &logger);
    std::string proj = root + "/Projects/TestProj [ProjectData]/song.xpj";
    writeFileAtomic(proj, "project-bytes");
    auto snap = safety.snapshotBeforeRiskyWrite(proj, "before-save");
    CHECK(snap.has_value(), "snapshot created");
    std::string copied;
    CHECK(snap && readFile(*snap, copied) && copied == "project-bytes",
          "snapshot content matches");
    CHECK(snap && snap->find("/WingmanQOL/snapshots/") != std::string::npos,
          "snapshot inside WingmanQOL folder");
    auto prot = safety.protectTempProject(proj);
    CHECK(prot.has_value() && fs::exists(proj), "temp protection copies, original kept");
    CHECK(safety.writeCrashLog("test crash detail"), "crash log written");
    CHECK(!safety.snapshotBeforeRiskyWrite(root + "/missing.xpj", "x").has_value(),
          "missing source snapshot fails closed");
  }

  // ---- autosave queue: enqueue never blocks, idle gate respected
  {
    AutosaveQueue queue;
    std::string src = root + "/WingmanQOL/settings.conf";
    std::string dst = root + "/WingmanQOL/autosave/settings.conf";
    queue.setIdlePredicate([] { return false; });
    queue.enqueue({src, dst, "settings"});
    CHECK(queue.pending() == 1, "job queued");
    CHECK(!queue.processOne(false), "busy playback: job waits");
    CHECK(queue.processOne(true), "forced run processes job");
    CHECK(fs::exists(dst), "autosave copy landed");
  }

  // ---- state model commands
  {
    StateModel state;
    Json stateJson = state.toJson();
    CHECK(stateJson.find("unit") && stateJson.find("transport") &&
              stateJson.find("tracks") && stateJson.find("pads") &&
              stateJson.find("metronome") && stateJson.find("routing") &&
              stateJson.find("jobs"),
          "state shape complete");
    CHECK(stateJson.find("pads")->arr.size() == 16, "16 pads in state");

    Json play;
    jsonParse("{\"command\":\"play\"}", play);
    Json resp = state.applyCommand(play);
    CHECK(resp.getBool("ok"), "play ok");
    CHECK(!resp.getBool("applied"), "play applied:false until hook pinned");
    CHECK(resp.getBool("modelUpdated"), "play updates model");
    CHECK(resp.find("state")->find("transport")->getBool("playing"), "model playing");

    Json badge;
    jsonParse("{\"command\":\"set_parameter\",\"name\":\"overlay.badge\",\"value\":false}", badge);
    resp = state.applyCommand(badge);
    CHECK(resp.getBool("applied"), "badge toggle applied mod-side");
    CHECK(!state.badge(), "badge off in model");

    Json destructive;
    jsonParse("{\"command\":\"load_project\",\"path\":\"x\"}", destructive);
    resp = state.applyCommand(destructive);
    CHECK(!resp.getBool("ok"), "destructive without confirm refused");
    jsonParse("{\"command\":\"load_project\",\"path\":\"x\",\"confirm\":true}", destructive);
    resp = state.applyCommand(destructive);
    CHECK(resp.getBool("ok") && !resp.getBool("applied"),
          "confirmed load is model-only until hook pinned");

    Json bad;
    jsonParse("{\"command\":\"set_bpm\",\"bpm\":9999}", bad);
    CHECK(!state.applyCommand(bad).getBool("ok"), "out-of-range bpm refused");
    jsonParse("{\"command\":\"frobnicate\"}", bad);
    CHECK(!state.applyCommand(bad).getBool("ok"), "unknown command refused");
  }

  // ---- HTTP service routes via handleRequest
  {
    ServiceConfig config;
    config.cardRoot = root;
    config.token = "test-token";
    config.port = 0;
    Logger logger(root + "/WingmanQOL/logs/wingman.log");
    Service service(config, &logger);

    std::string noAuth = service.handleRequest(
        "GET /api/state HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(noAuth.find("401") != std::string::npos, "no token = 401");

    std::string state = service.handleRequest(
        "GET /api/state HTTP/1.1\r\nAuthorization: Bearer test-token\r\n\r\n");
    CHECK(state.find("200") != std::string::npos &&
              state.find("\"transport\"") != std::string::npos,
          "state route with token");

    std::string body = "{\"command\":\"set_bpm\",\"bpm\":128}";
    std::string cmd = service.handleRequest(
        "POST /api/command HTTP/1.1\r\nAuthorization: Bearer test-token\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
    CHECK(cmd.find("\"applied\":false") != std::string::npos,
          "command response carries applied:false");

    std::string upload = service.handleRequest(
        "POST /api/files/upload?path=WingmanQOL/uploads/a.wav HTTP/1.1\r\n"
        "Authorization: Bearer test-token\r\nContent-Length: 4\r\n\r\nRIFF");
    CHECK(upload.find("200") != std::string::npos, "upload into WingmanQOL ok");
    CHECK(fs::exists(root + "/WingmanQOL/uploads/a.wav"), "upload landed");

    std::string evil = service.handleRequest(
        "POST /api/files/upload?path=Projects/evil.xpj HTTP/1.1\r\n"
        "Authorization: Bearer test-token\r\nContent-Length: 4\r\n\r\nEVIL");
    CHECK(evil.find("403") != std::string::npos, "upload outside guard refused");
    CHECK(!fs::exists(root + "/Projects/evil.xpj"), "refused upload not written");

    std::string traversal = service.handleRequest(
        "GET /api/files/download?path=..%2F..%2Fetc%2Fpasswd HTTP/1.1\r\n"
        "Authorization: Bearer test-token\r\n\r\n");
    CHECK(traversal.find("403") != std::string::npos, "download traversal refused");

    std::string shot = service.handleRequest(
        "GET /api/screenshot HTTP/1.1\r\nAuthorization: Bearer test-token\r\n\r\n");
    CHECK(shot.find("X-Wingman-Placeholder: true") != std::string::npos &&
              shot.find("placeholder") != std::string::npos,
          "screenshot clearly labelled placeholder");

    bool upgrade = false;
    std::string ws = service.handleRequest(
        "GET /api/events HTTP/1.1\r\nAuthorization: Bearer test-token\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n", &upgrade);
    CHECK(upgrade && ws.find("101") != std::string::npos, "websocket upgrade ok");
  }

  std::printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
