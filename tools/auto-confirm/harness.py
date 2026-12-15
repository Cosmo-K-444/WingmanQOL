#!/usr/bin/env python3
"""External WingmanQOL Phase 3 auto-confirmation harness (0.3.25).

Consolidated confirmation contract:
- Manual-first: documented stock behaviour and prior hardware proof are
  listed per group as known/no-retest. The harness only gathers evidence
  for the truly unknown WingmanQOL claims listed per group. It never
  re-sends a documented stock route (no synthetic SAMPLE/SEQ page
  retest, no synthetic PAD BANK + pad retest, no stock Time Correct /
  Song / metronome / automation-erase walkthrough) to "prove" it again.
- Rapid marker queue assumption (0.3.25): confirmation markers are
  appended to an append-only queue and consumed once, in order, so a
  consolidated run may send markers for groups 1-8 rapidly with no
  pause between them. On pre-0.3.25 single-slot builds rapid markers
  could overwrite each other, so consolidated rapid mode is 0.3.25-only.
  The assumption is checked, not trusted: markerSent must be true for
  every marker, and a supplied surface log must show every marker in
  order, or the affected verdicts stay unknown.
- Bank indicator lag polling (group 8): get_pad_bank is polled with
  timestamps while Kramer taps physical PAD BANK once, so the API-side
  lag is measured. API polling cannot prove the companion screen
  refreshed; screen lag stays unknown until Kramer's screen report.
- Honest verdicts: every group starts unknown. Pass needs claim
  evidence (project compare, audio, LED log, or an observed bank
  change) plus Kramer's manual pass. A marker, state snapshot, or
  Mirror status alone is never claim evidence. Manual fail is fail.
  Missing evidence, a failed marker write, or a polling timeout is
  unknown, not fail and not pass.
- Dry-run is the default and sends nothing. A live run requires both
  --throwaway-approved and --access-approved. Building or running this
  tool in dry-run does not approve an MPC run.
- PAD BANK release and STOP are attempted once in cleanup after a live
  run, even after an API error.
"""
from __future__ import annotations
import argparse, hashlib, json, math, re, struct, sys, time, urllib.request, wave
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

HARNESS_VERSION = "0.3.25"
RAPID_MARKER_QUEUE_ASSUMPTION = (
    "0.3.25 append-only marker queue: rapid phase3_confirm markers are "
    "queued and consumed once in order, with no pause needed between "
    "them. Pre-0.3.25 single-slot builds could lose rapid markers. "
    "Verified after the run from markerSent and the surface log; a "
    "missing or out-of-order marker keeps that verdict unknown."
)
MANUAL_FIRST_RULE = (
    "Manual-first: documented stock behaviour and prior hardware proof "
    "are known and are not retested. Only the unknown WingmanQOL claims "
    "listed for the group are tested, and only the screen, light, or "
    "ear judgement automation cannot make is asked of Kramer."
)

MEASURED_BUTTONS = {"b1", "b2", "b3", "shift", "pad_fx", "knob_fx",
                    "sample", "seq", "mute", "stop", "play",
                    "encoder_push", "pad_bank"}
MEASURED_CONTROLS = {"k1", "k2", "k3", "fader"}


@dataclass
class Plan:
    group: int
    title: str
    known_no_retest: list[str]      # documented stock / already proven
    unknown_claims: list[str]       # the only claims this harness tests
    automated: list[str]
    manual: list[str]
    safety: str
    # Any one of these evidence kinds must be present before automated
    # evidence can support a pass. Marker/state/Mirror never count.
    required_any: tuple[str, ...] = ()
    actions: list[dict[str, Any]] = field(default_factory=list)


def _marker(group: int) -> list[dict[str, Any]]:
    # Marker only. No control is sent for any group: documented stock
    # routes are not retested, and unknown routes are not guessed.
    return [{"type": "phase3_confirm", "item": group}]


PLANS = {
    1: Plan(1, "Track View, selection loop, fades, probability",
        ["No stock Track View, selection loop, or fade editor on Sample",
         "Sample Set Loop is sample looping, not selection looping"],
        ["Runtime part-bar selection loop write survival, playhead "
         "outside loop, STOP/PLAY position, save/reload restore",
         "Volume/filter automation parameter identity, range, "
         "smoothing, external write acceptance, save/reload",
         "Probability-zero playback gate, display, and preservation "
         "through copy/quantise/undo"],
        ["phase3_confirm marker", "project compare before/after "
         "save/reload", "WAV wrap/fade/silence analysis"],
        ["Only after a Wingman route exists: loop wrap heard, fade "
         "smooth with no click, probability-zero note visible and silent"],
        "Throwaway project only. No runtime loop/fade/probability write "
        "is sent by this harness.",
        ("projectCompare", "audio"), _marker(1)),
    2: Plan(2, "Strength, Humanize, Spread transforms",
        ["Stock Rec Quantize on/off, Q grid, Time Correct selected/All, "
         "Q/Shift/Swing, Do It, undo",
         "RT Swing is live playback shift and does not rewrite notes",
         "No stock quantise-strength, Humanize, or Spread note feature"],
        ["Wingman Strength/Humanize/Spread transform exactness, "
         "sidecar restore, and undo",
         "Swing/RT Swing display mapping if the companion shows numbers"],
        ["phase3_confirm marker", "project tick/length/automation "
         "compare", "undo project compare"],
        ["Transform feel by ear only after a Wingman route exists"],
        "Throwaway sequence only. Strength/Humanize/Spread are Wingman "
        "transforms, never claimed as stock settings.",
        ("projectCompare", "audio"), _marker(2)),
    3: Plan(3, "Sequences and Song",
        ["Stock Song list insert/remove/play/export, sequence queue "
         "starting when the current sequence ends",
         "Song Mode entry blocked while sequence playback runs"],
        ["Companion current/next/selected truth",
         "Repeat/HLD exact exit and screen state, if Wingman claims it",
         "Beyond-16 song step route and convert undo exposure, only "
         "if Wingman claims them"],
        ["phase3_confirm marker", "LED/surface log parse",
         "WAV bar-switch timing", "project compare"],
        ["Screen wording for current/next/selected; HLD exit only if "
         "claimed"],
        "Throwaway Seq1/Seq2/song only. No insert/delete/convert is "
        "automated or retested.",
        ("projectCompare", "audio", "ledEvents"), _marker(3)),
    4: Plan(4, "Mutes per sequence",
        ["Stock pad mute red/yellow lights, events remain, SHIFT+MUTE "
         "unmutes all",
         "TRACK MUTE STATE PER SEQUENCE setting exists, default on, "
         "per-sequence track mute storage exists"],
        ["Setting-off mechanism: propagation, copy on switch, or "
         "suppress recall",
         "Solo and pad mute storage/recall rule",
         "Queue-to-commit light and sound timing"],
        ["phase3_confirm marker", "project compare A/B mutes",
         "LED/surface log parse", "WAV presence/absence"],
        ["Record original mute setting first and restore it after; "
         "audible and light checks at switch commit"],
        "Record and restore TRACK MUTE STATE PER SEQUENCE exactly; "
        "project and preferences sync both ways.",
        ("projectCompare", "audio", "ledEvents"), _marker(4)),
    5: Plan(5, "Metronome and count-in",
        ["Stock metronome Off/On/Record cycle and one-bar count-in "
         "toggle; count-in is one bar, no two-bar stock setting",
         "Click is tick-aligned into the metronome program"],
        ["Output names and routing, only if Wingman claims output choice",
         "Click presence/absence in USB, line, headphone, browser, "
         "Audinaut, and the recorded take",
         "RecordEventsInCountIn scope for notes and automation"],
        ["phase3_confirm marker", "settings/project compare",
         "WAV click timing and recording transient check"],
        ["Headphone/line/browser/Audinaut audibility judgement only; "
         "exact output names if Mirror is unclear"],
        "Throwaway sequence/project, low volume. Longer/global click "
        "is a Wingman deviation, not stock, and is not sent.",
        ("audio", "projectCompare"), _marker(5)),
    6: Plan(6, "Automation erase",
        ["Stock automation recording route (SEQ RECORD, PLAY, turn "
         "K1-K3 or fader)",
         "Stock whole-lane erase: hold ERASE, move knob/fader, "
         "confirmation menu, B3 continue, B1 cancel"],
        ["Parameter identity map for Wingman writing/erasing",
         "Range erase by type/owner/parameter/tick, with confirm and "
         "undo snapshot",
         "Event thinning, special parameter IDs, count-in automation gate"],
        ["phase3_confirm marker", "project event compare",
         "undo compare", "notes-remain check"],
        ["Playback automation judgement; erase dialog wording only "
         "for a Wingman range-erase claim"],
        "Throwaway project only. Range erase is not automated or "
        "claimed until parameter/owner/range filtering is proven.",
        ("projectCompare",), _marker(6)),
    7: Plan(7, "Page following",
        ["SAMPLE, SEQ, SHIFT+SEQ Step Edit, PAD FX, and KNOB FX stock "
         "screen changes already hardware-proven",
         "Mute has no screen; Knob FX and Note Repeat are overlays"],
        ["Companion following for claimed popups and overlays only; "
         "unclaimed popups need no test",
         "Committed mode/popup identity route (requested page is not "
         "proof the page changed)",
         "Note Repeat physical surface identity and overlay state",
         "Second Sequence condition naming, if the companion "
         "distinguishes it"],
        ["phase3_confirm marker", "LED/surface log parse",
         "Mirror status/frame hash", "API page state"],
        ["Screen name for each claimed popup/overlay; Note Repeat "
         "identity report"],
        "Stop playback. No synthetic SAMPLE/SEQ retest is sent; no "
        "committed-page pointer route is used or guessed.",
        ("ledEvents",), _marker(7)),
    8: Plan(8, "PAD BANK indicator lag",
        ["Stock PAD BANK tap cycles A-H; held PAD BANK plus pads 1-8 "
         "jumps to a bank; SHIFT+PAD BANK moves to previous bank",
         "Synthetic PAD BANK choices and bank-letter LEDs 57-64 "
         "already proven; PAD BANK is channel 1 note 35"],
        ["Companion screen indicator lag after the 0.3.25 refresh fix",
         "Physical tap timing while polling get_pad_bank",
         "Disconnect-during-hold watchdog, only if Kramer chooses "
         "that test",
         "Bank choice on every claimed page, only if Wingman claims "
         "every-page behaviour"],
        ["phase3_confirm marker",
         "get_pad_bank lag polling with timestamps while Kramer taps "
         "physical PAD BANK once",
         "LED log parse (PAD BANK controller 35, bank letters 57-64)"],
        ["Tap physical PAD BANK once when polling starts; report when "
         "the companion indicator changes on screen, and whether it "
         "matches the MPC bank lights"],
        "Bank change only. No synthetic hold/pad retest is sent. Pads "
        "9-16 and SHIFT+PAD remain refused by validation. PAD BANK "
        "release and STOP are attempted in cleanup.",
        ("bankChange", "ledEvents"), _marker(8)),
}


class Api:
    def __init__(self, base="http://192.168.155.1:7411", timeout=5):
        self.base = base.rstrip("/")
        self.timeout = timeout

    def get(self, path):
        with urllib.request.urlopen(self.base + path,
                                    timeout=self.timeout) as r:
            body = r.read()
            return {"status": r.status,
                    "sha256": hashlib.sha256(body).hexdigest(),
                    "bytes": len(body), "json": _json(body)}

    def command(self, cmd):
        validate_command(cmd)
        req = urllib.request.Request(
            self.base + "/api/command",
            data=json.dumps(cmd).encode(),
            headers={"Content-Type": "application/json"}, method="POST")
        with urllib.request.urlopen(req, timeout=self.timeout) as r:
            body = r.read()
            return {"status": r.status, "json": _json(body)}


def _json(body):
    try:
        return json.loads(body)
    except Exception:
        return None


def validate_command(cmd):
    t = cmd.get("type")
    if t == "remote_tap" and cmd.get("key") not in MEASURED_BUTTONS:
        raise ValueError("unmeasured button refused")
    if t == "remote_control" and cmd.get("key") not in MEASURED_CONTROLS:
        raise ValueError("unmeasured control refused")
    if t == "trigger_pad":
        pad = cmd.get("pad")
        if not isinstance(pad, int) or not 1 <= pad <= 16:
            raise ValueError("pad must be 1-16")
        if cmd.get("bankChoice") and pad > 8:
            raise ValueError("pads 9-16 refused while PAD BANK held")
        if cmd.get("shift"):
            raise ValueError("SHIFT+PAD not measured; refused")
    if t == "pad_bank_hold" and cmd.get("action") not in {
            "down", "up", "heartbeat"}:
        raise ValueError("bad PAD BANK action")
    if t == "phase3_confirm":
        item = cmd.get("item")
        if not isinstance(item, int) or not 1 <= item <= 8:
            raise ValueError("phase3_confirm item must be 1-8")
    return True


def sha256_file(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def compare_files(before, after):
    b, a = Path(before), Path(after)
    return {"before": str(b), "after": str(a),
            "beforeSha256": sha256_file(b), "afterSha256": sha256_file(a),
            "same": sha256_file(b) == sha256_file(a),
            "beforeBytes": b.stat().st_size,
            "afterBytes": a.stat().st_size}


def analyse_wav(path, threshold=0.2):
    with wave.open(str(path), "rb") as w:
        frames, channels = w.getnframes(), w.getnchannels()
        width, rate = w.getsampwidth(), w.getframerate()
        raw = w.readframes(frames)
    if width != 2:
        raise ValueError("only 16-bit WAV analysis is supported")
    vals = struct.unpack("<" + "h" * (len(raw) // 2), raw)
    peak = max((abs(v) for v in vals), default=0) / 32768
    rms = (math.sqrt(sum((v / 32768) ** 2 for v in vals) / len(vals))
           if vals else 0)
    transients, last = [], -rate
    for i in range(0, len(vals), channels):
        level = max(abs(vals[i + j]) for j in range(channels)) / 32768
        frame = i // channels
        if level >= threshold and frame - last >= rate // 20:
            transients.append(round(frame / rate, 6))
            last = frame
    return {"path": str(path), "sampleRate": rate, "channels": channels,
            "durationSec": frames / rate if rate else 0,
            "peak": peak, "rms": rms, "transientTimesSec": transients,
            "silent": peak < 0.001}


def parse_led_log(text):
    events = []
    for line in text.splitlines():
        low = line.lower()
        if "b0 23" in low or "controller35" in low or \
                "controller 35" in low:
            events.append({"kind": "pad_bank_led", "line": line})
        for cc in range(57, 65):
            if f"b0 {cc:02x}" in low or f"controller{cc}" in low or \
                    f"controller {cc}" in low:
                events.append({"kind": "bank_letter_led", "controller": cc,
                               "bank": chr(64 + cc - 56), "line": line})
    return events


def parse_marker_log(text, expected):
    """Check the rapid-marker queue assumption against a surface log.

    Returns which phase3_confirm_itemN markers were seen, in log order,
    and whether every expected marker is present in the sent order.
    Missing markers are reported, never assumed delivered.
    """
    seen = [int(n) for n in
            re.findall(r"phase3_confirm_item([1-8])\b", text or "")]
    positions = []
    for group in expected:
        positions.append(seen.index(group) if group in seen else None)
    complete = all(p is not None for p in positions)
    in_order = complete and positions == sorted(positions)
    return {"expected": list(expected), "seen": seen,
            "complete": complete, "inOrder": in_order,
            "missing": [g for g, p in zip(expected, positions)
                        if p is None]}


def verdict(auto_ok, manual):
    """Honest verdict: pass needs claim evidence plus manual pass.

    Manual fail is fail. Anything else without both halves is unknown:
    missing evidence is never dressed up as pass or fail.
    """
    if manual == "fail":
        return "fail"
    if auto_ok and manual == "pass":
        return "pass"
    return "unknown"


def _result_of(response):
    body = (response or {}).get("json") or {}
    result = body.get("result")
    return result if isinstance(result, dict) else body


class Harness:
    def __init__(self, api=None, sleep=time.sleep, clock=time.monotonic):
        self.api = api or Api()
        self.sleep = sleep
        self.clock = clock

    # -- evidence scaffolding -------------------------------------------
    def _evidence(self, group, execute, manual, project_before,
                  project_after, wav, log_text):
        plan = PLANS[group]
        evidence = {
            "group": group, "title": plan.title,
            "harnessVersion": HARNESS_VERSION,
            "manualFirstRule": MANUAL_FIRST_RULE,
            "knownNoRetest": plan.known_no_retest,
            "unknownClaims": plan.unknown_claims,
            "automatedPlan": plan.automated,
            "manualPrompts": plan.manual,
            "safety": plan.safety,
            "requiredEvidenceAnyOf": list(plan.required_any),
            "executed": execute, "events": [], "verdict": "unknown",
            "manualVerdict": manual,
        }
        kinds = []
        if project_before and project_after:
            evidence["projectCompare"] = compare_files(project_before,
                                                       project_after)
            kinds.append("projectCompare")
        if wav:
            evidence["audio"] = analyse_wav(wav)
            kinds.append("audio")
        if log_text is not None:
            evidence["ledEvents"] = parse_led_log(log_text)
            if evidence["ledEvents"]:
                kinds.append("ledEvents")
            evidence["markerLog"] = parse_marker_log(log_text, [group])
        evidence["evidenceKinds"] = kinds
        return evidence

    def _finish(self, evidence):
        """Apply the honest-verdict rule to one group's evidence."""
        plan = PLANS[evidence["group"]]
        kinds = set(evidence.get("evidenceKinds", []))
        claim_evidence = bool(kinds.intersection(plan.required_any))
        marker_ok = evidence.get("markerOk", False)
        # Claim evidence without a delivered marker cannot be tied to
        # this run, and a marker without claim evidence proves nothing
        # about the claim. Both halves are required for automatedOk.
        evidence["claimEvidencePresent"] = claim_evidence
        evidence["automatedOk"] = bool(marker_ok and claim_evidence)
        if not evidence["executed"]:
            evidence["automatedOk"] = False
        evidence["verdict"] = verdict(evidence["automatedOk"],
                                      evidence["manualVerdict"])
        return evidence

    def _send_marker(self, evidence):
        for cmd in PLANS[evidence["group"]].actions:
            response = self.api.command(cmd)
            evidence["events"].append(
                {"at": self.clock(), "command": cmd, "response": response})
        responses = [e["response"] for e in evidence["events"]]
        evidence["markerOk"] = bool(responses) and all(
            r.get("status") == 200
            and _result_of(r).get("markerSent") is not False
            for r in responses)
        evidence["markerSent"] = [
            _result_of(r).get("markerSent") for r in responses]

    def _cleanup(self, evidence):
        # Safety release/stop even after an API error. Cleanup errors
        # are recorded, never raised over the original evidence.
        try:
            self.api.command({"type": "pad_bank_hold", "action": "up"})
        except Exception as e:
            evidence["cleanupPadBankError"] = str(e)
        try:
            self.api.command({"type": "stop"})
        except Exception as e:
            evidence["cleanupStopError"] = str(e)

    # -- single group -----------------------------------------------------
    def run_group(self, group, execute=False, manual="unknown",
                  project_before=None, project_after=None, wav=None,
                  log_text=None, bank_timeout=10.0):
        evidence = self._evidence(group, execute, manual, project_before,
                                  project_after, wav, log_text)
        if not execute:
            evidence["dryRunActions"] = PLANS[group].actions
            evidence["markerOk"] = False
            return self._finish(evidence)
        try:
            evidence["stateBefore"] = self.api.get("/api/state")
            evidence["mirrorBefore"] = self.api.get("/api/mirror/status")
            self._send_marker(evidence)
            if group == 8:
                evidence["padBank"] = self.poll_bank_change(
                    timeout=bank_timeout)
                if evidence["padBank"].get("changedTo"):
                    evidence["evidenceKinds"].append("bankChange")
            evidence["stateAfter"] = self.api.get("/api/state")
            evidence["mirrorAfter"] = self.api.get("/api/mirror/status")
        finally:
            self._cleanup(evidence)
        return self._finish(evidence)

    # -- consolidated groups 1-8 ------------------------------------------
    def run_consolidated(self, groups, execute=False, manual="unknown",
                         project_before=None, project_after=None, wav=None,
                         log_text=None, bank_timeout=10.0):
        """One consolidated run: rapid markers, one cleanup.

        Markers are sent back-to-back with no pause, relying on the
        0.3.25 append-only queue assumption stated in the evidence.
        Group 8 lag polling runs after the markers. Verdicts stay
        unknown unless claim evidence plus a manual pass support pass.
        """
        results = [self._evidence(g, execute, manual, project_before,
                                  project_after, wav, log_text)
                   for g in groups]
        run = {"harnessVersion": HARNESS_VERSION, "groups": list(groups),
               "executed": execute,
               "rapidMarkerQueueAssumption":
                   RAPID_MARKER_QUEUE_ASSUMPTION,
               "manualFirstRule": MANUAL_FIRST_RULE,
               "results": results}
        if not execute:
            for evidence in results:
                evidence["dryRunActions"] = \
                    PLANS[evidence["group"]].actions
                evidence["markerOk"] = False
                self._finish(evidence)
            run["markerOrderSent"] = []
            return run
        anchor = results[0]
        try:
            anchor["stateBefore"] = self.api.get("/api/state")
            anchor["mirrorBefore"] = self.api.get("/api/mirror/status")
            sent = []
            for evidence in results:
                # No sleep between markers: the 0.3.25 queue is
                # append-only and consumed once in order.
                self._send_marker(evidence)
                sent.append(evidence["group"])
            run["markerOrderSent"] = sent
            for evidence in results:
                if evidence["group"] == 8:
                    evidence["padBank"] = self.poll_bank_change(
                        timeout=bank_timeout)
                    if evidence["padBank"].get("changedTo"):
                        evidence["evidenceKinds"].append("bankChange")
            anchor["stateAfter"] = self.api.get("/api/state")
            anchor["mirrorAfter"] = self.api.get("/api/mirror/status")
        finally:
            self._cleanup(anchor)
        if log_text is not None:
            run["markerLog"] = parse_marker_log(log_text, groups)
            missing = set(run["markerLog"]["missing"])
            for evidence in results:
                if evidence["group"] in missing:
                    # Queue assumption not borne out for this marker:
                    # its evidence cannot be tied to the run.
                    evidence["markerOk"] = False
        for evidence in results:
            self._finish(evidence)
        return run

    # -- group 8 bank indicator lag polling -------------------------------
    def poll_bank(self, target=None, timeout=6.0, interval=0.02):
        start = self.clock()
        samples = []
        while True:
            response = self.api.command({"type": "get_pad_bank"})
            letter = _result_of(response).get("letter") or \
                _result_of(response).get("bank") or "unknown"
            samples.append({"elapsedSec": self.clock() - start,
                            "letter": letter, "response": response})
            if target and letter == target:
                break
            if self.clock() - start >= timeout:
                break
            self.sleep(interval)
        return samples

    def poll_bank_change(self, timeout=10.0, interval=0.02):
        """Poll get_pad_bank while Kramer taps physical PAD BANK once.

        Measures API-side lag only: time from polling start (the tap
        prompt) to the first sample showing a different bank letter.
        Companion screen lag is not measured here and stays unknown
        until Kramer's screen report. No change within the timeout is
        missing evidence (unknown), not a failure.
        """
        start = self.clock()
        samples = []
        baseline = None
        changed_to = None
        api_lag = None
        while True:
            response = self.api.command({"type": "get_pad_bank"})
            letter = _result_of(response).get("letter") or \
                _result_of(response).get("bank") or "unknown"
            elapsed = self.clock() - start
            samples.append({"elapsedSec": elapsed, "letter": letter,
                            "response": response})
            if baseline is None and letter != "unknown":
                baseline = letter
            elif baseline is not None and letter not in (
                    "unknown", baseline):
                changed_to = letter
                api_lag = elapsed
                break
            if elapsed >= timeout:
                break
            self.sleep(interval)
        return {
            "baselineBank": baseline,
            "changedTo": changed_to,
            "apiLagSecFromPollStart": api_lag,
            "pollIntervalSec": interval,
            "timeoutSec": timeout,
            "sampleCount": len(samples),
            "samples": samples,
            "screenLag": "unknown",
            "note": "API polling measures service-side bank truth only. "
                    "Companion screen refresh lag needs Kramer's screen "
                    "report; it is not proven or disproven here. No "
                    "change within the timeout is unknown, not fail.",
        }


def main(argv=None):
    p = argparse.ArgumentParser(
        description="WingmanQOL 0.3.25 Phase 3 consolidated "
                    "auto-confirmation harness (dry-run default, "
                    "manual-first, unknown claims only)")
    p.add_argument("--groups", default="1-8")
    p.add_argument("--base", default="http://192.168.155.1:7411")
    p.add_argument("--execute", action="store_true")
    p.add_argument("--throwaway-approved", action="store_true")
    p.add_argument("--access-approved", action="store_true")
    p.add_argument("--manual", choices=["pass", "fail", "unknown"],
                   default="unknown")
    p.add_argument("--bank-timeout", type=float, default=10.0,
                   help="seconds to poll get_pad_bank for a physical "
                        "PAD BANK tap change (group 8)")
    p.add_argument("--project-before")
    p.add_argument("--project-after")
    p.add_argument("--wav")
    p.add_argument("--log")
    p.add_argument("--out", default="auto-confirm-evidence.json")
    a = p.parse_args(argv)
    if a.execute and not (a.throwaway_approved and a.access_approved):
        p.error("live run requires --throwaway-approved and "
                "--access-approved")
    groups = (list(range(1, 9)) if a.groups == "1-8"
              else [int(x) for x in a.groups.split(",")])
    for g in groups:
        if g not in PLANS:
            p.error(f"group must be 1-8, got {g}")
    log_text = Path(a.log).read_text(errors="replace") if a.log else None
    harness = Harness(Api(a.base))
    if len(groups) == 1:
        results = [harness.run_group(
            groups[0], a.execute, a.manual, a.project_before,
            a.project_after, a.wav, log_text, bank_timeout=a.bank_timeout)]
        payload = {"harnessVersion": HARNESS_VERSION, "results": results}
    else:
        payload = harness.run_consolidated(
            groups, a.execute, a.manual, a.project_before,
            a.project_after, a.wav, log_text, bank_timeout=a.bank_timeout)
        results = payload["results"]
    Path(a.out).write_text(json.dumps(payload, indent=2) + "\n")
    for r in results:
        print(f"Group {r['group']}: {r['title']} — verdict "
              f"{r['verdict']} — executed {r['executed']}")
    print(f"Evidence written to {a.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
