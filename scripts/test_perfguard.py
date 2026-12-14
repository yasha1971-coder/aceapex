import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import Mock, patch

from perfguard import approved_levels, archive_verdict, release_round_trip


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
