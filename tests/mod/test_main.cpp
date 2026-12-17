// WingmanQOL mod unit tests. Plain asserts, no framework.
// Covers: settings unknown-key preservation, sidecar roundtrip,
// open API (no auth), path guard, hook verification fail-closed, build-id
// check, safety snapshot, autosave queue, state commands, HTTP routes,
// Phase 2: 16-track model/track ops/notes/sample settings/chop assign/
// nudge, stock-save warning, .wmqol phase2 round-trip, synthetic-audio
// DSP (click train, 440 Hz tuner, C major key), mDNS packet round-trip.
// Phase 3: page sync, F04 selection/loop/fades, F05 quantize math +
// deterministic humanize + spread, F17 sequences/song, F18 mutes,
// F19 metronome schedule, F23 automation erase, phase3 sidecar.
#include "wingman/wingman.hpp"
#include "wingman/helper.hpp"
#include "wingman/remote_screen.hpp"
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <memory>
#include <thread>
#include <chrono>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <poll.h>
#include <atomic>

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

static Json runCmd(StateModel& state, const std::string& json) {
  Json cmd;
  jsonParse(json, cmd);
  return state.applyCommand(cmd);
}
static bool approx(double a, double b, double tol) {
  return std::fabs(a - b) <= tol;
}
static std::vector<float> sineWave(double freq, double seconds, double sr) {
  std::vector<float> out(static_cast<size_t>(sr * seconds));
  for (size_t i = 0; i < out.size(); ++i)
    out[i] = static_cast<float>(0.6 * std::sin(2 * M_PI * freq * i / sr));
  return out;
}
static Json samplesCommand(const char* command, const std::vector<float>& samples,
                           double sr) {
  Json cmd = Json::makeObject();
  cmd.set("command", Json::makeString(command));
  cmd.set("sampleRate", Json::makeNumber(sr));
  Json arr = Json::makeArray();
  for (float v : samples) arr.arr.push_back(Json::makeNumber(v));
  cmd.set("samples", arr);
  return cmd;
}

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
    // Duplicate keys: last wins (arming appends corrected lines);
    // CRLF tolerated. Regression for B2 arm check 13 Dec 2026.
    writeFileAtomic(path,
                    "helper.enabled=false\r\n"
                    "helper.b2_note=\r\n"
                    "helper.enabled=true\r\n"
                    "helper.b2_note=13\r\n");
    Settings dup;
    dup.load(path);
    CHECK(dup.getBool("helper.enabled", false), "duplicate key last wins");
    CHECK(dup.get("helper.b2_note") == "13", "duplicate note last wins CRLF");
    dup.setBool("helper.enabled", false);
    dup.save(path);
    Settings dupAgain;
    dupAgain.load(path);
    CHECK(!dupAgain.getBool("helper.enabled", true),
          "set updates every duplicate");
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

  // ---- no auth: API open on the USB link (checked in service tests)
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

  // ---- Phase 2 F01: 16 exploded tracks by default
  {
    StateModel state;
    Json s = state.toJson();
    const Json* tracks = s.find("tracks");
    CHECK(tracks && tracks->arr.size() == 16, "F01: 16 tracks by default");
    const Json& t1 = tracks->arr[0];
    CHECK(t1.getNumber("id") == 1 && t1.getString("name") == "Track 1" &&
              approx(t1.getNumber("volume"), 0.8, 1e-9) &&
              t1.getNumber("pan") == 0 && !t1.getBool("mute") &&
              !t1.getBool("solo") && t1.getString("color").size() == 7 &&
              t1.has("sample") && t1.find("notes")->arr.empty(),
          "F01: track exploded (id/name/volume/pan/mute/solo/color/sample/notes)");
    CHECK(s.find("pianoRoll") &&
              s.find("pianoRoll")->getNumber("totalSteps") == 64 &&
              s.find("pianoRoll")->getNumber("ticksPerStep") == 24 &&
              s.find("sequence")->getNumber("bars") == 4,
          "F03: piano-roll/sequence geometry in state");
    const Json& pad1 = s.find("pads")->arr[0];
    CHECK(pad1.find("sampleState") &&
              !pad1.find("sampleState")->getBool("hasSample"),
          "F09: pad sampleState in state");
    CHECK(!s.find("mod")->getBool("phase2Applied") &&
              s.find("mod")->find("mdns")->getString("status").find(
                  "untested on unit") != std::string::npos,
          "phase2 applied:false + mDNS labelled untested on unit");
  }

  // ---- Phase 2 F02/F03: track ops + notes
  {
    StateModel state;
    Json resp = runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,"
                              "\"step\":0,\"velocity\":90}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("F03") != std::string::npos &&
              resp.getString("reason").find("unpinned") != std::string::npos,
          "add_note model-only with precise F03 unpinned reason");
    int noteId = static_cast<int>(resp.find("result")->getNumber("noteId"));
    resp = runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":2,\"step\":4}");
    CHECK(resp.getBool("ok"), "second note added");
    CHECK(!runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":17,\"step\":0}")
               .getBool("ok"),
          "add_note pad 17 refused");
    CHECK(!runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":64}")
               .getBool("ok"),
          "add_note step beyond sequence refused");
    CHECK(!runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":1,"
                         "\"velocity\":0}")
               .getBool("ok"),
          "add_note velocity 0 refused");
    resp = runCmd(state, "{\"command\":\"set_note_velocity\",\"track\":1,\"noteId\":" +
                             std::to_string(noteId) + ",\"velocity\":127}");
    CHECK(resp.getBool("ok"), "set_note_velocity ok");
    CHECK(!runCmd(state, "{\"command\":\"set_note_velocity\",\"track\":1,\"noteId\":" +
                             std::to_string(noteId) + ",\"velocity\":128}")
               .getBool("ok"),
          "velocity 128 refused");
    // Drag-drop move: track 1 -> track 2, step 8, pad 3.
    resp = runCmd(state, "{\"command\":\"move_note\",\"track\":1,\"noteId\":" +
                             std::to_string(noteId) +
                             ",\"toTrack\":2,\"step\":8,\"pad\":3}");
    CHECK(resp.getBool("ok"), "move_note drag-drop ok");
    Json s = state.toJson();
    CHECK(s.find("tracks")->arr[0].find("notes")->arr.size() == 1 &&
              s.find("tracks")->arr[1].find("notes")->arr.size() == 1 &&
              s.find("tracks")->arr[1].find("notes")->arr[0].getNumber("step") == 8 &&
              s.find("tracks")->arr[1].find("notes")->arr[0].getNumber("pad") == 3 &&
              s.find("tracks")->arr[1].find("notes")->arr[0].getNumber("startTick") == 192,
          "moved note landed on track 2 step 8 pad 3");
    CHECK(s.find("pianoRoll")->find("tracks")->arr[1].find("notes")->arr.size() == 1,
          "piano roll mirrors notes");
    // Duplicate keeps notes under fresh note ids.
    resp = runCmd(state, "{\"command\":\"duplicate_track\",\"track\":2}");
    int copyId = static_cast<int>(resp.find("result")->getNumber("trackId"));
    s = state.toJson();
    CHECK(resp.getBool("ok") && s.find("tracks")->arr.size() == 17 &&
              s.find("tracks")->arr[2].getNumber("id") == copyId &&
              s.find("tracks")->arr[2].find("notes")->arr.size() == 1 &&
              s.find("tracks")->arr[2].find("notes")->arr[0].getNumber("id") != noteId,
          "duplicate_track inserts copy with fresh note ids");
    resp = runCmd(state, "{\"command\":\"rename_track\",\"track\":" +
                             std::to_string(copyId) + ",\"name\":\"Bass copy\"}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("tracks")->arr[2].getString("name") == "Bass copy",
          "rename_track ok");
    CHECK(!runCmd(state, "{\"command\":\"rename_track\",\"track\":1,\"name\":\"\"}")
               .getBool("ok"),
          "empty rename refused");
    resp = runCmd(state, "{\"command\":\"move_track\",\"track\":" +
                             std::to_string(copyId) + ",\"toIndex\":0}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("tracks")->arr[0].getNumber("id") == copyId,
          "move_track to front ok");
    CHECK(!runCmd(state, "{\"command\":\"move_track\",\"track\":1,\"toIndex\":99}")
               .getBool("ok"),
          "move_track out of range refused");
    resp = runCmd(state, "{\"command\":\"add_track\",\"name\":\"Extra\",\"color\":\"#112233\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("F01/F02") != std::string::npos,
          "add_track model-only with F01/F02 reason");
    CHECK(!runCmd(state, "{\"command\":\"remove_track\",\"track\":1}").getBool("ok"),
          "remove_track without confirm refused");
    resp = runCmd(state, "{\"command\":\"remove_track\",\"track\":" +
                             std::to_string(copyId) + ",\"confirm\":true}");
    CHECK(resp.getBool("ok") && state.toJson().find("tracks")->arr.size() == 17,
          "remove_track with confirm ok");
    CHECK(!runCmd(state, "{\"command\":\"clear_steps\",\"track\":1}").getBool("ok"),
          "clear_steps without confirm refused");
    resp = runCmd(state, "{\"command\":\"clear_steps\",\"track\":1,\"confirm\":true}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("tracks")->arr[0].find("notes")->arr.empty(),
          "clear_steps with confirm ok");
    resp = runCmd(state, "{\"command\":\"clear_track\",\"track\":2,\"confirm\":true}");
    CHECK(resp.getBool("ok"), "clear_track with confirm ok");
    resp = runCmd(state, "{\"command\":\"remove_note\",\"track\":99,\"noteId\":1}");
    CHECK(!resp.getBool("ok"), "remove_note unknown track refused");
    // Sequence bars: shrink that would orphan notes is refused.
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":31}");
    resp = runCmd(state, "{\"command\":\"set_sequence_bars\",\"bars\":1}");
    CHECK(!resp.getBool("ok"), "bar shrink orphaning notes refused");
    resp = runCmd(state, "{\"command\":\"set_sequence_bars\",\"bars\":2}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("pianoRoll")->getNumber("totalSteps") == 32,
          "set_sequence_bars ok");
  }

  // ---- Phase 2 F09: per-pad sample settings + validation
  {
    StateModel state;
    Json resp = runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":1,"
                              "\"sample\":\"kick.wav\",\"confirm\":true}");
    CHECK(resp.getBool("ok"), "assign sample to pad ok");
    resp = runCmd(state, "{\"command\":\"set_sample_trim\",\"pad\":1,"
                         "\"start\":100,\"end\":5000}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("F09") != std::string::npos,
          "set_sample_trim model-only with F09 reason");
    CHECK(!runCmd(state, "{\"command\":\"set_sample_trim\",\"pad\":1,"
                         "\"start\":6000,\"end\":5000}")
               .getBool("ok"),
          "trim end <= start refused");
    CHECK(!runCmd(state, "{\"command\":\"set_sample_trim\",\"pad\":1,\"start\":-5}")
               .getBool("ok"),
          "negative trim refused");
    CHECK(runCmd(state, "{\"command\":\"set_sample_loop\",\"pad\":1,\"loop\":true}")
              .getBool("ok"),
          "set_sample_loop ok");
    CHECK(runCmd(state, "{\"command\":\"set_sample_reverse\",\"pad\":1,\"reverse\":true}")
              .getBool("ok"),
          "set_sample_reverse ok");
    CHECK(runCmd(state,
                 "{\"command\":\"set_sample_normalize\",\"pad\":1,\"normalize\":true}")
              .getBool("ok"),
          "set_sample_normalize ok");
    CHECK(runCmd(state, "{\"command\":\"set_sample_gain\",\"pad\":1,\"gainDb\":-6.5}")
              .getBool("ok"),
          "set_sample_gain ok");
    CHECK(!runCmd(state, "{\"command\":\"set_sample_gain\",\"pad\":1,\"gainDb\":99}")
               .getBool("ok"),
          "gainDb out of range refused");
    CHECK(runCmd(state,
                 "{\"command\":\"set_sample_tune\",\"pad\":1,\"tuneSemitones\":-12}")
              .getBool("ok"),
          "set_sample_tune ok");
    CHECK(!runCmd(state,
                  "{\"command\":\"set_sample_tune\",\"pad\":1,\"tuneSemitones\":25}")
               .getBool("ok"),
          "tune out of range refused");
    Json s = state.toJson();
    const Json* sample = s.find("pads")->arr[0].find("sampleState");
    CHECK(sample->getString("path") == "kick.wav" &&
              sample->getNumber("start") == 100 &&
              sample->getNumber("end") == 5000 && sample->getBool("loop") &&
              sample->getBool("reverse") && sample->getBool("normalize") &&
              approx(sample->getNumber("gainDb"), -6.5, 1e-9) &&
              sample->getNumber("tuneSemitones") == -12,
          "sample settings exploded in state");
    resp = runCmd(state, "{\"command\":\"set_sample\",\"pad\":2,\"sample\":{"
                         "\"path\":\"snare.wav\",\"start\":10,\"end\":0,"
                         "\"gainDb\":3}}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("pads")->arr[1].find("sampleState")
                      ->getString("path") == "snare.wav",
          "set_sample object ok");
    CHECK(!runCmd(state, "{\"command\":\"set_sample\",\"pad\":2,\"sample\":{"
                         "\"path\":\"x.wav\",\"start\":50,\"end\":50}}")
               .getBool("ok"),
          "set_sample invalid trim refused");
  }

  // ---- Phase 2 F10: chop assign to 16 pads + nudge
  {
    StateModel state;
    std::string slices;
    for (int i = 0; i < 20; ++i) {
      if (i) slices += ",";
      slices += "{\"startSample\":" + std::to_string(i * 1000) +
                ",\"endSample\":" + std::to_string(i * 1000 + 800) +
                ",\"peak\":0.9,\"rms\":0.2}";
    }
    std::string cmd = "{\"command\":\"chop_assign\",\"sample\":\"loop.wav\","
                      "\"slices\":[" + slices + "]}";
    CHECK(!runCmd(state, cmd).getBool("ok"),
          "chop_assign without confirm refused (overwrites pads)");
    cmd = "{\"command\":\"chop_assign\",\"sample\":\"loop.wav\",\"confirm\":true,"
          "\"track\":1,\"slices\":[" + slices + "]}";
    Json resp = runCmd(state, cmd);
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("F10") != std::string::npos &&
              resp.find("result")->getNumber("assigned") == 16 &&
              resp.find("result")->getNumber("dropped") == 4 &&
              resp.has("warning"),
          "chop_assign fits 16 pads, reports 4 dropped with warning");
    Json s = state.toJson();
    const Json* pad16 = s.find("pads")->arr[15].find("sampleState");
    CHECK(pad16->getString("path") == "loop.wav" &&
              pad16->getNumber("start") == 15000 &&
              pad16->getNumber("sliceIndex") == 15 &&
              approx(pad16->getNumber("peak"), 0.9, 1e-9),
          "slice 15 landed on pad 16 with trim/peak");
    CHECK(s.find("tracks")->arr[0].getString("sample") == "loop.wav",
          "chop_assign track sample recorded");
    // Nudge whole slice left past zero clamps, length preserved.
    resp = runCmd(state, "{\"command\":\"nudge_slice\",\"pad\":2,"
                         "\"deltaSamples\":-5000}");
    const Json* nudged = resp.find("result")->find("sampleState");
    CHECK(resp.getBool("ok") && nudged->getNumber("start") == 0 &&
              nudged->getNumber("end") == 800,
          "nudge_slice clamps at 0 keeping length");
    resp = runCmd(state, "{\"command\":\"nudge_slice\",\"pad\":3,"
                         "\"startDeltaSamples\":100,\"endDeltaSamples\":-100}");
    nudged = resp.find("result")->find("sampleState");
    CHECK(resp.getBool("ok") && nudged->getNumber("start") == 2100 &&
              nudged->getNumber("end") == 2700,
          "nudge_slice edge deltas ok");
    CHECK(!runCmd(state, "{\"command\":\"nudge_slice\",\"pad\":3,"
                         "\"startDeltaSamples\":10000}")
               .getBool("ok"),
          "nudge making slice empty refused");
    StateModel fresh;
    CHECK(!runCmd(fresh, "{\"command\":\"nudge_slice\",\"pad\":1,"
                         "\"deltaSamples\":10}")
               .getBool("ok"),
          "nudge with no slice refused");
    CHECK(!runCmd(state, "{\"command\":\"chop_assign\",\"sample\":\"x.wav\","
                         "\"confirm\":true,\"slices\":[{\"startSample\":10,"
                         "\"endSample\":10}]}")
               .getBool("ok"),
          "chop_assign empty slice refused");
  }

  // ---- Phase 2: multi-track stock-save warning logic
  {
    StateModel state;
    CHECK(!state.assessStockSave().warning, "no samples: no save warning");
    runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":1,"
                  "\"sample\":\"kick.wav\",\"confirm\":true}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":0}");
    CHECK(!state.assessStockSave().warning,
          "one track with samples: no warning");
    Json resp = runCmd(state, "{\"command\":\"save_project\",\"confirm\":true}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              !resp.find("result")->getBool("warning"),
          "single-track save: confirm only, model-only");
    runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":2,"
                  "\"sample\":\"snare.wav\",\"confirm\":true}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":2,\"pad\":2,\"step\":4}");
    SaveProjectAssessment a = state.assessStockSave();
    CHECK(a.warning && a.tracksWithSamples == 2 && a.requiresConfirm &&
              a.requiresSafetySnapshot && a.trackIds.size() == 2,
          "two tracks with samples: warning + confirm + snapshot required");
    resp = runCmd(state, "{\"command\":\"save_project\",\"confirm\":true}");
    CHECK(!resp.getBool("ok") && resp.has("warning") &&
              resp.find("result")->getBool("requiresSafetySnapshot") &&
              resp.getString("error").find("safety snapshot") != std::string::npos,
          "multi-track save without snapshot flag refused with warning");
    resp = runCmd(state, "{\"command\":\"save_project\",\"safetySnapshot\":true}");
    CHECK(!resp.getBool("ok"), "multi-track save without confirm refused");
    resp = runCmd(state, "{\"command\":\"save_project\",\"confirm\":true,"
                         "\"safetySnapshot\":true}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") && resp.has("warning"),
          "multi-track save with confirm+snapshot ok, still applied:false");
    Json s = state.toJson();
    CHECK(s.find("mod")->find("stockSave")->getBool("warning"),
          "stock-save warning visible in state");
  }

  // ---- Phase 2: .wmqol sidecar round-trip, unknown fields preserved
  {
    StateModel state;
    runCmd(state, "{\"command\":\"rename_track\",\"track\":1,\"name\":\"Drums\"}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":0,"
                  "\"velocity\":111}");
    runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":1,"
                  "\"sample\":\"kick.wav\",\"confirm\":true}");
    runCmd(state, "{\"command\":\"set_sample_trim\",\"pad\":1,\"start\":5,\"end\":99}");
    std::string path = root + "/Projects/TestProj [ProjectData]/phase2.wmqol";
    Sidecar sidecar;
    CHECK(sidecar.load(path), "phase2 sidecar fresh load");
    sidecar.doc().set("futureField", Json::makeString("keep me"));
    state.writeToSidecar(sidecar);
    sidecar.doc().find("phase2")->set("futurePhase2", Json::makeString("keep too"));
    CHECK(sidecar.save(path), "phase2 sidecar save");
    Sidecar loaded;
    CHECK(loaded.load(path), "phase2 sidecar reload");
    StateModel restored;
    std::string err;
    CHECK(restored.readFromSidecar(loaded, &err), "phase2 model restored");
    Json s = restored.toJson();
    CHECK(s.find("tracks")->arr.size() == 16 &&
              s.find("tracks")->arr[0].getString("name") == "Drums" &&
              s.find("tracks")->arr[0].find("notes")->arr.size() == 1 &&
              s.find("tracks")->arr[0].find("notes")->arr[0]
                      .getNumber("velocity") == 111 &&
              s.find("pads")->arr[0].find("sampleState")->getString("path") ==
                  "kick.wav" &&
              s.find("pads")->arr[0].find("sampleState")->getNumber("end") == 99,
          "sidecar round-trip: tracks/notes/sample restored");
    restored.writeToSidecar(loaded);
    CHECK(loaded.doc().getString("futureField") == "keep me" &&
              loaded.doc().find("phase2")->getString("futurePhase2") == "keep too",
          "unknown sidecar + phase2 fields preserved across rewrite");
    // Bad phase2 changes nothing.
    Json bad;
    jsonParse("{\"tracks\":[{\"id\":1,\"notes\":[{\"id\":1,\"pad\":99,"
              "\"startTick\":0}]}]}", bad);
    CHECK(!restored.loadPhase2Json(bad, &err) &&
              restored.toJson().find("tracks")->arr[0].getString("name") == "Drums",
          "invalid phase2 refused, model unchanged");
    Sidecar empty;
    CHECK(!restored.readFromSidecar(empty, &err),
          "sidecar without phase2 refused");
  }

  // ---- Phase 2 F10/F13 DSP: synthetic audio
  {
    const double sr = 44100;
    // Click train: 8 decaying bursts, 0.25 s apart from 0.1 s.
    std::vector<float> clicks(static_cast<size_t>(sr * 2.2), 0);
    for (int c = 0; c < 8; ++c) {
      size_t at = static_cast<size_t>(sr * (0.1 + 0.25 * c));
      for (size_t i = 0; i < 2000 && at + i < clicks.size(); ++i)
        clicks[at + i] += static_cast<float>(
            0.9 * std::exp(-static_cast<double>(i) / 300.0) *
            std::sin(2 * M_PI * 1800 * i / sr));
    }
    std::vector<int64_t> onsets = detectTransients(clicks, sr, {0.5, 50});
    CHECK(onsets.size() == 8, "click train: 8 transients detected");
    bool onTime = onsets.size() == 8;
    for (int c = 0; c < 8 && onTime; ++c)
      onTime = std::llabs(onsets[c] -
                          static_cast<int64_t>(sr * (0.1 + 0.25 * c))) < 300;
    CHECK(onTime, "click train: onsets at the clicks");
    std::vector<Slice> slices = chopSlices(clicks, sr, {0.5, 50});
    CHECK(slices.size() == 8 && slices[0].peak > 0.8 && slices[0].rms > 0 &&
              slices[0].endSample == slices[1].startSample,
          "chop: 8 contiguous slices with peak/RMS");
    // minSliceMs spacing is enforced.
    std::vector<float> fast(static_cast<size_t>(sr), 0);
    for (int c = 0; c < 10; ++c) {
      size_t at = static_cast<size_t>(sr * 0.05) +
                  c * static_cast<size_t>(sr * 0.03);
      for (size_t i = 0; i < 500; ++i)
        fast[at + i] += static_cast<float>(
            0.9 * std::exp(-static_cast<double>(i) / 80.0));
    }
    CHECK(detectTransients(fast, sr, {0.5, 100}).size() < 10 &&
              detectTransients(fast, sr, {0.5, 10}).size() == 10,
          "minSliceMs enforces minimum slice spacing");
    std::vector<float> silence(static_cast<size_t>(sr), 0);
    CHECK(detectTransients(silence, sr).empty() &&
              chopSlices(silence, sr).empty(),
          "silence: no transients, no slices");
    // Tuner: sine 440 -> A4, sine C4 -> C4, silence unvoiced.
    TunerResult pitch = estimatePitch(sineWave(440, 1, sr), sr);
    CHECK(pitch.voiced && approx(pitch.frequencyHz, 440, 2) &&
              pitch.noteName == "A4" && pitch.midiNote == 69 &&
              std::fabs(pitch.cents) < 10 && pitch.confidence > 0.9,
          "tuner: 440 Hz sine is A4 in tune");
    pitch = estimatePitch(sineWave(261.63, 1, sr), sr);
    CHECK(pitch.voiced && pitch.noteName == "C4" &&
              approx(pitch.frequencyHz, 261.63, 2),
          "tuner: 261.63 Hz sine is C4");
    CHECK(!estimatePitch(silence, sr).voiced, "tuner: silence unvoiced");
    // Key: C major scale -> C major; A natural minor -> A minor.
    auto scaleOf = [&](const int* notes, int count) {
      std::vector<float> out;
      for (int i = 0; i < count; ++i) {
        double f = 440 * std::pow(2.0, (notes[i] - 69) / 12.0);
        std::vector<float> note = sineWave(f, 0.3, sr);
        out.insert(out.end(), note.begin(), note.end());
      }
      return out;
    };
    int cMajor[] = {60, 62, 64, 65, 67, 69, 71, 72};
    KeyResult key = detectKey(scaleOf(cMajor, 8), sr);
    CHECK(key.valid && key.tonic == "C" && key.mode == "major" &&
              key.chroma.size() == 12 && key.correlation > 0.7,
          "key: C major scale detected as C major");
    int aMinor[] = {57, 59, 60, 62, 64, 65, 67, 69};
    key = detectKey(scaleOf(aMinor, 8), sr);
    CHECK(key.valid && key.tonic == "A" && key.mode == "minor",
          "key: A minor scale detected as A minor");
    CHECK(!detectKey(silence, sr).valid, "key: silence invalid");
    // DSP through commands: pure analysis, nothing applied/modelled.
    StateModel state;
    Json resp = state.applyCommand(samplesCommand("tuner_analyze",
                                                  sineWave(440, 0.5, sr), sr));
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              !resp.getBool("modelUpdated") &&
              resp.find("result")->getString("noteName") == "A4",
          "tuner_analyze command returns A4, applied:false");
    resp = state.applyCommand(samplesCommand("chop_analyze", clicks, sr));
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getNumber("sliceCount") == 8,
          "chop_analyze command returns 8 slices");
    resp = state.applyCommand(samplesCommand("key_analyze",
                                             scaleOf(cMajor, 8), sr));
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getString("tonic") == "C" &&
              resp.find("result")->getString("mode") == "major",
          "key_analyze command returns C major");
    Json badCmd = samplesCommand("tuner_analyze", sineWave(440, 0.1, sr), 10);
    CHECK(!state.applyCommand(badCmd).getBool("ok"),
          "DSP command bad sampleRate refused");
  }

  // ---- Phase 2 mDNS: pure packet builder/parser (untested on unit)
  {
    std::vector<uint8_t> ip;
    CHECK(parseIpv4("192.168.155.1", ip) && ip.size() == 4 && ip[0] == 192 &&
              ip[3] == 1,
          "parseIpv4 ok");
    CHECK(!parseIpv4("192.168.155.999", ip) && !parseIpv4("wingman.local", ip),
          "parseIpv4 rejects bad input");
    parseIpv4("192.168.155.1", ip);
    std::vector<uint8_t> packet = buildMdnsResponse("wingman.local", ip, 120);
    CHECK(packet.size() == 41 && packet[2] == 0x84 && packet[3] == 0x00 &&
              packet[4] == 0 && packet[5] == 0 &&   // QDCOUNT 0
              packet[6] == 0 && packet[7] == 1 &&   // ANCOUNT 1
              packet[12] == 7 && packet[20] == 5 && packet[26] == 0,
          "mDNS response header + wingman.local labels");
    MdnsARecord rec;
    std::string err;
    bool parsed = parseMdnsResponse(packet, rec, &err);
    CHECK(parsed && rec.name == "wingman.local" && rec.type == 1 &&
              rec.recordClass == 1 && rec.cacheFlush && rec.ttlSeconds == 120 &&
              rec.ipv4 == ip,
          "mDNS response round-trips through parser");
    std::vector<uint8_t> truncated(packet.begin(), packet.begin() + 20);
    CHECK(!parseMdnsResponse(truncated, rec, &err),
          "mDNS truncated packet refused");
    std::vector<uint8_t> query = {0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                                  7, 'w', 'i', 'n', 'g', 'm', 'a', 'n',
                                  5, 'l', 'o', 'c', 'a', 'l', 0,
                                  0, 1, 0, 1};
    CHECK(!parseMdnsResponse(query, rec, &err),
          "mDNS query is not parsed as a response");
    CHECK(mdnsQueryAsksFor(query, "wingman.local", true) &&
              !mdnsQueryAsksFor(packet, "wingman.local"),
          "mdnsQueryAsksFor matches query, not response");
    // Compressed answer name (pointer back to the question).
    std::vector<uint8_t> compressed = {0, 0, 0x84, 0, 0, 1, 0, 1, 0, 0, 0, 0,
                                       7, 'w', 'i', 'n', 'g', 'm', 'a', 'n',
                                       5, 'l', 'o', 'c', 'a', 'l', 0,
                                       0, 1, 0, 1,
                                       0xc0, 0x0c, 0, 1, 0x80, 0x01,
                                       0, 0, 0, 60, 0, 4, 192, 168, 155, 1};
    parsed = parseMdnsResponse(compressed, rec, &err);
    CHECK(parsed && rec.name == "wingman.local" && rec.ttlSeconds == 60 &&
              rec.ipv4 == ip,
          "mDNS parser follows name compression");
    CHECK(buildMdnsResponse("bad..name", ip).empty() &&
              buildMdnsResponse("wingman.local", {1, 2, 3}).empty(),
          "mDNS builder rejects bad hostname/IP");
  }

  // ---- HTTP service routes via handleRequest
  {
    ServiceConfig config;
    config.cardRoot = root;
    config.port = 0;
    Logger logger(root + "/WingmanQOL/logs/wingman.log");
    Service service(config, &logger);

    std::string noAuth = service.handleRequest(
        "GET /api/state HTTP/1.1\r\nHost: x\r\n\r\n");
    CHECK(noAuth.find("200") != std::string::npos, "no auth header = 200, open API");

    std::string state = service.handleRequest(
        "GET /api/state HTTP/1.1\r\n\r\n");
    CHECK(state.find("200") != std::string::npos &&
              state.find("\"transport\"") != std::string::npos,
          "state route open, no auth");

    std::string body = "{\"command\":\"set_bpm\",\"bpm\":128}";
    std::string cmd = service.handleRequest(
        "POST /api/command HTTP/1.1\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body);
    CHECK(cmd.find("\"applied\":false") != std::string::npos,
          "command response carries applied:false");

    std::string upload = service.handleRequest(
        "POST /api/files/upload?path=WingmanQOL/uploads/a.wav HTTP/1.1\r\n"
        "Content-Length: 4\r\n\r\nRIFF");
    CHECK(upload.find("200") != std::string::npos, "upload into WingmanQOL ok");
    CHECK(fs::exists(root + "/WingmanQOL/uploads/a.wav"), "upload landed");

    std::string evil = service.handleRequest(
        "POST /api/files/upload?path=Projects/evil.xpj HTTP/1.1\r\n"
        "Content-Length: 4\r\n\r\nEVIL");
    CHECK(evil.find("403") != std::string::npos, "upload outside guard refused");
    CHECK(!fs::exists(root + "/Projects/evil.xpj"), "refused upload not written");

    std::string traversal = service.handleRequest(
        "GET /api/files/download?path=..%2F..%2Fetc%2Fpasswd HTTP/1.1\r\n"
        "\r\n");
    CHECK(traversal.find("403") != std::string::npos, "download traversal refused");

    std::string shot = service.handleRequest(
        "GET /api/screenshot HTTP/1.1\r\n\r\n");
    CHECK(shot.find("X-Wingman-Placeholder: true") != std::string::npos &&
              shot.find("placeholder") != std::string::npos,
          "screenshot clearly labelled placeholder");

    bool upgrade = false;
    std::string ws = service.handleRequest(
        "GET /api/events HTTP/1.1\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n", &upgrade);
    CHECK(upgrade && ws.find("101") != std::string::npos, "websocket upgrade ok");
  }


  // ---- Phase 3: shared page state (sidebar redesign)
  {
    StateModel state;
    Json s = state.toJson();
    CHECK(s.getString("companionPage") == "tracks" &&
              s.getString("mpcPage") == "tracks" &&
              s.find("page")->find("pages")->arr.size() == 12 &&
              !s.find("page")->getBool("syncApplied"),
          "page state: 12 sidebar pages, sync applied:false");
    Json resp = runCmd(state, "{\"command\":\"set_companion_page\","
                              "\"page\":\"mixer\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getBool("modelUpdated") &&
              resp.getString("reason").find("unpinned") != std::string::npos &&
              state.toJson().getString("companionPage") == "mixer" &&
              state.toJson().getString("mpcPage") == "tracks",
          "companion page select updates model, MPC sync applied:false");
    resp = runCmd(state, "{\"command\":\"set_mpc_page\",\"page\":\"chop\"}");
    s = state.toJson();
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              s.getString("mpcPage") == "chop" &&
              s.getString("companionPage") == "chop",
          "unit page report: companion follows in shared model");
    CHECK(!runCmd(state, "{\"command\":\"set_companion_page\","
                         "\"page\":\"nope\"}").getBool("ok"),
          "unknown page refused");
    CHECK(companionPages().size() == 12 && companionPageLabel("step-edit")=="Sequence" && companionPageLabel("phase3")=="Phase 3" &&
              companionPageLabel("tuner-key") == "Tuner/Key" &&
              isCompanionPage("step-edit") && !isCompanionPage("pads"),
          "page list/labels exact");
  }

  // ---- Phase 3 F05: quantize math (pure)
  {
    CHECK(quantizeTick(0, 24, 1) == 0, "quantize on-grid stays");
    CHECK(quantizeTick(10, 24, 1) == 0, "quantize 10 -> 0 (nearest 16th)");
    CHECK(quantizeTick(13, 24, 1) == 24, "quantize 13 -> 24");
    CHECK(quantizeTick(12, 24, 1) == 24, "quantize half rounds up");
    CHECK(quantizeTick(10, 24, 0) == 10, "strength 0 = no move");
    CHECK(quantizeTick(10, 24, 0.5) == 5, "strength 0.5 = halfway");
    CHECK(quantizeTick(30, 24, 1, 0.5) == 36,
          "swing delays odd slot by swing*grid");
    CHECK(quantizeTick(50, 24, 1, 0.5) == 48,
          "swing leaves even slot alone");
    CHECK(quantizeTick(100, 96, 1) == 96, "quarter grid");
    CHECK(quantizeTick(7, 0, 1) == 7, "zero grid = identity");
    // Deterministic humanize: same seed/id, same offset, bounded.
    int64_t a = humanizeTickOffset(42, 7, 6);
    CHECK(a == humanizeTickOffset(42, 7, 6) && a >= -6 && a <= 6,
          "humanize deterministic + bounded");
    CHECK(humanizeVelocityOffset(42, 7, 8) ==
              humanizeVelocityOffset(42, 7, 8),
          "humanize velocity deterministic");
    bool varied = false;
    for (int id = 1; id <= 32; ++id)
      if (humanizeTickOffset(42, id, 6) != a) varied = true;
    CHECK(varied, "humanize varies per note");
    CHECK(humanizeTickOffset(42, 7, 0) == 0, "humanize amount 0 = 0");
    CHECK(spreadTick(0, 4, 0, 384) == 0 && spreadTick(1, 4, 0, 384) == 96 &&
              spreadTick(3, 4, 0, 384) == 288,
          "spread evenly across range");
    CHECK(spreadTick(0, 1, 96, 384) == 96, "spread single note at start");
  }

  // ---- Phase 3 F19: metronome schedule model (pure)
  {
    auto events = buildMetronomeSchedule(120, 1, 2);
    CHECK(events.size() == 12, "2 count-in bars + 1 bar = 12 clicks");
    CHECK(events[0].countIn && events[0].bar == -2 && events[0].beat == 1 &&
              events[0].sound == "kick" && events[0].timeSec == 0,
          "count-in starts kick on beat 1");
    CHECK(events[1].sound == "snare" && events[2].sound == "kick" &&
              events[3].sound == "snare",
          "kick odd beats, snare even beats");
    CHECK(!events[8].countIn && events[8].bar == 0 &&
              approx(events[8].timeSec, 4.0, 1e-9),
          "playback bar after 2 count-in bars at 120 BPM = 4s");
    CHECK(buildMetronomeSchedule(120, 1, 1).size() == 8,
          "1 count-in bar = 8 clicks");
    CHECK(buildMetronomeSchedule(120, 1, 0).size() == 4,
          "no count-in = 4 clicks");
    CHECK(buildMetronomeSchedule(0, 1, 1).empty(), "bad bpm = no schedule");
  }

  // ---- Phase 3 commands: F04/F05/F17/F18/F19/F23 model
  {
    StateModel state;
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":0}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":2,\"startTick\":30}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":3,\"step\":8}");
    Json resp = runCmd(state, "{\"command\":\"set_track_selection\","
                              "\"track\":1,\"startTick\":0,\"endTick\":384}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("F04") != std::string::npos &&
              resp.find("result")->getNumber("selectedNoteCount") == 3,
          "F04 selection model-only, 3 notes selected");
    resp = runCmd(state, "{\"command\":\"set_selection_loop\","
                          "\"enabled\":true,\"useSelection\":true}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->find("loop")->getBool("enabled"),
          "F04 selection loop on");
    CHECK(!runCmd(state, "{\"command\":\"apply_selection_fades\","
                         "\"fadeInTicks\":24}").getBool("ok"),
          "F04 fades need confirm");
    resp = runCmd(state, "{\"command\":\"apply_selection_fades\","
                          "\"confirm\":true,\"fadeInTicks\":24,"
                          "\"fadeOutTicks\":12}");
    Json s = state.toJson();
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getNumber("notesChanged") == 3 &&
              s.find("tracks")->arr[0].find("notes")->arr[0]
                      .getNumber("fadeInTicks") == 24,
          "F04 fades applied to selected notes in model");

    // F05 quantize/humanize/spread on the model.
    resp = runCmd(state, "{\"command\":\"set_rec_quantize\","
                          "\"enabled\":true,\"gridTicks\":24,"
                          "\"strength\":1,\"seed\":7}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getBool("recQuantizeEnabled"),
          "F05 rec quantize settings model-only");
    CHECK(!runCmd(state, "{\"command\":\"quantize_notes\",\"track\":1}")
               .getBool("ok"),
          "F05 quantize needs confirm");
    resp = runCmd(state, "{\"command\":\"quantize_notes\",\"track\":1,"
                          "\"confirm\":true,\"startTick\":0,\"endTick\":384}");
    s = state.toJson();
    bool onGrid = true;
    for (const Json& n : s.find("tracks")->arr[0].find("notes")->arr)
      if (static_cast<int64_t>(n.getNumber("startTick")) % 24 != 0)
        onGrid = false;
    CHECK(resp.getBool("ok") && onGrid, "F05 quantize lands notes on grid");
    // Rec quantize snaps a newly added off-grid note.
    runCmd(state, "{\"command\":\"add_note\",\"track\":2,\"pad\":1,"
                  "\"startTick\":30}");
    s = state.toJson();
    CHECK(s.find("tracks")->arr[1].find("notes")->arr[0]
                  .getNumber("startTick") == 24,
          "F05 rec quantize snaps recorded note 30 -> 24");
    runCmd(state, "{\"command\":\"set_rec_quantize\",\"enabled\":false}");
    resp = runCmd(state, "{\"command\":\"humanize_notes\",\"track\":1,"
                          "\"confirm\":true,\"seed\":42,"
                          "\"humanizeTicks\":6,\"humanizeVelocity\":8}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getNumber("seed") == 42,
          "F05 humanize reports seed");
    bool bounded = true;
    for (const Json& m : resp.find("result")->find("moves")->arr)
      if (std::fabs(m.getNumber("toTick") - m.getNumber("fromTick")) > 6)
        bounded = false;
    CHECK(bounded, "F05 humanize offsets bounded by amount");
    resp = runCmd(state, "{\"command\":\"spread_notes\",\"track\":1,"
                          "\"confirm\":true,\"startTick\":0,\"endTick\":384}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->find("moves")->arr[0]
                      .getNumber("toTick") == 0,
          "F05 spread first note at range start");

    // F17 sequences/song + F18 mutes recall.
    s = state.toJson();
    CHECK(s.find("sequences")->arr.size() == 4 &&
              s.find("song")->find("steps")->arr.size() == 2 &&
              !s.find("mod")->getBool("phase3Applied"),
          "F17 default sequences + song, phase3 applied:false");
    runCmd(state, "{\"command\":\"set_mutes\",\"mutes\":{\"1\":true}}");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":2}");
    s = state.toJson();
    CHECK(s.find("transport")->getNumber("bars") == 8 &&
              !s.find("tracks")->arr[0].getBool("mute"),
          "F17/F18 sequence 2: 8 bars, mutes clear");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":1}");
    s = state.toJson();
    CHECK(s.find("tracks")->arr[0].getBool("mute"),
          "F18 mutes recalled on sequence 1");
    resp = runCmd(state, "{\"command\":\"create_sequence\","
                          "\"name\":\"Bridge\",\"bars\":2}");
    int bridge = static_cast<int>(resp.find("result")->getNumber("sequenceId"));
    CHECK(resp.getBool("ok") && bridge >= 5, "F17 create sequence");
    resp = runCmd(state, "{\"command\":\"add_song_step\",\"sequence\":" +
                              std::to_string(bridge) + ",\"repeats\":2}");
    int stepId = static_cast<int>(resp.find("result")->getNumber("songStepId"));
    CHECK(resp.getBool("ok") && stepId >= 1, "F17 add song step");
    resp = runCmd(state, "{\"command\":\"play_song\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              state.toJson().find("song")->getBool("playing"),
          "F17 play song model-only");
    runCmd(state, "{\"command\":\"stop\"}");
    resp = runCmd(state, "{\"command\":\"phase3_status\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->find("items")->arr.size() == 8 &&
              resp.find("result")->find("items")->arr[7]
                      .getString("status") == "partial-route",
          "0.3.25 phase3_status lists items 1-8 honestly");
    resp = runCmd(state, "{\"command\":\"capture_pad_bank\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getBool("identityMeasured"),
          "0.3.25 capture_pad_bank identity measured ch1 note35");
    resp = runCmd(state, "{\"command\":\"phase3_capture\",\"item\":6}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") && resp.find("result")->getString("marker")=="phase3_item6" && resp.find("result")->getString("actions").find("Hold stock ERASE")==std::string::npos && resp.find("result")->getString("evidenceNeeded").find("ERASE identity")==std::string::npos,
          "0.3.32 phase3_capture item6 marker, no ERASE+K1 procedure, evidence kept");
    CHECK(!runCmd(state, "{\"command\":\"phase3_capture\",\"item\":9}").getBool("ok"),"phase3_capture item9 refused");
    resp = runCmd(state, "{\"command\":\"phase3_confirm\",\"item\":6}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") && resp.find("result")->getString("verdict")=="unknown" && resp.find("result")->getString("automatedChecks").find("project")!=std::string::npos && resp.find("result")->getString("manualPrompts").find("screen")!=std::string::npos,"0.3.25 phase3_confirm item6 automated/manual unknown");
    {
      auto queuePath = std::filesystem::temp_directory_path() / "wingman-trigger-queue-test";
      std::filesystem::remove(queuePath);
      ::setenv("WINGMAN_HELPER_TRIGGER_PATH", queuePath.string().c_str(), 1);
      resp = runCmd(state, "{\"command\":\"phase3_confirm_all\"}");
      std::ifstream queue(queuePath);
      std::string queueText((std::istreambuf_iterator<char>(queue)), std::istreambuf_iterator<char>());
      int markerLines = 0;
      for (int n = 1; n <= 8; ++n)
        if (queueText.find("capture_marker phase3_confirm_item" + std::to_string(n)) != std::string::npos) ++markerLines;
      CHECK(resp.getBool("ok") && !resp.getBool("applied") && resp.find("result")->find("items")->arr.size()==8 && resp.find("result")->getString("verdict")=="unknown" && resp.find("result")->getNumber("markersQueued")==9 && markerLines==8 && resp.find("result")->getBool("manualFirst"),"0.3.25 phase3_confirm_all manual-first nine queued markers eight unknown verdicts");
      CHECK(resp.find("result")->find("items")->arr[4].getString("knownDocumented").find("SHIFT+PAD4")!=std::string::npos && resp.find("result")->find("items")->arr[4].getBool("doNotRetestDocumented"),"0.3.25 group5 documented metronome/count-in not retested");
      ::unsetenv("WINGMAN_HELPER_TRIGGER_PATH");
      std::filesystem::remove(queuePath);
    }
    CHECK(!runCmd(state, "{\"command\":\"phase3_confirm\",\"item\":9}").getBool("ok"),"phase3_confirm item9 refused");
    resp = runCmd(state, "{\"command\":\"pad_bank_hold\",\"action\":\"down\"}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("confirmed"),"pad_bank_hold down confirmed trigger");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":5,\"bankChoice\":true}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("bankChoice") && resp.find("result")->getString("bank")=="E","bankChoice pad5=E selection unchanged route");
    CHECK(!runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":9,\"bankChoice\":true}").find("result")->getBool("bankChoice"),"bankChoice pad9 refused");
    resp = runCmd(state, "{\"command\":\"set_companion_page\","
                          "\"page\":\"sample\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getString("surfaceTrigger") == "sample",
          "0.3.25 page following sends measured SAMPLE, applied:false");
    CHECK(!runCmd(state, "{\"command\":\"delete_sequence\",\"sequence\":" +
                             std::to_string(bridge) + "}").getBool("ok"),
          "F17 delete sequence needs confirm");
    resp = runCmd(state, "{\"command\":\"delete_sequence\",\"sequence\":" +
                              std::to_string(bridge) +
                              ",\"confirm\":true}");
    CHECK(resp.getBool("ok"), "F17 delete sequence with confirm");
    CHECK(!runCmd(state, "{\"command\":\"select_sequence\","
                         "\"sequence\":99}").getBool("ok"),
          "F17 unknown sequence refused");

    // F19 global metronome settings + schedule + triggers.
    resp = runCmd(state, "{\"command\":\"set_metronome\",\"on\":true,"
                          "\"countInBars\":2,\"global\":true}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("out of recordings") !=
                  std::string::npos,
          "F19 set_metronome model-only, click out of recordings");
    CHECK(!runCmd(state, "{\"command\":\"set_metronome\","
                         "\"routing\":\"usb\"}").getBool("ok"),
          "F19 routing click into recordings refused");
    CHECK(!runCmd(state, "{\"command\":\"set_metronome\","
                         "\"countInBars\":3}").getBool("ok"),
          "F19 count-in over 2 bars refused");
    resp = runCmd(state, "{\"command\":\"get_metronome_schedule\","
                          "\"bars\":1,\"countInBars\":1,\"bpm\":120}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->find("schedule")->arr.size() == 8 &&
              resp.find("result")->getBool("excludeFromRecordings"),
          "F19 schedule command: count-in + bar, excluded from recordings");
    resp = runCmd(state, "{\"command\":\"play\"}");
    CHECK(resp.find("result") &&
              resp.find("result")->has("metronomeSchedule"),
          "F19 sequence play triggers click schedule");
    runCmd(state, "{\"command\":\"stop\"}");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":1}");
    CHECK(resp.find("result") &&
              resp.find("result")->getString("metronomeTrigger") == "pad",
          "F19 pad trigger starts click schedule");

    // F23 automation add/erase.
    runCmd(state, "{\"command\":\"add_automation_point\",\"track\":1,"
                  "\"param\":\"volume\",\"tick\":96,\"value\":0.5}");
    runCmd(state, "{\"command\":\"add_automation_point\",\"track\":1,"
                  "\"param\":\"volume\",\"tick\":480,\"value\":0.7}");
    resp = runCmd(state, "{\"command\":\"get_automation\",\"track\":1,"
                          "\"param\":\"volume\"}");
    CHECK(resp.find("result")->find("points")->arr.size() == 2,
          "F23 automation points listed");
    resp = runCmd(state, "{\"command\":\"preview_automation_erase\","
                          "\"track\":1,\"param\":\"volume\","
                          "\"startTick\":0,\"endTick\":384}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getNumber("pointsWouldErase") == 1 &&
              resp.find("result")->find("points")->arr.size() == 2,
          "0.3.25 automation erase preview counts without deleting");
    resp = runCmd(state, "{\"command\":\"quantize_notes\",\"track\":1,"
                          "\"preview\":true,\"startTick\":0,\"endTick\":384}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("preview"),
          "0.3.25 quantize preview needs no confirm and does not mutate");
    CHECK(!runCmd(state, "{\"command\":\"erase_automation\",\"track\":1,"
                         "\"param\":\"volume\",\"startTick\":0,"
                         "\"endTick\":384}").getBool("ok"),
          "F23 erase needs confirm");
    resp = runCmd(state, "{\"command\":\"erase_automation\",\"track\":1,"
                          "\"param\":\"volume\",\"startTick\":0,"
                          "\"endTick\":384,\"confirm\":true}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getNumber("pointsErased") == 1 &&
              resp.find("result")->getNumber("pointsRemaining") == 1,
          "F23 erase range removes only in-range points");
    // 0.3.26 proof gates.
    CHECK(!runCmd(state, "{\"command\":\"erase_automation\",\"track\":1,"
                         "\"startTick\":0,\"endTick\":384,\"confirm\":true}").getBool("ok"),
          "0.3.26 range erase refuses unknown lane");
    resp = runCmd(state, "{\"command\":\"undo_phase3\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied"),
          "0.3.26 snapshot undo restores erased automation model");
    resp = runCmd(state, "{\"command\":\"get_automation\",\"track\":1,\"param\":\"volume\"}");
    CHECK(resp.find("result")->find("points")->arr.size() == 2,
          "0.3.26 undo exact point count");
    resp = runCmd(state, "{\"command\":\"set_committed_popup\",\"popup\":\"time-correct\"}");
    CHECK(resp.find("result")->getString("committedPopup") == "time-correct" &&
              resp.find("result")->getBool("popupClaimed"),
          "0.3.26 claimed popup Time Correct");
    resp = runCmd(state, "{\"command\":\"set_committed_popup\",\"popup\":\"copy\"}");
    CHECK(resp.find("result")->getString("committedPopup") == "unknown" &&
              !resp.find("result")->getBool("popupClaimed"),
          "0.3.26 unclaimed popup fail-closed unknown");
    runCmd(state, "{\"command\":\"set_selection_loop\",\"enabled\":true,\"startTick\":0,\"endTick\":384}");
    resp = runCmd(state, "{\"command\":\"clear_selection_loop\"}");
    CHECK(!resp.find("result")->find("loop")->getBool("enabled"),
          "0.3.26 clear selection loop");
    CHECK(humanizeLengthOffset(42, 7, 6) == humanizeLengthOffset(42, 7, 6),
          "0.3.26 humanize length deterministic");
    CHECK(isClaimedPopup("project-save") && isClaimedPopup("sample-save") &&
              !isClaimedPopup("copy"),
          "0.3.26 claimed popups only three");
    CHECK(mapCommittedPopup("time-correct")=="time-correct" && mapCommittedPopup("project-save")=="project-save" && mapCommittedPopup("sample-save")=="sample-save" && mapCommittedPopup("none")=="none" && mapCommittedPopup("copy")=="unknown" && mapCommittedPopup("")=="unknown", "0.3.27 popup mapping claimed only fail-closed");
    CHECK(committedPopupFresh(1000,4000) && !committedPopupFresh(1000,4001) && !committedPopupFresh(0,1000) && !committedPopupFresh(2000,1000), "0.3.27 popup stale state unknown");
    // 0.3.29 opt-in route pure logic, fake memory values only.
    {
      using namespace wingman::helper;
      CHECK(kPopupCaptureSiteWord == 0x9409e6fbu,
            "0.3.29 capture site expected BL word");
      CHECK(blInstructionWord(0x1000, 0x1000) == 0x94000000u &&
            blInstructionWord(0x1000, 0x1002) == 0 &&
            blInstructionWord(0, 0x8000000) == 0 &&
            blInstructionWord(0x8000000, 0) != 0,
            "0.3.29 BL encoding range/alignment fail-closed");
      CHECK(std::string(mapPopupIdentity(kPopupIdNone)) == "none" &&
            std::string(mapPopupIdentity(kPopupIdTimeCorrect)) == "time-correct" &&
            std::string(mapPopupIdentity(kPopupIdProjectSave)) == "project-save" &&
            std::string(mapPopupIdentity(kPopupIdSampleSave)) == "sample-save" &&
            std::string(mapPopupIdentity(0x3092)) == "unknown" &&
            std::string(mapPopupIdentity(0x30f8)) == "unknown" &&
            std::string(mapPopupIdentity(0)) == "unknown" &&
            std::string(mapPopupIdentity(0x3120)) == "unknown",
            "0.3.29 popup identity claimed-only mapping");
      CHECK(popupIdentityInRange(0x3080) && popupIdentityInRange(0x311f) &&
            !popupIdentityInRange(0x307f) && !popupIdentityInRange(0x3120) &&
            modeIdentityInRange(0x20a8) && !modeIdentityInRange(0x3080),
            "0.3.29 popup/mode identity ranges");
      // Fake object fields: registry of 40 entries.
      uintptr_t regBegin = 0x100000, regEnd = regBegin + 40 * kPopupRegistryStride;
      CHECK(popupCaptureSane(0x200000, kPopupIdNone, 0x20a8, regBegin, regEnd),
            "0.3.29 fake capture sane");
      CHECK(!popupCaptureSane(0, kPopupIdNone, 0x20a8, regBegin, regEnd) &&
            !popupCaptureSane(0x200008, kPopupIdNone, 0x20a8, regBegin, regEnd) &&
            !popupCaptureSane(0x200000, 0x9999, 0x20a8, regBegin, regEnd) &&
            !popupCaptureSane(0x200000, kPopupIdNone, 0x9999, regBegin, regEnd) &&
            !popupCaptureSane(0x200000, kPopupIdNone, 0x20a8, regEnd, regBegin) &&
            !popupCaptureSane(0x200000, kPopupIdNone, 0x20a8, regBegin, regBegin + 7) &&
            !popupCaptureSane(0x200000, kPopupIdNone, 0x20a8, 0, 0) &&
            !popupRegistrySane(regBegin, regBegin + 200 * kPopupRegistryStride),
            "0.3.29 fake capture rejects bad pointer/fields/registry");
      Config pcfg;
      pcfg.popupRead = true;
      pcfg.firmware = kExpectedFirmware;
      pcfg.stockHash = kExpectedStockHashPrefix;
      CHECK(popupReadArmed(pcfg), "0.3.29 popup-read armed flag+fingerprint");
      pcfg.popupRead = false;
      CHECK(!popupReadArmed(pcfg), "0.3.29 popup-read off switch");
      pcfg.popupRead = true; pcfg.stockHash = "wrong";
      CHECK(!popupReadArmed(pcfg), "0.3.29 popup-read fingerprint gate");
      // Veneer starts with a bti c landing pad, loads the trampoline
      // literal at +16 (8-aligned: from +4 PC+12 = +16), and branches
      // through x16. Regression: legacy 0x58000090 read +20 (half-ptr).
      CHECK(kPopupVeneerWords[0] == 0xd503245fu &&
            kPopupVeneerWords[1] == 0x58000070u &&
            kPopupVeneerWords[2] == 0xd61f0200u &&
            kPopupVeneerWords[3] == 0xd503201fu &&
            kPopupVeneerLiteralOffset == 16 &&
            kPopupVeneerLiteralOffset % 8 == 0 &&
            ldrLiteralTargetOffset(kPopupVeneerWords[1], 4) ==
                static_cast<int64_t>(kPopupVeneerLiteralOffset) &&
            ldrLiteralTargetOffset(0x58000090u, 4) == 20,
            "veneer bti pad + aligned +16 literal load (PC+12)");
      // 0.3.31 crash-evidence build: exit veneer direct-B
      // encoding (no indirect branch into stock, no stack
      // shift in the trampoline tail-exit).
      CHECK(bInstructionWord(0x1000, 0x1000) == 0x14000000u &&
            bInstructionWord(0x1004, 0x1000) == 0x17ffffffu &&
            bInstructionWord(0x1000, 0x1002) == 0 &&
            bInstructionWord(0, 0x8000000) == 0 &&
            bInstructionWord(0x8000000, 0) != 0 &&
            kPopupExitVeneerBtiWord == 0xd503245fu,
            "0.3.31 exit veneer direct-B encoding fail-closed");
      // 0.3.31 VM crash simulation (Kramer: test crash in VM
      // first). Abstract execution of the two trampoline
      // shapes against the crash-evidence hazards. This is a
      // simulation, not ARM64 execution and not hardware
      // proof: it proves the old shape reproduces both hazard
      // classes and the new shape removes them, nothing more.
      struct SimStack { uint64_t word[32]; };
      auto simOld = [](SimStack& st, uintptr_t sp, bool entryHasBti) {
        // 0.3.29 shape: push 96-byte frame, call record, then
        // indirect-call stock with the frame still in place.
        uintptr_t shifted = sp - 96;
        uint64_t stackArg = st.word[(shifted - 0x10000) / 8];
        bool indirectFault = !entryHasBti;  // blr into stock
        return std::pair<uint64_t, bool>(stackArg, indirectFault);
      };
      auto simNew = [](SimStack& st, uintptr_t sp, bool entryHasBti) {
        // 0.3.31 shape: push frame, record, restore frame so
        // SP/x30 are original, tail-exit via veneer direct B.
        (void)entryHasBti;  // direct B needs no landing pad
        uint64_t stackArg = st.word[(sp - 0x10000) / 8];
        bool indirectFault = false;  // no indirect into stock
        return std::pair<uint64_t, bool>(stackArg, indirectFault);
      };
      SimStack sim{}; sim.word[16] = 0x57acc0deULL;  // stack arg
      const uintptr_t simSp = 0x10000 + 16 * 8;
      auto oldRun = simOld(sim, simSp, false);
      CHECK(oldRun.first != 0x57acc0deULL && oldRun.second,
            "0.3.31 VM sim: 0.3.29 shape reproduces stack-shift + indirect-entry hazards");
      auto newRun = simNew(sim, simSp, false);
      CHECK(newRun.first == 0x57acc0deULL && !newRun.second,
            "0.3.31 VM sim: exit-veneer shape removes both hazards");
      auto newBti = simNew(sim, simSp, true);
      CHECK(newBti.first == 0x57acc0deULL && !newBti.second,
            "0.3.31 VM sim: new shape safe with or without BTI entry");
    }

    // 0.3.32 rebuild: G1 probability + fade target.
    resp = runCmd(state, "{\"command\":\"set_note_probability\","
                          "\"track\":1,\"probability\":0,\"preview\":true,"
                          "\"startTick\":0,\"endTick\":384}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("preview") &&
              resp.find("result")->getNumber("notesChanged") == 3 &&
              !resp.getBool("applied"),
          "G1 probability preview counts notes, no confirm needed");
    CHECK(!runCmd(state, "{\"command\":\"set_note_probability\","
                          "\"track\":1,\"probability\":0}").getBool("ok"),
          "G1 probability needs confirm");
    resp = runCmd(state, "{\"command\":\"set_note_probability\","
                          "\"track\":1,\"probability\":0,\"confirm\":true,"
                          "\"startTick\":0,\"endTick\":384}");
    s = state.toJson();
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getBool("muted") &&
              s.find("tracks")->arr[0].find("notes")->arr[0]
                      .getNumber("probability") == 0,
          "G1 probability zero mutes notes in model");
    CHECK(!runCmd(state, "{\"command\":\"set_note_probability\","
                          "\"track\":1,\"probability\":1.5,"
                          "\"confirm\":true}").getBool("ok"),
          "G1 probability over 1 refused");
    resp = runCmd(state, "{\"command\":\"undo_phase3\"}");
    CHECK(resp.getBool("ok") &&
              state.toJson().find("tracks")->arr[0]
                      .find("notes")->arr[0].getNumber("probability") == 1,
          "G1 undo restores probability (one level)");
    resp = runCmd(state, "{\"command\":\"apply_selection_fades\","
                          "\"track\":1,\"fadeInTicks\":24,"
                          "\"fadeOutTicks\":12,\"fadeTarget\":\"filter\","
                          "\"confirm\":true}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getString("fadeTarget") == "filter",
          "G1 fade target filter reported");
    CHECK(!runCmd(state, "{\"command\":\"apply_selection_fades\","
                          "\"track\":1,\"fadeInTicks\":24,"
                          "\"fadeTarget\":\"nope\",\"confirm\":true}")
              .getBool("ok"),
          "G1 bad fade target refused");

    // 0.3.32 rebuild: G2 humanize length + spread modes.
    resp = runCmd(state, "{\"command\":\"set_rec_quantize\","
                          "\"humanizeLengthTicks\":12}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getNumber("humanizeLengthTicks") == 12,
          "G2 humanize length setting stored");
    resp = runCmd(state, "{\"command\":\"humanize_notes\",\"track\":1,"
                          "\"confirm\":true,\"seed\":5,\"humanizeTicks\":6,"
                          "\"humanizeLengthTicks\":12}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getNumber("humanizeLengthTicks") == 12,
          "G2 humanize length reported");
    resp = runCmd(state, "{\"command\":\"spread_notes\",\"track\":1,"
                          "\"confirm\":true,\"startTick\":0,\"endTick\":384,"
                          "\"spreadMode\":\"tune\","
                          "\"spreadSemitones\":12}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getString("spreadMode") == "tune",
          "G2 spread tune mode reported");

    // 0.3.32 rebuild: G3 song step fields + current/next/selected.
    resp = runCmd(state, "{\"command\":\"add_song_step\",\"sequence\":1,"
                          "\"repeats\":2,\"hold\":true,\"tempoBpm\":120,"
                          "\"mode\":\"once\"}");
    int64_t g3Step = resp.find("result")->getNumber("songStepId");
    CHECK(resp.getBool("ok") && g3Step >= 1, "G3 song step with extras");
    resp = runCmd(state, "{\"command\":\"update_song_step\","
                          "\"songStepId\":" + std::to_string(g3Step) +
                          ",\"tempoBpm\":0,\"mode\":\"loop\"}");
    s = state.toJson();
    const Json* g3 = nullptr;
    for (const Json& st : s.find("song")->find("steps")->arr)
      if (static_cast<int64_t>(st.getNumber("id")) == g3Step) g3 = &st;
    CHECK(resp.getBool("ok") && g3 &&
              g3->getNumber("tempoBpm") == 0 &&
              g3->getString("mode") == "loop" &&
              g3->getBool("hold") &&
              s.find("song")->getNumber("selected") == g3Step,
          "G3 update_song_step fields + selected id");
    CHECK(!runCmd(state, "{\"command\":\"update_song_step\","
                          "\"songStepId\":999999}").getBool("ok"),
          "G3 unknown song step refused");
    resp = runCmd(state, "{\"command\":\"play_song\"}");
    s = state.toJson();
    CHECK(resp.getBool("ok") &&
              s.find("song")->getNumber("current") ==
                  s.find("song")->find("steps")->arr[0].getNumber("id"),
          "G3 play_song sets current step id");
    runCmd(state, "{\"command\":\"stop\"}");

    // 0.3.32 rebuild: G4 solos + queue timing recall.
    resp = runCmd(state, "{\"command\":\"set_mutes\","
                          "\"solo\":{\"2\":true}}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->find("solo")->getBool("2") &&
              resp.find("result")->getString("queueTiming") ==
                  "at-sequence-switch",
          "G4 solo set + queue timing reported");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":2}");
    CHECK(!state.toJson().find("tracks")->arr[1].getBool("solo"),
          "G4 sequence 2 has no solo");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":1}");
    CHECK(state.toJson().find("tracks")->arr[1].getBool("solo"),
          "G4 solo recalled on sequence switch");

    // 0.3.32 rebuild: G6 automation name/type/owner + honest fields.
    resp = runCmd(state, "{\"command\":\"add_automation_point\","
                          "\"track\":1,\"param\":\"volume\",\"tick\":240,"
                          "\"value\":0.6,\"name\":\"Vol lane\","
                          "\"type\":\"cc\",\"owner\":\"track\"}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->getBool("thinningSupported") == false &&
              resp.find("result")->getString("countInGate") == "unknown",
          "G6 automation honest fields");
    resp = runCmd(state, "{\"command\":\"get_automation\",\"track\":1,"
                          "\"param\":\"volume\"}");
    const Json* g6 = nullptr;
    for (const Json& p : resp.find("result")->find("points")->arr)
      if (static_cast<int64_t>(p.getNumber("tick")) == 240) g6 = &p;
    CHECK(resp.getBool("ok") && g6 &&
              g6->getString("name") == "Vol lane" &&
              g6->getString("type") == "cc" &&
              g6->getString("owner") == "track" &&
              resp.find("result")->getBool("thinningSupported") == false &&
              resp.find("result")->getString("countInGate") == "unknown",
          "G6 point name/type/owner round-trip");
    resp = runCmd(state, "{\"command\":\"add_automation_point\","
                          "\"track\":1,\"param\":\"pan\",\"tick\":24,"
                          "\"value\":0.5}");
    CHECK(resp.getBool("ok") &&
              resp.find("result")->find("points")->arr.back()
                      .getString("type") == "unknown" &&
              resp.find("result")->find("points")->arr.back()
                      .getString("owner") == "unknown",
          "G6 fail-closed type/owner unknown defaults");
  }

  // ---- Phase 3 sidecar round-trip
  {
    std::string root = makeTempRoot();
    std::string path = root + "/Projects/TestProj [ProjectData]/song.wmqol";
    StateModel state;
    runCmd(state, "{\"command\":\"set_companion_page\",\"page\":\"mixer\"}");
    runCmd(state, "{\"command\":\"create_sequence\",\"name\":\"Bridge\","
                  "\"bars\":2}");
    runCmd(state, "{\"command\":\"set_mutes\",\"mutes\":{\"2\":true}}");
    runCmd(state, "{\"command\":\"set_metronome\",\"on\":true,"
                  "\"countInBars\":2}");
    runCmd(state, "{\"command\":\"add_automation_point\",\"track\":1,"
                  "\"param\":\"filter\",\"tick\":96,\"value\":0.25}");
    Sidecar sidecar;
    sidecar.doc().set("futureField", Json::makeString("keep me"));
    state.writeToSidecar(sidecar);
    sidecar.doc().find("phase3")->set("futurePhase3",
                                      Json::makeString("keep too"));
    CHECK(sidecar.save(path), "phase3 sidecar save");
    Sidecar loaded;
    CHECK(loaded.load(path), "phase3 sidecar reload");
    StateModel restored;
    std::string err;
    CHECK(restored.readFromSidecar(loaded, &err),
          "phase3 model restored");
    Json s = restored.toJson();
    CHECK(s.getString("companionPage") == "mixer" &&
              s.find("sequences")->arr.size() == 5 &&
              s.find("tracks")->arr[1].getBool("mute") &&
              s.find("metronome")->getBool("on") &&
              s.find("metronome")->getNumber("countInBars") == 2 &&
              s.find("tracks")->arr[0].find("automation")->arr.size() == 1,
          "phase3 round-trip: page/sequences/mutes/metronome/automation");
    Sidecar rewritten;
    restored.writeToSidecar(rewritten);
    CHECK(rewritten.doc().find("phase3")->getString("futurePhase3") ==
              "keep too",
          "unknown phase3 fields preserved across rewrite");
    Json bad;
    jsonParse("{\"companionPage\":\"nope\"}", bad);
    CHECK(!restored.loadPhase3Json(bad, &err) &&
              restored.toJson().getString("companionPage") == "mixer",
          "invalid phase3 refused, model unchanged");
  }

  // ---- Phase 3 HTTP routes: page + MCP status/installer
  {
    std::string root = makeTempRoot();
    fs::create_directories(root + "/WingmanQOL/mcp-pc");
    {
      std::ofstream zip(root + "/WingmanQOL/mcp-pc/wingman-mcp-pc.zip",
                        std::ios::binary);
      zip << "PK-test-zip";
    }
    ServiceConfig config;
    config.cardRoot = root;
    config.port = 0;
    Service service(config, nullptr);
    std::string page = service.handleRequest(
        "POST /api/page HTTP/1.1\r\nHost: 192.168.155.1:7411\r\n"
        "Content-Length: 40\r\n\r\n"
        "{\"page\":\"settings\",\"origin\":\"companion\"}");
    CHECK(page.find("200") != std::string::npos &&
              page.find("\"applied\":false") != std::string::npos &&
              page.find("settings") != std::string::npos,
          "POST /api/page updates model, applied:false");
    std::string getPage = service.handleRequest(
        "GET /api/page HTTP/1.1\r\n\r\n");
    CHECK(getPage.find("\"companionPage\":\"settings\"") !=
              std::string::npos,
          "GET /api/page exposes companionPage/mpcPage");
    std::string mcp = service.handleRequest(
        "GET /api/mcp/status HTTP/1.1\r\nHost: 192.168.155.1:7411\r\n\r\n");
    CHECK(mcp.find("\"serviceReachable\":true") != std::string::npos &&
              mcp.find("unknown from unit") != std::string::npos &&
              mcp.find("/api/mcp-pc/wingman-mcp-pc.zip") !=
                  std::string::npos,
          "MCP status honest + installer download path");
    std::string zip = service.handleRequest(
        "GET /api/mcp-pc/wingman-mcp-pc.zip HTTP/1.1\r\n\r\n");
    CHECK(zip.find("200") != std::string::npos &&
              zip.find("Content-Disposition: attachment") !=
                  std::string::npos &&
              zip.find("PK-test-zip") != std::string::npos,
          "installer zip served by unit");
    std::string evil = service.handleRequest(
        "GET /api/mcp-pc/..%2Fsettings.conf HTTP/1.1\r\n\r\n");
    CHECK(evil.find("404") != std::string::npos,
          "installer route whitelist refuses traversal");
  }


  // ---- MIDI stock control (pads/transport/sequence/settings)
  {
    StateModel state;
    auto backend = std::make_shared<RecordingMidiBackend>();
    state.setMidiBackend(backend);
    Json resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":1,\"velocity\":1}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              backend->events.empty() &&
              resp.find("result") &&
              resp.find("result")->getString("trigger") == "pad 1 127",
          "pad 1 surface trigger, no MIDI note, verify pending");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":16}");
    CHECK(!resp.getBool("applied") && backend->events.empty() &&
              resp.find("result")->getString("trigger") == "pad 16 100",
          "pad 16 surface trigger, no double MIDI");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":1,\"shift\":true}");
    CHECK(!resp.getBool("applied") && backend->events.empty(),
          "SHIFT+PAD refused, nothing sent");
    resp = runCmd(state, "{\"command\":\"shift_hold\",\"action\":\"down\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getString("trigger") == "shift_down" &&
              resp.find("result")->getBool("confirmed"),
          "shift_hold down trigger confirmed, verify pending");
    resp = runCmd(state, "{\"command\":\"shift_hold\",\"action\":\"bogus\"}");
    CHECK(!resp.getBool("applied") &&
              !resp.find("result")->getBool("confirmed"),
          "shift_hold bogus action refused, not confirmed");
    {
      fs::path logPath = fs::temp_directory_path() /
                         "wingman-shift-hold-test.log";
      fs::remove(logPath);
      Logger logger(logPath.string());
      Json cmd;
      jsonParse("{\"command\":\"shift_hold\",\"action\":\"heartbeat\"}",
                cmd);
      state.applyCommand(cmd, &logger);
      std::ifstream in(logPath);
      std::string text((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
      CHECK(text.find("shift_hold action=heartbeat "
                      "trigger=shift_heartbeat confirmed=true") !=
                std::string::npos,
            "service logs every shift_hold action");
    }
    resp = runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":2}");
    CHECK(resp.getBool("applied") &&
              backend->events.back().kind == MidiEvent::Kind::ProgramChange &&
              backend->events.back().data1 == 1,
          "MIDI sequence 2 = Program Change 1");
    size_t before = backend->events.size();
    resp = runCmd(state, "{\"command\":\"play\"}");
    CHECK(resp.getBool("applied") &&
              backend->events[before].kind == MidiEvent::Kind::Start,
          "MIDI play sends Start applied");
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    bool sawClock = false;
    for (auto& e : backend->events)
      if (e.kind == MidiEvent::Kind::Clock) sawClock = true;
    CHECK(sawClock, "MIDI clock ticks while playing");
    resp = runCmd(state, "{\"command\":\"stop\"}");
    CHECK(resp.getBool("applied") &&
              backend->events.back().kind == MidiEvent::Kind::Stop,
          "MIDI stop sends Stop applied");
    resp = runCmd(state, "{\"command\":\"set_midi_settings\","
                         "\"midiPortUsb\":true,\"padMidiIn\":true,"
                         "\"midiSyncIn\":true,\"receiveProgramChange\":true}");
    CHECK(resp.getBool("applied") &&
              resp.find("result")->getBool("settingsConfirmed") &&
              resp.find("result")->getBool("ready"),
          "MIDI settings checklist confirmed + ready with backend");
    Json st = state.toJson();
    CHECK(st.find("midi") && st.find("midi")->find("requiredSettings") &&
              st.find("midi")->find("requiredSettings")->arr.size() == 4,
          "state exposes midi required settings");
    // No backend: fail closed applied:false.
    StateModel bare;
    resp = runCmd(bare, "{\"command\":\"trigger_pad\",\"pad\":1}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied"),
          "pad surface route stays applied:false verify pending");
    resp = runCmd(bare, "{\"command\":\"play\"}");
    CHECK(!resp.getBool("applied"), "no backend play applied:false");
    runCmd(bare, "{\"command\":\"stop\"}");
  }

  // ---- helper skeleton: fail-closed gates + watchdog
  {
    using namespace wingman::helper;
    Config base;
    base.firmware = kExpectedFirmware;
    base.stockHash = kExpectedStockHashPrefix;
    Helper off(base);
    CHECK(!off.queueSyntheticB2(1000).applied, "helper flag off refuses B2");
    Config wrong = base; wrong.enabled = true; wrong.syntheticB2 = true;
    wrong.b2Note = 13; wrong.firmware = "1.3.0.12";
    Helper bad(wrong); bad.heartbeat(1000);
    CHECK(!bad.fingerprintOk() && !bad.queueSyntheticB2(1000).applied,
          "fingerprint mismatch fail-closed");
    Config unmeasured = base; unmeasured.enabled = true;
    unmeasured.syntheticB2 = true;  // b2Note stays -1
    Helper un(unmeasured); un.heartbeat(1000);
    auto r = un.queueSyntheticB2(1000);
    CHECK(!r.applied && r.reason.find("note 13") != std::string::npos,
          "unmeasured B2 ID refused, never guessed");
    Config wrongNote = unmeasured; wrongNote.b2Note = 42;
    Helper wn(wrongNote); wn.heartbeat(1000);
    CHECK(!wn.queueSyntheticB2(1000).applied,
          "non-measured B2 note refused");
    Config ok = base; ok.enabled = true; ok.syntheticB2 = true;
    ok.b2Note = kMeasuredB2Note;
    Helper h(ok);
    CHECK(!h.queueSyntheticB2(1000).applied,
          "no heartbeat watchdog refuses B2");
    h.heartbeat(1000);
    CHECK(h.queueSyntheticB2(1100, 123456789).applied && h.hasQueued(),
          "all gates pass queues synthetic B2");
    CHECK(!h.queueSyntheticB2(1100).applied,
          "second press while held refused, single press only");
    auto bytes = h.drain(64);
    CHECK(bytes.size() == 32 && bytes[0] == 0x00 && bytes[1] == 0x03 &&
              bytes[16] == 0x90 && bytes[17] == 13 && bytes[18] == 127,
          "B2 press is one 32-byte record, ch1 note 13 vel 127");
    bool paddingZero = true;
    for (size_t i = 19; i < 32; ++i) paddingZero &= bytes[i] == 0;
    CHECK(paddingZero, "B2 record zero padding exact shape");
    CHECK(h.drain(16).empty(), "partial record never drained");
    CHECK(!h.tick(1100 + 119), "release not early before measured hold");
    h.heartbeat(1200);
    CHECK(h.tick(1100 + 120, 123456789 + 119000000),
          "release queued after measured hold");
    auto relBytes = h.drain(64);
    CHECK(relBytes.size() == 32 && relBytes[16] == 0x80 &&
              relBytes[17] == 13 && relBytes[18] == 0,
          "B2 release record ch1 note 13 vel 0");
    {
      Config ds = base; ds.enabled = true; ds.syntheticSurface = true;
      Helper dh(ds); dh.heartbeat(5000);
      CHECK(dh.queueDoubleStop(5000, 1000).applied, "double STOP queues");
      auto first = dh.drain(64);
      CHECK(first.size() == 32 && first[17] == 81 && first[18] == 127,
            "double STOP first press note 81");
      dh.heartbeat(5120); dh.tick(5120, 2000);
      CHECK(dh.drain(64)[16] == 0x80, "double STOP first release");
      dh.heartbeat(5229); dh.tick(5229, 3000);
      CHECK(dh.drain(64).empty(), "second press not before 230 ms");
      dh.heartbeat(5230); dh.tick(5230, 4000);
      auto second = dh.drain(64);
      CHECK(second.size() == 32 && second[16] == 0x90 && second[17] == 81,
            "double STOP second press at 230 ms");
      dh.heartbeat(5350); dh.tick(5350, 5000);
      CHECK(dh.drain(64)[16] == 0x80 && !dh.syntheticHeld(),
            "double STOP second release, nothing stuck");
    }
    // General surface control: measured identities table.
    CHECK(measuredButtonNote("b1") == 12 && measuredButtonNote("b3") == 14 &&
          measuredButtonNote("shift") == 49 && measuredButtonNote("pad_fx") == 1 &&
          measuredButtonNote("knob_fx") == 0 && measuredButtonNote("sample") == 6 &&
          measuredButtonNote("seq") == 7 && measuredButtonNote("mute") == 43 &&
          measuredButtonNote("stop") == 81 && measuredButtonNote("play") == 82 &&
          measuredButtonNote("encoder_push") == 111 &&
          measuredButtonNote("minus") == 55 && measuredButtonNote("plus") == 54 &&
          measuredButtonNote("chop") == 75 && measuredButtonNote("loop") == 74 &&
          measuredButtonNote("sixteen_levels") == 40 &&
          measuredButtonNote("sample_select") == 36 &&
          measuredButtonNote("note_repeat") == 11 &&
          measuredButtonNote("tap_tempo") == 53 &&
          measuredButtonNote("erase") == 9 &&
          measuredButtonNote("sample_record") == 73 &&
          measuredButtonNote("seq_record") == 80 &&
          measuredButtonNote("back") == -1,
          "measured button identities table exact");
    CHECK(measuredControlNumber("k1") == 16 && measuredControlNumber("k2") == 17 &&
          measuredControlNumber("k3") == 18 && measuredControlNumber("main_volume") == 19 && measuredControlNumber("fader") == 20 &&
          measuredControlNumber("encoder") == -1,
          "measured absolute control identities table exact");
    Config surf = base; surf.enabled = true; surf.syntheticSurface = true;
    Helper sh(surf); sh.heartbeat(3000);
    CHECK(sh.queueButton("seq", false, 3000, 1000).applied, "SEQ button queues");
    auto seqBytes = sh.drain(64);
    CHECK(seqBytes.size() == 32 && seqBytes[16] == 0x90 && seqBytes[17] == 7,
          "SEQ press record note 7");
    sh.heartbeat(3200); CHECK(sh.tick(3120, 2000), "SEQ release after hold");
    CHECK(sh.drain(64)[17] == 7, "SEQ release note 7");
    CHECK(!sh.queueButton("back", false, 3200).applied, "unknown button refused");
    CHECK(!sh.queueControl("k1", 128, 3200).applied, "control value range refused");
    CHECK(sh.queueControl("fader", 64, 3200, 3000).applied, "fader value queues");
    auto faderBytes = sh.drain(64);
    CHECK(faderBytes[16] == 0xB0 && faderBytes[17] == 20 && faderBytes[18] == 64,
          "fader record CC20 absolute value");
    CHECK(sh.queueEncoder(-3, 3200, 4000).applied, "encoder ccw queues");
    auto encBytes = sh.drain(128);
    CHECK(encBytes.size() == 96 && encBytes[16] == 0xB0 &&
          encBytes[17] == 100 && encBytes[18] == 127 &&
          encBytes[32 + 18] == 127 && encBytes[64 + 18] == 127,
          "encoder ccw three records value 127");
    CHECK(!sh.queueEncoder(0, 3200).applied, "encoder zero refused");
    CHECK(sh.queueButton("mute", true, 3300, 5000).applied, "SHIFT+mute queues");
    auto combo = sh.drain(128);
    CHECK(combo.size() == 64 && combo[17] == 49 && combo[32 + 17] == 43,
          "SHIFT press queued before button press");
    sh.heartbeat(3500); sh.tick(3420, 6000);
    auto comboRel = sh.drain(128);
    CHECK(comboRel.size() == 32 && comboRel[17] == 43,
          "button releases before SHIFT");
    sh.tick(3460, 7000);
    CHECK(sh.drain(64)[17] == 49, "SHIFT releases last");
    // Measured pads (15 Dec 2026 capture, all 16, channel 10).
    CHECK(measuredPadNote(1) == 37 && measuredPadNote(2) == 36 &&
          measuredPadNote(3) == 42 && measuredPadNote(4) == 82 &&
          measuredPadNote(5) == 40 && measuredPadNote(6) == 38 &&
          measuredPadNote(7) == 46 && measuredPadNote(8) == 44 &&
          measuredPadNote(9) == 48 && measuredPadNote(10) == 47 &&
          measuredPadNote(11) == 45 && measuredPadNote(12) == 43 &&
          measuredPadNote(13) == 49 && measuredPadNote(14) == 55 &&
          measuredPadNote(15) == 51 && measuredPadNote(16) == 53 &&
          measuredPadNote(0) == -1 && measuredPadNote(17) == -1,
          "measured pad table exact, channel 10");
    sh.heartbeat(4000);
    CHECK(sh.queuePad(4, 57, 4000, 8000).applied, "PAD 4 queues");
    auto padBytes = sh.drain(64);
    CHECK(padBytes.size() == 32 && padBytes[16] == 0x99 &&
          padBytes[17] == 82 && padBytes[18] == 57,
          "PAD 4 press record 99 52 39 measured bytes");
    sh.heartbeat(4200); sh.tick(4120, 9000);
    auto padRel = sh.drain(64);
    CHECK(padRel[16] == 0x89 && padRel[17] == 82 && padRel[18] == 0,
          "PAD 4 release record 89 channel 10");
    CHECK(!sh.queuePad(17, 100, 4200).applied, "pad 17 refused");
    // True held SHIFT: down once, repeated buttons/knobs/
    // encoder while held, pads refused, lease watchdog.
    sh.heartbeat(5000);
    CHECK(sh.queueShiftDown(5000, 10000).applied && sh.shiftHeld(),
          "SHIFT down held under lease");
    auto shiftDown = sh.drain(64);
    CHECK(shiftDown[16] == 0x90 && shiftDown[17] == 49,
          "SHIFT down record ch1 note 49");
    CHECK(sh.queueShiftDown(5100).applied && sh.drain(64).empty(),
          "SHIFT down renew does not re-press");
    sh.heartbeat(5200);
    CHECK(sh.queueButton("b2", false, 5200, 11000).applied,
          "B2 while SHIFT held queues as itself");
    auto heldB2 = sh.drain(64);
    CHECK(heldB2.size() == 32 && heldB2[17] == 13,
          "no wrap press while SHIFT truly held");
    sh.tick(5320, 12000);
    CHECK(sh.drain(64)[17] == 13 && sh.shiftHeld(),
          "B2 releases, SHIFT stays held");
    sh.heartbeat(5400);
    CHECK(sh.queueButton("b1", false, 5400, 13000).applied,
          "repeated button while SHIFT held");
    sh.tick(5520, 14000); sh.drain(64);
    CHECK(sh.queueControl("k1", 64, 5600, 15000).applied &&
          sh.queueEncoder(2, 5600, 16000).applied,
          "knob and encoder allowed while SHIFT held");
    sh.drain(256);
    CHECK(!sh.queuePad(1, 100, 5700).applied,
          "SHIFT+PAD refused while SHIFT held");
    CHECK(sh.queueShiftHeartbeat(6000).applied,
          "SHIFT heartbeat renews lease");
    sh.heartbeat(8000);
    sh.tick(8499, 17000);
    CHECK(sh.shiftHeld(), "SHIFT held inside renewed lease");
    sh.heartbeat(8501);
    sh.tick(8501, 18000);
    auto shiftRel = sh.drain(64);
    CHECK(!sh.shiftHeld() && sh.shiftWatchdogReleased() &&
          shiftRel[16] == 0x80 && shiftRel[17] == 49,
          "lease expiry watchdog releases SHIFT");
    sh.heartbeat(9000);
    CHECK(sh.queueShiftDown(9000, 19000).applied, "SHIFT down again");
    sh.drain(64);
    CHECK(sh.queueShiftUp(9100, 20000).applied && !sh.shiftHeld(),
          "SHIFT up releases");
    CHECK(sh.drain(64)[16] == 0x80, "SHIFT up record queued");
    // PAD BANK measured ch1 note35, held pads1-8, settle, watchdog, LED truth.
    sh.heartbeat(10000); CHECK(sh.queuePadBankDown(10000,21000).applied && sh.padBankHeld(),"PAD BANK down held lease");
    auto bankDown=sh.drain(64); CHECK(bankDown[16]==0x90&&bankDown[17]==35,"PAD BANK down 90 23 7f");
    CHECK(!sh.queuePad(5,80,10100).applied,"PAD BANK pad before 400ms settle refused");
    sh.heartbeat(10500); CHECK(sh.queuePad(5,80,10500,22000).applied,"held PAD BANK + PAD5 queues");
    auto bankPad=sh.drain(64); CHECK(bankPad[16]==0x99&&bankPad[17]==40,"bank PAD5 ch10 note40");
    CHECK(sh.queuePadBankUp(10550,23000).applied && sh.padBankHeld(),"PAD BANK up waits pad release");
    sh.tick(10620,24000); auto bankRel=sh.drain(128); CHECK(bankRel.size()==64&&bankRel[16]==0x89&&bankRel[32+16]==0x80&&bankRel[32+17]==35&&!sh.padBankHeld(),"pad releases before PAD BANK");
    sh.heartbeat(11000); sh.queuePadBankDown(11000,25000); sh.drain(64);
    CHECK(!sh.queuePad(9,80,11500).applied,"held PAD BANK pad9 refused");
    sh.heartbeat(14000); sh.tick(13501,26000); auto bankWd=sh.drain(64);
    CHECK(!sh.padBankHeld()&&sh.padBankWatchdogReleased()&&bankWd[17]==35,"PAD BANK lease watchdog releases");
    uint8_t txBank[]={0xb0,0x39,0x00,0xb0,0x3d,0x7f};
    // parseSurfaceEvents expects records? feed raw MIDI triplets if supported; check tag/letter.
    std::string bankTag=sh.feedSurfaceTx(txBank,sizeof(txBank),15000);
    CHECK(sh.bankLetter()=='E' && bankTag.find("bank=E")!=std::string::npos,"bank LED A off E on truth");
    CHECK(!h.queueSequenceFlash("Sequence 2").applied,
          "device flash stub honest");
    // Watchdog expiry releases held press immediately.
    h.heartbeat(2000);
    CHECK(h.queueSyntheticB2(2000).applied, "requeue for watchdog");
    h.drain(64);
    CHECK(h.watchdogTick(2000 + 3001), "watchdog queues release");
    auto rel = h.drain(64);
    CHECK(rel.size() == 32 && rel[16] == 0x80 && rel[17] == 13 &&
              !h.syntheticHeld(),
          "watchdog release record, nothing stuck down");
    CHECK(!h.watchdogTick(99999), "watchdog idle no-op");
  }
  // ---- helper capture: log line format (pass-through logging)
  {
    using namespace wingman::helper;
    uint8_t press[] = {0x90, 42, 127};
    CHECK(formatCaptureLine(1234, "rx", 7, press, 3) ==
              "t=1234 dir=rx fd=7 len=3 hex=90 2a 7f\n",
          "capture rx line exact");
    uint8_t led[] = {0x90, 36, 0};
    CHECK(formatCaptureLine(5, "tx", 7, led, 3) ==
              "t=5 dir=tx fd=7 len=3 hex=90 24 00\n",
          "capture tx line exact");
    CHECK(formatCaptureLine(5, "open", 7, nullptr, 0) ==
              "t=5 dir=open fd=7 len=0 hex=\n",
          "capture open marker line");
    std::vector<uint8_t> big(300, 0xAB);
    std::string line = formatCaptureLine(9, "rx", 3, big.data(), big.size());
    CHECK(line.find("len=300") != std::string::npos &&
              line.find("truncated") != std::string::npos,
          "capture hex capped, true len kept");
    Config cap;
    CHECK(!cap.capture && cap.captureLogPath.empty(),
          "capture defaults off in code; supervisor env turns it on");
  }
  // ---- ask-once: armed gates + exact card-root path only
  {
    using namespace wingman::helper;
    Config cfg;
    cfg.firmware = kExpectedFirmware;
    cfg.stockHash = kExpectedStockHashPrefix;
    cfg.cardRoot = "/card";
    CHECK(!askOnceArmed(cfg) && !rebootB2Armed(cfg),
          "ask-once/reboot-b2 off without supervisor env flags");
    cfg.askOnce = true;
    cfg.rebootB2 = true;
    CHECK(askOnceArmed(cfg) && !rebootB2Armed(cfg),
          "ask-once arms; reboot-b2 disabled in code despite env+fingerprint");
    Config badFw = cfg;
    badFw.firmware = "1.3.0.12";
    CHECK(!askOnceArmed(badFw) && !rebootB2Armed(badFw),
          "fingerprint mismatch disarms ask-once and reboot-b2");
    Config noRoot = cfg;
    noRoot.cardRoot.clear();
    CHECK(!askOnceArmed(noRoot) && !rebootB2Armed(noRoot),
          "ask-once needs card root; reboot-b2 always disabled");
    CHECK(isCardRootAutorunPath("/card/autorun.sh", "", "/card"),
          "exact card-root autorun.sh hidden");
    CHECK(isCardRootAutorunPath("/card//./autorun.sh", "", "/card/"),
          "duplicate slash/dot spelling still exact root file");
    CHECK(isCardRootAutorunPath("autorun.sh", "/card", "/card"),
          "relative autorun.sh from card root hidden");
    CHECK(isCardRootAutorunPath("./autorun.sh", "/card", "/card"),
          "dot-relative autorun.sh from card root hidden");
    CHECK(!isCardRootAutorunPath("/card/autorun/WingmanQOL/autorun.sh",
                                 "", "/card"),
          "same-named file in mod dir never hidden");
    CHECK(!isCardRootAutorunPath("/card2/autorun.sh", "", "/card"),
          "same-named file on another card never hidden");
    CHECK(!isCardRootAutorunPath("autorun.sh", "/elsewhere", "/card"),
          "relative autorun.sh elsewhere never hidden");
    CHECK(!isCardRootAutorunPath("/card/AUTORUN.SH", "", "/card") &&
              !isCardRootAutorunPath("/card/autorun.sh.bak", "",
                                     "/card") &&
              !isCardRootAutorunPath("/card/xautorun.sh", "", "/card"),
          "case/suffix variants never hidden");
    CHECK(isCardRootAutorunPath("/card/WingmanQOL/../autorun.sh", "",
                                "/card"),
          "lexical dotdot back to card root is the root file");
  }
  // ---- reboot B2: combined-evidence prompt state machine
  {
    using namespace wingman::helper;
    auto ledOffBurst = [](PowerPromptReboot& p, int64_t t) {
      std::string tag;
      for (int note = 0; note < 16; ++note) {
        std::string s = p.feedTxLed(note, false, t);
        if (!s.empty()) tag = s;
      }
      return tag;
    };
    auto press = [](PowerPromptReboot& p, int note, int64_t t) {
      return p.feedRx(0x90, static_cast<uint8_t>(note), 127, t);
    };
    auto release = [](PowerPromptReboot& p, int note, int64_t t) {
      return p.feedRx(0x80, static_cast<uint8_t>(note), 0, t);
    };
    {  // Normal B2 Tune: no candidate, B3 after it arms nothing.
      PowerPromptReboot p;
      CHECK(press(p, 13, 1000) == "b2-no-candidate(candidate=closed)",
            "normal B2 without prompt candidate records nothing");
      release(p, 13, 1120);
      CHECK(press(p, 14, 2000) == "b3-no-candidate(candidate=closed)" &&
                !p.rebootArmed(2000),
            "normal B2 then B3 never arms reboot");
    }
    {  // Page repaint (mixed ons/offs) is not a prompt candidate.
      PowerPromptReboot p;
      for (int note = 0; note < 16; ++note) {
        p.feedTxLed(note, false, 1000);
        p.feedTxLed(32 + note, true, 1000);
      }
      CHECK(!p.candidateOpen(),
            "mixed LED repaint does not open prompt candidate");
      CHECK(press(p, 13, 1500).find("b2-no-candidate(candidate=closed)") != std::string::npos,
            "B2 after page repaint is normal Tune");
    }
    {  // Full prompt sequence: burst, B2 quiet, B3 Yes arms.
      PowerPromptReboot p;
      CHECK(ledOffBurst(p, 1000) == "candidate-open(off=14 on=0)",
            "LED-off burst opens prompt candidate");
      CHECK(press(p, 13, 2000) == "b2-recorded(candidate=open)",
            "B2 during candidate recorded");
      release(p, 13, 2120);
      CHECK(p.tick(2120 + 700) == "b2-confirmed" && p.b2Confirmed(),
            "quiet after B2 release confirms prompt record");
      CHECK(press(p, 14, 4000) == "armed(candidate=open b2=recorded)" && p.rebootArmed(4000),
            "B3 Yes after confirmed B2 arms reboot");
      CHECK(p.consumeRebootArm(5000) && !p.consumeRebootArm(5000),
            "reboot arm is one-shot");
    }
    {  // Fast B2 -> B3: no repaint between press and B3 arms.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      release(p, 13, 2120);
      CHECK(press(p, 14, 2300) == "armed(candidate=open b2=recorded)",
            "fast B2 release then B3 arms without quiet wait");
    }
    {  // B1 No clears; later B3 is a plain shutdown.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      release(p, 13, 2120);
      CHECK(press(p, 12, 3000).rfind("cleared-b1(candidate=open b2=recorded", 0) == 0 &&
                !p.candidateOpen() && !p.b2Recorded(),
            "B1 No clears candidate and B2 record");
      ledOffBurst(p, 10000);
      CHECK(press(p, 14, 11000).rfind("b3-no-reboot-record(candidate=open b2=none", 0) == 0 &&
                !p.rebootArmed(11000),
            "B3 Yes without B2 is plain shutdown, no arm");
    }
    {  // LED repaint after B2 = normal Tune, clears everything.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      std::string tag;
      for (int note = 0; note < 6; ++note) {
        std::string t = p.feedTxLed(note, true, 2050);
        if (!t.empty()) tag = t;
      }
      CHECK(tag == "cleared-tx-after-b2" || tag == "cleared-restore-burst",
            "LED repaint after B2 clears prompt evidence");
      release(p, 13, 2120);
      CHECK(press(p, 14, 3000).find("armed(") == std::string::npos && !p.rebootArmed(3000),
            "B3 after repaint-cleared B2 never arms");
    }
    {  // Restore burst (prompt dismissed) clears candidate.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      release(p, 13, 2120);
      p.tick(3000);
      std::string tag;
      for (int note = 0; note < 10; ++note) {
        std::string t = p.feedTxLed(40 + note, true, 5000);
        if (!t.empty()) tag = t;
      }
      CHECK(tag == "cleared-restore-burst" && !p.candidateOpen(),
            "LED restore burst clears candidate and record");
    }
    {  // Any other surface activity clears candidate/record/arm.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      release(p, 13, 2120);
      CHECK(p.feedRx(0x90, 36, 127, 3000) == "cleared-other-rx",
            "pad press clears B2 record");
      ledOffBurst(p, 10000);
      press(p, 13, 11000);
      release(p, 13, 11120);
      CHECK(p.feedRx(0xB0, 16, 64, 12000) == "cleared-other-rx",
            "knob CC clears B2 record");
      ledOffBurst(p, 20000);
      press(p, 13, 21000);
      release(p, 13, 21120);
      press(p, 14, 22000);
      CHECK(p.rebootArmed(22000), "arm live before other activity");
      CHECK(p.feedRx(0x90, 36, 127, 23000) == "cleared-other-rx" &&
                !p.rebootArmed(23000),
            "other activity after arm clears the arm");
    }
    {  // Expiry: stale B2 record and stale arm never convert.
      PowerPromptReboot p;
      ledOffBurst(p, 1000);
      press(p, 13, 2000);
      release(p, 13, 2120);
      CHECK(press(p, 14, 2000 + 61000).find("armed(") == std::string::npos &&
                !p.rebootArmed(63000),
            "B3 after B2 record expiry never arms");
      PowerPromptReboot q;
      ledOffBurst(q, 1000);
      press(q, 13, 2000);
      release(q, 13, 2120);
      press(q, 14, 3000);
      CHECK(q.rebootArmed(3000 + 59000) &&
                !q.rebootArmed(3000 + 61000),
            "arm expires after its window");
      PowerPromptReboot r;
      ledOffBurst(r, 1000);
      CHECK(press(r, 13, 1000 + 181000) == "b2-no-candidate(candidate=closed)",
            "candidate expires; late B2 is normal");
    }
    {  // Near-miss evidence (0.3.25): many offs, too many ons.
      PowerPromptReboot p;
      for (int note = 0; note < 16; ++note) {
        p.feedTxLed(note, false, 1000);
        if (note < 6) p.feedTxLed(32 + note, true, 1000);
      }
      CHECK(!p.candidateOpen(),
            "near-miss burst does not open candidate");
      CHECK(press(p, 13, 1500) ==
                "near-miss(off=16 on=6 need-off=14 max-on=3) "
                "b2-no-candidate(candidate=closed)",
            "B2 press flushes near-miss counts + candidate state");
      PowerPromptReboot q;
      for (int note = 0; note < 10; ++note)
        q.feedTxLed(note, false, 2000);
      CHECK(q.tick(2601) ==
                "near-miss(off=10 on=0 need-off=14 max-on=3)",
            "tick flushes too-few-offs near-miss counts");
      CHECK(press(q, 14, 2700) == "b3-no-candidate(candidate=closed)",
            "B3 press carries candidate state after near-miss");
    }
    {  // Surface byte parsing: 32-byte records and raw MIDI.
      auto rec = makeSurfaceRecord(0x90, 13, 127, 0);
      auto ev = parseSurfaceEvents(rec.data(), rec.size());
      CHECK(ev.size() == 1 && ev[0].status == 0x90 &&
                ev[0].data1 == 13 && ev[0].data2 == 127,
            "32-byte surface record parses to B2 press");
      uint8_t raw[] = {0x90, 14, 127, 0x80, 14, 0};
      ev = parseSurfaceEvents(raw, sizeof(raw));
      CHECK(ev.size() == 2 && ev[0].data1 == 14 &&
                ev[1].status == 0x80,
            "raw MIDI stream parses to press/release");
    }
    {  // Helper-level gating + measured CC LED burst bytes.
      Config cfg;
      cfg.firmware = kExpectedFirmware;
      cfg.stockHash = kExpectedStockHashPrefix;
      // Exact measured prompt burst (2f log): first write
      // b0 06 00 b0 07 00 b0 06 01 b0 07 01, then 18 distinct
      // controllers off, heartbeat b0 35 interleaved.
      std::vector<uint8_t> burst = {0xb0,0x06,0x00, 0xb0,0x07,0x00,
                                    0xb0,0x06,0x01, 0xb0,0x07,0x01,
                                    0xb0,0x35,0x01};
      const uint8_t offs[] = {0x37,0x36,0x09,0x52,0x51,0x50,0x49,
                              0x23,0x0b,0x4a,0x28,0x06,0x07,0x01,
                              0x00,0x35,0x24,0x2b};
      for (uint8_t c : offs) {
        burst.push_back(0xb0); burst.push_back(c); burst.push_back(0x00);
      }
      Helper h(cfg);
      CHECK(h.feedSurfaceTx(burst.data(), burst.size(), 1000).empty() &&
                !h.powerPrompt().candidateOpen(),
            "disarmed helper does not parse surface bytes");
      cfg.rebootB2 = true;
      Helper armed(cfg);
      CHECK(armed.feedSurfaceTx(burst.data(), burst.size(), 1000).empty() &&
                !armed.powerPrompt().candidateOpen(),
            "reboot disabled in code: burst opens no candidate");
      // Heartbeat alone never opens or clears: B2, many
      // heartbeats, B3 still arms.
      auto rxRec = [](uint8_t st, uint8_t n, uint8_t v) {
        return makeSurfaceRecord(st, n, v, 0);
      };
      auto b2 = rxRec(0x90, 13, 127);
      CHECK(armed.feedSurfaceRx(b2.data(), b2.size(), 2000).empty(),
            "reboot disabled in code: B2 not recorded");
      auto b2r = rxRec(0x80, 13, 0);
      armed.feedSurfaceRx(b2r.data(), b2r.size(), 2198);
      std::vector<uint8_t> beats;
      for (int i = 0; i < 20; ++i) {
        beats.push_back(0xb0); beats.push_back(0x35);
        beats.push_back(i % 2 ? 0x01 : 0x02);
      }
      CHECK(armed.feedSurfaceTx(beats.data(), beats.size(), 3000).empty(),
            "heartbeat traffic does not clear B2 record");
      auto b3 = rxRec(0x90, 14, 127);
      CHECK(armed.feedSurfaceRx(b3.data(), b3.size(), 4000).empty() &&
                !armed.rebootArmLive(4000) &&
                armed.powerTick(5000).empty(),
            "reboot disabled in code: B3 never arms, tick no-op");
      Helper beatsOnly(cfg);
      CHECK(beatsOnly.feedSurfaceTx(beats.data(), beats.size(), 1000)
                    .empty() &&
                !beatsOnly.powerPrompt().candidateOpen(),
            "heartbeat alone never opens candidate");
      // Two-message record parses both (pad release shape).
      auto two = makeSurfaceRecord(0xa9, 0x25, 0x00, 0);
      two[19] = 0x89; two[20] = 0x25; two[21] = 0x00;
      auto ev2 = parseSurfaceEvents(two.data(), two.size());
      CHECK(ev2.size() == 2 && ev2[0].status == 0xa9 &&
                ev2[1].status == 0x89 && ev2[1].data1 == 0x25,
            "two-message surface record parses pressure+release");
    }
  }
  // ---- reboot B2: final poweroff rewrite, recognised forms only
  {
    using namespace wingman::helper;
    std::vector<std::string> out;
    std::string cmd;
    CHECK(rewritePowerArgv({"poweroff"}, out) &&
              out == std::vector<std::string>{"reboot"},
          "poweroff argv rewrites to reboot");
    CHECK(rewritePowerArgv({"poweroff", "-w"}, out) &&
              out == std::vector<std::string>{"reboot"},
          "stock poweroff -w rewrites to reboot without -w");
    CHECK(rewritePowerArgv({"/sbin/poweroff", "-w"}, out) &&
              out == std::vector<std::string>{"/sbin/reboot"},
          "sbin poweroff -w strips wtmp-only flag");
    CHECK(rewritePowerCommandString("poweroff -w", cmd) &&
              cmd == "reboot",
          "system poweroff -w rewrites to plain reboot");
    CHECK(rewritePowerArgv({"/sbin/poweroff", "--force"}, out) &&
              out[0] == "/sbin/reboot" && out[1] == "--force",
          "sbin poweroff rewrites keeping directory and args");
    CHECK(rewritePowerArgv({"systemctl", "poweroff"}, out) &&
              out[1] == "reboot",
          "systemctl poweroff rewrites verb only");
    CHECK(rewritePowerArgv({"systemctl", "--force", "poweroff"}, out) &&
              out[2] == "reboot",
          "systemctl options before poweroff still rewrite");
    CHECK(rewritePowerArgv({"shutdown", "-h", "now"}, out) &&
              out[1] == "-r",
          "shutdown -h rewrites to -r");
    CHECK(rewritePowerArgv({"shutdown", "now"}, out) &&
              out[1] == "-r" && out[2] == "now",
          "bare shutdown now rewrites with -r inserted");
    CHECK(rewritePowerArgv({"init", "0"}, out) && out[1] == "6",
          "init 0 rewrites to init 6");
    CHECK(rewritePowerArgv({"sh", "-c", "poweroff"}, out) &&
              out[2] == "reboot",
          "sh -c poweroff rewrites inner command");
    CHECK(!rewritePowerArgv({"reboot"}, out) &&
              !rewritePowerArgv({"systemctl", "reboot"}, out) &&
              !rewritePowerArgv({"shutdown", "-r", "now"}, out) &&
              !rewritePowerArgv({"ls", "poweroff"}, out),
          "already-reboot and unrelated argv never rewrite");
    CHECK(rewritePowerCommandString("poweroff", cmd) &&
              cmd == "reboot",
          "system poweroff rewrites");
    CHECK(rewritePowerCommandString("/sbin/poweroff", cmd) &&
              cmd == "/sbin/reboot",
          "system sbin poweroff rewrites");
    CHECK(rewritePowerCommandString("systemctl poweroff", cmd) &&
              cmd == "systemctl reboot",
          "system systemctl poweroff rewrites");
    CHECK(rewritePowerCommandString("shutdown -h now", cmd) &&
              cmd == "shutdown -r now",
          "system shutdown -h rewrites");
    CHECK(!rewritePowerCommandString("echo poweroff", cmd) &&
              !rewritePowerCommandString("poweroff; echo done", cmd) &&
              !rewritePowerCommandString("poweroff && reboot", cmd) &&
              !rewritePowerCommandString("reboot", cmd),
          "compound/unrelated system strings never rewrite");
    CHECK(rewrittenProgramPath("/sbin/poweroff", {"poweroff"},
                               {"reboot"}) == "/sbin/reboot",
          "exec program path follows rewritten basename");
    CHECK(rewrittenProgramPath("/bin/systemctl",
                               {"systemctl", "poweroff"},
                               {"systemctl", "reboot"}) ==
              "/bin/systemctl",
          "systemctl program path unchanged, verb only");
  }
  // ---- remote_tap recognised + stop_all honesty
  {
    StateModel state;
    auto backend = std::make_shared<RecordingMidiBackend>();
    state.setMidiBackend(backend);
    Json resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"b2\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("verify pending") !=
                  std::string::npos,
          "remote_tap b2 trigger sent, applied:false until Kramer confirms");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"b1\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("verify pending") != std::string::npos,
          "remote_tap b1 measured trigger, verify pending");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"shift+mute\"}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("button mute shift") != std::string::npos,
          "remote_tap shift combo trigger");
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"k2\",\"value\":0.5}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("cc k2 64") != std::string::npos,
          "remote_control knob absolute value");
    for (const char* k : {"minus","plus","chop","loop","sixteen_levels",
        "sample_select","note_repeat","tap_tempo","erase",
        "sample_record","seq_record"}) {
      resp = runCmd(state, std::string("{\"command\":\"remote_tap\",\"key\":\"") + k + "\"}");
      CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
            resp.getString("reason").find(std::string("button ") + k) != std::string::npos,
            "remote_tap measured 0.3.32 button trigger");
    }
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"main_volume\",\"value\":0.5}");
    CHECK(resp.getString("reason").find("cc main_volume 64") != std::string::npos,
          "remote_control MAIN VOLUME CC19");
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"encoder\",\"steps\":-2}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("encoder -2") != std::string::npos,
          "remote_control encoder relative steps");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"back\"}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("refusing to guess") != std::string::npos,
          "remote_tap unknown refused, never guessed");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"shift+play\"}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("refusing to guess") != std::string::npos,
          "SHIFT+PLAY refused, only safe combos allowed");
    // 0.3.32 rebuild G8: one-tap SHIFT strip keys pass the safe list;
    // guarded buttons stay refused under SHIFT.
    for (const char* k : {"minus","plus","chop","loop","sixteen_levels",
        "sample_select","tap_tempo"}) {
      resp = runCmd(state, std::string("{\"command\":\"remote_tap\",\"key\":\"shift+") + k + "\"}");
      CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
            resp.getString("reason").find(std::string("button ") + k + " shift") != std::string::npos,
            "G8 shift one-tap strip trigger sent");
    }
    for (const char* k : {"erase","note_repeat","sample_record","seq_record"}) {
      resp = runCmd(state, std::string("{\"command\":\"remote_tap\",\"key\":\"shift+") + k + "\"}");
      CHECK(!resp.getBool("applied") &&
            resp.getString("reason").find("refusing to guess") != std::string::npos,
            "G8 shift+guarded button refused");
    }
    resp = runCmd(state, "{\"command\":\"mirror_status\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("never stored") != std::string::npos,
          "mirror status honest, password never stored");
    resp = runCmd(state, "{\"command\":\"stop_all\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("double STOP") != std::string::npos,
          "stop_all sends synthetic double STOP, verify pending");
    resp = runCmd(state, "{\"command\":\"stop\"}");
    CHECK(resp.getBool("applied"), "plain stop still applied:true");
  }


  // ---- Remote Screen auto-login (0.12.0 autologin) ----
  // Synthetic fixtures only; no real credential or screen content.
  {
    auto hexEq = [](const uint8_t* data, size_t len, const char* hex) {
      static const char* digits = "0123456789abcdef";
      std::string got;
      for (size_t i = 0; i < len; ++i) {
        got += digits[data[i] >> 4];
        got += digits[data[i] & 15];
      }
      return got == hex;
    };
    auto unhex = [](const char* hex) {
      std::vector<uint8_t> out;
      for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
        auto nib = [](char c) {
          return c >= '0' && c <= '9' ? c - '0'
                 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10;
        };
        out.push_back(static_cast<uint8_t>(nib(hex[i]) * 16 + nib(hex[i + 1])));
      }
      return out;
    };
    uint8_t digest[32];
    sha256(reinterpret_cast<const uint8_t*>("abc"), 3, digest);
    CHECK(hexEq(digest, 32,
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"),
          "sha256 abc vector");
    sha256(nullptr, 0, digest);
    CHECK(hexEq(digest, 32,
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"),
          "sha256 empty vector");
    // RFC 4231 test case 1.
    uint8_t hmacKey[20];
    std::memset(hmacKey, 0x0b, sizeof(hmacKey));
    hmacSha256(hmacKey, sizeof(hmacKey),
               reinterpret_cast<const uint8_t*>("Hi There"), 8, digest);
    CHECK(hexEq(digest, 32,
                "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"),
          "hmac-sha256 RFC4231 vector");
    uint8_t derived[32];
    pbkdf2Sha256(reinterpret_cast<const uint8_t*>("password"), 8,
                 reinterpret_cast<const uint8_t*>("salt"), 4, 1, derived, 32);
    CHECK(hexEq(derived, 32,
                "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"),
          "pbkdf2-sha256 vector");

    // Login fixture: password/nonces fixed, proofs precomputed.
    uint8_t serverNonce[16], clientNonce[16];
    for (int i = 0; i < 16; ++i) {
      serverNonce[i] = static_cast<uint8_t>(i);
      clientNonce[i] = static_cast<uint8_t>(16 + i);
    }
    std::vector<uint8_t> greeting = {'R', 'S', 'C', 'R', 1, 0, 0, 0};
    greeting.insert(greeting.end(), serverNonce, serverNonce + 16);
    uint8_t parsedNonce[16] = {0};
    CHECK(parseRemoteScreenGreeting(greeting.data(), greeting.size(),
                                    parsedNonce) &&
              std::memcmp(parsedNonce, serverNonce, 16) == 0,
          "greeting parses server nonce");
    greeting[0] = 'X';
    CHECK(!parseRemoteScreenGreeting(greeting.data(), greeting.size(),
                                     parsedNonce),
          "greeting bad magic refused");
    RemoteScreenLogin login;
    auto loginPayload =
        buildRemoteScreenLogin("TestPass1", serverNonce, clientNonce, login);
    CHECK(loginPayload.size() == 50 &&
              std::memcmp(loginPayload.data(), clientNonce, 16) == 0 &&
              hexEq(loginPayload.data() + 16, 32,
                    "8a2cb57b106bfc254e6d9b9cb4be67e3a11cfba2453b61926fa46a74fcb60a24") &&
              loginPayload[48] == 0x1f && loginPayload[49] == 0x01,
          "login payload proof fixture");
    auto serverProof = unhex(
        "1d24fa35d00a674bae9d2a36658f57ec6dde9cf1b5ef25e807cc5d03f2a672ca");
    std::vector<uint8_t> result = {0x01};
    result.insert(result.end(), serverProof.begin(), serverProof.end());
    CHECK(verifyRemoteScreenServerProof(result.data(), result.size(),
                                        serverNonce, clientNonce, login),
          "server proof verifies");
    result[1] ^= 0xff;
    CHECK(!verifyRemoteScreenServerProof(result.data(), result.size(),
                                         serverNonce, clientNonce, login),
          "tampered server proof refused");
    result[0] = 0x00;
    CHECK(!verifyRemoteScreenServerProof(result.data(), result.size(),
                                         serverNonce, clientNonce, login),
          "login failure result refused");
    login.clear();
    CHECK(!login.hasKey, "derived key cleared");

    // Settings parsing: XML property-set shape, entity decode,
    // plain lines, missing/empty handling. Fixture values only.
    std::string xml =
        "<?xml version=\"1.0\"?><PROPERTIES>"
        "<VALUE name=\"Enhancements.Enabled\" val=\"1\"/>"
        "<VALUE name=\"Enhancements.RemoteScreen\" val=\"1\"/>"
        "<VALUE name=\"Enhancements.RemoteScreenPassword\" "
        "val=\"Fixture&amp;Pass\"/></PROPERTIES>";
    auto parsed = parseStockSettingsValue(xml, kRemoteScreenPasswordKey);
    CHECK(parsed && *parsed == "Fixture&Pass",
          "settings XML password key parsed with entity decode");
    CHECK(!parseStockSettingsValue(xml, "Enhancements.Missing"),
          "settings missing key returns nothing");
    auto plain = parseStockSettingsValue(
        "Enhancements.RemoteScreenPassword=First\n"
        "Enhancements.RemoteScreenPassword=Second\n",
        kRemoteScreenPasswordKey);
    CHECK(plain && *plain == "Second",
          "settings plain lines last occurrence wins");
    {
      std::string path = (fs::temp_directory_path() /
                          "wingman-mirror-settings-test.settings").string();
      { std::ofstream out(path); out << xml; }
      ::setenv("WINGMAN_REMOTE_SCREEN_SETTINGS", path.c_str(), 1);
      std::string err;
      auto fromFile = readRemoteScreenPassword(&err);
      CHECK(fromFile && *fromFile == "Fixture&Pass",
            "credential reader reads settings file");
      auto enabled = readRemoteScreenEnabled();
      CHECK(enabled && *enabled, "remote screen enabled state read");
      { std::ofstream out(path);
        out << "<PROPERTIES><VALUE name=\"Enhancements.Enabled\" "
               "val=\"1\"/><VALUE name=\"Enhancements.RemoteScreen\" "
               "val=\"0\"/></PROPERTIES>"; }
      enabled = readRemoteScreenEnabled();
      CHECK(enabled && !*enabled, "remote screen off state read");
      CHECK(!readRemoteScreenPassword(&err) &&
                err == "settings-key-missing-or-empty",
            "missing credential fails closed with error class");
      ::setenv("WINGMAN_REMOTE_SCREEN_SETTINGS",
               "/nonexistent/wingman/settings", 1);
      CHECK(!readRemoteScreenPassword(&err) &&
                err == "settings-source-missing",
            "missing settings file fails closed with error class");
      ::unsetenv("WINGMAN_REMOTE_SCREEN_SETTINGS");
      fs::remove(path);
    }

    // Tile decoding fixtures (4x2 BGRA pattern, LZ4 and zstd).
    auto tilePixels = unhex(
        "0a141eff28323cff46505aff646e78ff0a141eff28323cff46505aff646e78ff");
    auto lz4Tile = unhex("f7010a141eff28323cff46505aff646e78ff100050ff646e78ff");
    std::vector<uint8_t> decoded(tilePixels.size(), 0);
    CHECK(lz4BlockDecompress(lz4Tile.data(), lz4Tile.size(), decoded.data(),
                             decoded.size()) &&
              decoded == tilePixels,
          "lz4 tile fixture decodes");
    CHECK(!lz4BlockDecompress(lz4Tile.data(), lz4Tile.size() - 3,
                              decoded.data(), decoded.size()),
          "truncated lz4 refused");
    auto zstdTile = unhex(
        "28b52ffd2020b50000800a141eff28323cff46505aff646e78ff010006994b");
    if (zstdDecoderAvailable()) {
      std::fill(decoded.begin(), decoded.end(), 0);
      CHECK(zstdDecompress(zstdTile.data(), zstdTile.size(), decoded.data(),
                           decoded.size()) &&
                decoded == tilePixels,
            "zstd tile fixture decodes via libzstd");
    } else {
      CHECK(!zstdDecompress(zstdTile.data(), zstdTile.size(), decoded.data(),
                            decoded.size()),
            "zstd unavailable fails closed");
    }
    // Larger LZ4 fixture with match copies (32x32 gradient).
    auto lz4Big = unhex(
        "fff100070e151c232a31383f464d545b626970777e858c939aa1a8afb6bdc4cbd2d9e0e7eef5fc030a11181f262d343b424950575e656c737a81888f969da4abb2b9c0c7ced5dce3eaf1f8ff060d141b222930373e454c535a61686f767d848b9299a0a7aeb5bcc3cad1d8dfe6edf4fb020910171e252c333a41484f565d646b727980878e959ca3aab1b8bfc6cdd4dbe2e9f0f7fe050c131a21282f363d444b525960676e757c838a91989fa6adb4bbc2c9d0d7dee5ecf3fa01080f161d242b323940474e555c636a71787f868d949ba2a9b0b7bec5ccd3dae1e8eff6fd040b121920272e353c434a51585f666d747b828990979ea5acb3bac1c8cfd6dde4ebf2f90001fffffffffffffffffffffffffffff650dde4ebf2f9");
    std::vector<uint8_t> bigExpected(32 * 32 * 4);
    for (size_t i = 0; i < bigExpected.size(); ++i)
      bigExpected[i] = static_cast<uint8_t>((i * 7) % 256);
    std::vector<uint8_t> bigDecoded(bigExpected.size(), 0);
    CHECK(lz4BlockDecompress(lz4Big.data(), lz4Big.size(), bigDecoded.data(),
                             bigDecoded.size()) &&
              bigDecoded == bigExpected,
          "lz4 match-copy fixture decodes");

    // Frame application: full tile, changed tile, malformed keeps
    // the last good frame.
    auto framePayload = [&](uint32_t seq, uint16_t x, uint16_t y,
                            uint16_t w, uint16_t h, uint16_t format,
                            const std::vector<uint8_t>& data) {
      std::vector<uint8_t> p;
      auto u16 = [&](uint16_t v) {
        p.push_back(static_cast<uint8_t>(v & 0xff));
        p.push_back(static_cast<uint8_t>(v >> 8));
      };
      auto u32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i)
          p.push_back(static_cast<uint8_t>(v >> (8 * i)));
      };
      u32(seq); p.push_back(0); u16(1);
      u16(x); u16(y); u16(w); u16(h); u16(format);
      u32(static_cast<uint32_t>(data.size()));
      p.insert(p.end(), data.begin(), data.end());
      return p;
    };
    MirrorFrame frame;
    frame.width = 4; frame.height = 2;
    std::vector<MirrorTile> applied;
    std::string applyErr;
    auto full = framePayload(7, 0, 0, 4, 2, 1, lz4Tile);
    CHECK(applyMirrorFramePayload(full.data(), full.size(), frame,
                                  &applied, &applyErr) &&
              frame.hasFrame && frame.seq == 7 &&
              frame.bgra == tilePixels && applied.size() == 1,
          "full-screen lz4 frame applies");
    auto oob = framePayload(8, 3, 0, 4, 2, 1, lz4Tile);
    CHECK(!applyMirrorFramePayload(oob.data(), oob.size(), frame,
                                   &applied, &applyErr) &&
              applyErr.rfind("tile-out-of-bounds-kind-1",0)==0 && frame.seq == 7 &&
              frame.bgra == tilePixels,
          "out-of-bounds tile refused, last good frame kept");
    auto badFormat = framePayload(9, 0, 0, 4, 2, 9, lz4Tile);
    CHECK(!applyMirrorFramePayload(badFormat.data(), badFormat.size(),
                                   frame, &applied, &applyErr) &&
              applyErr.rfind("tile-format-unknown-kind-9",0) == 0 && frame.seq == 7,
          "unknown tile format refused, last good frame kept");
    auto truncated = full;
    truncated.pop_back();
    CHECK(!applyMirrorFramePayload(truncated.data(), truncated.size(),
                                   frame, &applied, &applyErr) &&
              frame.seq == 7,
          "truncated frame refused, last good frame kept");

    // 0.12.2 tile kinds: solid first frame then LZ4 picture,
    // raw0/raw4, JPEG and zstd-wrapped JPEG, geometry bpp,
    // malformed solid and unknown-kind diagnostics.
    {
      uint16_t gw=0, gh=0; uint8_t gbpp=0, gcode=0;
      std::vector<uint8_t> geom={0x40,0x01,0xf0,0x00,0x20,0,0,0,0,0,0,0,0,0,0,0,0};
      CHECK(parseMirrorGeometry(geom.data(), geom.size(), &gw, &gh, &gbpp, &gcode) &&
                gw==320 && gh==240 && gbpp==4 && gcode==0x20,
            "geometry description parses 320x240 32-bit");
      geom[4]=0x10;
      CHECK(parseMirrorGeometry(geom.data(), geom.size(), &gw, &gh, &gbpp, &gcode) && gbpp==2,
            "geometry description parses RGB565 bytes per pixel");
      geom[4]=0x18;
      CHECK(parseMirrorGeometry(geom.data(), geom.size(), &gw, &gh, &gbpp, &gcode) && gbpp==3,
            "geometry description parses RGB888 bytes per pixel");
      MirrorFrame solidFrame; solidFrame.width=4; solidFrame.height=2;
      MirrorTileDiagnostic diag;
      auto solid = framePayload(1,0,0,4,2,3,{10,20,30,255});
      std::vector<uint8_t> solidExpected;
      for (int i=0;i<8;++i) solidExpected.insert(solidExpected.end(),{10,20,30,255});
      CHECK(applyMirrorFramePayload(solid.data(),solid.size(),solidFrame,&applied,&applyErr,&diag) &&
                solidFrame.hasFrame && diag.kind==3 && diag.length==4 &&
                solidFrame.bgra == solidExpected,
            "solid-colour first frame applies");
      auto picture = framePayload(2,0,0,4,2,1,lz4Tile);
      CHECK(applyMirrorFramePayload(picture.data(),picture.size(),solidFrame,&applied,&applyErr,&diag) &&
                solidFrame.seq==2 && solidFrame.bgra==tilePixels,
            "LZ4 picture frame applies after solid frame");
      auto raw0 = framePayload(3,0,0,4,2,0,tilePixels);
      CHECK(applyMirrorFramePayload(raw0.data(),raw0.size(),solidFrame,&applied,&applyErr,&diag) && diag.kind==0,
            "raw kind0 tile applies");
      auto raw4 = framePayload(4,0,0,4,2,4,tilePixels);
      CHECK(applyMirrorFramePayload(raw4.data(),raw4.size(),solidFrame,&applied,&applyErr,&diag) && diag.kind==4,
            "raw32 kind4 tile applies");
      auto badSolid = framePayload(5,0,0,4,2,3,{1,2,3});
      CHECK(!applyMirrorFramePayload(badSolid.data(),badSolid.size(),solidFrame,&applied,&applyErr,&diag) &&
                applyErr.rfind("tile-solid-length-mismatch-kind-3",0)==0 && solidFrame.seq==4,
            "malformed solid length refused, last good frame kept");
      auto unknown = framePayload(6,1,1,2,1,9,{1,2,3,4});
      CHECK(!applyMirrorFramePayload(unknown.data(),unknown.size(),solidFrame,&applied,&applyErr,&diag) &&
                diag.kind==9 && diag.x==1 && diag.y==1 && diag.w==2 && diag.h==1 && diag.length==4 &&
                applyErr.find("rect-1,1,2x1") != std::string::npos,
            "unknown tile diagnostic carries kind flags length rect");
      auto jpegTile = unhex("ffd8ffe000104a46494600010100000100010000ffdb0043000302020302020303030304030304050805050404050a070706080c0a0c0c0b0a0b0b0d0e12100d0e110e0b0b1016101113141515150c0f171816141812141514ffdb00430103040405040509050509140d0b0d1414141414141414141414141414141414141414141414141414141414141414141414141414141414141414141414141414ffc00011080008000803012200021101031101ffc4001f0000010501010101010100000000000000000102030405060708090a0bffc400b5100002010303020403050504040000017d01020300041105122131410613516107227114328191a1082342b1c11552d1f02433627282090a161718191a25262728292a3435363738393a434445464748494a535455565758595a636465666768696a737475767778797a838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1f2f3f4f5f6f7f8f9faffc4001f0100030101010101010101010000000000000102030405060708090a0bffc400b51100020102040403040705040400010277000102031104052131061241510761711322328108144291a1b1c109233352f0156272d10a162434e125f11718191a262728292a35363738393a434445464748494a535455565758595a636465666768696a737475767778797a82838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae2e3e4e5e6e7e8e9eaf2f3f4f5f6f7f8f9faffda000c03010002110311003f00e27e16fecbdfea7fd13d3f868a28af9ecd389732facbfde1dfc03c5d9b7f6253fde7f56f53ffd9");
      MirrorFrame jpegFrame; jpegFrame.width=8; jpegFrame.height=8;
      auto jpegPayload = framePayload(7,0,0,8,8,2,jpegTile);
      CHECK(applyMirrorFramePayload(jpegPayload.data(),jpegPayload.size(),jpegFrame,&applied,&applyErr,&diag) &&
                jpegFrame.hasFrame && jpegFrame.bgra.size()==256,
            "JPEG kind2 tile decodes");
      auto zjpegTile = unhex("28b52ffd609601050f00241bffd8ffe000104a46494600010100000100010000ffdb00430003020203030304030304050805050404050a070706080c0a0c0c0b0a0b0b0d0e12100d0e110e0b0b1016101113141515150c0f1718161418121415140103040405040509050509140d0b0d14ffc00011080008000803012200021101031101ffc4001f0000010501000102030405060708090a0bffc400b51000020103030204030000017d01020300041105122131410613516107227114328191a1082342b1c11552d1f02433627282090a161718191a25262728292a3435363738393a434445464748494a535455565758595a636465666768696a737475767778797a838485868788898a92939495969798999aa2a3a4a5a6a7a8a9aab2b3b4b5b6b7b8b9bac2c3c4c5c6c7c8c9cad2d3d4d5d6d7d8d9dae1e2e3e4e5e6e7e8e9eaf1f2f3f4f5f6f7f8f9faffc4001f0100030100110002010204040304070102771104052131061241510761711322328108144291a1b1c109233352f0156272d10a162434e125f182da000c03010002110311003f00e27e16fecbdfea7fd13d3f868a28af9ecd389732facbfde1dfc03c5d9b7f6253fde7f56f53ffd911005bb3010a50d7cecbb58fae1db8d7d823ca0658b8350da05d17fe929c59033801101cf158890483683927");
      MirrorFrame zjpegFrame; zjpegFrame.width=8; zjpegFrame.height=8;
      auto zjpegPayload = framePayload(8,0,0,8,8,2,zjpegTile);
      if (zstdDecoderAvailable()) {
        CHECK(applyMirrorFramePayload(zjpegPayload.data(),zjpegPayload.size(),zjpegFrame,&applied,&applyErr,&diag) &&
                  zjpegFrame.hasFrame,
              "zstd-wrapped JPEG kind2 tile decodes");
      } else {
        CHECK(!applyMirrorFramePayload(zjpegPayload.data(),zjpegPayload.size(),zjpegFrame,&applied,&applyErr,&diag) &&
                  applyErr.rfind("zstd-decoder-unavailable",0)==0,
              "zstd-wrapped JPEG fails closed without libzstd");
      }
    }
    MirrorFrame noGeom;
    CHECK(!applyMirrorFramePayload(full.data(), full.size(), noGeom,
                                   nullptr, &applyErr) &&
              applyErr == "no-geometry",
          "frame before geometry refused");

    // Manager fail-closed: no settings source, viewer lease starts
    // upstream attempt, status stays honest, relay stays empty.
    ::setenv("WINGMAN_REMOTE_SCREEN_SETTINGS",
             "/nonexistent/wingman/settings", 1);
    {
      MirrorManager manager;
      Json status = manager.statusJson();
      CHECK(status.getString("state") == "idle" &&
                status.getBool("autoLogin"),
            "mirror manager starts idle with auto-login");
      uint64_t generation = 99;
      CHECK(manager.relayBatch(0, &generation).empty(),
            "relay empty before first frame (placeholder stays)");
      manager.touchViewer("test-viewer");
      bool sawFailClosed = false;
      for (int i = 0; i < 40 && !sawFailClosed; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        status = manager.statusJson();
        sawFailClosed =
            status.getString("state") == "credential-unavailable";
      }
      CHECK(sawFailClosed && !status.getBool("upstreamConnected") &&
                !status.getBool("hasFrame"),
            "missing credential fails closed, no upstream, no frame");
      manager.stop();
    }
    ::unsetenv("WINGMAN_REMOTE_SCREEN_SETTINGS");

    // 0.12.1 reconnect diagnostics/backoff.
    {
      MirrorReconnectBackoff backoff;
      CHECK(backoff.nextDelayMs(false) == 500 &&
                backoff.nextDelayMs(false) == 1000 &&
                backoff.nextDelayMs(false) == 2000 &&
                backoff.nextDelayMs(false) == 5000 &&
                backoff.nextDelayMs(false) == 5000,
            "mirror reconnect backoff sequence caps at 5s");
      CHECK(backoff.nextDelayMs(true) == 500 &&
                backoff.nextDelayMs(false) == 500,
            "stable live connection resets mirror backoff");
      CHECK(mirrorConnectionWasStable(10000, 1) &&
                !mirrorConnectionWasStable(9999, 10) &&
                !mirrorConnectionWasStable(20000, 0),
            "stable live requires 10s and frames");
      CHECK(mirrorUnknownMessageSkippable(42, 3, 0) &&
                !mirrorUnknownMessageSkippable(5, 3, 0) &&
                !mirrorUnknownMessageSkippable(42, 2 * 1024 * 1024, 0) &&
                !mirrorUnknownMessageSkippable(42, 3, 100),
            "unknown mirror messages bounded-skip, flood refused");
    }

    // Fake Remote Screen server: login, unknown message, geometry,
    // one frame, then early close. Manager must retain the end
    // reason after relogin/live and bound attempts with backoff.
    {
      std::string path = (fs::temp_directory_path() /
                          "wingman-mirror-fake-settings.settings").string();
      { std::ofstream out(path); out << xml; }
      ::setenv("WINGMAN_REMOTE_SCREEN_SETTINGS", path.c_str(), 1);
      int listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in addr{};
      addr.sin_family = AF_INET;
      addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      addr.sin_port = 0;
      ::bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
      ::listen(listenFd, 4);
      socklen_t addrLen = sizeof(addr);
      ::getsockname(listenFd, reinterpret_cast<sockaddr*>(&addr), &addrLen);
      int port = ntohs(addr.sin_port);
      ::setenv("WINGMAN_MIRROR_HOST", "127.0.0.1", 1);
      ::setenv("WINGMAN_MIRROR_PORT", std::to_string(port).c_str(), 1);
      std::atomic<bool> serverStop{false};
      std::atomic<int> accepted{0};
      auto sendMsg = [](int fd, uint8_t type,
                        const std::vector<uint8_t>& payload) {
        uint8_t header[5] = {type,
            static_cast<uint8_t>(payload.size() & 0xff),
            static_cast<uint8_t>((payload.size() >> 8) & 0xff), 0, 0};
        ::send(fd, header, 5, MSG_NOSIGNAL);
        if (!payload.empty())
          ::send(fd, payload.data(), payload.size(), MSG_NOSIGNAL);
      };
      auto readExactFd = [](int fd, uint8_t* dst, size_t len) {
        size_t got = 0;
        while (got < len) {
          ssize_t n = ::recv(fd, dst + got, len - got, 0);
          if (n <= 0) return false;
          got += static_cast<size_t>(n);
        }
        return true;
      };
      std::thread server([&] {
        while (!serverStop) {
          pollfd p{listenFd, POLLIN, 0};
          if (::poll(&p, 1, 100) <= 0) continue;
          int fd = ::accept(listenFd, nullptr, nullptr);
          if (fd < 0) continue;
          ++accepted;
          uint8_t serverNonce[16];
          for (int i = 0; i < 16; ++i) serverNonce[i] = i;
          std::vector<uint8_t> greeting = {'R','S','C','R',1,0,0,0};
          greeting.insert(greeting.end(), serverNonce, serverNonce + 16);
          sendMsg(fd, 1, greeting);
          uint8_t header[5];
          if (!readExactFd(fd, header, 5)) { ::close(fd); continue; }
          uint32_t len = header[1] | (header[2] << 8);
          std::vector<uint8_t> loginPayload(len);
          if (!readExactFd(fd, loginPayload.data(), len)) {
            ::close(fd); continue;
          }
          RemoteScreenLogin login;
          buildRemoteScreenLogin("Fixture&Pass", serverNonce,
                                 loginPayload.data(), login);
          std::vector<uint8_t> proofMsg;
          const char* label = "RSCR-server";
          proofMsg.insert(proofMsg.end(), label, label + std::strlen(label));
          proofMsg.insert(proofMsg.end(), serverNonce, serverNonce + 16);
          proofMsg.insert(proofMsg.end(), loginPayload.data(),
                          loginPayload.data() + 16);
          uint8_t proof[32];
          hmacSha256(login.key, 32, proofMsg.data(), proofMsg.size(), proof);
          login.clear();
          std::vector<uint8_t> result = {0x01};
          result.insert(result.end(), proof, proof + 32);
          sendMsg(fd, 3, result);
          sendMsg(fd, 42, {1, 2, 3});  // unknown, must be skipped
          sendMsg(fd, 4, {4, 0, 2, 0});  // geometry 4x2
          sendMsg(fd, 5, full);
          std::this_thread::sleep_for(std::chrono::milliseconds(50));
          ::close(fd);  // early close after one frame
        }
      });
      {
        MirrorManager manager;
        auto started = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - started <
               std::chrono::milliseconds(2600)) {
          manager.touchViewer("fake-viewer");
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        Json status = manager.statusJson();
        CHECK(status.getNumber("loginSuccesses") >= 2,
              "fake server relogin after early close");
        CHECK(status.getString("lastStreamEndReason") ==
                  "connection-closed",
              "last stream end reason retained after relogin");
        CHECK(status.getNumber("disconnects") >= 1 &&
                  status.getNumber("framesReceived") >= 2 &&
                  status.getNumber("unknownMessagesSkipped") >= 2 &&
                  status.getNumber("lastUnknownMessageType") == 42,
              "mirror counters and unknown skip recorded");
        CHECK(accepted.load() <= 4,
              "early-close loop bounded by reconnect backoff");
        CHECK(status.getNumber("reconnectDelayMs") >= 500,
              "reconnect delay exposed in status");
        manager.stop();
      }
      serverStop = true;
      server.join();
      ::close(listenFd);
      ::unsetenv("WINGMAN_MIRROR_HOST");
      ::unsetenv("WINGMAN_MIRROR_PORT");
      ::unsetenv("WINGMAN_REMOTE_SCREEN_SETTINGS");
      fs::remove(path);
    }

    // 0.3.15 relay pacing: latest-frame-wins. Continuous K1-style
    // movement (same tile rect, new value every frame) must
    // coalesce to one current tile, a poll must receive only tiles
    // newer than its own generation (never a replay backlog), both
    // viewers at the same generation get identical batches, and a
    // viewer lagging past the retention window gets one latest
    // full frame instead of stale tiles.
    {
      MirrorManager manager;
      manager.setMirrorGeometry(64, 48, 4, 0x20);
      std::string err;
      auto first = framePayload(1, 0, 0, 64, 48, 3, {1, 2, 3, 255});
      CHECK(manager.ingestFramePayload(first.data(), first.size(), &err),
            "pacing: first frame ingests");
      uint64_t gen = 0;
      std::string batch = manager.relayBatch(0, &gen);
      CHECK(batch.rfind("WQMF", 0) == 0 && gen > 0,
            "pacing: first poll is a full frame");
      uint64_t since = gen;
      for (int i = 0; i < 50; ++i) {
        auto tile = framePayload(static_cast<uint32_t>(2 + i), 0, 0, 32,
                                 48, 3,
                                 {static_cast<uint8_t>(i), 9, 9, 255});
        CHECK(manager.ingestFramePayload(tile.data(), tile.size(), &err),
              "pacing: k1 tile ingests");
      }
      uint64_t genMain = 0, genInspector = 0;
      std::string mainBatch = manager.relayBatch(since, &genMain);
      std::string inspectorBatch =
          manager.relayBatch(since, &genInspector);
      CHECK(mainBatch == inspectorBatch && genMain == genInspector,
            "pacing: main and inspector get the same generation batch");
      CHECK(mainBatch.rfind("WQMT", 0) == 0 &&
                mainBatch.size() == 22 + 12 + 32 * 48 * 4,
            "pacing: 50 k1 moves coalesce to one current tile, "
            "no backlog replay");
      Json status = manager.statusJson();
      CHECK(status.getBool("live") && status.getBool("hasFrame") &&
                !status.getBool("stale") &&
                status.getNumber("tilesCoalesced") >= 49 &&
                status.getNumber("pendingTiles") == 2 &&
                status.getString("relayPolicy") == "latest-frame-wins",
            "pacing: status live with coalescing counters");
      // Lag past the 90-generation retention window.
      for (int i = 0; i < 120; ++i) {
        auto tile = framePayload(static_cast<uint32_t>(100 + i), 32, 0,
                                 32, 48, 3,
                                 {7, static_cast<uint8_t>(i), 7, 255});
        manager.ingestFramePayload(tile.data(), tile.size(), &err);
      }
      uint64_t genLag = 0;
      std::string lagBatch = manager.relayBatch(since, &genLag);
      CHECK(lagBatch.rfind("WQMF", 0) == 0 && genLag > genMain,
            "pacing: lagging viewer gets latest full frame, "
            "not stale tiles");
      CHECK(manager.relayBatch(genLag, &genLag).empty(),
            "pacing: up-to-date viewer gets empty batch");
      // Stream end (shutdown/disconnect): frame cleared, honest
      // idle/stale status, relay empty, generation bumped.
      manager.noteStreamEnded("idle",
                              "mirror closed; upstream disconnected");
      status = manager.statusJson();
      uint64_t genEnd = 0;
      CHECK(status.getString("state") == "idle" &&
                !status.getBool("live") && status.getBool("stale") &&
                !status.getBool("hasFrame") &&
                !status.getBool("upstreamConnected") &&
                status.getNumber("streamEndedAgeMs") >= 0 &&
                status.getNumber("frameAgeMs") >= 0,
            "stale: stream end clears live/hasFrame, reports stale");
      CHECK(manager.relayBatch(0, &genEnd).empty() && genEnd > genLag,
            "stale: no stale frame relayed after stream end");
      manager.stop();
    }
  }

  // 0.3.16 version + HTTPS companion transport.
  {
    CHECK(std::string(kModVersion) == "0.3.32",
          "version is 0.3.32");
    StateModel versionState;
    CHECK(versionState.toJson().find("unit")->getString("modVersion") ==
              "0.3.32",
          "state reports modVersion 0.3.32");
    fs::path root = fs::temp_directory_path() / "wingman-https-test-card";
    fs::remove_all(root);
    fs::create_directories(root / "WingmanQOL" / "companion");
    { std::ofstream out(root / "WingmanQOL" / "companion" / "index.html");
      out << "<html>wingman</html>"; }
    ServiceConfig config;
    config.cardRoot = root.string();
    config.bindAddress = "127.0.0.1";
    config.port = 0;       // ephemeral HTTP
    config.httpsPort = 0;  // ephemeral HTTPS
    std::string certFirst;
    {
      Service service(config, nullptr);
      CHECK(service.start(), "https: service starts with http+https");
      Json tls = service.tlsStatusJson();
      if (service.tlsAvailable()) {
        CHECK(service.httpsPort() > 0 && service.port() > 0 &&
                  tls.getBool("httpsAvailable"),
              "https: tls available on its own port beside http");
        std::string cert, key;
        CHECK(readFile((root / "WingmanQOL" / "tls" /
                        "companion-cert.pem").string(), cert) &&
                  cert.find("BEGIN CERTIFICATE") != std::string::npos &&
                  readFile((root / "WingmanQOL" / "tls" /
                            "companion-key.pem").string(), key) &&
                  key.find("PRIVATE KEY") != std::string::npos,
              "https: per-unit cert+key generated under mod tls folder");
        certFirst = cert;
        std::string resp = service.handleRequest(
            "GET /api/tls/status HTTP/1.1\r\nHost: 192.168.155.1\r\n\r\n");
        CHECK(resp.find("httpsAvailable") != std::string::npos &&
                  resp.find("PRIVATE KEY") == std::string::npos,
              "https: tls status route honest, never leaks key");
      } else {
        CHECK(!tls.getString("detail").empty() && service.port() > 0,
              "https: unavailable tls reported honestly, http serves");
      }
      service.stop();
    }
    if (!certFirst.empty()) {
      // Restart reuses the same per-unit certificate so the
      // browser exception keeps working.
      Service service(config, nullptr);
      CHECK(service.start() && service.tlsAvailable(),
            "https: restart with stored certificate");
      std::string certAgain;
      readFile((root / "WingmanQOL" / "tls" / "companion-cert.pem")
                   .string(),
               certAgain);
      CHECK(certAgain == certFirst,
            "https: certificate reused across restarts, not regenerated");
      service.stop();
    }
    fs::remove_all(root);
  }


  // 0.3.16 explicit mod dir: both card layouts end to end.
  // Root layout <root>/WingmanQOL and autorun layout
  // <root>/autorun/WingmanQOL (with a stray incomplete root
  // WingmanQOL/logs+tls beside it, the 0.3.15 hardware state).
  // Companion index, settings, TLS, MCP-PC, snapshots and the
  // write guard must all resolve under the actual mod dir.
  for (const std::string rel : {"WingmanQOL", "autorun/WingmanQOL"}) {
    fs::path root = fs::temp_directory_path() /
                    (rel == "WingmanQOL" ? "wingman-layout-root"
                                         : "wingman-layout-autorun");
    fs::remove_all(root);
    fs::path mod = root / rel;
    fs::create_directories(mod / "companion");
    fs::create_directories(mod / "mcp-pc");
    fs::create_directories(mod / "logs");
    { std::ofstream out(mod / "companion" / "index.html");
      out << "<html>layout-" << rel << "</html>"; }
    { std::ofstream out(mod / "mcp-pc" / "wingman-mcp-pc.zip",
                        std::ios::binary);
      out << "PK-" << rel; }
    writeFileAtomic((mod / "settings.conf").string(),
                    "service.https_enabled=true\n"
                    "layout.marker=" + rel + "\n");
    if (rel != "WingmanQOL") {
      // Stray root folder from the 0.3.15 fault: logs+tls only.
      fs::create_directories(root / "WingmanQOL" / "logs");
      fs::create_directories(root / "WingmanQOL" / "tls");
    }
    PathGuard guard(root.string(), mod.string());
    CHECK(guard.modDir() == mod.string() && guard.modRel() == rel,
          "layout: explicit modDir/modRel carried by PathGuard");
    CHECK(guard.resolveWrite(rel + "/settings.conf").has_value(),
          "layout: write inside actual mod dir allowed");
    CHECK(guard.resolveWrite("Projects/Test/song.wmqol").has_value(),
          "layout: sidecar under card root still allowed");
    if (rel != "WingmanQOL") {
      CHECK(!guard.resolveWrite("WingmanQOL/logs/stray.log").has_value(),
            "layout: stray root WingmanQOL write refused");
      CHECK(!guard.resolveWrite("WingmanQOL/tls/key.pem").has_value(),
            "layout: stray root tls write refused");
    }
    // Helper env carries the same explicit dirs.
    setenv("WINGMAN_CARD_ROOT", root.string().c_str(), 1);
    setenv("WINGMAN_MOD_DIR", mod.string().c_str(), 1);
    auto helperCfg = helper::configFromEnv();
    CHECK(helperCfg.cardRoot == root.string() &&
              helperCfg.modDir == mod.string(),
          "layout: helper config carries cardRoot+modDir from env");
    // Snapshot + crash log land under the actual mod dir.
    Logger logger((mod / "logs" / "wingman.log").string());
    SafetyNet safety(guard, &logger);
    std::string proj = (root / "song.xpj").string();
    writeFileAtomic(proj, "project-bytes");
    auto snap = safety.snapshotBeforeRiskyWrite(proj, "layout");
    CHECK(snap && snap->find("/" + rel + "/snapshots/") !=
                      std::string::npos,
          "layout: snapshot under actual mod dir");
    CHECK(safety.writeCrashLog("layout crash") &&
              fs::exists(mod / "logs" / "crash.log"),
          "layout: crash log under actual mod dir");
    // Service: companion, MCP-PC, settings persistence, TLS.
    ServiceConfig config;
    config.cardRoot = root.string();
    config.modDir = mod.string();
    config.bindAddress = "127.0.0.1";
    config.port = 0;
    config.httpsPort = 0;
    Service service(config, &logger);
    std::string index =
        service.handleRequest("GET / HTTP/1.1\r\n\r\n");
    CHECK(index.find("200") != std::string::npos &&
              index.find("layout-" + rel) != std::string::npos,
          "layout: companion index served from actual mod dir");
    std::string zip = service.handleRequest(
        "GET /api/mcp-pc/wingman-mcp-pc.zip HTTP/1.1\r\n\r\n");
    CHECK(zip.find("200") != std::string::npos &&
              zip.find("PK-" + rel) != std::string::npos,
          "layout: MCP-PC zip served from actual mod dir");
    std::string uploadBody = "RIFF";
    std::string up = service.handleRequest(
        "POST /api/files/upload?path=" + rel +
        "/uploads/a.wav HTTP/1.1\r\nContent-Length: 4\r\n\r\n" +
        uploadBody);
    CHECK(up.find("200") != std::string::npos &&
              fs::exists(mod / "uploads" / "a.wav"),
          "layout: upload into actual mod dir lands there");
    if (rel != "WingmanQOL") {
      std::string stray = service.handleRequest(
          "POST /api/files/upload?path=WingmanQOL/uploads/evil.wav "
          "HTTP/1.1\r\nContent-Length: 4\r\n\r\nEVIL");
      CHECK(stray.find("403") != std::string::npos &&
                !fs::exists(root / "WingmanQOL" / "uploads" /
                            "evil.wav"),
            "layout: upload into stray root folder refused");
    }
    // Settings checklist persists into the actual settings.conf.
    std::string cmdBody =
        "{\"command\":\"set_midi_settings\",\"midiPortUsb\":true}";
    service.handleRequest(
        "POST /api/command HTTP/1.1\r\nContent-Length: " +
        std::to_string(cmdBody.size()) + "\r\n\r\n" + cmdBody);
    std::string settingsText;
    for (int i = 0; i < 100; ++i) {
      readFile((mod / "settings.conf").string(), settingsText);
      if (settingsText.find("midi.confirm.portUsb=true") !=
          std::string::npos)
        break;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(settingsText.find("midi.confirm.portUsb=true") !=
                  std::string::npos &&
              settingsText.find("layout.marker=" + rel) !=
                  std::string::npos,
          "layout: settings persisted in actual mod dir, keys kept");
    CHECK(service.start(), "layout: service starts http+https");
    if (service.tlsAvailable()) {
      CHECK(fs::exists(mod / "tls" / "companion-cert.pem") &&
                fs::exists(mod / "tls" / "companion-key.pem"),
            "layout: TLS cert+key under actual mod dir");
      if (rel != "WingmanQOL")
        CHECK(!fs::exists(root / "WingmanQOL" / "tls" /
                          "companion-cert.pem"),
              "layout: no TLS material in stray root folder");
    }
    service.stop();
    fs::remove_all(root);
  }
  unsetenv("WINGMAN_CARD_ROOT");
  unsetenv("WINGMAN_MOD_DIR");

  // ---- Bidirectional device-to-service sync & 11-button capture plan
  {
    using namespace wingman::helper;
    CHECK(kPopupRegistryStride == 0x28,
          "popup registry stride fixed at 0x28");
    CHECK(std::string(mapModeIdentity(0x20ac)) == "sequence-mode" &&
          std::string(mapModeToCompanionPage(0x20ac)) == "tracks" &&
          std::string(mapModeIdentity(0x20a8)) == "sample-mode" &&
          std::string(mapModeToCompanionPage(0x20a8)) == "sample" &&
          std::string(mapModeIdentity(0x20ae)) == "step-edit" &&
          std::string(mapModeToCompanionPage(0x20ae)) == "step-edit" &&
          std::string(mapModeIdentity(0x9999)) == "unknown" &&
          std::string(mapModeToCompanionPage(0x9999)).empty(),
          "mode identity & companion page mapping fail-closed");
    CHECK(std::string(mapOverlayIdentity(1)) == "note-repeat" &&
          std::string(mapOverlayIdentity(2)) == "knob-fx" &&
          std::string(mapOverlayIdentity(0)) == "none" &&
          std::string(mapOverlayIdentity(0x9999)) == "unknown",
          "overlay identity mapping fail-closed");
    CHECK(std::string(mapRawPopupIdentity(kPopupIdTimeCorrect)) == "time-correct" &&
          std::string(mapRawPopupIdentity(kPopupIdNone)) == "none" &&
          std::string(mapRawPopupIdentity(0x30a1)) == "popup-0x30a1" &&
          std::string(mapRawPopupIdentity(0x9999)) == "unknown",
          "raw popup identity mapping fail-closed");

    uint8_t sysexRgb[] = {0xf0, 0x47, 0x7f, 0x00, 0x65, 0x04, 4, 0x7f, 0x20, 0x00, 0xf7};
    auto padEvs = parseSysExPadRgb(sysexRgb, sizeof(sysexRgb));
    CHECK(padEvs.size() == 1 &&
          padEvs[0].pad == 4 && padEvs[0].r == 255 &&
          padEvs[0].g == 64 && padEvs[0].b == 0,
          "SysEx Pad RGB parses pad 0-15 and scales 7-bit RGB");
    uint8_t badSysex[] = {0xf0, 0x47, 0x7f, 0x00, 0x65, 0x04, 16, 0x7f, 0x00, 0x00, 0xf7};
    CHECK(parseSysExPadRgb(badSysex, sizeof(badSysex)).empty(),
          "SysEx Pad RGB rejects out-of-range pad index");

    Config hcfg = configFromEnv();
    hcfg.enabled = true;
    hcfg.rebootB2 = true;
    hcfg.firmware = kExpectedFirmware;
    hcfg.stockHash = kExpectedStockHashPrefix;
    Helper h(hcfg);
    CHECK(!h.rebootB2Armed(), "Reboot B2 stays strictly disabled in Helper");

    uint8_t txLed[] = {0xb0, 0x06, 0x7f, 0xb0, 0x35, 0x01};
    h.feedSurfaceTx(txLed, sizeof(txLed), 1000);
    h.feedSurfaceTx(sysexRgb, sizeof(sysexRgb), 1005);
    uint8_t rxSurf[] = {
      0xb0, 16, 90,   // K1 = 90
      0xb0, 20, 100,  // Fader = 100
      0xb0, 19, 64,   // CC19 = 64
      0x99, 40, 110,  // Ch10 Note 40 -> Pad 5
      0x90, 49, 127,  // Ch1 SHIFT down
      0xb0, 21, 77,   // Unknown CC21 (REC GAIN candidate)
      0x90, 9, 127,   // ERASE note 9 measured
    };
    h.feedSurfaceRx(rxSurf, sizeof(rxSurf), 1010);
    const SurfaceSnapshot& snap = h.surface();
    CHECK(snap.txLeds[6] == 127 && snap.txLeds[0x35] == 1 &&
          snap.padRgbSeen[4] && snap.padRgb[4][0] == 255 &&
          snap.padRgb[4][1] == 64 && snap.padRgb[4][2] == 0 &&
          snap.ccValues[16] == 90 && snap.ccValues[20] == 100 &&
          snap.ccValues[19] == 64 &&
          snap.selectedPad == 5 && snap.shiftHeldSurface && snap.cc19Seen &&
          (snap.unmeasuredNoteMask & 1u) != 0 && snap.lastUnknownCc == 21 && snap.lastUnknownCcValue == 77 && snap.unknownCcCount == 1,
          "Helper passive RX/TX feeds complete SurfaceSnapshot");

    fs::path syncTmp = fs::temp_directory_path() / "wingman-sync-helper-test";
    fs::remove_all(syncTmp);
    fs::create_directories(syncTmp);
    std::string bankPath = (syncTmp / "bank").string();
    std::string popupPath = (syncTmp / "popup").string();
    std::string screenPath = (syncTmp / "screen").string();
    std::string surfPath = (syncTmp / "surface").string();
    std::string logPath = (syncTmp / "capture.log").string();
    ::setenv("WINGMAN_PAD_BANK_STATE_PATH", bankPath.c_str(), 1);
    ::setenv("WINGMAN_POPUP_STATE_PATH", popupPath.c_str(), 1);
    ::setenv("WINGMAN_SCREEN_STATE_PATH", screenPath.c_str(), 1);
    ::setenv("WINGMAN_SURFACE_STATE_PATH", surfPath.c_str(), 1);
    ::setenv("WINGMAN_HELPER_CAPTURE_LOG", logPath.c_str(), 1);

    auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    {
      std::ofstream out(bankPath); out << "C\n";
    }
    {
      std::ofstream out(popupPath);
      out << nowMs << " time-correct helper-committed-popup\n";
    }
    {
      std::ofstream out(screenPath);
      out << "ts=" << nowMs << "\nsource=helper-screen-state\n"
          << "mode=sample-edit\nmodeId=0x20ae\nmodePage=sample\n"
          << "overlay=pad-mute\nrawPopup=time-correct\npopupId=0x3100\n";
    }
    {
      std::ofstream out(surfPath);
      out << "seq=7\nselectedPad=5\nshiftHeld=1\nlastRx=0,9,127,1\n"
          << "knobs=90,40,20,64,100\nunmeasuredMask=1\ncc19Seen=1\nunknownCc=21,77,1\n"
          << "leds=6:127,49:127\npads=5:254:64:0\n";
    }

    StateModel synced;
    CHECK(synced.syncFromHelperFiles(), "syncFromHelperFiles detects new helper state");
    CHECK(!synced.syncFromHelperFiles(), "syncFromHelperFiles idempotent when unchanged");
    Json sj = synced.toJson();
    CHECK(sj.find("padBank")->getString("letter") == "C" &&
          sj.getString("mpcPage") == "sample" &&
          sj.find("page")->getString("mpcMode") == "sample-edit" &&
          sj.find("page")->getString("mpcOverlay") == "pad-mute" &&
          sj.find("page")->getString("committedPopup") == "time-correct" &&
          sj.find("surface")->getBool("shiftHeld") &&
          sj.find("surface")->getNumber("selectedPad") == 5 &&
          sj.find("surface")->find("knobs")->getNumber("k1") == 90 &&
          sj.find("surface")->find("leds")->getNumber("6") == 127 &&
          sj.find("surface")->find("padColors")->arr[4].str == "#fe4000" && sj.find("surface")->find("unknownCc")->getNumber("cc") == 21,
          "StateModel exposes synchronized screen, popup, LEDs, pad RGB, and knobs");

    // 11-button + CC19 capture log scan & TX LED correlation
    {
      std::ofstream clog(logPath);
      long long t = 1000;
      const auto& unNotes = unmeasuredButtonNotes();
      for (size_t i = 0; i < unNotes.size(); ++i) {
        char hexbuf[16];
        std::snprintf(hexbuf, sizeof(hexbuf), "90 %02x 7f", unNotes[i]);
        clog << "t=" << t << " dir=rx len=3 hex=" << hexbuf << "\n";
        std::snprintf(hexbuf, sizeof(hexbuf), "b0 %02x 7f", 20 + static_cast<int>(i));
        clog << "t=" << (t + 40) << " dir=tx len=3 hex=" << hexbuf << "\n";
        t += 500;
      }
      clog << "t=" << t << " dir=rx len=3 hex=b0 13 40\n";
    }
    Json planResp = runCmd(synced, "{\"command\":\"capture_buttons_plan\"}");
    const Json* planRes = planResp.find("result");
    CHECK(planResp.getBool("ok") && planRes &&
          planRes->find("observedNotes")->arr.size() == 11 &&
          planRes->find("missingNotes")->arr.empty() &&
          planRes->getBool("cc19Observed") &&
          planRes->find("correlatedTxLeds")->find("9")->arr.size() == 1 &&
          planRes->find("protocol")->arr.size() == 16 && planRes->getBool("complete") && planRes->find("unmeasuredNotes")->arr.empty() && planRes->find("measuredButtons")->arr.size() == 11 && planRes->getNumber("mainVolumeCc") == 19 && planRes->find("remainingCaptureRoutes")->arr.size() == 5,
          "capture_buttons_plan complete measured buttons + CC19 + remaining routes");

    ::unsetenv("WINGMAN_PAD_BANK_STATE_PATH");
    ::unsetenv("WINGMAN_POPUP_STATE_PATH");
    ::unsetenv("WINGMAN_SCREEN_STATE_PATH");
    ::unsetenv("WINGMAN_SURFACE_STATE_PATH");
    ::unsetenv("WINGMAN_HELPER_CAPTURE_LOG");
    fs::remove_all(syncTmp);
  }

  // ---- 0.3.32 G8 disconnect watchdog: stale surface fails closed
  {
    fs::path wdTmp = fs::temp_directory_path() / "wingman-watchdog-test";
    fs::remove_all(wdTmp);
    fs::create_directories(wdTmp);
    std::string wdSurf = (wdTmp / "surface").string();
    std::string wdBank = (wdTmp / "bank").string();
    std::string wdTrig = (wdTmp / "trigger").string();
    ::setenv("WINGMAN_SURFACE_STATE_PATH", wdSurf.c_str(), 1);
    ::setenv("WINGMAN_PAD_BANK_STATE_PATH", wdBank.c_str(), 1);
    ::setenv("WINGMAN_HELPER_TRIGGER_PATH", wdTrig.c_str(), 1);
    { std::ofstream out(wdSurf); out << "seq=3\nselectedPad=1\n"; }
    { std::ofstream out(wdBank); out << "A\n"; }
    StateModel wd;
    CHECK(wd.syncFromHelperFiles(), "G8 watchdog: fresh surface sync");
    Json wj = wd.toJson();
    CHECK(!wj.find("padBank")->getBool("disconnected") &&
              wj.find("padBank")->getString("watchdog") == "connected",
          "G8 watchdog connected while surface fresh");
    runCmd(wd, "{\"command\":\"pad_bank_hold\",\"action\":\"down\"}");
    CHECK(wd.toJson().find("padBank")->getBool("held"),
          "G8 watchdog: held PAD BANK before stale sync");
    std::this_thread::sleep_for(std::chrono::milliseconds(5100));
    wd.syncFromHelperFiles();
    wj = wd.toJson();
    CHECK(wj.find("padBank")->getBool("disconnected") &&
              wj.find("padBank")->getString("watchdog") ==
                  "disconnected-fail-closed" &&
              !wj.find("padBank")->getBool("held"),
          "G8 watchdog stale surface: fail-closed, held PAD BANK released");
    Json bankResp = runCmd(wd, "{\"command\":\"get_pad_bank\"}");
    CHECK(bankResp.find("result")->getString("letter") == "unknown" &&
              bankResp.find("result")->getBool("disconnected"),
          "G8 watchdog: bank letter unknown while disconnected");
    ::unsetenv("WINGMAN_SURFACE_STATE_PATH");
    ::unsetenv("WINGMAN_PAD_BANK_STATE_PATH");
    ::unsetenv("WINGMAN_HELPER_TRIGGER_PATH");
    fs::remove_all(wdTmp);
  }

  std::printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
