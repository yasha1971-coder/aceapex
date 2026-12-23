import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

from perfguard import approved_levels, approved_speed, archive_verdict, release_round_trip, speed_declarations, speed_result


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
