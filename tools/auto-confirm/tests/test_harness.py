import json
import struct
import sys
import tempfile
import unittest
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parents[1]))
from harness import (HARNESS_VERSION, Harness, PLANS, analyse_wav,
                     compare_files, parse_led_log, parse_marker_log,
                     validate_command, verdict)


class FakeApi:
    """Records commands; bank letter changes after N get_pad_bank polls."""

    def __init__(self, bank_after_polls=None, marker_sent=True):
        self.commands = []
        self.bank = "A"
        self.bank_after_polls = bank_after_polls
        self.marker_sent = marker_sent
        self.polls = 0

    def get(self, path):
        return {"status": 200, "json": {"path": path}}

    def command(self, cmd):
        validate_command(cmd)
        self.commands.append(cmd)
        if cmd.get("type") == "get_pad_bank":
            self.polls += 1
            if (self.bank_after_polls is not None
                    and self.polls > self.bank_after_polls):
                self.bank = "B"
            return {"status": 200, "json": {"result": {"letter": self.bank}}}
        if cmd.get("type") == "phase3_confirm":
            return {"status": 200, "json": {"result": {
                "verdict": "unknown", "markerSent": self.marker_sent,
                "marker": f"phase3_confirm_item{cmd['item']}"}}}
        return {"status": 200, "json": {"result": {}}}


class FakeClock:
    def __init__(self):
        self.now = 0.0
        self.sleeps = []

    def clock(self):
        return self.now

    def sleep(self, seconds):
        self.sleeps.append(seconds)
        self.now += seconds


def make_harness(api):
    fake = FakeClock()
    return Harness(api, sleep=fake.sleep, clock=fake.clock), fake


class PlanTests(unittest.TestCase):
    def test_version_and_groups(self):
        self.assertEqual(HARNESS_VERSION, "0.3.25")
        self.assertEqual(sorted(PLANS), list(range(1, 9)))

    def test_manual_first_unknown_claims_only(self):
        for plan in PLANS.values():
            self.assertTrue(plan.known_no_retest, plan.group)
            self.assertTrue(plan.unknown_claims, plan.group)
            self.assertTrue(plan.required_any, plan.group)
            # Marker only: no documented stock route is re-sent.
            self.assertEqual(
                plan.actions,
                [{"type": "phase3_confirm", "item": plan.group}])

    def test_documented_stock_named_as_no_retest(self):
        joined = {g: " ".join(p.known_no_retest) for g, p in PLANS.items()}
        self.assertIn("Time Correct", joined[2])
        self.assertIn("one-bar count-in", joined[5])
        self.assertIn("whole-lane erase", joined[6])
        self.assertIn("SAMPLE, SEQ", joined[7])
        self.assertIn("held PAD BANK plus pads 1-8", joined[8])

    def test_refusals(self):
        for cmd in [{"type": "remote_tap", "key": "guess"},
                    {"type": "trigger_pad", "pad": 9, "bankChoice": True},
                    {"type": "trigger_pad", "pad": 1, "shift": True},
                    {"type": "phase3_confirm", "item": 9}]:
            with self.assertRaises(ValueError):
                validate_command(cmd)


class VerdictTests(unittest.TestCase):
    def test_honest_verdict_matrix(self):
        self.assertEqual(verdict(True, "pass"), "pass")
        self.assertEqual(verdict(True, "unknown"), "unknown")
        self.assertEqual(verdict(False, "pass"), "unknown")
        self.assertEqual(verdict(True, "fail"), "fail")
        self.assertEqual(verdict(False, "fail"), "fail")
        self.assertEqual(verdict(False, "unknown"), "unknown")

    def test_dry_run_sends_nothing_and_stays_unknown(self):
        api = FakeApi()
        harness, _ = make_harness(api)
        result = harness.run_group(8, manual="pass")
        self.assertEqual(result["verdict"], "unknown")
        self.assertFalse(result["automatedOk"])
        self.assertEqual(api.commands, [])
        self.assertTrue(result["knownNoRetest"])
        self.assertTrue(result["unknownClaims"])

    def test_marker_plus_manual_pass_without_claim_evidence_unknown(self):
        api = FakeApi()
        harness, _ = make_harness(api)
        result = harness.run_group(4, execute=True, manual="pass")
        self.assertTrue(result["markerOk"])
        self.assertFalse(result["claimEvidencePresent"])
        self.assertEqual(result["verdict"], "unknown")

    def test_failed_marker_write_is_unknown_not_pass_or_fail(self):
        api = FakeApi(marker_sent=False)
        harness, _ = make_harness(api)
        with tempfile.TemporaryDirectory() as d:
            before, after = Path(d) / "a", Path(d) / "b"
            before.write_bytes(b"x")
            after.write_bytes(b"y")
            result = harness.run_group(
                4, execute=True, manual="pass",
                project_before=str(before), project_after=str(after))
        self.assertFalse(result["markerOk"])
        self.assertTrue(result["claimEvidencePresent"])
        self.assertEqual(result["verdict"], "unknown")

    def test_claim_evidence_plus_manual_pass_passes(self):
        api = FakeApi()
        harness, _ = make_harness(api)
        with tempfile.TemporaryDirectory() as d:
            before, after = Path(d) / "a", Path(d) / "b"
            before.write_bytes(b"x")
            after.write_bytes(b"y")
            result = harness.run_group(
                4, execute=True, manual="pass",
                project_before=str(before), project_after=str(after))
        self.assertTrue(result["automatedOk"])
        self.assertEqual(result["verdict"], "pass")


class ConsolidatedTests(unittest.TestCase):
    def test_rapid_markers_in_order_no_pause_one_cleanup(self):
        api = FakeApi(bank_after_polls=2)
        harness, fake = make_harness(api)
        run = harness.run_consolidated(list(range(1, 9)), execute=True)
        markers = [c["item"] for c in api.commands
                   if c["type"] == "phase3_confirm"]
        self.assertEqual(markers, list(range(1, 9)))
        self.assertEqual(run["markerOrderSent"], list(range(1, 9)))
        self.assertIn("append-only", run["rapidMarkerQueueAssumption"])
        # No 0.35s-style pause between markers; only bank polling sleeps.
        self.assertTrue(all(s <= 0.02 for s in fake.sleeps))
        # One cleanup for the whole consolidated run.
        self.assertEqual(
            api.commands.count({"type": "pad_bank_hold", "action": "up"}), 1)
        self.assertEqual(api.commands.count({"type": "stop"}), 1)
        # No control retest anywhere in the run.
        self.assertFalse(any(c["type"] in ("remote_tap", "trigger_pad")
                             for c in api.commands))
        self.assertFalse(any(
            c["type"] == "pad_bank_hold" and c["action"] == "down"
            for c in api.commands))
        # Unknown claims only: no claim evidence supplied, so even the
        # observed bank change cannot pass group 8 without manual pass,
        # and marker-only groups stay unknown.
        self.assertTrue(all(r["verdict"] == "unknown"
                            for r in run["results"]))

    def test_consolidated_dry_run_sends_nothing(self):
        api = FakeApi()
        harness, _ = make_harness(api)
        run = harness.run_consolidated(list(range(1, 9)), manual="pass")
        self.assertEqual(api.commands, [])
        self.assertEqual(run["markerOrderSent"], [])
        self.assertTrue(all(r["verdict"] == "unknown"
                            for r in run["results"]))

    def test_missing_marker_in_log_keeps_verdict_unknown(self):
        log = "\n".join(f"capture_marker phase3_confirm_item{n}"
                        for n in range(1, 8))  # item 8 missing
        api = FakeApi(bank_after_polls=1)
        harness, _ = make_harness(api)
        run = harness.run_consolidated(
            list(range(1, 9)), execute=True, manual="pass", log_text=log)
        self.assertEqual(run["markerLog"]["missing"], [8])
        group8 = run["results"][7]
        self.assertFalse(group8["markerOk"])
        self.assertEqual(group8["verdict"], "unknown")


class MarkerLogTests(unittest.TestCase):
    def test_complete_in_order(self):
        log = " ".join(f"phase3_confirm_item{n}" for n in range(1, 9))
        check = parse_marker_log(log, list(range(1, 9)))
        self.assertTrue(check["complete"])
        self.assertTrue(check["inOrder"])
        self.assertEqual(check["missing"], [])

    def test_out_of_order_and_missing_reported(self):
        check = parse_marker_log(
            "phase3_confirm_item2 phase3_confirm_item1", [1, 2, 3])
        self.assertFalse(check["complete"])
        self.assertFalse(check["inOrder"])
        self.assertEqual(check["missing"], [3])


class BankLagPollingTests(unittest.TestCase):
    def test_physical_tap_change_measured_screen_lag_unknown(self):
        api = FakeApi(bank_after_polls=3)
        harness, _ = make_harness(api)
        result = harness.run_group(8, execute=True, manual="pass",
                                   bank_timeout=5.0)
        pad_bank = result["padBank"]
        self.assertEqual(pad_bank["baselineBank"], "A")
        self.assertEqual(pad_bank["changedTo"], "B")
        self.assertIsNotNone(pad_bank["apiLagSecFromPollStart"])
        self.assertGreater(pad_bank["sampleCount"], 3)
        # API polling never claims the companion screen refreshed.
        self.assertEqual(pad_bank["screenLag"], "unknown")
        # Bank change is claim evidence; with manual pass it can pass.
        self.assertEqual(result["verdict"], "pass")
        # No synthetic bank-choice retest was sent.
        self.assertFalse(any(c["type"] == "trigger_pad"
                             for c in api.commands))

    def test_no_change_within_timeout_is_unknown_not_fail(self):
        api = FakeApi(bank_after_polls=None)
        harness, _ = make_harness(api)
        result = harness.run_group(8, execute=True, manual="pass",
                                   bank_timeout=0.1)
        self.assertIsNone(result["padBank"]["changedTo"])
        self.assertIsNone(result["padBank"]["apiLagSecFromPollStart"])
        self.assertEqual(result["verdict"], "unknown")
        # Cleanup still attempted.
        self.assertIn({"type": "pad_bank_hold", "action": "up"},
                      api.commands)
        self.assertIn({"type": "stop"}, api.commands)


class EvidenceHelperTests(unittest.TestCase):
    def test_files_audio_log(self):
        with tempfile.TemporaryDirectory() as d:
            a, b = Path(d) / "a", Path(d) / "b"
            a.write_bytes(b"x")
            b.write_bytes(b"y")
            self.assertFalse(compare_files(a, b)["same"])
            p = Path(d) / "a.wav"
            with wave.open(str(p), "wb") as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(44100)
                w.writeframes(struct.pack("<h", 30000) * 100)
            self.assertGreater(analyse_wav(p)["peak"], 0.9)
        events = parse_led_log("tx b0 23 03\ntx b0 3d 01")
        self.assertEqual(len(events), 2)
        self.assertEqual(events[1]["bank"], "E")

    def test_evidence_is_json_serialisable(self):
        api = FakeApi(bank_after_polls=1)
        harness, _ = make_harness(api)
        run = harness.run_consolidated(list(range(1, 9)), execute=True)
        json.dumps(run)  # must not raise


if __name__ == "__main__":
    unittest.main()
