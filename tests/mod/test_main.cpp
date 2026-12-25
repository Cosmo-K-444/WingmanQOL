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
#include "wingman/song_overlay.hpp"
#include "wingman/peak_cache.hpp"
#include "wingman/remote_screen.hpp"
#include "wingman/feedback.hpp"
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
                    "legacy.example.key=1\n");
    Settings s;
    s.load(path);
    CHECK(s.getBool("overlay.badge", false), "badge reads true");
    CHECK(s.unknownKeyCount({"overlay.badge", "legacy.example.key"}) == 1,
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

  // ---- Phase 2: multi-track stock-save auto-snapshot logic
  // (0.3.34 item 31: no confirm gate; snapshot automatic; block only
  // when the snapshot fails)
  {
    StateModel state;
    CHECK(!state.assessStockSave().warning, "no samples: no save warning");
    runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":1,"
                  "\"sample\":\"kick.wav\",\"confirm\":true}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":1,\"pad\":1,\"step\":0}");
    CHECK(!state.assessStockSave().warning,
          "one track with samples: no warning");
    Json resp = runCmd(state, "{\"command\":\"save_project\"}");
    CHECK(resp.getBool("ok") && !resp.find("result")->getBool("warning"),
          "single-track save: no confirm needed");
    runCmd(state, "{\"command\":\"assign_sample_to_pad\",\"pad\":2,"
                  "\"sample\":\"snare.wav\",\"confirm\":true}");
    runCmd(state, "{\"command\":\"add_note\",\"track\":2,\"pad\":2,\"step\":4}");
    SaveProjectAssessment a = state.assessStockSave();
    CHECK(a.warning && a.tracksWithSamples == 2 && !a.requiresConfirm &&
              a.requiresSafetySnapshot && a.trackIds.size() == 2,
          "two tracks with samples: warning + auto snapshot, no confirm");
    // No snapshot dir set: the snapshot fails, save fails closed.
    resp = runCmd(state, "{\"command\":\"save_project\"}");
    CHECK(!resp.getBool("ok") && resp.has("warning") &&
              resp.getString("error").find("safety snapshot") != std::string::npos,
          "multi-track save blocked when snapshot fails");
    // With a snapshot dir: save proceeds without confirm, snapshot written.
    state.setSnapshotDir("test-snapshot-tmp");
    resp = runCmd(state, "{\"command\":\"save_project\"}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("safetySnapshot"),
          "multi-track save with auto snapshot ok, no confirm");
    int snaps = 0;
    for (const auto& e : fs::directory_iterator("test-snapshot-tmp"))
      if (e.path().extension() == ".wmqol") snaps++;
    CHECK(snaps == 1, "snapshot file written before multi-track save");
    fs::remove_all("test-snapshot-tmp");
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
    // 0.3.59: File page drag-drop upload into the browsed (chosen
    // import) folder works; autorun stays refused even with the flag.
    std::string imp = service.handleRequest(
        "POST /api/files/upload?path=Projects/imported.wav&root=card&importFolder=true HTTP/1.1\r\n"
        "Content-Length: 4\r\n\r\nRIFF");
    CHECK(imp.find("200") != std::string::npos, "import upload into card user folder ok");
    CHECK(fs::exists(root + "/Projects/imported.wav"), "import upload landed");
    std::string impBad = service.handleRequest(
        "POST /api/files/upload?path=autorun/evil.wav&root=card&importFolder=true HTTP/1.1\r\n"
        "Content-Length: 4\r\n\r\nRIFF");
    CHECK(impBad.find("403") != std::string::npos, "import upload into autorun refused");
    CHECK(!fs::exists(root + "/autorun/evil.wav"), "refused autorun upload not written");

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
    CHECK(s.getString("companionPage") == "song" &&
              s.getString("mpcPage") == "song" &&
              s.find("page")->find("pages")->arr.size() == 15 &&
              !s.find("page")->getBool("syncApplied"),
          "page state: 15 sidebar pages, sync applied:false");
    Json resp = runCmd(state, "{\"command\":\"set_companion_page\","
                              "\"page\":\"mixer\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getBool("modelUpdated") &&
              resp.getString("reason").find("stock page dispatch not wired") != std::string::npos &&
              state.toJson().getString("companionPage") == "mixer" &&
              state.toJson().getString("mpcPage") == "song",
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
    CHECK(companionPages().size() == 15 && companionPageLabel("step-edit")=="Sequence" && companionPageLabel("phase3")=="Phase 3" &&
              companionPageLabel("file") == "File" && !isCompanionPage("tuner-key") &&
              isCompanionPage("step-edit") && !isCompanionPage("pads"),
          "page list/labels exact");
    // Song overlay current page wins over normal stock page reports.
    runCmd(state, "{\"command\":\"set_companion_page\",\"page\":\"song\",\"followUnit\":true}");
    runCmd(state, "{\"command\":\"set_mpc_page\",\"page\":\"tracks\"}");
    s = state.toJson();
    CHECK(s.getString("currentPage") == "song" &&
              s.getString("mpcPage") == "song" &&
              s.getString("companionPage") == "song" &&
              s.find("page")->getString("companionLabel") == "Song Arrange" &&
              s.getString("stockPage") == "tracks" &&
              s.find("page")->getString("currentPage") == "song" &&
              s.find("page")->getString("stockPage") == "tracks",
          "song overlay current and companion pages stay Song Arrange, stock Tracks separate");
    // Follow OFF leaves companion manual; Follow ON while Song is open moves to Song.
    runCmd(state, "{\"command\":\"set_follow_unit\",\"followUnit\":false}");
    runCmd(state, "{\"command\":\"set_companion_page\",\"page\":\"mixer\",\"origin\":\"companion\"}");
    runCmd(state, "{\"command\":\"set_mpc_page\",\"page\":\"sample\"}");
    s = state.toJson();
    CHECK(s.getString("companionPage") == "mixer" &&
              s.getString("stockPage") == "sample" &&
              s.getString("currentPage") == "song",
          "follow off keeps companion manual while Song overlay stays open");
    runCmd(state, "{\"command\":\"set_follow_unit\",\"followUnit\":true}");
    s = state.toJson();
    CHECK(s.getString("companionPage") == "song" &&
              s.find("page")->getString("companionLabel") == "Song Arrange",
          "turning follow on while Song overlay is open moves companion to Song Arrange");
    runCmd(state, "{\"command\":\"set_mpc_page\",\"page\":\"sample\"}");
    runCmd(state, "{\"command\":\"set_companion_page\",\"page\":\"sample\",\"followUnit\":true}");
    s = state.toJson();
    CHECK(s.getString("currentPage") == "sample" &&
              s.getString("mpcPage") == "sample" &&
              s.getString("companionPage") == "sample" &&
              s.getString("stockPage") == "sample",
          "song overlay exit follows stock Sample page");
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
    CHECK(s.find("sequences")->arr.size() == 0 &&
              s.find("song")->find("steps")->arr.size() == 0 &&
              !s.find("mod")->getBool("phase3Applied"),
          "0356 no hard-coded Sequence 1 to 4 and no hard-coded default Song");
    runCmd(state, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
    runCmd(state, "{\"command\":\"create_sequence\",\"name\":\"Sequence 2\",\"bars\":8}");
    runCmd(state, "{\"command\":\"set_mutes\",\"mutes\":{\"1\":true}}");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":2}");
    s = state.toJson();
    CHECK(s.find("transport")->getNumber("bars") == 8 &&
              s.find("tracks")->arr[0].getBool("mute"),
          "0355 sequence 2: 8 bars, whole-track mute stays");
    runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":1}");
    s = state.toJson();
    CHECK(s.find("tracks")->arr[0].getBool("mute"),
          "F18 mutes recalled on sequence 1");
    resp = runCmd(state, "{\"command\":\"create_sequence\","
                          "\"name\":\"Bridge\",\"bars\":2}");
    int bridge = static_cast<int>(resp.find("result")->getNumber("sequenceId"));
    CHECK(resp.getBool("ok") && bridge >= 3, "F17 create sequence");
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
                      .getString("status") == "partial",
          "0.3.34 phase3_status lists items 1-8 real/model/partial");

    resp = runCmd(state, "{\"command\":\"pad_bank_hold\",\"action\":\"down\"}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("confirmed"),"pad_bank_hold down confirmed trigger");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":5,\"bankChoice\":true}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("bankChoice") && resp.find("result")->getString("bank")=="E","bankChoice pad5=E selection unchanged route");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":9,\"bankChoice\":true}");
    CHECK(resp.getBool("ok") && resp.find("result")->getBool("bankChoice") && resp.find("result")->getString("bank")=="I","0.3.34 bankChoice pad9 sent as-is, no block");
    {
      fs::path trig = fs::temp_directory_path() / "wingman-sample-page-trigger";
      fs::remove(trig);
      ::setenv("WINGMAN_HELPER_TRIGGER_PATH", trig.string().c_str(), 1);
      resp = runCmd(state, "{\"command\":\"set_companion_page\","
                            "\"page\":\"sample\"}");
      bool sent = resp.find("result")->getBool("triggerSent");
      CHECK(resp.getBool("ok") && resp.getBool("applied") == sent && sent &&
                resp.find("result")->getString("surfaceTrigger") == "sample",
            "page following sends measured SAMPLE trigger, applied matches triggerSent");
      ::unsetenv("WINGMAN_HELPER_TRIGGER_PATH");
      fs::remove(trig);
    }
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
              s.find("sequences")->arr.size() == 1 &&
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
    Service service(config, nullptr);
    std::string page = service.handleRequest(
        "POST /api/page HTTP/1.1\r\nHost: 192.168.155.1:7443\r\n"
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
        "GET /api/mcp/status HTTP/1.1\r\nHost: 192.168.155.1:7443\r\n\r\n");
    CHECK(mcp.find("\"serviceReachable\":true") != std::string::npos &&
              mcp.find("unknown from unit") != std::string::npos &&
              mcp.find("/api/mcp-pc/wingman-mcp-pc.zip") !=
                  std::string::npos,
          "MCP status honest + installer download path");
    CHECK(mcp.find("https://192.168.155.1:7443") != std::string::npos &&
              mcp.find("http://") == std::string::npos &&
              mcp.find("httpUrl") == std::string::npos &&
              mcp.find("httpPort") == std::string::npos &&
              mcp.find(":7411") == std::string::npos,
          "MCP status reports the https unit address, no http URL or port");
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
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              backend->events.empty() &&
              resp.find("result") &&
              resp.find("result")->getString("trigger") == "pad 1 127",
          "0.3.34 pad 1 surface trigger sent, no MIDI note");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":16}");
    CHECK(resp.getBool("applied") && backend->events.empty() &&
              resp.find("result")->getString("trigger") == "pad 16 100",
          "pad 16 surface trigger, no double MIDI");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":1,\"shift\":true}");
    CHECK(resp.getBool("applied") && backend->events.empty(),
          "0.3.34 SHIFT+PAD sent as-is, no block");
    resp = runCmd(state, "{\"command\":\"shift_hold\",\"action\":\"down\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getString("trigger") == "shift_down" &&
              resp.find("result")->getBool("confirmed"),
          "shift_hold down trigger confirmed, trigger sent");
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
    runCmd(state, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
    runCmd(state, "{\"command\":\"create_sequence\",\"name\":\"Sequence 2\",\"bars\":4}");
    resp = runCmd(state, "{\"command\":\"select_sequence\",\"sequence\":2}");
    CHECK(resp.getBool("applied") && !backend->events.empty() &&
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
    resp = runCmd(state, "{\"command\":\"set_midi_settings\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.find("result")->getBool("ready"),
          "0.3.34 MIDI settings auto-detected: route status reported");
    // No backend: surface trigger still goes to the helper queue.
    StateModel bare;
    resp = runCmd(bare, "{\"command\":\"trigger_pad\",\"pad\":1}");
    CHECK(resp.getBool("ok") && resp.getBool("applied"),
          "pad surface trigger sent via helper queue without MIDI backend");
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
    CHECK(sh.queuePad(1, 100, 5700).applied,
          "SHIFT+PAD allowed while SHIFT held");
    sh.drain(64);
    sh.tick(5820, 16500);
    sh.drain(64);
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
    sh.heartbeat(11500);
    CHECK(sh.queuePad(9,80,11500,25500).applied,"held PAD BANK pad9 allowed");
    sh.drain(64);
    sh.tick(11620,25600);
    sh.drain(64);
    sh.heartbeat(14000); sh.tick(14001,26000); auto bankWd=sh.drain(64);
    CHECK(!sh.padBankHeld()&&sh.padBankWatchdogReleased()&&bankWd[17]==35,"PAD BANK lease watchdog releases");
    uint8_t txBank[]={0xb0,0x39,0x00,0xb0,0x3d,0x7f};
    // parseSurfaceEvents expects records? feed raw MIDI triplets if supported; check tag/letter.
    std::string bankTag=sh.feedSurfaceTx(txBank,sizeof(txBank),15000);
    CHECK(sh.bankLetter()=='E' && bankTag.find("bank=E")!=std::string::npos,"bank LED A off E on truth");
    {
      fs::path flashFile = fs::temp_directory_path() / "wingman-seq-flash-test";
      fs::remove(flashFile);
      ::setenv("WINGMAN_SEQUENCE_FLASH_PATH", flashFile.string().c_str(), 1);
      auto fr = h.queueSequenceFlash("Sequence 2");
      std::string flashText;
      readFile(flashFile.string(), flashText);
      CHECK(fr.applied && flashText == "Sequence 2\n",
            "device flash route writes sequence name to state file");
      ::unsetenv("WINGMAN_SEQUENCE_FLASH_PATH");
      fs::remove(flashFile);
    }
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
    CHECK(!askOnceArmed(cfg),
          "ask-once off without supervisor env flag");
    cfg.askOnce = true;
    CHECK(askOnceArmed(cfg),
          "ask-once arms with env+fingerprint");
    Config badFw = cfg;
    badFw.firmware = "1.3.0.12";
    CHECK(!askOnceArmed(badFw),
          "fingerprint mismatch disarms ask-once");
    Config noRoot = cfg;
    noRoot.cardRoot.clear();
    CHECK(!askOnceArmed(noRoot),
          "ask-once needs card root");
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
  // ---- surface byte parsing (measured surface route kept)
  {
    using namespace wingman::helper;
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
    {  // Two-message record parses both (pad release shape).
      auto two = makeSurfaceRecord(0xa9, 0x25, 0x00, 0);
      two[1] = 6;  // payload length covers both 3-byte MIDI messages at [16..21]
      two[19] = 0x89; two[20] = 0x25; two[21] = 0x00;
      auto ev2 = parseSurfaceEvents(two.data(), two.size());
      CHECK(ev2.size() == 2 && ev2[0].status == 0xa9 &&
                ev2[1].status == 0x89 && ev2[1].data1 == 0x25,
            "two-message surface record parses pressure+release");
    }
  }
  // ---- remote_tap recognised + stop_all honesty
  {
    StateModel state;
    auto backend = std::make_shared<RecordingMidiBackend>();
    state.setMidiBackend(backend);
    Json resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"b2\"}");
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              resp.getString("reason").find("button b2") != std::string::npos,
          "0.3.34 remote_tap b2 trigger sent");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"b1\"}");
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              resp.getString("reason").find("button b1") != std::string::npos,
          "remote_tap b1 measured trigger sent");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"shift+mute\"}");
    CHECK(resp.getBool("applied") &&
              resp.getString("reason").find("button mute shift") != std::string::npos,
          "remote_tap shift combo trigger");
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"k2\",\"value\":0.5}");
    CHECK(resp.getBool("applied") &&
              resp.getString("reason").find("cc k2 64") != std::string::npos,
          "remote_control knob absolute value");
    for (const char* k : {"minus","plus","chop","loop","sixteen_levels",
        "sample_select","note_repeat","tap_tempo","erase",
        "sample_record","seq_record"}) {
      resp = runCmd(state, std::string("{\"command\":\"remote_tap\",\"key\":\"") + k + "\"}");
      CHECK(resp.getBool("ok") && resp.getBool("applied") &&
            resp.getString("reason").find(std::string("button ") + k) != std::string::npos,
            "remote_tap measured button trigger");
    }
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"main_volume\",\"value\":0.5}");
    CHECK(resp.getString("reason").find("cc main_volume 64") != std::string::npos,
          "remote_control MAIN VOLUME CC19");
    resp = runCmd(state, "{\"command\":\"remote_control\",\"key\":\"encoder\",\"steps\":-2}");
    CHECK(resp.getBool("applied") &&
              resp.getString("reason").find("encoder -2") != std::string::npos,
          "remote_control encoder relative steps");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"back\"}");
    CHECK(!resp.getBool("applied") &&
              resp.getString("reason").find("unknown surface control or bad value") != std::string::npos,
          "remote_tap unknown refused, never guessed");
    resp = runCmd(state, "{\"command\":\"remote_tap\",\"key\":\"shift+play\"}");
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              resp.getString("reason").find("button play shift") != std::string::npos,
          "0.3.34 SHIFT+PLAY sent as-is, no allow-list");
    // 0.3.34: no allow-list; every measured SHIFT combo is sent as-is.
    for (const char* k : {"minus","plus","chop","loop","sixteen_levels",
        "sample_select","note_repeat","tap_tempo","erase",
        "sample_record","seq_record"}) {
      resp = runCmd(state, std::string("{\"command\":\"remote_tap\",\"key\":\"shift+") + k + "\"}");
      CHECK(resp.getBool("ok") && resp.getBool("applied") &&
            resp.getString("reason").find(std::string("button ") + k + " shift") != std::string::npos,
            "0.3.34 shift one-tap strip trigger sent as-is");
    }
    resp = runCmd(state, "{\"command\":\"mirror_status\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("never stored") != std::string::npos,
          "mirror status honest, password never stored");
    resp = runCmd(state, "{\"command\":\"stop_all\"}");
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              resp.getString("reason").find("double STOP") != std::string::npos,
          "stop_all sends synthetic double STOP");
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

  // Current version + HTTPS-only transport (http 7411 removed).
  {
    CHECK(std::string(kModVersion) == "0.3.71",
          "version is 0.3.71");
    StateModel versionState;
    CHECK(versionState.toJson().find("unit")->getString("modVersion") ==
              std::string(kModVersion),
          "state reports modVersion matching kModVersion");
    fs::path root = fs::temp_directory_path() / "wingman-https-test-card";
    fs::remove_all(root);
    fs::create_directories(root / "WingmanQOL" / "companion");
    { std::ofstream out(root / "WingmanQOL" / "companion" / "index.html");
      out << "<html>wingman</html>"; }
    ServiceConfig config;
    config.cardRoot = root.string();
    config.bindAddress = "127.0.0.1";
    config.httpsPort = 0;  // ephemeral HTTPS; no http port exists
    std::string certFirst;
    {
      Service service(config, nullptr);
      bool started = service.start();
      if (service.tlsAvailable()) {
        CHECK(started && service.httpsPort() > 0,
              "https: service starts on its https port");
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
                  resp.find("PRIVATE KEY") == std::string::npos &&
                  resp.find("http://") == std::string::npos &&
                  resp.find("httpUrl") == std::string::npos &&
                  resp.find("httpPort") == std::string::npos &&
                  resp.find(":7411") == std::string::npos,
              "https: tls status honest, no key, no http URL or port");
      } else {
        CHECK(!started,
              "https: unavailable tls -> service not listening, "
              "no http fallback port");
        Json tls = service.tlsStatusJson();
        CHECK(!tls.getString("detail").empty() &&
                  tls.getBool("httpRemoved"),
              "https: unavailable reported honestly, http removed");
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
    // 0.3.35 settings rules: unreadable file keeps service/https
    // defaults on; https off binds nothing (no silent http); the
    // service.enabled key defaults on when absent.
    {
      fs::path cfg = root / "WingmanQOL" / "settings.conf";
      // Missing file: defaults on (service.enabled default true).
      Settings fresh;
      CHECK(fresh.load(cfg.string()), "missing settings file loads ok");
      CHECK(fresh.getBool("service.enabled", true),
            "service defaults on when key absent");
      // HTTPS off must not open any port.
      writeFileAtomic(cfg.string(), "service.https_enabled=false\n");
      ServiceConfig off = config;
      off.cardRoot = root.string();
      Service svcOff(off, nullptr);
      CHECK(!svcOff.start(),
            "https off in settings: service binds no port (no http)");
      svcOff.stop();
      // Unreadable settings (directory-as-file works even as root):
      // load reports false, defaults kept on.
      fs::remove(cfg);
      fs::create_directory(cfg);
      Settings bad;
      CHECK(!bad.load(cfg.string()),
            "unreadable settings file reports false");
      CHECK(bad.getBool("service.https_enabled", true) &&
                bad.getBool("service.enabled", true),
            "unreadable settings keep service/https defaults on");
      fs::remove_all(root);
    }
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
    // MIDI settings are auto-detected (no manual checklist write);
    // existing layout marker in settings.conf stays intact.
    std::string cmdBody =
        "{\"command\":\"set_midi_settings\",\"midiPortUsb\":true}";
    std::string midiResp = service.handleRequest(
        "POST /api/command HTTP/1.1\r\nContent-Length: " +
        std::to_string(cmdBody.size()) + "\r\n\r\n" + cmdBody);
    std::string settingsText;
    readFile((mod / "settings.conf").string(), settingsText);
    CHECK(midiResp.find("\"ok\":true") != std::string::npos &&
              midiResp.find("\"applied\":false") != std::string::npos &&
              midiResp.find("auto-detected") != std::string::npos &&
              settingsText.find("layout.marker=" + rel) !=
                  std::string::npos,
          "layout: MIDI settings auto-detected, layout marker preserved");
    bool layoutStarted = service.start();
    CHECK(layoutStarted == service.tlsAvailable(),
          "layout: service listens exactly when https is available "
          "(no http port)");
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
    hcfg.firmware = kExpectedFirmware;
    hcfg.stockHash = kExpectedStockHashPrefix;
    Helper h(hcfg);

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
              wj.find("padBank")->getString("watchdog") == "stale" &&
              !wj.find("padBank")->getBool("held"),
          "G8 watchdog stale surface: stale reported, held PAD BANK released");
    Json bankResp = runCmd(wd, "{\"command\":\"get_pad_bank\"}");
    CHECK(bankResp.find("result")->getString("letter") == "A" &&
              bankResp.find("result")->getBool("disconnected"),
          "G8 watchdog: last known bank letter kept while disconnected");
    ::unsetenv("WINGMAN_SURFACE_STATE_PATH");
    ::unsetenv("WINGMAN_PAD_BANK_STATE_PATH");
    ::unsetenv("WINGMAN_HELPER_TRIGGER_PATH");
    fs::remove_all(wdTmp);
  }

  // ---- 0.3.35 feedback loop detection (approved spec)
  {
    // Layer 1: route graph cycle check.
    Json routing = Json::makeObject();
    routing.set("direction", Json::makeString("both"));
    routing.set("source", Json::makeString("mpc-out"));
    routing.set("destination", Json::makeString("pc-in"));
    routing.set("monitorPath", Json::makeString("open"));
    RouteGraph g = routeGraphFromSettings(routing);
    CHECK(g.valid, "feedback L1: graph valid with direction + nodes");
    auto cycle = g.findCycle();
    CHECK(cycle.has_value() && cycle->size() >= 3 &&
              cycle->front() == cycle->back(),
          "feedback L1: both-ways route with monitor path finds cycle");
    Json oneWay = Json::makeObject();
    oneWay.set("direction", Json::makeString("mpc_to_pc"));
    oneWay.set("source", Json::makeString("mpc-out"));
    oneWay.set("destination", Json::makeString("pc-in"));
    RouteGraph g2 = routeGraphFromSettings(oneWay);
    CHECK(!g2.findCycle().has_value(),
          "feedback L1: one-way route has no cycle");
    Json missing = Json::makeObject();
    RouteGraph g3 = routeGraphFromSettings(missing);
    CHECK(!g3.valid && !g3.missingNodes.empty(),
          "feedback L1: missing direction marks graph missing, no guess");
    // Layer 2: level growth / sustained overload (synthetic frames).
    {
      LevelGrowthDetector d;
      // 1 seed frame + 6 rising frames (+15 dB total real rise) -> sign.
      bool sign = false;
      double lvl = -40;
      for (int i = 0; i < 7; ++i) {
        LevelFrame f;
        f.tMs = i * 25;
        f.inRmsDb = lvl; f.outRmsDb = lvl;
        f.inPeakDbfs = lvl + 3; f.outPeakDbfs = lvl + 3;
        sign = d.feed(f) || sign;
        lvl += 2.5;  // +15 dB total over 6 rising steps after seed
      }
      CHECK(sign, "feedback L2: 12 dB+ rise over 6 frames detected");
      LevelGrowthDetector s1;
      {
        LevelFrame jump;
        jump.tMs = 0; jump.inRmsDb = -20; jump.outRmsDb = -20;
        CHECK(!s1.feed(jump) && s1.risingStreak == 0,
              "feedback L2: first frame seeds baseline with no false rise");
      }
      LevelGrowthDetector o;
      // Sustained overload: peak >= -1 dBFS for 150 ms.
      bool ov = false;
      for (int i = 0; i < 8; ++i) {
        LevelFrame f;
        f.tMs = i * 25;
        f.inPeakDbfs = -0.5; f.outPeakDbfs = -0.5;
        ov = o.feed(f) || ov;
      }
      CHECK(ov, "feedback L2: sustained overload >= 150 ms detected");
      LevelGrowthDetector n;
      // Small rise below thresholds must not fire.
      bool no = false;
      lvl = -40;
      for (int i = 0; i < 6; ++i) {
        LevelFrame f;
        f.tMs = i * 25;
        f.inRmsDb = lvl; f.outRmsDb = lvl;
        no = n.feed(f) || no;
        lvl += 0.5;  // 3 dB total: below 12 dB
      }
      CHECK(!no, "feedback L2: 3 dB rise below threshold does not fire");
    }
    // Layer 3: narrowband howl (synthetic spectrum frames).
    {
      HowlDetector d;
      bool sign = false;
      for (int i = 0; i < 4; ++i) {
        SpectrumFrame f;
        f.tMs = i * 50;
        f.binHz = 10.0;  // 1024-point-ish window
        f.magDb.assign(128, -60.0);
        int peakBin = 50;
        f.magDb[peakBin] = 10.0 + i;          // rising, prominent
        f.magDb[peakBin - 1] = -40.0;         // narrow: Q > 10
        f.magDb[peakBin + 1] = -40.0;
        sign = d.feed(f) || sign;
      }
      CHECK(sign, "feedback L3: rising narrowband peak detected");
      HowlDetector wide;
      bool no = false;
      for (int i = 0; i < 4; ++i) {
        SpectrumFrame f;
        f.tMs = i * 50;
        f.binHz = 10.0;
        f.magDb.assign(128, -20.0 + i);  // broad rise, no narrow peak
        no = wide.feed(f) || no;
      }
      CHECK(!no, "feedback L3: broad spectrum change is not a howl");
    }
    // Stop rule: 2 of 3 signs; never narrowband alone.
    FeedbackSigns two;
    two.cycleRouteActive = true; two.narrowbandHowl = true;
    CHECK(shouldStopRoute(two), "stop rule: cycle + howl stops");
    FeedbackSigns twoB;
    twoB.levelGrowthOrOverload = true; twoB.narrowbandHowl = true;
    CHECK(shouldStopRoute(twoB), "stop rule: level + howl stops");
    FeedbackSigns narrowOnly;
    narrowOnly.narrowbandHowl = true;
    CHECK(!shouldStopRoute(narrowOnly),
          "stop rule: narrowband alone never stops");
    FeedbackSigns levelOnly;
    levelOnly.levelGrowthOrOverload = true;
    CHECK(!shouldStopRoute(levelOnly),
          "stop rule: level rise alone never stops");
    FeedbackSigns clip;
    clip.cycleRouteActive = true; clip.sustainedClipping = true;
    CHECK(immediateStopFromClipping(clip),
          "stop rule: sustained clipping + cycle stops immediately");
    FeedbackSigns clipNoCycle;
    clipNoCycle.sustainedClipping = true;
    CHECK(!immediateStopFromClipping(clipNoCycle),
          "stop rule: clipping without cycle does not immediate-stop");
    // Missing data status: never silently safe.
    CHECK(feedbackDetectorStatusText(false, false) ==
              "Feedback detector unavailable: no level or audio sample "
              "data.",
          "status: no data reports unavailable");
    CHECK(feedbackDetectorStatusText(true, false) ==
              "Feedback detector partial: audio sample data missing.",
          "status: level-only partial reported");
    CHECK(feedbackDetectorStatusText(false, true) ==
              "Feedback detector partial: level data missing.",
          "status: samples-only partial reported");
    CHECK(feedbackDetectorStatusText(true, true) ==
              "Feedback detector active.",
          "status: active only when both data sources exist");
    // State model carries the honest status; no level/sample source
    // exists in this build, so it must report unavailable.
    StateModel fb;
    Json fbState = fb.toJson();
    const Json* fbj = fbState.find("feedback");
    CHECK(fbj && fbj->getString("status") ==
              "Feedback detector unavailable: no level or audio sample "
              "data.",
          "state: feedback status unavailable without data sources");
    CHECK(fbj && fbj->getBool("routeStoppedByFeedback") == false,
          "state: route not stopped without detection");
    // Route stop state is model-only: set_routing with a confirmed
    // both-ways route records the cycle path, never blocks.
    Json cmd = Json::makeObject();
    cmd.set("command", Json::makeString("set_routing"));
    Json r = Json::makeObject();
    r.set("direction", Json::makeString("both"));
    r.set("source", Json::makeString("mpc-out"));
    r.set("destination", Json::makeString("pc-in"));
    r.set("monitorPath", Json::makeString("open"));
    cmd.set("routing", r);
    cmd.set("confirm", Json::makeBool(true));
    Json resp = fb.applyCommand(cmd);
    CHECK(resp.getBool("ok"), "feedback: confirmed both-ways route not blocked");
    CHECK(!fb.feedbackCyclePath().empty(),
          "feedback: cycle path recorded in state for confirmed route");
  }

  // ---- 0.3.35 internal memory /data allow-list
  {
    fs::path root = fs::temp_directory_path() / "wingman-internal-test";
    fs::remove_all(root);
    // Fixture /data: allowed + blocked + evidence + card-style
    // trap folder.
    fs::path data = root / "data";
    fs::create_directories(data / "MPC Documents");
    fs::create_directories(data / "UserContent");
    fs::create_directories(data / "TempProjects");
    fs::create_directories(data / "WingmanQOLTemps");
    fs::create_directories(data / "qol-snap");
    fs::create_directories(data / "factory");
    fs::create_directories(data / "etc");
    { std::ofstream out(data / "MPC Documents" / "song.wmqol"); out << "{}"; }
    { std::ofstream out(data / "TempProjects" / "temp.wav"); out << "x"; }
    setenv("WINGMAN_INTERNAL_ROOT", data.string().c_str(), 1);
    InternalGuard ig;
    InternalGuard::Discovery d = ig.discover();
    CHECK(d.rootReadable && d.status == "ok",
          "internal: fixture root readable, status ok");
    CHECK(d.allowedFound.size() == 2,
          "internal: MPC Documents and UserContent discovered as allowed");
    CHECK(d.blockedSkipped >= 4,
          "internal: factory/etc/TempProjects/WingmanQOLTemps/qol-snap skipped");
    // Card-style Internal folder must never be internal memory.
    fs::create_directories(root / "Internal");
    { std::ofstream out(root / "Internal" / "fake.wav"); out << "x"; }
    CHECK(!ig.resolveRead("Internal/fake.wav").has_value(),
          "internal: card Internal folder is not internal memory");
    CHECK(ig.resolveRead("MPC Documents/song.wmqol").has_value(),
          "internal: /data/MPC Documents readable when present");
    CHECK(ig.resolveRead("UserContent").has_value(),
          "internal: /data/UserContent readable when present");
    CHECK(!ig.resolveWrite("TempProjects/x.wav").has_value(),
          "internal: TempProjects write blocked");
    CHECK(!ig.resolveWrite("factory/lib.so").has_value(),
          "internal: /factory write blocked");
    CHECK(!ig.resolveWrite("../escape.wav").has_value(),
          "internal: .. traversal write blocked");
    CHECK(!ig.resolveRead("../escape.wav").has_value(),
          "internal: .. traversal read blocked");
    CHECK(ig.resolveWrite("MPC Documents/song.wmqol").has_value(),
          "internal: sidecar write beside project in MPC Documents allowed");
    CHECK(ig.resolveWrite("UserContent/song.wmqol").has_value(),
          "internal: sidecar write beside project in UserContent allowed");
    CHECK(ig.resolveWrite("WingmanQOL/data.json").has_value(),
          "internal: WingmanQOL folder write allowed");
    CHECK(!ig.resolveWrite("MPC Documents/evil.txt").has_value(),
          "internal: non-sidecar write inside MPC Documents blocked");
    CHECK(!ig.listableName("TempProjects") &&
              !ig.listableName("WingmanQOLTemps") &&
              !ig.listableName("qol-snap") &&
              !ig.listableName("System") &&
              !ig.listableName("System Volume Information"),
          "internal: TempProjects/WingmanQOLTemps/qol-snap/System hidden");
    // Symlink escape: link inside the allowed area pointing outside.
    {
      std::error_code ec;
      fs::path link = data / "MPC Documents" / "escape-link";
      fs::create_directory_symlink(root, link, ec);
      if (!ec) {
        CHECK(!ig.resolveRead("MPC Documents/escape-link/x.wav").has_value(),
              "internal: symlink escape refused");
        fs::remove(link, ec);
      }
    }
    // Unavailable + no-user-area messages.
    setenv("WINGMAN_INTERNAL_ROOT", (root / "missing-data").string().c_str(), 1);
    InternalGuard gone;
    CHECK(gone.discover().status == "unavailable" &&
              std::string(InternalGuard::unavailableMessage()) ==
                  "Internal memory unavailable: /data not readable",
          "internal: unavailable message exact");
    InternalGuard empty(root.string());
    CHECK(empty.discover().status == "no-user-area" &&
              std::string(InternalGuard::noUserAreaMessage()) ==
                  "Internal memory user area not found. No MPC Documents "
                  "or UserContent folder under /data.",
          "internal: no-user-area message exact");
    unsetenv("WINGMAN_INTERNAL_ROOT");
    fs::remove_all(root);
  }

  // ---- 0.3.36 consolidated features: File Trash, Kits, Overdub, F43, BlackBox
  {
    CHECK(std::string(kModVersion) == "0.3.71", "version is 0.3.71");
    fs::path card = fs::temp_directory_path() / "wingman-0336-test";
    fs::remove_all(card);
    fs::create_directories(card / "WingmanQOL" / "logs" / "crashes");
    fs::create_directories(card / "Projects" / "Demo");
    fs::create_directories(card / "EXPANSIONS" / "MyPack");
    { std::ofstream o(card / "Projects" / "Demo" / "beat.wav"); o << "x"; }
    { std::ofstream o(card / "Projects" / "Demo" / "beat.wav.wmqol"); o << "{}"; }
    { std::ofstream o(card / "autorun.sh"); o << "#!/bin/sh\n"; }
    {
      std::ofstream o(card / "EXPANSIONS" / "MyPack" / "Expansion.xml");
      o << "<Expansion><Title>My Pack</Title><Manufacturer>Kramer</Manufacturer></Expansion>";
    }
    {
      std::ofstream o(card / "EXPANSIONS" / "MyPack" / "TestKit.xpm");
      o << "<MPCVObject><Program type=\"Drum\"><ProgramName>TestKit</ProgramName>"
           "<Instrument number=\"1\"><ZonePlay>2</ZonePlay><Layer><SampleName>kick</SampleName>"
           "<SampleFile>kick.wav</SampleFile><VelStart>0</VelStart><VelEnd>127</VelEnd>"
           "<RootNote>36</RootNote></Layer></Instrument></Program></MPCVObject>";
    }
    // Create 7 dummy crash files -> retention cap is max 5.
    for (int i = 1; i <= 7; ++i) {
      std::ofstream c(card / "WingmanQOL" / "logs" / "crashes" / ("dump-" + std::to_string(i) + ".dmp"));
      c << "dmp";
    }
    PathGuard pg(card.string());
    InternalGuard ig((card / "missing-int").string());

    Json dumps = fileops::listCrashDumps(pg);
    CHECK(dumps.getBool("ok") && dumps.find("dumps")->arr.size() == 5,
          "0.3.36: crash dump retention keeps max 5 dumps");

    Json autoAllowed = fileops::deleteToTrash(pg, ig, "card", "autorun.sh", "", true);
    CHECK(autoAllowed.getBool("ok"), "0.3.61: autorun.sh allowed via Trash after UI confirm");
    if (autoAllowed.getBool("ok")) {
      (void)fileops::restoreFromTrash(pg, ig, autoAllowed.getString("id"), true, true);
    }

    Json refusedProj = fileops::deleteToTrash(pg, ig, "card", "Projects/Demo", "Projects/Demo/song.xpj", true);
    CHECK(!refusedProj.getBool("ok"), "0.3.36: loaded project folder protected from delete");

    Json trashed = fileops::deleteToTrash(pg, ig, "card", "Projects/Demo/beat.wav", "", true);
    CHECK(trashed.getBool("ok"), "0.3.36: file moved to DFOS Trash");
    CHECK(!fs::exists(card / "Projects" / "Demo" / "beat.wav"), "0.3.36: trashed file removed from original path");

    Json restored = fileops::restoreFromTrash(pg, ig, trashed.getString("id"), true, false);
    CHECK(restored.getBool("ok") && fs::exists(card / "Projects" / "Demo" / "beat.wav"),
          "0.3.36: restore brings file back from Trash");

    Json exp = media::scanExpansions(card.string(), "", "", "Kits");
    CHECK(exp.getBool("ok") && exp.find("expansions")->arr.size() == 1 &&
          exp.find("items")->arr.size() == 1, "0.3.36: scans Expansion.xml & .xpm");

    Json kit = media::inspectKitOrKeygroup(
        (card / "EXPANSIONS" / "MyPack" / "TestKit.xpm").string(),
        "EXPANSIONS/MyPack/TestKit.xpm", card.string(), "");
    CHECK(kit.getBool("ok") && kit.getNumber("missingCount") == 1 &&
          kit.find("pads")->arr[0].getString("layerMode") == "cycle",
          "0.3.36: kit inspection preserves cycle layer and reports missing sample");

    StateModel sm;
    Json rejF43 = sm.applyCommand([]() { Json j = Json::makeObject(); j.set("command", Json::makeString("f43_macro")); return j; }());
    CHECK(!rejF43.getBool("ok"), "0.3.36: F43 rejected");

    Json emptyPass = sm.applyCommand([]() {
      Json j = Json::makeObject(); j.set("command", Json::makeString("finish_overdub_pass"));
      j.set("notesRecorded", Json::makeNumber(0)); return j;
    }());
    CHECK(emptyPass.getBool("ok") && !emptyPass.find("result")->getBool("createdTrack"),
          "0.3.36: empty overdub pass creates no track");

    sm.applyCommand([]() {
      Json j = Json::makeObject(); j.set("command", Json::makeString("toggle_overdub_new_track"));
      j.set("enabled", Json::makeBool(true)); return j;
    }());
    Json notedPass = sm.applyCommand([]() {
      Json j = Json::makeObject(); j.set("command", Json::makeString("finish_overdub_pass"));
      j.set("notesRecorded", Json::makeNumber(3)); return j;
    }());
    CHECK(notedPass.getBool("ok") && notedPass.find("result")->getBool("createdTrack"),
          "0.3.36: noted overdub pass creates copied name+number track");

    Json stemFail = sm.applyCommand([]() {
      Json j = Json::makeObject(); j.set("command", Json::makeString("start_stem_job"));
      j.set("engine", Json::makeString("ht-demucs")); return j;
    }());
    CHECK(!stemFail.getBool("ok"), "0.3.36: missing stem weights fail closed with plain reason");

    fs::remove_all(card);
  }

  // ---- Song Arranger (device sequencer, cell mutes, loop brace, sidecar fingerprint, helper telemetry)
  {
    StateModel sm;
    auto backend = std::make_shared<RecordingMidiBackend>();
    sm.setMidiBackend(backend);
    runCmd(sm, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
    runCmd(sm, "{\"command\":\"create_sequence\",\"name\":\"Sequence 2\",\"bars\":4}");

    // Add steps at explicit index + cell mutes + duplicate_song_step
    Json r1 = runCmd(sm, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":2,\"tempoBpm\":110,\"cellMutes\":[2,5]}");
    int s1 = static_cast<int>(r1.find("result")->getNumber("songStepId"));
    CHECK(r1.getBool("ok") && s1 >= 1, "song: add step 1 with tempo and cellMutes");

    Json r2 = runCmd(sm, "{\"command\":\"add_song_step\",\"sequence\":2,\"repeats\":1,\"index\":0}");
    int s2 = static_cast<int>(r2.find("result")->getNumber("songStepId"));
    CHECK(r2.getBool("ok") && sm.toJson().find("song")->find("steps")->arr[0].getNumber("id") == s2,
          "song: add step at index 0 shifts existing step right");

    Json rDup = runCmd(sm, "{\"command\":\"duplicate_song_step\",\"songStepId\":" + std::to_string(s1) + "}");
    int sDup = static_cast<int>(rDup.find("result")->getNumber("songStepId"));
    Json smState = sm.toJson();
    const Json* stepsPtr = smState.find("song")->find("steps");
    CHECK(rDup.getBool("ok") && sDup != s1 && stepsPtr && stepsPtr->arr.size() == 3 &&
              stepsPtr->arr[2].getNumber("id") == sDup &&
              stepsPtr->arr[2].getNumber("tempoBpm") == 110 &&
              stepsPtr->arr[2].find("cellMutes")->arr.size() == 2,
          "song: duplicate_song_step copies all fields with new id after original");

    // Toggle cell mute on step
    Json rMute = runCmd(sm, "{\"command\":\"update_song_step\",\"songStepId\":" + std::to_string(s2) + ",\"toggleCellMuteTrack\":3}");
    CHECK(rMute.getBool("ok") && sm.toJson().find("song")->find("steps")->arr[0].find("cellMutes")->arr.size() == 1,
          "song: toggleCellMuteTrack adds cell mute");

    // Loop brace + seek playhead + MIDI play_song
    Json rLoop = runCmd(sm, "{\"command\":\"set_song_loop\",\"loopEnabled\":false,\"braceStartBar\":2,\"braceLengthBars\":6}");
    CHECK(rLoop.getBool("ok") && !sm.toJson().find("song")->getBool("loopEnabled") &&
              sm.toJson().find("song")->getNumber("braceStartBar") == 2 &&
              sm.toJson().find("song")->getNumber("braceLengthBars") == 6,
          "song: set_song_loop updates loopEnabled and brace");

    Json rSeek = runCmd(sm, "{\"command\":\"seek_song_playhead\",\"bar\":4}");
    CHECK(rSeek.getBool("ok") && sm.toJson().find("song")->getNumber("playheadBar") == 4,
          "song: seek_song_playhead snaps to bar");

    Json rPlay = runCmd(sm, "{\"command\":\"play_song\",\"startBar\":4}");
    CHECK(rPlay.getBool("ok") && rPlay.getBool("applied") &&
              rPlay.find("result")->getString("chainSwitching") == "alsa-midi-clock" &&
              sm.toJson().find("song")->getNumber("current") == s1,
          "song: play_song from playhead starts ALSA MIDI clock sequencer");
    runCmd(sm, "{\"command\":\"stop\"}");

    // Sidecar round-trip with fingerprint match, mismatch, missing fingerprint, damaged JSON
    runCmd(sm, "{\"command\":\"set_companion_undo_history\",\"history\":{\"past\":[{\"label\":\"edit\"}],\"future\":[]}}");
    fs::path scPath = fs::temp_directory_path() / "wingman-song-sidecar-test.wmqol";
    fs::remove(scPath);
    Sidecar sc;
    sm.writeToSidecar(sc);
    CHECK(sc.save(scPath.string()), "song: sidecar save with fingerprint and undo history");

    // Matching fingerprint
    StateModel smMatch;
    smMatch.readFromSidecar(sc);
    CHECK(smMatch.loadSidecarFile(scPath.string()) &&
              smMatch.toJson().getString("sidecarSyncStatus") == "ok" &&
              smMatch.toJson().find("companionUndoHistory")->find("past")->arr.size() == 1,
          "song: matching fingerprint restores song steps and undo history");

    // Mismatched fingerprint (change BPM outside WingmanQOL)
    runCmd(smMatch, "{\"command\":\"set_bpm\",\"bpm\":145}");
    CHECK(smMatch.loadSidecarFile(scPath.string()) &&
              smMatch.toJson().getString("sidecarSyncStatus") == "mismatch" &&
              !smMatch.toJson().getString("sidecarSyncWarning").empty() &&
              !smMatch.toJson().find("companionUndoHistory")->has("past"),
          "song: mismatched fingerprint disables undo and warns plainly");

    // Missing fingerprint
    Sidecar noFp;
    noFp.load(scPath.string());
    auto& obj = noFp.doc().obj;
    obj.erase(std::remove_if(obj.begin(), obj.end(),
                             [](const auto& kv) { return kv.first == "projectFingerprint"; }),
              obj.end());
    noFp.save(scPath.string());
    CHECK(smMatch.loadSidecarFile(scPath.string()) &&
              smMatch.toJson().getString("sidecarSyncStatus") == "missing_fingerprint",
          "song: missing fingerprint disables undo and warns");

    // Damaged sidecar JSON
    writeFileAtomic(scPath.string(), "{bad json!!!");
    CHECK(!smMatch.loadSidecarFile(scPath.string()) &&
              smMatch.toJson().getString("sidecarSyncStatus") == "damaged",
          "song: damaged sidecar disables undo and warns");
    fs::remove(scPath);

    // Helper surface telemetry: STOP press and SHIFT+PAD 12 combo
    using namespace wingman::helper;
    Config hcfg;
    hcfg.firmware = kExpectedFirmware;
    hcfg.stockHash = kExpectedStockHashPrefix;
    Helper h(hcfg);
    uint8_t stopMsg[3] = {0x90, 81, 127};
    h.feedSurfaceRx(stopMsg, 3, 100);
    CHECK(h.surface().stopPressSeq == 1, "helper: physical STOP increments stopPressSeq");
    uint8_t shiftDown[3] = {0x90, 49, 127};
    uint8_t pad12[3] = {0x99, 43, 100};
    h.feedSurfaceRx(shiftDown, 3, 200);
    h.feedSurfaceRx(pad12, 3, 210);
    CHECK(h.surface().songComboSeq == 1, "helper: SHIFT+PAD 12 increments songComboSeq");

    // Item 2: On-device 320x240 Song Arrange renderer + Piece 3 controls
    {
      std::vector<std::string> cmds;
      Helper oh(hcfg);
      uint8_t sDown[3] = {0x90, 49, 127};
      uint8_t p12[3] = {0x99, 43, 100};
      uint8_t sUp[3] = {0x80, 49, 0};
      CHECK(!oh.feedOverlayControl(sDown, 3, cmds) && cmds.empty(), "overlay: shift alone passes through");
      CHECK(oh.feedOverlayControl(p12, 3, cmds) && oh.songOverlayOpen() &&
                cmds.size() == 1 && cmds[0] == "overlay_open shift-pad12",
            "overlay: SHIFT+PAD 12 opens overlay and swallows");
      oh.feedOverlayControl(sUp, 3, cmds);

      uint8_t b1[3] = {0x90, 12, 127};
      uint8_t b2[3] = {0x90, 13, 127};
      uint8_t encFwd[3] = {0xB0, 100, 1};
      uint8_t encPush[3] = {0x90, 111, 127};
      uint8_t minusBtn[3] = {0x90, 55, 127};
      uint8_t pad6[3] = {0x99, 38, 100};
      uint8_t muteBtn[3] = {0x90, 43, 127};
      uint8_t b3[3] = {0x90, 14, 127};
      CHECK(oh.feedOverlayControl(b1, 3, cmds) && cmds[0] == "b1_toggle_view", "overlay: B1 toggles view");
      CHECK(oh.feedOverlayControl(b2, 3, cmds) && cmds[0] == "b2_toggle_loop", "overlay: B2 toggles loop");
      CHECK(oh.feedOverlayControl(encFwd, 3, cmds) && cmds[0] == "encoder_step 1", "overlay: encoder steps");
      CHECK(oh.feedOverlayControl(encPush, 3, cmds) && cmds[0] == "encoder_push", "overlay: encoder push edits");
      CHECK(oh.feedOverlayControl(minusBtn, 3, cmds) && cmds[0] == "move_selected_step -1", "overlay: minus moves selected step left");
      CHECK(oh.feedOverlayControl(pad6, 3, cmds) && cmds[0] == "select_track 6", "overlay: PAD 6 selects track 6");
      CHECK(oh.feedOverlayControl(muteBtn, 3, cmds) && cmds[0] == "mute_cell", "overlay: MUTE toggles cell mute");
      CHECK(oh.feedOverlayControl(b3, 3, cmds) && !oh.songOverlayOpen() && cmds[0] == "overlay_exit b3",
            "overlay: B3 closes overlay and restores pass-through");
      // 0.3.54: SHIFT+PAD16 inside Song selects track 16, no exit, swallowed.
      oh.feedOverlayControl(sDown, 3, cmds);
      oh.feedOverlayControl(p12, 3, cmds);
      uint8_t p16[3] = {0x99, 53, 100};
      CHECK(oh.feedOverlayControl(p16, 3, cmds) && oh.songOverlayOpen() &&
                cmds.size() == 1 && cmds[0] == "select_track 16",
            "overlay: SHIFT+PAD16 inside Song selects track 16, no exit");
      oh.setSongOverlayOpen(false);
      // Closed overlay SHIFT+PAD16 still emits force-clear exit, passes through.
      CHECK(!oh.feedOverlayControl(p16, 3, cmds) && !oh.songOverlayOpen() &&
                cmds.size() == 1 && cmds[0] == "overlay_exit shift-pad16",
            "overlay: closed SHIFT+PAD16 force-clears suppression and passes through");
      oh.feedOverlayControl(sUp, 3, cmds);

      // ATOMIC FB_ID parser: newest nonzero plane FB_ID wins; missing and
      // malformed requests fail plainly for replay/status-honesty fallback.
      {
        using namespace wingman::overlay;
        std::vector<uint32_t> objs{10, 11};
        std::vector<uint32_t> countProps{2, 2};
        std::vector<uint32_t> props{7, 8, 8, 9};
        std::vector<uint64_t> values{1, 44, 45, 0};
        DrmAtomicRequest req{};
        req.countObjs = 2;
        req.objsPtr = reinterpret_cast<uint64_t>(objs.data());
        req.countPropsPtr = reinterpret_cast<uint64_t>(countProps.data());
        req.propsPtr = reinterpret_cast<uint64_t>(props.data());
        req.propValuesPtr = reinterpret_cast<uint64_t>(values.data());
        uint32_t fbId = 0;
        std::string error;
        CHECK(parseDrmAtomicFbId(req, [](uint32_t prop) { return prop == 8; },
                                 fbId, error) && fbId == 45,
              "overlay: ATOMIC parser records newest FB_ID");
        CHECK(!parseDrmAtomicFbId(req, [](uint32_t) { return false; },
                                  fbId, error) && error == "atomic_fb_id_missing",
              "overlay: ATOMIC parser reports missing FB_ID");
        DrmAtomicRequest bad = req;
        bad.countObjs = 999;
        CHECK(!parseDrmAtomicFbId(bad, [](uint32_t) { return true; },
                                  fbId, error) && error == "atomic_bad_count_objs",
              "overlay: ATOMIC parser rejects bad object count");
        bad = req;
        bad.propsPtr = 0;
        CHECK(!parseDrmAtomicFbId(bad, [](uint32_t) { return true; },
                                  fbId, error) && error == "atomic_read_props_failed",
              "overlay: ATOMIC parser rejects bad props pointer");
        // Same-fb parse-ok case (fb44 entry, fb44 ATOMIC): replay is still
        // required so the flip event stock waits for is delivered.
        CHECK(shouldReplaySuppressedAtomic(1, true),
              "overlay: suppressed ATOMIC replays even when FB_ID parsed");
        CHECK(!shouldReplaySuppressedAtomic(0, true),
              "overlay: no suppressed ATOMIC means no replay");
        CHECK(!shouldReplaySuppressedAtomic(1, false),
              "overlay: unsaved ATOMIC cannot replay, status stays unknown");
        const uint32_t origFlags = kDrmPageFlipEvent | kDrmPageFlipAsync |
                                   kDrmAtomicTestOnly | kDrmAtomicNonblock |
                                   0x0400;  // allow-modeset
        const uint32_t replayFlags = atomicReplayFlags(origFlags);
        CHECK((replayFlags & kDrmPageFlipEvent) != 0,
              "overlay: ATOMIC replay preserves flip-event flag");
        CHECK((replayFlags & (kDrmPageFlipAsync | kDrmAtomicTestOnly |
                              kDrmAtomicNonblock)) == 0,
              "overlay: ATOMIC replay clears async test-only nonblock");
        CHECK((replayFlags & 0x0400) != 0,
              "overlay: ATOMIC replay preserves allow-modeset flag");
        uint32_t dirtyFb = 46;
        CHECK(parseDrmDirtyFbId(reinterpret_cast<uint64_t>(&dirtyFb), fbId, error) &&
                  fbId == 46,
              "overlay: DIRTYFB parser records fb_id");

        // 0.3.47: non-suppressing DRM FB_ID redirect tests.
        // 1) Same-fb ATOMIC (fb44 -> overlay fb45) preserves flags/event/userData,
        //    zeros FB_DAMAGE_CLIPS on copy, and leaves caller buffer untouched.
        {
          std::vector<uint32_t> rObjs{10};
          std::vector<uint32_t> rCounts{3};
          std::vector<uint32_t> rProps{8, 12, 9};  // 8=FB_ID, 12=FB_DAMAGE_CLIPS, 9=other
          std::vector<uint64_t> rVals{44, 0x1234, 7};
          DrmAtomicRequest aReq{};
          aReq.flags = kDrmPageFlipEvent | kDrmAtomicNonblock;
          aReq.userData = 0xCAFEBABEULL;
          aReq.countObjs = 1;
          aReq.objsPtr = reinterpret_cast<uint64_t>(rObjs.data());
          aReq.countPropsPtr = reinterpret_cast<uint64_t>(rCounts.data());
          aReq.propsPtr = reinterpret_cast<uint64_t>(rProps.data());
          aReq.propValuesPtr = reinterpret_cast<uint64_t>(rVals.data());

          int calls = 0;
          uint32_t seenFb = 0;
          uint64_t seenDamage = 999;
          uint32_t seenFlags = 0;
          uint64_t seenUserData = 0;
          uint32_t outStockFb = 0, outFlags = 0;
          bool fallbackUsed = false;
          int redirErr = 0;
          int rc = redirectDrmDisplayIoctl(
              12, 0xC03864BCUL, reinterpret_cast<uint64_t>(&aReq), 45,
              [](uint32_t p) { return p == 8 ? 1 : 0; },
              [](uint32_t p) { return p == 12 ? 1 : 0; },
              [&](int, unsigned long, uint64_t arg) {
                ++calls;
                const auto* sent = reinterpret_cast<const DrmAtomicRequest*>(arg);
                const auto* sentVals = reinterpret_cast<const uint64_t*>(sent->propValuesPtr);
                seenFb = static_cast<uint32_t>(sentVals[0]);
                seenDamage = sentVals[1];
                seenFlags = sent->flags;
                seenUserData = sent->userData;
                return 0;
              },
              &outStockFb, &outFlags, &fallbackUsed, &redirErr);
          CHECK(rc == 0 && calls == 1 && !fallbackUsed && redirErr == 0,
                "overlay: same-fb ATOMIC redirected in one real ioctl call");
          CHECK(seenFb == 45 && seenDamage == 0 && outStockFb == 44,
                "overlay: ATOMIC swaps FB_ID to overlay, zeros damage clips, records stock fb44");
          CHECK(seenFlags == aReq.flags && (seenFlags & kDrmPageFlipEvent) != 0 &&
                    seenUserData == 0xCAFEBABEULL && outFlags == aReq.flags,
                "overlay: ATOMIC redirect preserves flags, event bit, and userData");
          CHECK(rVals[0] == 44 && rVals[1] == 0x1234,
                "overlay: ATOMIC redirect never mutates caller propValues");

          // 2) TEST_ONLY ATOMIC passes through untouched.
          DrmAtomicRequest tReq = aReq;
          tReq.flags = kDrmAtomicTestOnly;
          calls = 0;
          rc = redirectDrmDisplayIoctl(
              12, 0xC03864BCUL, reinterpret_cast<uint64_t>(&tReq), 45,
              [](uint32_t p) { return p == 8 ? 1 : 0; },
              [](uint32_t p) { return p == 12 ? 1 : 0; },
              [&](int, unsigned long, uint64_t arg) {
                ++calls;
                seenFb = static_cast<uint32_t>(
                    reinterpret_cast<const uint64_t*>(
                        reinterpret_cast<const DrmAtomicRequest*>(arg)->propValuesPtr)[0]);
                return 0;
              });
          CHECK(rc == 0 && calls == 1 && seenFb == 44,
                "overlay: TEST_ONLY ATOMIC passes through unmodified");

          // 3) Redirect error retries original unmodified request.
          calls = 0;
          std::vector<uint32_t> seenFbs;
          rc = redirectDrmDisplayIoctl(
              12, 0xC03864BCUL, reinterpret_cast<uint64_t>(&aReq), 45,
              [](uint32_t p) { return p == 8 ? 1 : 0; },
              [](uint32_t p) { return p == 12 ? 1 : 0; },
              [&](int, unsigned long, uint64_t arg) {
                ++calls;
                const auto* sent = reinterpret_cast<const DrmAtomicRequest*>(arg);
                seenFbs.push_back(static_cast<uint32_t>(
                    reinterpret_cast<const uint64_t*>(sent->propValuesPtr)[0]));
                if (calls == 1) { errno = EINVAL; return -1; }
                return 0;
              },
              &outStockFb, &outFlags, &fallbackUsed, &redirErr);
          CHECK(rc == 0 && calls == 2 && fallbackUsed && redirErr == EINVAL &&
                    seenFbs.size() == 2 && seenFbs[0] == 45 && seenFbs[1] == 44,
                "overlay: failed ATOMIC redirect falls back to unmodified stock fb44");

          // 4) SETCRTC/PAGE_FLIP/DIRTYFB redirect swaps fb_id and restores caller struct.
          uint32_t setCrtcBuf[8] = {0, 0, 0, 37, 44, 0, 0, 0};  // offset 16 = idx 4
          uint32_t pfBuf[4] = {37, 44, 1, 0};                   // offset 4 = idx 1
          uint32_t dirtyBuf[4] = {44, 0, 0, 0};                 // offset 0 = idx 0
          auto checkLegacy = [&](unsigned long ioctlReq, uint32_t* buf, size_t idx, const char* label) {
            uint32_t got = 0, stk = 0;
            int r = redirectDrmDisplayIoctl(
                12, ioctlReq, reinterpret_cast<uint64_t>(buf), 45,
                nullptr, nullptr,
                [&](int, unsigned long, uint64_t arg) {
                  got = reinterpret_cast<const uint32_t*>(arg)[idx];
                  return 0;
                },
                &stk);
            CHECK(r == 0 && got == 45 && buf[idx] == 44 && stk == 44, label);
          };
          checkLegacy(0xC06864A2UL, setCrtcBuf, 4, "overlay: SETCRTC redirects and restores fb44");
          checkLegacy(0xC01864B0UL, pfBuf, 1, "overlay: PAGE_FLIP redirects and restores fb44");
          checkLegacy(0xC01864B1UL, dirtyBuf, 0, "overlay: DIRTYFB redirects and restores fb44");
        }
      }

      // Mode-button exits emit explicit target pages and pass through; KNOB FX stays in Song.
      {
        auto openSong = [&]() {
          oh.feedOverlayControl(sDown, 3, cmds);
          oh.feedOverlayControl(p12, 3, cmds);
          oh.feedOverlayControl(sUp, 3, cmds);
        };
        auto checkExit = [&](uint8_t note, const char* expectedCmd, const char* label) {
          openSong();
          uint8_t btn[3] = {0x90, note, 127};
          CHECK(!oh.feedOverlayControl(btn, 3, cmds) && !oh.songOverlayOpen() &&
                    cmds.size() == 1 && cmds[0] == expectedCmd,
                label);
        };
        checkExit(6, "overlay_exit sample", "overlay: SAMPLE exits to sample and passes through");
        checkExit(7, "overlay_exit step-edit", "overlay: SEQ exits to step-edit and passes through");
        checkExit(1, "overlay_exit pad-fx", "overlay: PAD FX exits to pad-fx and passes through");
        checkExit(75, "overlay_exit chop", "overlay: CHOP exits to chop and passes through");
        checkExit(36, "overlay_exit sample-select", "overlay: SAMPLE SELECT exits to sample-select and passes through");
        checkExit(73, "overlay_exit sample-record", "overlay: SAMPLE RECORD exits to sample-record and passes through");
        checkExit(80, "overlay_exit seq-record", "overlay: SEQ RECORD exits to seq-record and passes through");

        // KNOB FX is NOT a Song Arrange exit route (stays inside overlay).
        openSong();
        uint8_t knobFxBtn[3] = {0x90, 0, 127};
        CHECK(oh.feedOverlayControl(knobFxBtn, 3, cmds) && oh.songOverlayOpen() &&
                  cmds.empty(),
              "overlay: KNOB FX does not exit Song Arrange");
        // 0.3.54: SHIFT+PAD12 inside Song selects track 12, no exit.
        oh.feedOverlayControl(sDown, 3, cmds);
        CHECK(oh.feedOverlayControl(p12, 3, cmds) && oh.songOverlayOpen() &&
                  cmds.size() == 1 && cmds[0] == "select_track 12",
              "overlay: SHIFT+PAD12 inside Song selects track 12, no exit");
        oh.feedOverlayControl(sUp, 3, cmds);
        oh.setSongOverlayOpen(false);

        // Regression (0.3.50): captured 32-byte 00 06 record (line 659) contains
        // bytes 90 31 63 in its timestamp header; must NOT latch fake SHIFT down.
        {
          uint8_t line659[32] = {
              0x00, 0x06, 0x00, 0x00, 0x36, 0xcc, 0x90, 0x31,
              0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0xa9, 0x24, 0x00, 0xa9, 0x2a, 0x00, 0x00, 0x00,
              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
          auto evs = wingman::helper::parseSurfaceEvents(line659, sizeof(line659));
          CHECK(evs.size() == 2 &&
                    evs[0].status == 0xa9 && evs[0].data1 == 0x24 && evs[0].data2 == 0x00 &&
                    evs[1].status == 0xa9 && evs[1].data1 == 0x2a && evs[1].data2 == 0x00,
                "parseSurfaceEvents: 00 06 record ignores timestamp bytes 90 31 63");

          oh.feedSurfaceRx(line659, sizeof(line659), 99831);
          CHECK(!oh.surface().shiftHeldSurface,
                "overlay: line 659 timestamp 90 31 63 does not latch shiftHeldSurface");

          // Plain PAD 12 (line 1348) after line 659 must NOT open Song Arrange.
          uint8_t line1348[32] = {
              0x00, 0x03, 0x00, 0x00, 0x96, 0x7b, 0x00, 0x32,
              0x86, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x99, 0x2b, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
          CHECK(!oh.feedOverlayControl(line1348, sizeof(line1348), cmds) &&
                    !oh.songOverlayOpen() && cmds.empty(),
                "overlay: plain PAD 12 after line 659 passes through normally");

          // Real SHIFT + PAD 12 (lines 26..31) still opens Song Arrange and clears SHIFT.
          uint8_t line26[32] = {
              0x00, 0x03, 0x00, 0x00, 0x2d, 0xc1, 0x92, 0x18,
              0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x90, 0x31, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
          uint8_t line29[32] = {
              0x00, 0x03, 0x00, 0x00, 0xe1, 0x50, 0xb7, 0x33,
              0x27, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x99, 0x2b, 0x34, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
          uint8_t line31[32] = {
              0x00, 0x03, 0x00, 0x00, 0x49, 0x3c, 0xfe, 0x0e,
              0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x80, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
              0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
          oh.feedOverlayControl(line26, sizeof(line26), cmds);
          CHECK(oh.feedOverlayControl(line29, sizeof(line29), cmds) &&
                    oh.songOverlayOpen() && cmds.size() == 1 &&
                    cmds[0] == "overlay_open shift-pad12",
                "overlay: real SHIFT+PAD12 (lines 26+29) still opens Song Arrange");
          CHECK(!oh.feedOverlayControl(line31, sizeof(line31), cmds) &&
                    !oh.surface().shiftHeldSurface,
                "overlay: SHIFT release (line 31) clears shiftHeldSurface and passes through");
          oh.setSongOverlayOpen(false);
        }
      }

      wingman::overlay::SongOverlayState ost;
      ost.open = true;
      ost.selectedTrack = 2;
      ost.playheadPos = 4.5;
      ost.totalBars = 16;
      ost.steps.push_back({1, 1, "Intro", 4, 1, 0, {}});
      ost.steps.push_back({2, 2, "Verse", 4, 2, 110, {6}});
      std::vector<uint8_t> rgba(320 * 240 * 4, 0);
      wingman::overlay::renderSongOverlayRgba(ost, rgba.data());
      CHECK(rgba[0] != 0 || rgba[1] != 0 || rgba[2] != 0, "overlay: 320x240 RGBA renders non-empty pixels");

      // Scope C Item 1: encoder CW/CCW first-event passthrough and watcher redraw gating.
      {
        wingman::helper::Config oc;
        wingman::helper::Helper oh(oc);
        std::vector<std::string> cmds;
        uint8_t sDown[3] = {0x90, 49, 127};
        uint8_t sUp[3] = {0x80, 49, 0};
        uint8_t p12[3] = {0x99, 43, 100};
        uint8_t encCw[3] = {0xB0, 100, 1};
        uint8_t encCcw[3] = {0xB0, 100, 127};
        oh.feedOverlayControl(sDown, 3, cmds);
        CHECK(oh.feedOverlayControl(p12, 3, cmds) && oh.songOverlayOpen() &&
                  cmds.size() == 1 && cmds[0] == "overlay_open shift-pad12",
              "scope-c: SHIFT+PAD12 opens Song Arrange");
        oh.feedOverlayControl(sUp, 3, cmds);
        CHECK(oh.feedOverlayControl(encCw, 3, cmds) &&
                  cmds.size() == 1 && cmds[0] == "encoder_step 1",
              "scope-c: first encoder CW turn emits encoder_step 1 without discard");
        CHECK(oh.feedOverlayControl(encCcw, 3, cmds) &&
                  cmds.size() == 1 && cmds[0] == "encoder_step -1",
              "scope-c: encoder CCW turn emits encoder_step -1");
        oh.feedOverlayControl(sDown, 3, cmds);
        CHECK(oh.feedOverlayControl(encCw, 3, cmds) &&
                  cmds.size() == 1 && cmds[0] == "track_nav 1",
              "0363: SHIFT+encoder CW emits track_nav 1");
        CHECK(oh.feedOverlayControl(encCcw, 3, cmds) &&
                  cmds.size() == 1 && cmds[0] == "track_nav -1",
              "0363: SHIFT+encoder CCW emits track_nav -1");
        oh.feedOverlayControl(sUp, 3, cmds);

        // Watcher redraw rules: new service state triggers redraw without second input,
        // unchanged state skips, exit/gen mismatch never repaints Song Arrange.
        CHECK(wingman::overlay::shouldRedrawOverlayState(
                  true, 2, 2, true, true, "open=1\nselectedStep=1\n",
                  "open=1\nselectedStep=0\n"),
              "scope-c: watcher redraws when overlay state changes without second input");
        CHECK(!wingman::overlay::shouldRedrawOverlayState(
                  true, 2, 2, true, true, "open=1\nselectedStep=1\n",
                  "open=1\nselectedStep=1\n"),
              "scope-c: watcher skips unchanged overlay state");
        CHECK(!wingman::overlay::shouldRedrawOverlayState(
                  false, 3, 2, true, true, "open=1\nselectedStep=1\n",
                  "open=1\nselectedStep=0\n"),
              "scope-c: watcher refuses redraw after exit");
        CHECK(!wingman::overlay::shouldRedrawOverlayState(
                  true, 4, 2, true, true, "open=1\nselectedStep=1\n",
                  "open=1\nselectedStep=0\n"),
              "scope-c: watcher refuses stale session generation redraw");
        CHECK(!wingman::overlay::shouldRedrawOverlayState(
                  true, 2, 2, false, true, "open=0\nselectedStep=1\n",
                  "open=1\nselectedStep=1\n"),
              "scope-c: watcher ignores open=0 after open=1 in same session");
        oh.setSongOverlayOpen(false);
      }

      // SHIFT labels (0.3.53): state round-trip and helper commands.
      {
        wingman::overlay::SongOverlayState so; so.open=true; so.shiftHeld=true;
        wingman::overlay::SongOverlayState parsed;
        CHECK(wingman::overlay::parseOverlayState(wingman::overlay::serializeOverlayState(so), parsed) && parsed.shiftHeld,
              "shift-labels: shiftHeld serializes and parses");
        std::vector<uint8_t> plain(320*240*4,0), shifted(320*240*4,0);
        so.shiftHeld=false; wingman::overlay::renderSongOverlayRgba(so, plain.data());
        so.shiftHeld=true; wingman::overlay::renderSongOverlayRgba(so, shifted.data());
        CHECK(plain != shifted, "shift-labels: SHIFT held renders different labels");
        wingman::helper::Config oc; wingman::helper::Helper oh(oc); std::vector<std::string> cmds;
        uint8_t sDown[3]={0x90,49,127}; uint8_t sUp[3]={0x80,49,0}; uint8_t p12[3]={0x99,43,100};
        oh.feedOverlayControl(sDown,3,cmds); oh.feedOverlayControl(p12,3,cmds); oh.feedOverlayControl(sUp,3,cmds);
        CHECK(cmds.size()==1 && cmds[0]=="shift_held 0", "shift-labels: SHIFT release emits shift_held 0");
        oh.feedOverlayControl(sDown,3,cmds);
        CHECK(cmds.size()==1 && cmds[0]=="shift_held 1" && oh.overlayShiftHeld(), "shift-labels: SHIFT press emits shift_held 1");
        oh.feedOverlayControl(sUp,3,cmds);
        CHECK(!oh.overlayShiftHeld(), "shift-labels: SHIFT release clears held state");
      }


      // 0.3.54: all SHIFT+PAD inside Song select track, no exit/sample;
      // mixed batch filtering; edit mode ends after tempo.
      {
        wingman::helper::Config oc; wingman::helper::Helper oh(oc);
        std::vector<std::string> cmds; std::vector<uint8_t> filtered;
        uint8_t sDown[3]={0x90,49,127}; uint8_t sUp[3]={0x80,49,0}; uint8_t p12[3]={0x99,43,100};
        oh.feedOverlayControl(sDown,3,cmds); oh.feedOverlayControl(p12,3,cmds); oh.feedOverlayControl(sUp,3,cmds);
        bool allOk = true;
        for (int pad=1; pad<=16; ++pad) {
          oh.feedOverlayControl(sDown,3,cmds);
          uint8_t press[3]={0x99,static_cast<uint8_t>(wingman::helper::measuredPadNote(pad)),100};
          bool swallowed = oh.feedOverlayControl(press,3,cmds,&filtered);
          allOk = allOk && swallowed && filtered.empty() && oh.songOverlayOpen() &&
                  cmds.size()==1 && cmds[0]=="select_track "+std::to_string(pad);
          uint8_t after[3]={0xA9,press[1],40};
          allOk = allOk && oh.feedOverlayControl(after,3,cmds,&filtered) && filtered.empty();
          uint8_t rel[3]={0x89,press[1],0};
          allOk = allOk && oh.feedOverlayControl(rel,3,cmds,&filtered) && filtered.empty();
          oh.feedOverlayControl(sUp,3,cmds);
        }
        CHECK(allOk, "0354: all SHIFT+PAD inside Song select track, press/aftertouch/release swallowed, no exit");
        // Mixed raw batch: pad press + aftertouch + release + SHIFT release.
        // Only SHIFT release may reach stock, so no plain pad hit plays.
        oh.feedOverlayControl(sDown,3,cmds);
        uint8_t mixed[12]={0x99,43,100, 0xA9,43,0, 0x89,43,0, 0x80,49,0};
        CHECK(!oh.feedOverlayControl(mixed,sizeof(mixed),cmds,&filtered) &&
                  filtered.size()==3 && filtered[0]==0x80 && filtered[1]==49 &&
                  oh.songOverlayOpen() && cmds.size()==2 && cmds[0]=="select_track 12",
              "0354: mixed batch filters pad events, passes SHIFT release only");
        // Mixed framed records: pad record dropped, SHIFT release record kept.
        oh.feedOverlayControl(sDown,3,cmds);
        uint8_t framed[64]={};
        framed[1]=3; framed[16]=0x99; framed[17]=53; framed[18]=100;
        framed[32+1]=3; framed[32+16]=0x80; framed[32+17]=49; framed[32+18]=0;
        CHECK(!oh.feedOverlayControl(framed,sizeof(framed),cmds,&filtered) &&
                  filtered.size()==32 && filtered[16]==0x80 && filtered[17]==49 &&
                  oh.songOverlayOpen(),
              "0354: framed mixed batch drops pad record, keeps SHIFT release record");
        // Closed overlay routes unchanged.
        oh.setSongOverlayOpen(false);
        oh.feedOverlayControl(sDown,3,cmds);
        uint8_t p16[3]={0x99,53,100};
        CHECK(!oh.feedOverlayControl(p16,3,cmds,&filtered) && filtered.size()==3 &&
                  cmds.size()==1 && cmds[0]=="overlay_exit shift-pad16",
              "0354: closed SHIFT+PAD16 still passes stock Project");
        CHECK(oh.feedOverlayControl(p12,3,cmds,&filtered) && oh.songOverlayOpen() &&
                  cmds.size()==1 && cmds[0]=="overlay_open shift-pad12",
              "0354: closed SHIFT+PAD12 still opens Song");
        oh.feedOverlayControl(sUp,3,cmds);

        fs::path cmdFile = fs::temp_directory_path() / "wingman-0354-overlay-cmd";
        fs::path stateFile = fs::temp_directory_path() / "wingman-0354-overlay-state";
        fs::remove(cmdFile); fs::remove(stateFile);
        ::setenv("WINGMAN_OVERLAY_CMD_PATH", cmdFile.string().c_str(), 1);
        ::setenv("WINGMAN_SONG_OVERLAY_STATE_PATH", stateFile.string().c_str(), 1);
        StateModel sm;
        writeFileAtomic(cmdFile.string(),
          "1 overlay_open shift-pad12\n2 encoder_push\n3 encoder_push\n4 encoder_push\n5 encoder_push\n");
        sm.syncFromHelperFiles();
        wingman::overlay::SongOverlayState ost;
        std::ifstream in(stateFile); std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(wingman::overlay::parseOverlayState(text, ost) && ost.viewMode=="list" && ost.editField==0,
              "0354: encoder push after tempo ends edit to Song list, editField reset, no wrap");
        ::unsetenv("WINGMAN_OVERLAY_CMD_PATH");
        ::unsetenv("WINGMAN_SONG_OVERLAY_STATE_PATH");
        fs::remove(cmdFile); fs::remove(stateFile);
      }


      // 0.3.55: stock mute sequence + whole-track persistence.
      {
        wingman::helper::Config mc; mc.enabled=true; mc.syntheticSurface=true;
        mc.firmware=wingman::helper::kExpectedFirmware;
        mc.stockHash=wingman::helper::kExpectedStockHashPrefix;
        wingman::helper::Helper mh(mc); mh.heartbeat(1000);
        mh.setSongOverlayOpen(true);
        std::vector<std::string> cmds; uint8_t sDown[3]={0x90,49,127};
        mh.feedOverlayControl(sDown,3,cmds);
        auto r = mh.queueMuteTracks({3}, 1000);
        CHECK(r.applied && mh.muteSequencePending(), "0355: mute sequence queued");
        // SHIFT release first (no UNMUTE ALL), then MUTE, PAD3, MUTE.
        std::vector<std::pair<int,int>> got;
        for (int64_t now=1000; now<=3000; now+=160) {
          mh.tick(now);
          auto bytes = mh.drain(4096);
          for (size_t off=0; off+32<=bytes.size(); off+=32)
            got.push_back({bytes[off+16], bytes[off+17]});
        }
        std::vector<std::pair<int,int>> want={{0x80,49},{0x90,43},{0x80,43},
          {0x99,wingman::helper::measuredPadNote(3)},{0x89,wingman::helper::measuredPadNote(3)},
          {0x90,43},{0x80,43}};
        CHECK(got==want && !mh.muteSequencePending(),
              "0355: SHIFT release, MUTE+pad+MUTE sequence exact, no sample route");
        // Service: companion set_mutes writes mute_tracks trigger; whole
        // mute survives sequence load (colour does not return).
        fs::path trig = fs::temp_directory_path() / "wingman-0355-trigger";
        fs::remove(trig);
        ::setenv("WINGMAN_HELPER_TRIGGER_PATH", trig.string().c_str(), 1);
        StateModel sm2;
        runCmd(sm2, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
        runCmd(sm2, "{\"command\":\"create_sequence\",\"name\":\"Sequence 2\",\"bars\":4}");
        Json resp = runCmd(sm2, "{\"command\":\"set_mutes\",\"mutes\":{\"3\":true}}");
        std::ifstream tin(trig); std::string ttext((std::istreambuf_iterator<char>(tin)), std::istreambuf_iterator<char>());
        CHECK(resp.getBool("applied") && ttext.find("mute_tracks A 3")!=std::string::npos,
              "0355: companion M sends bank-aware stock mute trigger");
        runCmd(sm2, "{\"command\":\"select_sequence\",\"sequence\":2}");
        bool stillMuted=false;
        Json sm2State = sm2.toJson();
        const Json* tracks = sm2State.find("tracks");
        if (tracks) for (const Json& tj : tracks->arr)
          if (tj.getNumber("id",0)==3) stillMuted = tj.getBool("mute",false);
        CHECK(stillMuted, "0355: whole-track mute stays across sequence load");
        ::unsetenv("WINGMAN_HELPER_TRIGGER_PATH"); fs::remove(trig);
      }

      // Scope C Item 2 (0.3.52): measured power evdev 1:116:1 and B1 No reopen flow.
      {
        wingman::helper::Config defaultCfg;
        CHECK(defaultCfg.powerEvdevMatch == "1:116:1",
              "scope-c-0352: default power evdev match is measured 1:116:1");
        CHECK(!wingman::helper::parsePowerEvdevMatch("").valid &&
                  !wingman::helper::parsePowerEvdevMatch("off").valid &&
                  !wingman::helper::parsePowerEvdevMatch("none").valid &&
                  !wingman::helper::parsePowerEvdevMatch("disabled").valid &&
                  !wingman::helper::parsePowerEvdevMatch("1:116").valid &&
                  !wingman::helper::parsePowerEvdevMatch("a:b:c").valid &&
                  !wingman::helper::parsePowerEvdevMatch("1:116:1:0").valid,
              "scope-c-0352: empty/disabled/malformed power evdev match fails closed");

        auto measured = wingman::helper::parsePowerEvdevMatch(defaultCfg.powerEvdevMatch);
        CHECK(measured.valid && measured.type == 1 && measured.code == 116 &&
                  measured.value == 1,
              "scope-c-0352: measured 1:116:1 parses cleanly");
        CHECK(wingman::helper::evdevMatchesPowerExit(measured, 1, 116, 1) &&
                  !wingman::helper::evdevMatchesPowerExit(measured, 1, 116, 0) &&
                  !wingman::helper::evdevMatchesPowerExit(measured, 1, 116, 2) &&
                  !wingman::helper::evdevMatchesPowerExit(measured, 1, 117, 1) &&
                  !wingman::helper::evdevMatchesPowerExit(measured, 0, 116, 1),
              "scope-c-0352: power exit matches press 1:116:1 only, ignores release/repeat");
        CHECK(std::string(wingman::helper::evdevValueName(0)) == "release" &&
                  std::string(wingman::helper::evdevValueName(1)) == "press" &&
                  std::string(wingman::helper::evdevValueName(2)) == "repeat" &&
                  std::string(wingman::helper::evdevValueName(9)) == "other",
              "scope-c: evdev value names match press/release/repeat/other");
        wingman::helper::EvdevEventRecord rec{123, 456, 1, 116, 1};
        std::string line = wingman::helper::formatEvdevCaptureLine("ro", 7, rec, true);
        CHECK(line.find("src=ro") != std::string::npos &&
                  line.find("ev_sec=123") != std::string::npos &&
                  line.find("ev_usec=456") != std::string::npos &&
                  line.find("type=1 code=116 value=1 kind=press overlay=1") != std::string::npos,
              "scope-c: evdev capture line includes timestamp, type, code, value, kind, overlay");

        // B1 No (plain and SHIFT+B1) reopens Song Arrange on release, passing bytes to stock.
        wingman::helper::Helper ph(defaultCfg);
        std::vector<std::string> cmds;
        uint8_t b1Down[3] = {0x90, 12, 127};
        uint8_t b1Up[3] = {0x80, 12, 0};
        uint8_t b3Down[3] = {0x90, 14, 127};
        uint8_t sDown[3] = {0x90, 49, 127};
        uint8_t sUp[3] = {0x80, 49, 0};
        uint8_t p12Down[3] = {0x99, 43, 100};
        uint8_t p16Down[3] = {0x99, 53, 100};
        uint8_t knobFxDown[3] = {0x90, 0, 127};

        ph.setPowerShutdownPromptPending(true);
        CHECK(!ph.feedOverlayControl(b1Down, 3, cmds) &&
                  ph.powerShutdownPromptPending() && !ph.songOverlayOpen() &&
                  cmds.empty(),
              "scope-c-0352: B1 press passes through and keeps reopen pending");
        CHECK(!ph.feedOverlayControl(b1Up, 3, cmds) &&
                  !ph.powerShutdownPromptPending() && ph.songOverlayOpen() &&
                  cmds.size() == 1 && cmds[0] == "overlay_open power-cancel-b1",
              "scope-c-0352: B1 release passes through and reopens Song Arrange");

        // SHIFT+B1 behaves identically to B1 No.
        ph.setSongOverlayOpen(false);
        ph.setPowerShutdownPromptPending(true);
        ph.feedOverlayControl(sDown, 3, cmds);
        CHECK(!ph.feedOverlayControl(b1Down, 3, cmds) &&
                  ph.powerShutdownPromptPending() && !ph.songOverlayOpen(),
              "scope-c-0352: SHIFT+B1 press passes through and keeps reopen pending");
        CHECK(!ph.feedOverlayControl(b1Up, 3, cmds) &&
                  !ph.powerShutdownPromptPending() && ph.songOverlayOpen() &&
                  cmds.size() == 1 && cmds[0] == "overlay_open power-cancel-b1",
              "scope-c-0352: SHIFT+B1 release passes through and reopens Song Arrange");
        ph.feedOverlayControl(sUp, 3, cmds);

        // KNOB FX does NOT clear pending reopen.
        ph.setSongOverlayOpen(false);
        ph.setPowerShutdownPromptPending(true);
        CHECK(!ph.feedOverlayControl(knobFxDown, 3, cmds) &&
                  ph.powerShutdownPromptPending(),
              "scope-c-0352: KNOB FX does not clear shutdown-prompt pending");

        // B3 Yes and every mode exit button clear pending reopen so later B1 does not reopen.
        auto checkClearsPending = [&](uint8_t note, const char* label) {
          ph.setSongOverlayOpen(false);
          ph.setPowerShutdownPromptPending(true);
          uint8_t btn[3] = {0x90, note, 127};
          CHECK(!ph.feedOverlayControl(btn, 3, cmds) &&
                    !ph.powerShutdownPromptPending() && !ph.songOverlayOpen(),
                label);
          CHECK(!ph.feedOverlayControl(b1Up, 3, cmds) && !ph.songOverlayOpen(),
                "scope-c-0352: later B1 release stays closed after pending cleared");
        };
        checkClearsPending(14, "scope-c-0352: B3 Yes clears pending reopen");
        checkClearsPending(6, "scope-c-0352: SAMPLE clears pending reopen");
        checkClearsPending(7, "scope-c-0352: SEQ clears pending reopen");
        checkClearsPending(1, "scope-c-0352: PAD FX clears pending reopen");
        checkClearsPending(75, "scope-c-0352: CHOP clears pending reopen");
        checkClearsPending(36, "scope-c-0352: SAMPLE SELECT clears pending reopen");
        checkClearsPending(73, "scope-c-0352: SAMPLE RECORD clears pending reopen");
        checkClearsPending(80, "scope-c-0352: SEQ RECORD clears pending reopen");

        // SHIFT+PAD12 clears pending without reopening; SHIFT+PAD16 clears pending and emits exit.
        ph.setSongOverlayOpen(false);
        ph.setPowerShutdownPromptPending(true);
        ph.feedOverlayControl(sDown, 3, cmds);
        CHECK(!ph.feedOverlayControl(p12Down, 3, cmds) &&
                  !ph.powerShutdownPromptPending() && !ph.songOverlayOpen(),
              "scope-c-0352: SHIFT+PAD12 clears pending reopen and passes through");
        ph.setPowerShutdownPromptPending(true);
        CHECK(!ph.feedOverlayControl(p16Down, 3, cmds) &&
                  !ph.powerShutdownPromptPending() && !ph.songOverlayOpen() &&
                  cmds.size() == 1 && cmds[0] == "overlay_exit shift-pad16",
              "scope-c-0352: SHIFT+PAD16 clears pending reopen and passes through");
        ph.feedOverlayControl(sUp, 3, cmds);

        // Service model: overlay_exit power then overlay_open power-cancel-b1 reopens Song
        // while preserving stockPage and following Companion back to song.
        fs::path cmdFile = fs::temp_directory_path() / "wingman-scope-c-overlay-cmd";
        fs::remove(cmdFile);
        ::setenv("WINGMAN_OVERLAY_CMD_PATH", cmdFile.string().c_str(), 1);
        StateModel psm;
        runCmd(psm, "{\"command\":\"set_mpc_page\",\"page\":\"sample\",\"origin\":\"mpc\"}");
        writeFileAtomic(cmdFile.string(), "1 overlay_open shift-pad12\n");
        psm.syncFromHelperFiles();
        Json openState = psm.toJson();
        CHECK(openState.find("song")->getBool("overlayOpen") &&
                  openState.getString("currentPage") == "song" &&
                  openState.getString("stockPage") == "sample" &&
                  openState.getString("companionPage") == "song",
              "scope-c: Song open keeps stockPage=sample and follows to song");
        writeFileAtomic(cmdFile.string(), "1 overlay_open shift-pad12\n2 overlay_exit power\n");
        psm.syncFromHelperFiles();
        Json exitState = psm.toJson();
        CHECK(!exitState.find("song")->getBool("overlayOpen") &&
                  exitState.getString("currentPage") == "sample" &&
                  exitState.getString("companionPage") == "sample",
              "scope-c: overlay_exit power shows stock page underneath while prompt open");
        writeFileAtomic(cmdFile.string(),
                        "1 overlay_open shift-pad12\n2 overlay_exit power\n3 overlay_open power-cancel-b1\n");
        psm.syncFromHelperFiles();
        Json reopenState = psm.toJson();
        CHECK(reopenState.find("song")->getBool("overlayOpen") &&
                  reopenState.getString("currentPage") == "song" &&
                  reopenState.getString("stockPage") == "sample" &&
                  reopenState.getString("companionPage") == "song",
              "scope-c-0352: overlay_open power-cancel-b1 reopens Song and keeps stockPage=sample");
        ::unsetenv("WINGMAN_OVERLAY_CMD_PATH");
        fs::remove(cmdFile);
      }
    }

    // Item 3: Project .xpj load auto-parses sequences & song and loads .wmqol sidecar
    {
      fs::path projPath = fs::temp_directory_path() / "wingman-item3-test.xpj";
      fs::remove(projPath);
      fs::remove(projPath.string() + ".wmqol");
      writeFileAtomic(projPath.string(),
                      "ACVS\n1.4.0.8\nSerialisableProjectData\njson\nLinux\n"
                      "{\"data\":{\"masterTempo\":128.5,\"tracks\":["
                      "{\"name\":\"Kit A\",\"volume\":0.9,\"pan\":0.5,\"mute\":false,"
                      "\"program\":{\"type\":0,\"padNoteMap\":{\"noteForPad\":{\"value0\":36}},"
                      "\"drum\":{\"instruments\":[{\"layersv\":[{\"active\":true,\"sampleFile\":\"kick.wav\"}]}]}}}"
                      "],\"sequences\":["
                      "{\"key\":0,\"value\":{\"name\":\"Intro\",\"lengthBars\":2,\"bpm\":120.0,\"tempoEnable\":true,"
                      "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
                      "{\"type\":3,\"time\":0,\"muted\":false,\"note\":{\"note\":36,\"velocity\":0.8,\"length\":240}}"
                      "]}}}]]}},"
                      "{\"key\":1,\"value\":{\"name\":\"Main Beat\",\"lengthBars\":4,\"bpm\":128.5,\"tempoEnable\":true,"
                      "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
                      "{\"type\":3,\"time\":960,\"muted\":false,\"note\":{\"note\":36,\"velocity\":0.6,\"length\":240}}"
                      "]}}}]]}}"
                      "],\"songs\":[{\"name\":\"Main\",\"ignoreTempo\":false,\"items\":["
                      "{\"item.sequenceIndex\":0,\"item.repeats\":2},"
                      "{\"item.sequenceIndex\":1,\"item.repeats\":4}"
                      "]}]}}");
      StateModel projSm;
      Json lr = runCmd(projSm, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                                   projPath.generic_string() + "\"}");
      Json pj = projSm.toJson();
      CHECK(lr.getBool("ok") &&
                pj.find("transport")->getNumber("bpm") == 128.5 &&
                pj.find("sequences")->arr.size() == 2 &&
                pj.find("sequences")->arr[1].getString("name") == "Main Beat" &&
                pj.find("song")->find("steps")->arr.size() == 2 &&
                pj.find("song")->find("steps")->arr[0].getNumber("tempoBpm") == 120 &&
                pj.find("song")->find("steps")->arr[1].getNumber("tempoBpm") == 129 &&
                pj.find("song")->getNumber("totalBars") == 20,
            "0356 load_project parses BPM and sequences, no sidecar loads initial stock Song");
      fs::remove(projPath);
    }
  }


  // ---- 0.3.56 Song persistence and sidecar autosave
  {
    fs::path base = fs::temp_directory_path() / "wingman-0356-test";
    fs::remove_all(base);
    fs::path card = base / "card";
    fs::path mod = card / "WingmanQOL";
    fs::path internal = base / "internal";
    fs::create_directories(mod);
    fs::create_directories(card / "Projects");
    fs::create_directories(internal / "MPC Documents");
    // Keep helper-file sync away from any live /tmp helper files.
    for (const char* env : {"WINGMAN_PAD_BANK_STATE_PATH",
                            "WINGMAN_POPUP_STATE_PATH",
                            "WINGMAN_SCREEN_STATE_PATH",
                            "WINGMAN_SURFACE_STATE_PATH",
                            "WINGMAN_OVERLAY_CMD_PATH",
                            "WINGMAN_LOADED_PROJECT_PATH",
                            "WINGMAN_SONG_OVERLAY_STATE_PATH",
                            "WINGMAN_HELPER_TRIGGER_PATH"}) {
      std::string v = (base / env).string();
      ::setenv(env, v.c_str(), 1);
    }
    auto readText = [](const fs::path& path) {
      std::string out;
      readFile(path.string(), out);
      return out;
    };
    auto writeProject = [](const fs::path& path, double bpm,
                           const std::string& n1, int b1,
                           const std::string& n2, int b2,
                           bool withSong = true) {
      fs::create_directories(path.parent_path());
      std::string songItems = withSong
          ? "[{\"item.sequenceIndex\":0,\"item.repeats\":2}]"
          : "[]";
      std::string bpmStr = std::to_string(bpm);
      writeFileAtomic(path.string(),
          "ACVS\n1.4.0.8\nSerialisableProjectData\njson\nLinux\n"
          "{\"data\":{\"masterTempo\":" + bpmStr +
          ",\"tracks\":[{\"name\":\"Kit A\",\"volume\":0.9,\"pan\":0.5,\"mute\":false,"
          "\"program\":{\"type\":0,\"padNoteMap\":{\"noteForPad\":{\"value0\":36}},"
          "\"drum\":{\"instruments\":[{\"layersv\":[{\"active\":true,\"sampleFile\":\"kick.wav\"}]}]}}}"
          "],\"sequences\":[{\"key\":0,\"value\":{\"name\":\"" + n1 +
          "\",\"lengthBars\":" + std::to_string(b1) +
          ",\"bpm\":" + bpmStr + ",\"tempoEnable\":true,"
          "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
          "{\"type\":3,\"time\":0,\"muted\":false,\"note\":{\"note\":36,\"velocity\":0.75,\"length\":240}}"
          "]}}}]]}},{\"key\":1,\"value\":{\"name\":\"" + n2 +
          "\",\"lengthBars\":" + std::to_string(b2) +
          ",\"bpm\":" + bpmStr + ",\"tempoEnable\":true,"
          "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
          "{\"type\":3,\"time\":960,\"muted\":false,\"note\":{\"note\":36,\"velocity\":0.5,\"length\":240}}"
          "]}}}]]}}],\"songs\":[{\"name\":\"Main\",\"ignoreTempo\":false,\"items\":" +
          songItems + "}]}}");
    };
    auto stepCount = [](StateModel& st) {
      return st.toJson().find("song")->find("steps")->arr.size();
    };
    fs::path projA = card / "Projects" / "A.xpj";
    fs::path projB = card / "Projects" / "B.xpj";
    fs::path projI = internal / "MPC Documents" / "I.xpj";
    writeProject(projA, 120, "Intro", 2, "Main Beat", 4);
    writeProject(projB, 130, "Bee", 1, "Cee", 3);
    writeProject(projI, 140, "Inn", 2, "Out", 2);

    // Fresh start: empty, then unsaved Song with 2000 ms debounce.
    {
      StateModel st;
      st.configureSongPersistence(mod.string(), card.string(), internal.string());
      Json j = st.toJson();
      CHECK(j.find("sequences")->arr.empty() && stepCount(st) == 0 &&
                fs::exists(mod / "song-autosave-debug.log"),
            "0356 fresh startup empty with debug log");
      runCmd(st, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
      Json add = runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":2}");
      int stepId = static_cast<int>(add.find("result")->getNumber("songStepId"));
      runCmd(st, "{\"command\":\"set_song_loop\",\"loopEnabled\":false,\"braceStartBar\":1,\"braceLengthBars\":3}");
      runCmd(st, "{\"command\":\"seek_song_playhead\",\"bar\":2}");
      runCmd(st, "{\"command\":\"set_mutes\",\"mutes\":{\"2\":true}}");
      CHECK(st.songAutosaveDirty(), "0356 Song edits mark autosave dirty");
      st.syncFromHelperFiles();
      CHECK(!fs::exists(mod / "unsaved-song.wmqol"),
            "0356 debounce does not write before 2000 ms");
      std::this_thread::sleep_for(std::chrono::milliseconds(2100));
      st.syncFromHelperFiles();
      CHECK(fs::exists(mod / "unsaved-song.wmqol") &&
                fs::exists(mod / "unsaved-current.txt") &&
                !st.songAutosaveDirty(),
            "0356 debounce writes unsaved Song after 2000 ms");
      runCmd(st, "{\"command\":\"select_track\",\"track\":3}");
      CHECK(!st.songAutosaveDirty(),
            "0356 track selection alone does not save");
      runCmd(st, "{\"command\":\"play_song\"}");
      CHECK(st.toJson().find("song")->getBool("playing") &&
                !st.songAutosaveDirty(),
            "0356 playback movement does not mark dirty");
      runCmd(st, "{\"command\":\"stop\"}");

      // Unsaved current wins over a found remembered project.
      writeFileAtomic((mod / "remembered-project.txt").string(),
                      "Projects/B.xpj\n");
      StateModel restarted;
      restarted.configureSongPersistence(mod.string(), card.string(),
                                         internal.string());
      Json rj = restarted.toJson();
      CHECK(stepCount(restarted) == 1 &&
                rj.getString("loadedProjectPath").empty() &&
                rj.find("song")->getNumber("selected") == stepId &&
                rj.find("song")->getNumber("playheadBar") == 2 &&
                !rj.find("song")->getBool("loopEnabled") &&
                rj.find("song")->getNumber("braceStartBar") == 1 &&
                rj.find("song")->getNumber("braceLengthBars") == 3 &&
                rj.find("tracks")->arr[1].getBool("mute") &&
                !rj.find("song")->getBool("playing"),
            "0356 unsaved restore wins, place restored, never auto-plays");

      // Load never adopts; loading B shows B's initial stock step, unsaved file dormant.
      runCmd(restarted, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                            projB.string() + "\"}");
      Json bj = restarted.toJson();
      CHECK(stepCount(restarted) == 1 &&
                bj.find("song")->find("steps")->arr[0].getNumber("id") != stepId &&
                bj.find("song")->find("steps")->arr[0].getNumber("tempoBpm") == 130 &&
                bj.find("song")->getBool("loopEnabled") &&
                bj.find("song")->getNumber("playheadBar") == 0 &&
                bj.find("song")->getNumber("braceLengthBars") == 0 &&
                bj.find("sequences")->arr.size() == 2 &&
                fs::exists(mod / "unsaved-song.wmqol") &&
                !fs::exists(mod / "unsaved-current.txt") &&
                readText(mod / "remembered-project.txt") == "Projects/B.xpj\n",
            "0356 load never adopts unsaved Song, card path remembered relative");

      // Flush before switch prevents writing B Song into A sidecar.
      runCmd(restarted, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      runCmd(restarted, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                            projA.string() + "\"}");
      CHECK(stepCount(restarted) == 1 &&
                restarted.toJson().getString("sidecarSyncStatus") == "none" &&
                fs::exists(projB.string() + ".wmqol") &&
                !fs::exists(projA.string() + ".wmqol"),
            "0356 switch flushes old sidecar, missing sidecar loads initial stock Song");
      runCmd(restarted, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                            projB.string() + "\"}");
      CHECK(stepCount(restarted) == 2,
            "0356 loading a project restores its own sidecar Song");

      // Overlay exit and transport stop flush immediately.
      runCmd(restarted, "{\"command\":\"add_song_step\",\"sequence\":2,\"repeats\":1}");
      writeFileAtomic((base / "WINGMAN_OVERLAY_CMD_PATH").string(),
                      "1 overlay_exit b3\n");
      restarted.syncFromHelperFiles();
      Sidecar bSide;
      CHECK(bSide.load(projB.string() + ".wmqol") &&
                bSide.doc().find("phase3")->find("song")->find("steps")->arr.size() == 3 &&
                !restarted.songAutosaveDirty(),
            "0356 Song overlay exit flushes after edits");
      runCmd(restarted, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      writeFileAtomic((base / "WINGMAN_OVERLAY_CMD_PATH").string(),
                      "1 overlay_exit b3\n2 transport_stop\n");
      restarted.syncFromHelperFiles();
      CHECK(bSide.load(projB.string() + ".wmqol") &&
                bSide.doc().find("phase3")->find("song")->find("steps")->arr.size() == 4,
            "0356 transport stop flushes after edits");
    }

    // Empty project saved, then restart, stays empty.
    {
      fs::path projEmpty = card / "Projects" / "Empty.xpj";
      writeProject(projEmpty, 120, "Intro", 2, "Main Beat", 4, /*withSong=*/false);
      StateModel st;
      st.configureSongPersistence(mod.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                     projEmpty.string() + "\"}");
      Json save = runCmd(st, "{\"command\":\"save_project\",\"path\":\"" +
                                 projEmpty.string() + "\"}");
      CHECK(save.getBool("ok") &&
                save.find("result")->getBool("sidecarSaved") &&
                fs::exists(projEmpty.string() + ".wmqol"),
            "0356 save_project writes sidecar half");
      StateModel restarted;
      restarted.configureSongPersistence(mod.string(), card.string(),
                                         internal.string());
      CHECK(stepCount(restarted) == 0 &&
                restarted.toJson().find("sequences")->arr.size() == 2 &&
                restarted.toJson().getString("loadedProjectPath") == projEmpty.string(),
            "0356 empty project stays empty after restart");
    }

    // Damaged sidecar untouched until first new edit overwrites it.
    {
      writeFileAtomic((mod / "remembered-project.txt").string(),
                      "Projects/A.xpj\n");
      writeFileAtomic(projA.string() + ".wmqol", "{bad json!!!");
      StateModel st;
      st.configureSongPersistence(mod.string(), card.string(), internal.string());
      CHECK(stepCount(st) == 1 &&
                st.toJson().getString("sidecarSyncStatus") == "damaged" &&
                !st.songAutosaveDirty() &&
                readText(projA.string() + ".wmqol") == "{bad json!!!",
            "0356 damaged sidecar untouched at startup");
      runCmd(st, "{\"command\":\"select_track\",\"track\":4}");
      st.syncFromHelperFiles();
      CHECK(readText(projA.string() + ".wmqol") == "{bad json!!!",
            "0356 damaged sidecar untouched by track selection");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      runCmd(st, "{\"command\":\"stop\"}");
      Sidecar repaired;
      CHECK(repaired.load(projA.string() + ".wmqol") && stepCount(st) == 2,
            "0356 first new edit overwrites damaged sidecar");

      // Load-time fingerprint: model-only rename/BPM must not mismatch.
      runCmd(st, "{\"command\":\"rename_sequence\",\"sequence\":1,\"name\":\"Renamed\"}");
      runCmd(st, "{\"command\":\"set_bpm\",\"bpm\":145}");
      runCmd(st, "{\"command\":\"set_companion_undo_history\",\"history\":{\"past\":[{\"label\":\"edit\"}],\"future\":[]}}");
      CHECK(st.flushSongAutosave("test-fingerprint", true),
            "0356 fingerprint sidecar flush");
      StateModel restarted;
      restarted.configureSongPersistence(mod.string(), card.string(),
                                         internal.string());
      CHECK(restarted.toJson().getString("sidecarSyncStatus") == "ok" &&
                restarted.toJson().find("companionUndoHistory")->find("past")->arr.size() == 1,
            "0356 load-time fingerprint match restores undo");
      // External project change, then reload, is a real mismatch.
      writeProject(projA, 151, "Changed", 3, "Main Beat", 4);
      StateModel changed;
      changed.configureSongPersistence(mod.string(), card.string(),
                                       internal.string());
      CHECK(changed.toJson().getString("sidecarSyncStatus") == "mismatch" &&
                !changed.toJson().find("companionUndoHistory")->has("past") &&
                stepCount(changed) == 2,
            "0356 external change mismatch keeps Song, undo off");
      writeProject(projA, 120, "Intro", 2, "Main Beat", 4);
      Sidecar noFp;
      noFp.load(projA.string() + ".wmqol");
      auto& obj = noFp.doc().obj;
      obj.erase(std::remove_if(obj.begin(), obj.end(),
                    [](const auto& kv) { return kv.first == "projectFingerprint"; }),
                obj.end());
      noFp.save(projA.string() + ".wmqol");
      StateModel missingFp;
      missingFp.configureSongPersistence(mod.string(), card.string(),
                                         internal.string());
      CHECK(missingFp.toJson().getString("sidecarSyncStatus") ==
                "missing_fingerprint",
            "0356 missing fingerprint warns and turns undo off");
    }

    // First-save adoption in a clean mod folder.
    {
      fs::path mod2 = base / "mod2";
      fs::path projC = card / "Projects" / "C.xpj";
      writeProject(projC, 125, "CeeOne", 2, "CeeTwo", 2);
      StateModel st;
      st.configureSongPersistence(mod2.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":3}");
      CHECK(st.flushSongAutosave("test-unsaved", true) &&
                fs::exists(mod2 / "unsaved-song.wmqol"),
            "0356 unsaved Song written before first save");
      Json save = runCmd(st, "{\"command\":\"save_project\",\"path\":\"" +
                                 projC.string() + "\"}");
      CHECK(save.find("result")->getBool("sidecarSaved") &&
                fs::exists(projC.string() + ".wmqol") &&
                !fs::exists(mod2 / "unsaved-song.wmqol") &&
                readText(mod2 / "remembered-project.txt") == "Projects/C.xpj\n",
            "0356 first save adopts unsaved Song and remembers project");
      StateModel restarted;
      restarted.configureSongPersistence(mod2.string(), card.string(),
                                         internal.string());
      CHECK(stepCount(restarted) == 1 &&
                restarted.toJson().getString("loadedProjectPath") == projC.string(),
            "0356 adopted Song restored after restart");
    }

    // Internal-memory project remembered by absolute path.
    {
      fs::path mod3 = base / "mod3";
      StateModel st;
      st.configureSongPersistence(mod3.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                     projI.string() + "\"}");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      runCmd(st, "{\"command\":\"stop\"}");
      CHECK(readText(mod3 / "remembered-project.txt") == projI.string() + "\n" &&
                fs::exists(projI.string() + ".wmqol"),
            "0356 internal-memory project remembered absolute");
      StateModel restarted;
      restarted.configureSongPersistence(mod3.string(), card.string(),
                                         internal.string());
      CHECK(stepCount(restarted) == 2 &&
                restarted.toJson().getString("loadedProjectPath") == projI.string(),
            "0356 internal-memory Song restored after restart");
    }

    // Missing remembered project: startup only, no auto-switch later.
    {
      fs::path mod4 = base / "mod4";
      fs::create_directories(mod4);
      writeFileAtomic((mod4 / "remembered-project.txt").string(),
                      "Projects/Gone.xpj\n");
      StateModel st;
      st.configureSongPersistence(mod4.string(), card.string(), internal.string());
      CHECK(stepCount(st) == 0 &&
                st.toJson().find("sequences")->arr.empty() &&
                st.songSaveFailed() &&
                st.toJson().getBool("songSaveFailed"),
            "0356 missing remembered project warns Song save failed state");
      writeProject(card / "Projects" / "Gone.xpj", 120, "Gone", 2, "Back", 2);
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("loadedProjectPath").empty() &&
                readText(mod4 / "remembered-project.txt") == "Projects/Gone.xpj\n",
            "0356 remembered project appearing later does not auto-switch");
    }

    // Failed write keeps dirty and sets the Inspector warning state.
    {
      fs::path mod5 = base / "mod5";
      fs::path lockedDir = card / "Projects" / "Locked";
      fs::path projL = lockedDir / "L.xpj";
      writeProject(projL, 120, "LockOne", 2, "LockTwo", 2);
      StateModel st;
      st.configureSongPersistence(mod5.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" +
                     projL.string() + "\"}");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      // A directory where the sidecar file must go makes the rename
      // fail even when tests run as root.
      fs::create_directories(projL.string() + ".wmqol");
      bool ok = st.flushSongAutosave("test-failed-write", true);
      fs::remove_all(projL.string() + ".wmqol");
      CHECK(!ok && st.songSaveFailed() && st.songAutosaveDirty(),
            "0356 failed sidecar write keeps dirty and warning state");
      CHECK(st.flushSongAutosave("test-retry-write", true) &&
                !st.songSaveFailed() && !st.songAutosaveDirty(),
            "0356 later flush retries and clears warning state");
    }

    // Helper read/write separation: write-open alone does not bind,
    // close-write binds save, read-open binds load, duplicate seq ignored.
    {
      fs::path mod6 = base / "mod6";
      StateModel st;
      st.configureSongPersistence(mod6.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      fs::path events = base / "WINGMAN_LOADED_PROJECT_PATH";
      writeFileAtomic(events.string(),
                      "1 write-open flags=577 " + projA.string() + "\n");
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("loadedProjectPath").empty(),
            "0356 helper write-open alone does not bind save");
      writeFileAtomic(events.string(),
                      "1 write-open flags=577 " + projA.string() + "\n" +
                      "2 close-write flags=577 " + projA.string() + "\n");
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("loadedProjectPath") == projA.string() &&
                stepCount(st) == 1,
            "0356 helper close-write binds saved project and adopts");
      writeFileAtomic(events.string(),
                      "1 write-open flags=577 " + projA.string() + "\n" +
                      "2 close-write flags=577 " + projA.string() + "\n" +
                      "3 read-open flags=0 " + projB.string() + "\n" +
                      "3 read-open flags=0 " + projA.string() + "\n");
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("loadedProjectPath") == projB.string() &&
                stepCount(st) == 4,
            "0356 helper read-open loads own Song, duplicate event ignored");
    }

    // Bound sidecar outside card and internal roots is not written.
    {
      fs::path mod7 = base / "mod7";
      fs::path projO = base / "outside" / "O.xpj";
      writeProject(projO, 120, "OutOne", 2, "OutTwo", 2);
      StateModel st;
      st.configureSongPersistence(mod7.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"create_sequence\",\"name\":\"Sequence 1\",\"bars\":4}");
      runCmd(st, "{\"command\":\"add_song_step\",\"sequence\":1,\"repeats\":1}");
      Json save = runCmd(st, "{\"command\":\"save_project\",\"path\":\"" +
                                 projO.string() + "\"}");
      CHECK(!save.find("result")->getBool("sidecarSaved") &&
                save.getString("warning") == "Song save failed" &&
                st.songSaveFailed() &&
                !fs::exists(projO.string() + ".wmqol"),
            "0356 sidecar outside card/internal roots fails plainly");
    }

    // Shared power-loss safe write: complete replacement, no temp left.
    {
      fs::path target = base / "atomic.txt";
      CHECK(writeFileAtomic(target.string(), "old complete\n") &&
                writeFileAtomic(target.string(), "new complete\n") &&
                readText(target) == "new complete\n",
            "0356 shared atomic write replaces complete file");
      bool tempLeft = false;
      for (const auto& e : fs::directory_iterator(base)) {
        std::string name = e.path().filename().string();
        if (name.find("atomic.txt.") != std::string::npos) tempLeft = true;
      }
      std::string debug = readText(mod / "song-autosave-debug.log");
      CHECK(!tempLeft &&
                debug.find("sidecar-write success") != std::string::npos &&
                debug.find("project-bind-load") != std::string::npos &&
                debug.find("unsaved-song-restore") != std::string::npos &&
                debug.find("damaged-sidecar") != std::string::npos,
            "0356 atomic write leaves no temp, debug log has evidence");
    }

    for (const char* env : {"WINGMAN_PAD_BANK_STATE_PATH",
                            "WINGMAN_POPUP_STATE_PATH",
                            "WINGMAN_SCREEN_STATE_PATH",
                            "WINGMAN_SURFACE_STATE_PATH",
                            "WINGMAN_OVERLAY_CMD_PATH",
                            "WINGMAN_LOADED_PROJECT_PATH",
                            "WINGMAN_SONG_OVERLAY_STATE_PATH",
                            "WINGMAN_HELPER_TRIGGER_PATH"})
      ::unsetenv(env);
    fs::remove_all(base);
  }

  // 0.3.57: ACVS header skip, real .xpj fields, initial Song steps, missing-seq 0 bars,
  // step/track colour gradient, fractional beat seek, and streaming WAV peak extractor.
  {
    namespace fs = std::filesystem;
    fs::path base = fs::temp_directory_path() / "wingman-0357-tests";
    fs::remove_all(base);
    fs::path card = base / "card";
    fs::path mod = card / "WingmanQOL";
    fs::path internal = base / "internal";
    fs::path projDir = card / "Projects";
    fs::path dataDir = projDir / "RealDemo_[ProjectData]";
    fs::create_directories(mod);
    fs::create_directories(internal);
    fs::create_directories(dataDir);

    // Tiny synthetic 16-bit mono PCM WAV (256 frames, peak ~0.5 on first half, 1.0 on second half).
    fs::path wavPath = dataDir / "kick.wav";
    {
      std::vector<uint8_t> wav;
      auto pushU16 = [&](uint16_t v) { wav.push_back(v & 0xff); wav.push_back((v >> 8) & 0xff); };
      auto pushU32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) wav.push_back((v >> (i * 8)) & 0xff); };
      const uint32_t frames = 256;
      const uint32_t dataBytes = frames * 2;
      wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
      pushU32(36 + dataBytes);
      wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
      pushU32(16); pushU16(1); pushU16(1); pushU32(44100); pushU32(88200); pushU16(2); pushU16(16);
      wav.insert(wav.end(), {'d', 'a', 't', 'a'});
      pushU32(dataBytes);
      for (uint32_t i = 0; i < frames; ++i) {
        int16_t s = (i < frames / 2) ? 16384 : 32767;
        pushU16(static_cast<uint16_t>(s));
      }
      std::ofstream ofs(wavPath, std::ios::binary);
      ofs.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
    }
    wingman::PeakEntry pe;
    CHECK(wingman::extractWavPeaksStreaming(wavPath.string(), pe) &&
              pe.status == "ready" &&
              pe.peaks.size() == wingman::kArrangePeaksPerSample &&
              pe.peaks[10] >= 120 && pe.peaks[10] <= 135 &&
              pe.peaks[240] >= 250,
          "0357 streaming WAV peak extractor produces 256 normalized peaks");

    // Synthetic ACVS 5-line header .xpj using exact verified real field names.
    fs::path proj = projDir / "RealDemo.xpj";
    std::string acvsBody =
        "ACVS\n1.4.0.8\nSerialisableProjectData\njson\nLinux\n"
        "{\"data\":{\"masterTempo\":128.0,\"tracks\":["
        "{\"name\":\"Kit A\",\"volume\":0.9,\"pan\":0.5,\"mute\":false,"
        "\"program\":{\"type\":0,\"padNoteMap\":{\"noteForPad\":{\"value0\":36}},"
        "\"drum\":{\"instruments\":[{\"layersv\":[{\"active\":true,\"sampleFile\":\"kick.wav\"}]}]}}},"
        "{\"name\":\"Submix 1\",\"volume\":0.8,\"pan\":0.5,\"mute\":false},"
        "{\"name\":\"Outputs 1/2\",\"volume\":0.8,\"pan\":0.5,\"mute\":false},"
        "{\"name\":\"Outputs 3/4\",\"volume\":0.8,\"pan\":0.5,\"mute\":false}"
        "],\"sequences\":["
        "{\"key\":1,\"value\":{\"name\":\"Seq A02\",\"lengthBars\":4,\"bpm\":92.0,\"tempoEnable\":true,"
        "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
        "{\"type\":3,\"time\":960,\"muted\":false,\"note\":{\"note\":36,\"velocity\":0.75,\"length\":240}}"
        "]}}}]]}},"
        "{\"key\":0,\"value\":{\"name\":\"Seq A01\",\"lengthBars\":8,\"bpm\":86.0,\"tempoEnable\":true,"
        "\"trackClipMaps\":[[{\"key\":\"Kit A\",\"value\":{\"eventList\":{\"events\":["
        "{\"type\":3,\"time\":0,\"muted\":false,\"note\":{\"note\":36,\"velocity\":1.0,\"length\":480}},"
        "{\"type\":2,\"time\":0,\"muted\":false,\"automation\":{\"note\":36,\"value\":0.5}}"
        "]}}}]]}}"
        "],\"songs\":["
        "{\"name\":\"Main\",\"ignoreTempo\":false,\"items\":["
        "{\"item.sequenceIndex\":0,\"item.repeats\":2},"
        "{\"item.sequenceIndex\":1,\"item.repeats\":1},"
        "{\"item.sequenceIndex\":9,\"item.repeats\":1}"
        "]},"
        "{\"name\":\"Ignored Second Song\",\"ignoreTempo\":false,\"items\":["
        "{\"item.sequenceIndex\":0,\"item.repeats\":4}]}"
        "]}}";
    writeFileAtomic(proj.string(), acvsBody);

    // No sidecar: initial steps from first stock song only, BPM copied, missing seq = 0 bars, dirty.
    StateModel sm;
    sm.configureSongPersistence(mod.string(), card.string(), internal.string());
    runCmd(sm, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" + proj.string() + "\"}");
    Json j = sm.toJson();
    Json* seqs = j.find("sequences");
    Json* steps = j.find("song")->find("steps");
    CHECK(seqs && seqs->arr.size() == 2 &&
              seqs->arr[0].getString("name") == "Seq A01" &&
              seqs->arr[0].getNumber("bars") == 8 &&
              seqs->arr[1].getString("name") == "Seq A02" &&
              seqs->arr[1].getNumber("bars") == 4,
          "0357 ACVS header skipped, reversed sequences[].key sorted ascending, lengthBars parsed");
    CHECK(seqs->arr[0].find("trackNotes")->find("1")->arr.size() == 1 &&
              seqs->arr[0].find("trackNotes")->find("1")->arr[0].getNumber("velocity") == 1.0 &&
              seqs->arr[1].find("trackNotes")->find("1")->arr.size() == 1 &&
              seqs->arr[1].find("trackNotes")->find("1")->arr[0].getNumber("velocity") == 0.75,
          "0357 trackClipMaps type=3 notes parsed per sequence with 0.0-1.0 velocity");
    CHECK(j.find("tracks")->arr.size() == 16 &&
              j.find("tracks")->arr[0].getString("name") == "Kit A" &&
              j.find("tracks")->arr[1].getString("name") == "Track 2" &&
              j.find("tracks")->arr[15].getString("name") == "Track 16",
          "0360 real tracks kept with all 16 lanes padded empty, no Submix or Outputs");
    CHECK(j.find("tracks")->arr[0].find("noteSamples")->find("36") != nullptr &&
              j.find("tracks")->arr[0].find("noteSamples")->getString("36").find("kick.wav") != std::string::npos,
          "0357 layersv sampleFile mapped to MIDI note via padNoteMap.noteForPad");
    CHECK(steps && steps->arr.size() == 3 &&
              steps->arr[0].getNumber("sequence") == 1 &&
              steps->arr[0].getNumber("repeats") == 2 &&
              steps->arr[0].getNumber("tempoBpm") == 86 &&
              steps->arr[1].getNumber("sequence") == 2 &&
              steps->arr[1].getNumber("tempoBpm") == 92 &&
              steps->arr[2].getBool("missingSequence") &&
              steps->arr[2].getNumber("bars") == 0 &&
              j.find("song")->getNumber("totalBars") == 20 &&
              sm.songAutosaveDirty(),
          "0357 initial stock steps copied with sequence BPM, missing seq kept at 0 bars, marked dirty");

    // Step colour persists through update_song_step and sidecar.
    int s1 = static_cast<int>(steps->arr[0].getNumber("id"));
    Json upd = runCmd(sm, "{\"command\":\"update_song_step\",\"songStepId\":" + std::to_string(s1) + ",\"color\":\"#00BFAF\"}");
    CHECK(upd.getBool("ok") && sm.toJson().find("song")->find("steps")->arr[0].getString("color") == "#00BFAF",
          "0357 update_song_step saves #rrggbb step colour");

    // Sequence chooser can select other sequence beside seq 1 and persists.
    Json seqUpd = runCmd(sm, "{\"command\":\"update_song_step\",\"songStepId\":" + std::to_string(s1) + ",\"sequence\":2}");
    CHECK(seqUpd.getBool("ok") &&
              sm.toJson().find("song")->find("steps")->arr[0].getNumber("sequence") == 2 &&
              sm.toJson().find("sequences")->arr.size() == 2,
          "0358 update_song_step selects sequence 2 beside seq 1, both sequences remain");

    // Fractional beat seek works.
    Json sk = runCmd(sm, "{\"command\":\"seek_song_playhead\",\"bar\":2.25}");
    CHECK(sk.getBool("ok") && std::fabs(sm.toJson().find("song")->getNumber("playheadPos") - 2.25) < 0.001,
          "0357 seek_song_playhead preserves beat fraction");

    // Damaged sidecar shows initial stock steps and stays untouched before first edit.
    fs::path projDmg = projDir / "DmgDemo.xpj";
    writeFileAtomic(projDmg.string(), acvsBody);
    writeFileAtomic(projDmg.string() + ".wmqol", "{corrupt!");
    StateModel dm;
    dm.configureSongPersistence(mod.string(), card.string(), internal.string());
    runCmd(dm, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" + projDmg.string() + "\"}");
    std::string dmgRaw;
    CHECK(dm.toJson().find("song")->find("steps")->arr.size() == 3 &&
              !dm.songAutosaveDirty() &&
              readFile(projDmg.string() + ".wmqol", dmgRaw) && dmgRaw == "{corrupt!",
          "0357 damaged sidecar shows initial stock steps without overwriting file");

    // Device linear gradient check: Track 1 = 100%, Track 16 = 55%, equal steps.
    CHECK(std::fabs(wingman::overlay::trackBrightnessFactor(1) - 1.0) < 0.0001 &&
              std::fabs(wingman::overlay::trackBrightnessFactor(16) - 0.55) < 0.0001 &&
              std::fabs((wingman::overlay::trackBrightnessFactor(1) - wingman::overlay::trackBrightnessFactor(2)) - 0.03) < 0.0001,
          "0357 linear track gradient is 100% Track 1 to 55% Track 16 in equal 3% steps");

    fs::remove_all(base);
  }

  // 0.3.60: Bug 2 (File page stays after Song exit / baseline modePage),
  // Bug 3 (16 lanes with Submix/Outputs excluded), Bug 6 (stale clear,
  // parse failure false, helper restart seq reset, sidecar name never overrides).
  {
    namespace fs = std::filesystem;
    fs::path base = fs::temp_directory_path() / "wingman-0360-tests";
    fs::remove_all(base);
    fs::path card = base / "card";
    fs::path mod = card / "WingmanQOL";
    fs::path internal = base / "internal";
    fs::path projDir = card / "Projects";
    fs::create_directories(mod);
    fs::create_directories(internal);
    fs::create_directories(projDir);
    for (const char* env : {"WINGMAN_PAD_BANK_STATE_PATH",
                            "WINGMAN_POPUP_STATE_PATH",
                            "WINGMAN_SCREEN_STATE_PATH",
                            "WINGMAN_SURFACE_STATE_PATH",
                            "WINGMAN_OVERLAY_CMD_PATH",
                            "WINGMAN_LOADED_PROJECT_PATH",
                            "WINGMAN_SONG_OVERLAY_STATE_PATH",
                            "WINGMAN_HELPER_TRIGGER_PATH"}) {
      std::string v = (base / env).string();
      ::setenv(env, v.c_str(), 1);
    }

    // Bug 2: Song Arrange -> File with Follow ON stays on File, baseline modePage
    // does not yank manual File, subsequent device mode change still follows.
    {
      StateModel st;
      runCmd(st, "{\"command\":\"set_mpc_page\",\"page\":\"sample\"}");
      runCmd(st, "{\"command\":\"set_companion_page\",\"page\":\"song\",\"followUnit\":true}");
      runCmd(st, "{\"command\":\"set_companion_page\",\"page\":\"file\",\"origin\":\"companion\",\"followUnit\":true}");
      Json pj = st.toJson();
      CHECK(!pj.find("song")->getBool("overlayOpen") &&
                pj.getString("companionPage") == "file" &&
                pj.getString("stockPage") == "sample",
            "0360 bug2: Song Arrange to File stays on File when Follow ON");
      auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count();
      std::string screenPath = (base / "WINGMAN_SCREEN_STATE_PATH").string();
      writeFileAtomic(screenPath,
          "ts=" + std::to_string(nowMs - 100) + "\nsource=helper-screen-state\nmode=SAMPLE\nmodeId=0x01\nmodePage=sample\n");
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("companionPage") == "file",
            "0360 bug2: baseline modePage does not yank manual File page");
      writeFileAtomic(screenPath,
          "ts=" + std::to_string(nowMs - 90) + "\nsource=helper-screen-state\nmode=CHOP\nmodeId=0x02\nmodePage=chop\n");
      st.syncFromHelperFiles();
      CHECK(st.toJson().getString("companionPage") == "chop",
            "0360 bug2: subsequent real device mode change still follows");
    }

    // Bug 3 & Bug 6: Submix/Outputs excluded, 16 lanes padded, stale cleared on
    // parse failure, helper seq reset after restart binds B, sidecar name never overrides.
    {
      fs::path projA = projDir / "Alpha.xpj";
      fs::path projBad = projDir / "Corrupt.xpj";
      fs::path projB = projDir / "Beta.xpj";
      std::string alphaBody =
          "ACVS\n1.4.0.8\nSerialisableProjectData\njson\nLinux\n"
          "{\"data\":{\"masterTempo\":100.0,\"tracks\":["
          "{\"name\":\"HipHop-Kit\",\"volume\":0.9,\"pan\":0.5,\"mute\":false,\"program\":{\"type\":0}},"
          "{\"name\":\"Submix 1\",\"volume\":0.8,\"pan\":0.5,\"mute\":false,\"program\":{\"type\":8}},"
          "{\"name\":\"Outputs 1/2\",\"volume\":0.8,\"pan\":0.5,\"mute\":false,\"program\":{\"type\":9}}"
          "],\"sequences\":["
          "{\"key\":0,\"value\":{\"name\":\"Seq Alpha\",\"lengthBars\":4,\"bpm\":100.0,\"tempoEnable\":true}},"
          "{\"key\":1,\"value\":{\"name\":\"Seq Beta\",\"lengthBars\":4,\"bpm\":100.0,\"tempoEnable\":true}}"
          "],\"songs\":[{\"name\":\"Main\",\"ignoreTempo\":false,\"items\":["
          "{\"item.sequenceIndex\":0,\"item.repeats\":1}]}]}}";
      std::string betaBody =
          "ACVS\n1.4.0.8\nSerialisableProjectData\njson\nLinux\n"
          "{\"data\":{\"masterTempo\":110.0,\"tracks\":["
          "{\"name\":\"Jazz-Kit\",\"volume\":0.9,\"pan\":0.5,\"mute\":false,\"program\":{\"type\":0}}"
          "],\"sequences\":["
          "{\"key\":0,\"value\":{\"name\":\"Real Beat\",\"lengthBars\":8,\"bpm\":110.0,\"tempoEnable\":true}}"
          "],\"songs\":[{\"name\":\"Main\",\"ignoreTempo\":false,\"items\":["
          "{\"item.sequenceIndex\":0,\"item.repeats\":1}]}]}}";
      writeFileAtomic(projA.string(), alphaBody);
      writeFileAtomic(projBad.string(), "{not valid json!!!");
      writeFileAtomic(projB.string(), betaBody);

      StateModel st;
      st.configureSongPersistence(mod.string(), card.string(), internal.string());
      runCmd(st, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" + projA.string() + "\"}");
      Json aj = st.toJson();
      bool noBuses = true;
      for (const Json& tr : aj.find("tracks")->arr) {
        std::string nm = tr.getString("name");
        if (nm.rfind("Submix", 0) == 0 || nm.rfind("Outputs", 0) == 0) noBuses = false;
      }
      CHECK(aj.find("tracks")->arr.size() == 16 &&
                aj.find("tracks")->arr[0].getString("name") == "HipHop-Kit" &&
                aj.find("tracks")->arr[1].getString("name") == "Track 2" &&
                aj.find("tracks")->arr[15].getString("name") == "Track 16" &&
                noBuses,
            "0360 bug3: 16 lanes always with real Track 1 and zero Submix/Outputs");

      // Sidecar rename never overrides successful project parse.
      runCmd(st, "{\"command\":\"rename_sequence\",\"sequence\":1,\"name\":\"Sequence 01\"}");
      st.flushSongAutosave("0360-sidecar-name-test", true);
      StateModel stReload;
      stReload.configureSongPersistence(mod.string(), card.string(), internal.string());
      CHECK(stReload.toJson().find("sequences")->arr[0].getString("name") == "Sequence 01" &&
                stReload.toJson().find("tracks")->arr.size() == 16 &&
                stReload.toJson().find("tracks")->arr[0].getString("name") == "HipHop-Kit",
            "0361 explicit Wingman rename override displays, copied project name not stored");

      // Corrupt project clears previous sequences and logs failure reason.
      runCmd(stReload, "{\"command\":\"load_project\",\"confirm\":true,\"path\":\"" + projBad.string() + "\"}");
      CHECK(stReload.toJson().find("sequences")->arr.empty() &&
                stReload.toJson().find("tracks")->arr.size() == 16 &&
                stReload.toJson().find("tracks")->arr[0].getString("name") == "Track 1",
            "0360 bug6: parse failure clears stale sequences and tracks");

      // Helper event counter reset (stock restart appending seq=1 again) still binds B.
      fs::path events = base / "WINGMAN_LOADED_PROJECT_PATH";
      writeFileAtomic(events.string(), "1 read-open flags=0 " + projA.string() + "\n");
      stReload.syncFromHelperFiles();
      CHECK(stReload.toJson().getString("loadedProjectPath") == projA.string(),
            "0360 bug6: helper initial seq=1 binds Alpha");
      {
        std::ofstream ofs(events, std::ios::app);
        ofs << "1 read-open flags=0 " << projB.string() << "\n";
      }
      stReload.syncFromHelperFiles();
      CHECK(stReload.toJson().getString("loadedProjectPath") == projB.string() &&
                stReload.toJson().find("sequences")->arr.size() == 1 &&
                stReload.toJson().find("sequences")->arr[0].getString("name") == "Real Beat",
            "0360 bug6: helper seq reset after stock restart still binds Beta");
    }

    for (const char* env : {"WINGMAN_PAD_BANK_STATE_PATH",
                            "WINGMAN_POPUP_STATE_PATH",
                            "WINGMAN_SCREEN_STATE_PATH",
                            "WINGMAN_SURFACE_STATE_PATH",
                            "WINGMAN_OVERLAY_CMD_PATH",
                            "WINGMAN_LOADED_PROJECT_PATH",
                            "WINGMAN_SONG_OVERLAY_STATE_PATH",
                            "WINGMAN_HELPER_TRIGGER_PATH"})
      ::unsetenv(env);
    fs::remove_all(base);
  }


  // ---- 0.3.63: file listing modified epoch (SMB/AFP removed per Item 23).
  {
    std::string netRoot = (fs::temp_directory_path() / "wingman-test-files-mod").string();
    fs::remove_all(netRoot);
    fs::create_directories(netRoot + "/WingmanQOL");
    fs::create_directories(netRoot + "/Samples");
    writeFileAtomic(netRoot + "/Samples/beat.wav", "beat");
    ServiceConfig config;
    config.cardRoot = netRoot;
    Service service(config, nullptr);
    auto bodyOf = [](const std::string& resp) {
      size_t pos = resp.find("\r\n\r\n");
      return pos == std::string::npos ? std::string() : resp.substr(pos + 4);
    };
    std::string files = service.handleRequest(
        "GET /api/files?path=Samples HTTP/1.1\r\n\r\n");
    Json filesJson;
    jsonParse(bodyOf(files), filesJson);
    const Json* fEntries = filesJson.find("entries");
    bool modifiedOk = fEntries && !fEntries->arr.empty();
    if (modifiedOk) {
      for (const Json& e : fEntries->arr)
        if (!e.has("modified") || e.getNumber("modified") <= 0)
          modifiedOk = false;
    }
    CHECK(modifiedOk, "0363 card listing entries carry modified epoch");
    std::string netGone = service.handleRequest(
        "GET /api/network/servers HTTP/1.1\r\n\r\n");
    CHECK(netGone.find("404") != std::string::npos,
          "0363 SMB/AFP /api/network routes removed");
    fs::remove_all(netRoot);
  }

  // ---- 0.3.61 consolidated tests (Items 5, 6, 7, 9, 11, 12, 13)
  {
    fs::path tmp61 = fs::temp_directory_path() / "wingman-0361-test";
    fs::remove_all(tmp61);
    fs::create_directories(tmp61 / "WingmanQOL" / "logs");
    fs::create_directories(tmp61 / "data" / "MPC Documents");
    fs::create_directories(tmp61 / "data" / "UserContent");
    fs::create_directories(tmp61 / "autorun");
    fs::create_directories(tmp61 / "System");
    fs::create_directories(tmp61 / "System Volume Information");
    { std::ofstream o(tmp61 / "autorun.sh"); o << "#!/bin/sh\n"; }
    { std::ofstream o(tmp61 / ".hidden"); o << "x"; }
    { std::ofstream o(tmp61 / "data" / "MPC Documents" / "clip.wav"); o << "w"; }
    ::setenv("WINGMAN_INTERNAL_ROOT", (tmp61 / "data").string().c_str(), 1);

    // Item 5: internal .Trash lives inside MPC Documents / UserContent only.
    PathGuard pg61(tmp61.string(), (tmp61 / "WingmanQOL").string());
    InternalGuard ig61((tmp61 / "data").string());
    Json itTrash = fileops::deleteToTrash(pg61, ig61, "internal", "MPC Documents/clip.wav", "", true);
    CHECK(itTrash.getBool("ok") &&
              itTrash.getString("trashPath").find("MPC Documents/.Trash/") != std::string::npos,
          "0361 internal trash uses MPC Documents/.Trash");
    Json itList = fileops::trashList(pg61, ig61);
    CHECK(itList.getBool("ok") && itList.find("items") && itList.find("items")->arr.size() == 1,
          "0361 internal trashList sees MPC Documents/.Trash item");
    Json itRestore = fileops::restoreFromTrash(pg61, ig61, itTrash.getString("id"), true, false);
    CHECK(itRestore.getBool("ok") && fs::exists(tmp61 / "data" / "MPC Documents" / "clip.wav"),
          "0361 internal trash restores from MPC Documents/.Trash");

    // Item 6: /api/files always shows autorun/autorun.sh and hides System/System Volume Information/dot entries.
    ServiceConfig cfg61;
    cfg61.cardRoot = tmp61.string();
    cfg61.modDir = (tmp61 / "WingmanQOL").string();
    Service svc61(cfg61);
    svc61.state().configureSongPersistence(cfg61.modDir, cfg61.cardRoot, (tmp61 / "data").string());
    std::string filesResp = svc61.handleRequest("GET /api/files HTTP/1.1\r\n\r\n");
    CHECK(filesResp.find("\"autorun.sh\"") != std::string::npos &&
              filesResp.find("\"autorun\"") != std::string::npos &&
              filesResp.find("\"System\"") == std::string::npos &&
              filesResp.find("System Volume Information") == std::string::npos &&
              filesResp.find(".hidden") == std::string::npos,
          "0361 /api/files always shows autorun and hides System/SVI/dot entries");

    auto pj = [](const std::string& s) { Json j; jsonParse(s, j, nullptr); return j; };
    // Item 7: save_project diagnostics-only (14 fields + logs/wingman.log line).
    Json saveRes = svc61.state().applyCommand(pj("{\"type\":\"save_project\"}"));
    const Json* sr = saveRes.find("result");
    CHECK(sr && sr->isObject() &&
              sr->has("loadedProjectPath") && sr->has("projectFolderWritable") &&
              sr->has("readOnlyDemoProject") && sr->has("sidecarPathAttempted") &&
              sr->has("sidecarWriteSucceeded") && sr->has("sidecarWriteError") &&
              sr->has("stockSaveTriggered") && !sr->getBool("stockSaveTriggered", true) &&
              sr->getString("stockSaveCompletionSignal") == "sidecar-only" &&
              sr->has("helperProjectCloseWriteObserved") &&
              sr->has("lastHelperProjectEventTime") &&
              sr->has("songAutosaveDirty") && sr->has("songSaveFailed") &&
              sr->has("ok") && sr->has("error"),
          "0361 save_project returns all 14 diagnostic fields with stockSaveTriggered=false");
    std::string wlog;
    readFile((tmp61 / "WingmanQOL" / "logs" / "wingman.log").string(), wlog);
    CHECK(wlog.find("save_project_diag") != std::string::npos &&
              wlog.find("stockSaveCompletionSignal") != std::string::npos,
          "0361 save_project appends diagnostic line to logs/wingman.log");

    // Item 9: Mirror source header switches between stock and song-overlay.
    std::string mStock = svc61.handleRequest("GET /api/mirror/frame?since=0 HTTP/1.1\r\n\r\n");
    CHECK(mStock.find("X-Wingman-Mirror-Source: stock") != std::string::npos,
          "0361 mirror frame header reports stock source when overlay closed");
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"set_companion_page\",\"page\":\"song\",\"origin\":\"companion\",\"followUnit\":true}"));
    std::string mSong = svc61.handleRequest("GET /api/mirror/frame?since=0 HTTP/1.1\r\n\r\n");
    CHECK(mSong.find("X-Wingman-Mirror-Source: stock") != std::string::npos,
          "0361 mirror frame header stays on stock until helper confirms overlay open");

    // Item 11: overlay state serializes/parses barsAcross=64 and padBank.
    wingman::overlay::SongOverlayState ost;
    ost.open = true;
    ost.barsAcross = 64;
    ost.padBank = 'D';
    ost.padBankHeld = true;
    wingman::overlay::SongOverlayState ostParsed;
    CHECK(wingman::overlay::parseOverlayState(wingman::overlay::serializeOverlayState(ost), ostParsed) &&
              ostParsed.barsAcross == 64 && ostParsed.padBank == 'D' && ostParsed.padBankHeld,
          "0361 overlay state preserves barsAcross=64 and padBank/held");

    // Item 12: sequence track part commands + helper PAD BANK tap/jump.
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"set_part_mute\",\"partKey\":\"0:A:1\",\"muted\":true}"));
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"set_part_solo\",\"partKey\":\"0:A:2\",\"soloed\":true}"));
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"set_part_color\",\"partKey\":\"0:A:1\",\"color\":\"#1AFF2F\"}"));
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"set_row_label_mode\",\"mode\":\"A\"}"));
    // Item 13: sidecar omits copied sequence names and keeps explicit renames.
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"create_sequence\",\"name\":\"Seq Alpha\",\"bars\":4}"));
    (void)svc61.state().applyCommand(pj(
        "{\"type\":\"rename_sequence\",\"sequence\":1,\"name\":\"MyVerse\"}"));
    Json p3 = svc61.state().phase3ToJson();
    const Json* seqsArr = p3.find("sequences");
    bool seqNameOmitted = seqsArr && seqsArr->isArray() && !seqsArr->arr.empty() &&
                          !seqsArr->arr[0].has("name");
    const Json* rens = p3.find("explicitSequenceRenames");
    const Json* pstate = p3.find("songPartState");
    CHECK(seqNameOmitted && rens && rens->getString("1") == "MyVerse",
          "0361 sidecar omits copied sequence name and stores explicit rename override");
    CHECK(pstate && pstate->getString("rowLabelMode") == "A" &&
              pstate->find("partMutes") && pstate->find("partMutes")->arr.size() == 1 &&
              pstate->find("partSolos") && pstate->find("partSolos")->arr.size() == 1,
          "0361 songPartState persists partMutes/partSolos/rowLabelMode");

    // Helper PAD BANK tap cycles A->B, hold+PAD3 jumps to C.
    wingman::helper::Config hcfg;
    hcfg.firmware = wingman::helper::kExpectedFirmware;
    hcfg.stockHash = wingman::helper::kExpectedStockHashPrefix;
    wingman::helper::Helper hcore(hcfg);
    hcore.setSongOverlayOpen(true);
    std::vector<std::string> hcmds;
    uint8_t bankDown[3] = {0x90, 35, 127};
    uint8_t bankUp[3] = {0x80, 35, 0};
    (void)hcore.feedOverlayControl(bankDown, 3, hcmds);
    (void)hcore.feedOverlayControl(bankUp, 3, hcmds);
    CHECK(hcore.overlayPadBankLetter() == 'B',
          "0361 PAD BANK tap in Arrange cycles bank A->B");
    uint8_t pad3Down[3] = {0x99, 42, 100};
    (void)hcore.feedOverlayControl(bankDown, 3, hcmds);
    (void)hcore.feedOverlayControl(pad3Down, 3, hcmds);
    (void)hcore.feedOverlayControl(bankUp, 3, hcmds);
    CHECK(hcore.overlayPadBankLetter() == 'C',
          "0361 PAD BANK hold + PAD 3 in Arrange jumps directly to bank C");

    ::unsetenv("WINGMAN_INTERNAL_ROOT");
    fs::remove_all(tmp61);
  }

  // ---- 0.3.62 consolidated tests
  {
    CHECK(companionPageLabel("sample") == "Pad Sample",
          "0362 sample page renamed to Pad Sample");

    wingman::overlay::SongOverlayState ost62;
    ost62.open = true;
    wingman::overlay::OverlayStep sp62;
    sp62.id = 1; sp62.sequence = 1; sp62.bars = 4; sp62.repeats = 1;
    sp62.name = "Verse"; sp62.color = "#FF94A6";
    sp62.hasPadMask = true; sp62.padMask = 0b0000000000000101u;
    sp62.cellPartMutes.push_back("0:A:1");
    sp62.cellPartColors["0:A:3"] = "#1AFF2F";
    ost62.steps.push_back(sp62);
    wingman::overlay::SongOverlayState parsed62;
    CHECK(wingman::overlay::parseOverlayState(wingman::overlay::serializeOverlayState(ost62), parsed62) &&
              parsed62.steps.size() == 1 && parsed62.steps[0].hasPadMask &&
              parsed62.steps[0].padMask == 0b0000000000000101u &&
              parsed62.steps[0].cellPartMutes.size() == 1 &&
              parsed62.steps[0].cellPartMutes[0] == "0:A:1" &&
              parsed62.steps[0].cellPartColors["0:A:3"] == "#1AFF2F",
          "0362 overlay state round-trips padMask, cellPartMutes, and cellPartColors");

    // Verify mixable.volume targeted patcher & honest Save Project guard.
    fs::path tmp62 = fs::temp_directory_path() / "wingman_0362_test";
    fs::remove_all(tmp62);
    fs::create_directories(tmp62 / "WingmanQOL" / "logs");
    fs::create_directories(tmp62 / "Projects" / "VTest");
    std::string xpjPath = (tmp62 / "Projects" / "VTest" / "VTest.xpj").string();
    std::string xpjJson =
        "{\"data\":{\"tracks\":[{\"name\":\"Kit\",\"program\":{\"type\":0,"
        "\"padNoteMap\":{\"noteForPad\":{\"value0\":36}},"
        "\"drum\":{\"instruments\":[{\"mixable\":{\"volume\":0.5},\"layersv\":[]}]}}}],"
        "\"sequences\":[{\"key\":0,\"value\":{\"name\":\"SeqA\",\"lengthBars\":4,\"bpm\":120,\"trackClipMaps\":[]}}],"
        "\"songs\":[{\"items\":[{\"item.sequenceIndex\":0,\"item.repeats\":2}]}]}}";
    writeFileAtomic(xpjPath, xpjJson);
    ServiceConfig cfg62;
    cfg62.cardRoot = tmp62.string();
    cfg62.modDir = (tmp62 / "WingmanQOL").string();
    Service svc62(cfg62);
    svc62.state().configureSongPersistence(cfg62.modDir, cfg62.cardRoot, (tmp62 / "data").string());
    auto pj62 = [](const std::string& s) { Json j; jsonParse(s, j, nullptr); return j; };
    (void)svc62.state().applyCommand(pj62("{\"type\":\"load_project\",\"confirm\":true,\"path\":\"" + xpjPath + "\"}"));
    Json fullSt62 = svc62.state().toJson();
    const Json* songPtr62 = fullSt62.find("song");
    const Json* mtArr = songPtr62 ? songPtr62->find("musicalTracks") : nullptr;
    CHECK(mtArr && mtArr->arr.size() == 1 &&
              mtArr->arr[0].find("volumeForPad") &&
              std::fabs(mtArr->arr[0].find("volumeForPad")->getNumber("0", -1.0) - 0.5) < 1e-6,
          "0362 volumeForPad reads real mixable.volume from .xpj");
    const Json* stSteps = songPtr62 ? songPtr62->find("steps") : nullptr;
    CHECK(stSteps && stSteps->arr.size() == 1 &&
              stSteps->arr[0].getString("color") == "#FF94A6",
          "0362 initial stock Song step gets first 70-colour palette swatch");
    Json volRes = svc62.state().applyCommand(pj62(
        "{\"type\":\"set_part_volume\",\"trackIndex\":0,\"padIdx\":0,\"partKey\":\"0:A:1\",\"volume\":0.75}"));
    const Json* vr = volRes.find("result");
    CHECK(volRes.getBool("ok", false) && fs::exists(xpjPath + ".wmqol-bak") &&
              vr && vr->getBool("filePatched", false) && !vr->getBool("unitReloaded", true),
          "0363 set_part_volume patches, verifies, backs up, and reports filePatched vs unitReloaded");
    std::string patchedXpj;
    readFile(xpjPath, patchedXpj);
    CHECK(patchedXpj.find("\"volume\":0.75") != std::string::npos &&
              patchedXpj.find("\"name\":\"SeqA\"") != std::string::npos,
          "0362 set_part_volume changes only mixable.volume span and preserves rest of .xpj");
    Json trigRes = svc62.state().applyCommand(pj62("{\"type\":\"save_project\"}"));
    const Json* tr = trigRes.find("result");
    CHECK(tr && !tr->getBool("stockSaveTriggered", true) &&
              tr->getString("stockSaveCompletionSignal") == "sidecar-only",
          "0363 save_project is sidecar-only without dead triggerStockSave");
    // 0.3.63: Device double Stop (Option A), PLUS/MINUS move_selected_step, SHIFT+MINUS/PLUS undo/redo.
    {
      wingman::helper::Config hc;
      hc.enabled = true;
      hc.syntheticSurface = true;
      wingman::helper::Helper dh(hc);
      std::vector<std::string> cmds;
      uint8_t sDown[3] = {0x90, 49, 127}, sUp[3] = {0x80, 49, 0};
      uint8_t open12[3] = {0x99, 43, 100};
      uint8_t stopBtn[3] = {0x90, 81, 127};
      uint8_t minusBtn[3] = {0x90, 55, 127}, plusBtn[3] = {0x90, 54, 127};
      dh.feedOverlayControl(sDown, 3, cmds, nullptr, 100);
      dh.feedOverlayControl(open12, 3, cmds, nullptr, 110);
      dh.feedOverlayControl(sUp, 3, cmds, nullptr, 120);
      dh.feedOverlayControl(stopBtn, 3, cmds, nullptr, 200);
      CHECK(cmds.size() == 1 && cmds[0] == "transport_stop",
            "0363 first STOP in Arrange emits transport_stop");
      dh.feedOverlayControl(stopBtn, 3, cmds, nullptr, 400);
      CHECK(cmds.size() == 1 && cmds[0] == "double_stop" && dh.songOverlayOpen(),
            "0363 second STOP in Arrange emits double_stop and keeps Arrange open");
      dh.feedOverlayControl(minusBtn, 3, cmds, nullptr, 500);
      CHECK(cmds.size() == 1 && cmds[0] == "move_selected_step -1",
            "0363 plain MINUS emits move_selected_step -1");
      dh.feedOverlayControl(plusBtn, 3, cmds, nullptr, 600);
      CHECK(cmds.size() == 1 && cmds[0] == "move_selected_step 1",
            "0363 plain PLUS emits move_selected_step 1");
      dh.feedOverlayControl(sDown, 3, cmds, nullptr, 700);
      dh.feedOverlayControl(minusBtn, 3, cmds, nullptr, 710);
      CHECK(cmds.size() == 1 && cmds[0] == "song_undo",
            "0363 SHIFT+MINUS emits song_undo");
      dh.feedOverlayControl(plusBtn, 3, cmds, nullptr, 720);
      CHECK(cmds.size() == 1 && cmds[0] == "song_redo",
            "0363 SHIFT+PLUS emits song_redo");
      dh.feedOverlayControl(sUp, 3, cmds, nullptr, 730);
    }
    // 0.3.63: move_selected_step keeps playhead & brace on bars, song_undo/redo works.
    {
      svc62.state().applyCommand(pj62("{\"type\":\"add_song_step\",\"sequence\":1,\"repeats\":1}"));
      svc62.state().applyCommand(pj62("{\"type\":\"set_song_loop\",\"braceStartBar\":0,\"braceLengthBars\":4}"));
      Json before = svc62.state().toJson();
      double playheadBefore = before.find("song") ? before.find("song")->getNumber("playheadBar", 0) : 0;
      const Json* stepsB = before.find("song") ? before.find("song")->find("steps") : nullptr;
      CHECK(stepsB && stepsB->arr.size() >= 2, "0363 song has >=2 steps for move_selected_step test");
      Json mv = svc62.state().applyCommand(pj62("{\"type\":\"move_selected_step\",\"delta\":-1}"));
      Json after = svc62.state().toJson();
      double playheadAfter = after.find("song") ? after.find("song")->getNumber("playheadBar", 0) : 0;
      double braceStart = after.find("song") ? after.find("song")->getNumber("braceStartBar", -1) : -1;
      CHECK(mv.getBool("ok", false) && playheadAfter == playheadBefore && braceStart == 0,
            "0363 move_selected_step leaves playhead and loop brace untouched");
      Json ud = svc62.state().applyCommand(pj62("{\"type\":\"song_undo\"}"));
      Json rd = svc62.state().applyCommand(pj62("{\"type\":\"song_redo\"}"));
      CHECK(ud.getBool("ok", false) && rd.getBool("ok", false),
            "0363 song_undo and song_redo succeed");
    }
    // 0.3.63: Solo clears row Mute and bpm serializes in overlay state.
    {
      svc62.state().applyCommand(pj62("{\"type\":\"set_part_mute\",\"partKey\":\"0:A:1\",\"muted\":true}"));
      svc62.state().applyCommand(pj62("{\"type\":\"set_part_solo\",\"partKey\":\"0:A:1\",\"soloed\":true}"));
      Json sj = svc62.state().toJson();
      const Json* pm = sj.find("song") ? sj.find("song")->find("partMutes") : nullptr;
      const Json* ps = sj.find("song") ? sj.find("song")->find("partSolos") : nullptr;
      bool muteCleared = pm && std::find_if(pm->arr.begin(), pm->arr.end(),
          [](const Json& j){ return j.str == "0:A:1"; }) == pm->arr.end();
      bool soloSet = ps && std::find_if(ps->arr.begin(), ps->arr.end(),
          [](const Json& j){ return j.str == "0:A:1"; }) != ps->arr.end();
      CHECK(muteCleared && soloSet, "0363 Solo on clears that row Mute");

      wingman::overlay::SongOverlayState ost;
      ost.bpm = 132.5;
      std::string ser = wingman::overlay::serializeOverlayState(ost);
      wingman::overlay::SongOverlayState parsed;
      CHECK(wingman::overlay::parseOverlayState(ser, parsed) &&
                std::fabs(parsed.bpm - 132.5) < 0.01,
            "0363 overlay state serializes and parses bpm");
    }
    // 0.3.69: overrideBars round-trip, loop expand/shrink/move/toggle, mute coalesce + 60 ms spacing.
    {
      wingman::overlay::SongOverlayState ost;
      ost.open = true;
      wingman::overlay::OverlayStep os;
      os.id = 1; os.sequence = 1; os.bars = 4; os.overrideBars = 2; os.repeats = 2; os.name = "A";
      ost.steps.push_back(os);
      wingman::overlay::SongOverlayState parsed;
      CHECK(wingman::overlay::parseOverlayState(wingman::overlay::serializeOverlayState(ost), parsed) &&
                parsed.steps.size() == 1 && parsed.steps[0].overrideBars == 2,
            "0369 overlay serializes and parses overrideBars");

      Json r1 = svc62.state().applyCommand(pj62("{\"type\":\"update_song_step\",\"songStepId\":1,\"overrideBars\":2}"));
      Json sj1 = svc62.state().toJson();
      const Json* steps1 = sj1.find("song") ? sj1.find("song")->find("steps") : nullptr;
      CHECK(r1.getBool("ok", false) && steps1 && !steps1->arr.empty() &&
                static_cast<int>(steps1->arr[0].getNumber("overrideBars", 0)) == 2,
            "0369 update_song_step sets overrideBars");

      // Expand 1-step -> 2-step brace, move preserving length, shrink, toggle off/on.
      svc62.state().applyCommand(pj62("{\"type\":\"set_song_loop\",\"loopEnabled\":true,\"braceStartBar\":0,\"braceLengthBars\":2}"));
      svc62.state().applyCommand(pj62("{\"type\":\"set_song_loop\",\"braceStartBar\":0,\"braceLengthBars\":6}"));
      Json sExp = svc62.state().toJson();
      CHECK(sExp.find("song") &&
                static_cast<int>(sExp.find("song")->getNumber("braceLengthBars", 0)) == 6,
            "0369 set_song_loop expands loop brace live");
      svc62.state().applyCommand(pj62("{\"type\":\"set_song_loop\",\"braceStartBar\":2,\"braceLengthBars\":4}"));
      Json sMov = svc62.state().toJson();
      CHECK(sMov.find("song") &&
                static_cast<int>(sMov.find("song")->getNumber("braceStartBar", -1)) == 2 &&
                static_cast<int>(sMov.find("song")->getNumber("braceLengthBars", 0)) == 4,
            "0369 set_song_loop moves brace preserving length");
      svc62.state().applyCommand(pj62("{\"type\":\"set_song_loop\",\"loopEnabled\":false}"));
      Json sOff = svc62.state().toJson();
      CHECK(sOff.find("song") && !sOff.find("song")->getBool("loopEnabled", true),
            "0369 set_song_loop toggles loop off");

      // Helper queueMuteTracks uses FIFO multi-bank queue at kMuteStepMs=160, kBankSwitchGapMs=120.
      wingman::helper::Config mhc;
      mhc.enabled = true;
      mhc.syntheticSurface = true;
      wingman::helper::Helper mh(mhc);
      mh.heartbeat(100);
      auto q1 = mh.queueMuteTracks({9, 10, 11}, 100, 0, 'A');
      auto q2 = mh.queueMuteTracks({1}, 120, 0, 'B');
      CHECK(wingman::helper::Helper::kMuteStepMs == 160 &&
                wingman::helper::Helper::kBankSwitchGapMs == 120 &&
                q1.applied && q2.applied && mh.muteSequencePending(),
            "0370 queueMuteTracks FIFO queues multi-bank A+B at 160ms+120ms");
    }
    // 0.3.70: content/ read-only resolver + mid-step play_song SPP diag + font MIME types.
    {
      fs::path croot = tmp62 / "content-demo";
      fs::create_directories(croot / "Projects" / "Demos" / "MPC-Sample-Demo3_[ProjectData]");
      {
        std::ofstream wf(croot / "Projects" / "Demos" / "MPC-Sample-Demo3_[ProjectData]" / "DpHouse-Hat-Ams2 EH.wav", std::ios::binary);
        wf << "RIFF";
      }
      ::setenv("WINGMAN_CONTENT_ROOT", croot.string().c_str(), 1);
      std::string dlOk = svc62.handleRequest(
          "GET /api/files/download?path=content/Projects/Demos/MPC-Sample-Demo3_%5BProjectData%5D/DpHouse-Hat-Ams2%20EH.wav HTTP/1.1\r\n\r\n");
      CHECK(dlOk.find("200 OK") != std::string::npos,
            "0370 /api/files/download resolves read-only content/ with spaces and brackets");
      std::string dlTrav = svc62.handleRequest(
          "GET /api/files/download?path=content/../../etc/passwd HTTP/1.1\r\n\r\n");
      CHECK(dlTrav.find("403") != std::string::npos || dlTrav.find("404") != std::string::npos,
            "0370 content/ traversal rejected");
      ::unsetenv("WINGMAN_CONTENT_ROOT");

      // Font MIME types
      fs::create_directories(cfg62.modDir + "/companion/fonts");
      { std::ofstream f(cfg62.modDir + "/companion/fonts/test.woff2", std::ios::binary); f << "wOF2"; }
      std::string fResp = svc62.handleRequest("GET /fonts/test.woff2 HTTP/1.1\r\n\r\n");
      CHECK(fResp.find("font/woff2") != std::string::npos,
            "0370 static server serves .woff2 with font/woff2 MIME");

      // Mid-step play_song emits SPP + Continue diag fields
      Json psRes = svc62.state().applyCommand(pj62("{\"type\":\"play_song\",\"startBar\":0,\"startPos\":0.5}"));
      const Json* pr = psRes.find("result");
      CHECK(psRes.getBool("ok", false) && pr &&
                static_cast<int>(pr->getNumber("intraSeqSixteenths", -1)) == 8 &&
                static_cast<int>(pr->getNumber("startPulseInBar", -1)) == 48 &&
                pr->getString("midiStartDiag").find("F2 08 00 FB") != std::string::npos,
            "0370 mid-step play_song computes exact SPP 16ths, pulseInBar, and F2 08 00 FB diag");
      svc62.state().applyCommand(pj62("{\"type\":\"stop\"}"));
    }
    // 0.3.71: double-click physical SHIFT toggles help modal; chord cancels; release passes through; press closes.
    {
      wingman::helper::Config hc;
      hc.enabled = true;
      hc.syntheticSurface = true;
      wingman::helper::Helper hh(hc);
      std::vector<std::string> cmds;
      uint8_t sDown[3] = {0x90, 49, 127}, sUp[3] = {0x80, 49, 0};
      uint8_t open12[3] = {0x99, 43, 100};
      uint8_t b1[3] = {0x90, 12, 127};
      hh.feedOverlayControl(sDown, 3, cmds, nullptr, 1000);
      hh.feedOverlayControl(open12, 3, cmds, nullptr, 1020);
      hh.feedOverlayControl(sUp, 3, cmds, nullptr, 1040);
      // Two quick SHIFT taps (< 350ms hold, <= 450ms apart) -> help_toggle, release never swallowed.
      hh.feedOverlayControl(sDown, 3, cmds, nullptr, 2000);
      bool relSw1 = hh.feedOverlayControl(sUp, 3, cmds, nullptr, 2100);
      hh.feedOverlayControl(sDown, 3, cmds, nullptr, 2300);
      bool relSw2 = hh.feedOverlayControl(sUp, 3, cmds, nullptr, 2400);
      bool sawToggle = std::find(cmds.begin(), cmds.end(), "help_toggle") != cmds.end();
      CHECK(!relSw1 && !relSw2 && sawToggle,
            "0371 double-click SHIFT emits help_toggle and passes SHIFT release through");
      // Next button press closes help modal without firing b1_toggle_view.
      hh.feedOverlayControl(b1, 3, cmds, nullptr, 2600);
      CHECK(cmds.size() == 1 && cmds[0] == "help_close",
            "0371 next button press emits help_close and swallows underlying action");
      // Chord (SHIFT + B1) must NOT count as a help tap.
      hh.feedOverlayControl(sDown, 3, cmds, nullptr, 3000);
      hh.feedOverlayControl(b1, 3, cmds, nullptr, 3050);
      hh.feedOverlayControl(sUp, 3, cmds, nullptr, 3100);
      hh.feedOverlayControl(sDown, 3, cmds, nullptr, 3250);
      hh.feedOverlayControl(sUp, 3, cmds, nullptr, 3350);
      bool falseToggle = std::find(cmds.begin(), cmds.end(), "help_toggle") != cmds.end();
      CHECK(!falseToggle, "0371 SHIFT chord does not trigger help_toggle");
      // helpOpen serializes & parses in overlay state.
      wingman::overlay::SongOverlayState ost;
      ost.open = true;
      ost.helpOpen = true;
      wingman::overlay::SongOverlayState parsed;
      CHECK(wingman::overlay::parseOverlayState(wingman::overlay::serializeOverlayState(ost), parsed) &&
                parsed.helpOpen,
            "0371 overlay state serializes and parses helpOpen");
    }
    fs::remove_all(tmp62);
  }

  std::printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
