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
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <memory>
#include <thread>
#include <chrono>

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
              s.find("page")->find("pages")->arr.size() == 11 &&
              !s.find("page")->getBool("syncApplied"),
          "page state: 11 sidebar pages, sync applied:false");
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
    CHECK(companionPages().size() == 11 &&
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
    CHECK(resp.getBool("ok") && resp.getBool("applied") &&
              backend->events.size() >= 1 &&
              backend->events[0].kind == MidiEvent::Kind::NoteOn &&
              backend->events[0].channel == 0 &&
              backend->events[0].data1 == 36 &&
              backend->events[0].data2 == 127,
          "MIDI pad 1 = ch1 note 36 applied");
    resp = runCmd(state, "{\"command\":\"trigger_pad\",\"pad\":16}");
    CHECK(resp.getBool("applied") && backend->events.back().data1 == 51,
          "MIDI pad 16 = note 51");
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
          "no MIDI backend stays applied:false");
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
    CHECK(!h.queueDoubleStop(1100).applied, "double-stop stub honest");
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
              resp.getString("reason").find("unpinned") != std::string::npos,
          "remote_tap b1 still unpinned, not unknown command");
    resp = runCmd(state, "{\"command\":\"stop_all\"}");
    CHECK(resp.getBool("ok") && !resp.getBool("applied") &&
              resp.getString("reason").find("not pinned") != std::string::npos,
          "stop_all downgraded honest until helper double-stop");
    resp = runCmd(state, "{\"command\":\"stop\"}");
    CHECK(resp.getBool("applied"), "plain stop still applied:true");
  }

  std::printf("%d checks, %d failures\n", checks, failures);
  return failures == 0 ? 0 : 1;
}
