import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

from perfguard import (approved_levels, approved_size, approved_speed, archive_verdict, measure_round, parse_phases, phase_summary,
                       release_round_trip, size_declarations, speed_declarations, speed_result)


def pull_request(labels, body="PERFGUARD-ARCHIVE-CHANGES: 21, 23"):
    return {"pull_request": {"labels": [{"name": label} for label in labels], "body": body}}


class ArchivePolicyTest(unittest.TestCase):
    def test_permission_is_scoped_by_label_and_declared_level(self):
        self.assertEqual(approved_levels(pull_request([]), "21"), set())
        self.assertEqual(approved_levels(pull_request(["other"]), ""), set())
        self.assertEqual(approved_levels(pull_request(["bytes-change"]), ""), {21, 23})
        self.assertEqual(approved_levels({}, "21"), {21})
        with self.assertRaises(ValueError):
            approved_levels(pull_request(["bytes-change"], ""), "")

    def test_labeled_pr_rejects_growth_above_exact_limit(self):
        event = json.loads(json.dumps(pull_request(["bytes-change"])))
        allowed = 21 in approved_levels(event, "")
        decoder = Mock(return_value=True)
        self.assertEqual(archive_verdict(True, allowed, [2_000_000, 2_001_001], decoder)[0], "FAIL")
        decoder.assert_not_called()
        self.assertEqual(archive_verdict(True, allowed, [2_000_000, 2_001_000], decoder)[0], "CHANGED")
        decoder.assert_called_once_with()

    def test_declared_size_growth(self):
        # TRINITY-PERFGUARD-SIZE-1: #161's level 22 grows 47 508 293 -> 47 563 083 B (+0.1153 %); declared +0.12 % with the size-change label
        body = "PERFGUARD-ARCHIVE-CHANGES: 22\nPERFGUARD-SIZE-CHANGES: 22 +0.12% reason=encoder-2x\n"
        event = json.loads(json.dumps(pull_request(["bytes-change", "size-change"], body)))
        allowed, declared = 22 in approved_levels(event, ""), approved_size(event)
        sizes = [47_508_293, 47_563_083]
        ok = Mock(return_value=True)
        state, reason = archive_verdict(True, allowed, sizes, ok, None, declared.get(22))
        self.assertEqual(state, "CHANGED"); self.assertIn("declared growth +0.12%", reason); ok.assert_called_once_with()
        # above the declared percent: fails before the released decoder is asked
        tight = size_declarations("PERFGUARD-SIZE-CHANGES: 22 +0.1% reason=encoder-2x")
        bad = Mock(return_value=True)
        self.assertEqual(archive_verdict(True, True, sizes, bad, None, tight[22])[0], "FAIL"); bad.assert_not_called()
        # without the size-change label the declaration is ignored: the 0.05 % limit holds
        nolabel = json.loads(json.dumps(pull_request(["bytes-change"], body)))
        self.assertEqual(approved_size(nolabel), {})
        self.assertEqual(archive_verdict(True, True, sizes, Mock(return_value=True), None, approved_size(nolabel).get(22))[0], "FAIL")
        # a level that is not declared keeps 0.05 %; a level outside PERFGUARD-ARCHIVE-CHANGES fails as before
        self.assertIsNone(declared.get(13))
        self.assertEqual(archive_verdict(True, True, sizes, Mock(return_value=True), None, declared.get(13))[0], "FAIL")
        self.assertEqual(archive_verdict(True, False, sizes, Mock(return_value=True), None, declared.get(22))[0], "FAIL")
        # the released decoder must still restore the bytes
        self.assertEqual(archive_verdict(True, True, sizes, Mock(return_value=False), None, declared.get(22))[0], "FAIL")
        # declarations: at most +0.5 %, known levels, one line, the label needs the line
        for text in ("PERFGUARD-SIZE-CHANGES: 22 +0.6% reason=x", "PERFGUARD-SIZE-CHANGES: 2 +0.1% reason=x",
                     "PERFGUARD-SIZE-CHANGES: 22 -0.1% reason=x", "PERFGUARD-SIZE-CHANGES: 22 +0.1%",
                     "PERFGUARD-SIZE-CHANGES: 22 +0.1% reason=x\nPERFGUARD-SIZE-CHANGES: 23 +0.1% reason=x"):
            with self.assertRaises(ValueError):
                size_declarations(text)
        with self.assertRaises(ValueError):
            approved_size(json.loads(json.dumps(pull_request(["size-change"], "PERFGUARD-ARCHIVE-CHANGES: 22\n"))))

    def test_no_header_version_exception_after_2_12(self):
        # TRINITY-PERFGUARD22-1: 2.12.0 reads version 7 - level 22 goes to the released decoder again (no exception left)
        from perfguard import NEW_HEADER_VERSION
        self.assertEqual(NEW_HEADER_VERSION, {})

    def test_new_header_version_skips_only_the_released_decoder(self):
        # BWT-TAR-1: level 22 writing header version 7 - the released decoder is not asked; approval and the size limit still apply
        decoder = Mock(return_value=False)
        self.assertEqual(archive_verdict(True, True, [2_000, 1_900], decoder, 7)[0], "CHANGED")
        self.assertEqual(archive_verdict(True, False, [2_000, 1_900], decoder, 7)[0], "FAIL")
        self.assertEqual(archive_verdict(True, True, [2_000_000, 2_001_001], decoder, 7)[0], "FAIL")
        decoder.assert_not_called()
        self.assertEqual(archive_verdict(True, True, [2_000, 1_900], decoder)[0], "FAIL")
        decoder.assert_called_once_with()

    def test_unapproved_or_unreadable_archives_fail(self):
        decoder = Mock(return_value=False)
        self.assertEqual(archive_verdict(True, False, [2_000, 1_900], decoder)[0], "FAIL")
        self.assertEqual(archive_verdict(False, False, [2_000, 2_000], decoder)[0], "PASS")
        decoder.assert_not_called()
        self.assertEqual(archive_verdict(True, True, [2_000, 1_900], decoder)[0], "FAIL")
        decoder.assert_called_once_with()

    def test_release_check_requires_exact_bytes_and_successful_exit(self):
        with TemporaryDirectory() as directory:
            work = Path(directory)
            raw = work / "raw"
            raw.write_bytes(b"original\x00bytes")
            archive, decoder = work / "archive", work / "decoder"

            def run(args, check):
                self.assertFalse(check)
                self.assertEqual(args[:4], [str(decoder.resolve()), "d", "--in", str(archive)])
                Path(args[5]).write_bytes(restored)
                return subprocess.CompletedProcess(args, exit_code)

            for restored, exit_code, ok in [(raw.read_bytes(), 0, True), (b"original\x00byteX", 0, False),
                                             (raw.read_bytes()[:-1], 0, False), (raw.read_bytes(), 1, False)]:
                with self.subTest(restored=restored, exit_code=exit_code), patch("perfguard.subprocess.run", run):
                    self.assertEqual(release_round_trip(decoder, archive, raw, work), ok)


def rounds(change, aa=0.009, base=1189.0):
    """5 rounds (base, head, base) with the given A/A spread and paired change of the head."""
    return [(base * (1 + aa / 2), base * (1 + change), base * (1 - aa / 2)) for _ in range(5)]


class SpeedPolicyTest(unittest.TestCase):   # ZCHKD-SPEED-1
    def test_declaration_needs_label_and_format(self):
        body = "PERFGUARD-SPEED-CHANGES: 13 D -6.5% reason=zstd-content-checksum"
        self.assertEqual(approved_speed(pull_request([], body), ""), {})
        self.assertEqual(approved_speed(pull_request(["speed-change"], body), "")[13]["fraction"], 0.065)
        self.assertEqual(set(approved_speed({}, "13 D -6.5% reason=x; 21 D -2% reason=y")), {13, 21})
        for bad in ("13 D -6.5%", "13 C -6.5% reason=x", "14 D -6.5% reason=x", "13 D -60% reason=x",
                    "13 D -1% reason=x; 13 D -2% reason=y", "13 D +6.5% reason=x"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                speed_declarations(f"PERFGUARD-SPEED-CHANGES: {bad}")
        with self.assertRaises(ValueError):
            approved_speed(pull_request(["speed-change"], "no declaration"), "")

    def test_declared_slowdown_passes_only_up_to_its_percent(self):
        declared = {"fraction": 0.065, "reason": "zstd-content-checksum"}
        self.assertEqual(speed_result(rounds(-0.0613))["state"], "FAIL")                    # undeclared: as before
        self.assertEqual(speed_result(rounds(-0.0613), declared=declared)["state"], "DECLARED")
        self.assertEqual(speed_result(rounds(-0.09), declared=declared)["state"], "FAIL")    # beyond declared + A/A
        self.assertEqual(speed_result(rounds(-0.0613), declared={"fraction": 0.03, "reason": "x"})["state"], "FAIL")
        self.assertEqual(speed_result(rounds(-0.01), declared=declared)["state"], "WATCH")   # inside 3 %: unchanged


class PhaseTest(unittest.TestCase):   # GATE-PHASE-1
    def test_phases_argument(self):
        self.assertEqual(parse_phases("malloc"), [None])
        self.assertEqual(parse_phases("0:0, 512:3136"), [(0, 0), (512, 3136)])
        for bad in ("", "0", "0:4096", "4096:0", "0:0,0:0", "-1:0", "0:0;1:1"):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                parse_phases(bad)

    @staticmethod
    def triplet(base, head, rates=(100.0, 100.0, 100.0)):
        return [{"phase": list(p), "D": d} for p, d in zip((base, head, base), rates)]

    def test_different_phases_are_reported(self):
        alike = phase_summary([self.triplet((16, 16, 0), (16, 16, 0))] * 5)
        self.assertTrue(alike["same"])
        self.assertEqual(len(alike["met"]), 1)
        differ = phase_summary([self.triplet((16, 16, 0), (16, 16, 0)), self.triplet((16, 16, 0), (0, 1088, 3008), (100, 97, 100))])
        self.assertFalse(differ["same"])
        self.assertAlmostEqual(min(m["change"] for m in differ["met"]), -0.03)

    def test_worker_must_use_the_requested_phases(self):
        process = Mock()
        process.stdout.readline.return_value = "10 - 5.0 16 16 0\n"
        self.assertEqual(measure_round(process, 100)["phase"], [16, 16, 0])
        process.stdin.write.assert_called_with("round\n")
        with self.assertRaises(RuntimeError):
            measure_round(process, 100, (0, 1088))
        process.stdin.write.assert_called_with("round 0 1088\n")
