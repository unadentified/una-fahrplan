"""Tests for the bake driver's source selection.

Run as the sibling build-tooling tests are:

    python3 -m unittest discover -s scripts/tests -t scripts

Drives the real script through subprocess with local fixtures, so nothing here touches
the network and the exit codes and reported counts are the ones CI would see.
"""

from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts" / "bake-schedule.py"
FIXTURES = ROOT / "bridge" / "tests" / "fixtures"

FAHRPLAN = FIXTURES / "schedule-38c3.json"
HALF_JSON = FIXTURES / "halfnarp-40c3.json"
HALF_HTML = FIXTURES / "halfnarp-40c3.html"


def run(*args):
    return subprocess.run([sys.executable, str(SCRIPT), *map(str, args)],
                          capture_output=True, text=True)


class BakeDriverTests(unittest.TestCase):
    def test_fahrplan_source_from_a_local_feed(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "fahrplan", "--feed", FAHRPLAN, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("140 talks", r.stdout)
            self.assertTrue(out.exists())
            self.assertIn("GUID=140", out.read_text())   # the feed carries identities

    def test_halfnarp_source_from_local_page_and_payload(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "halfnarp", "--page", HALF_HTML, "--data", HALF_JSON, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("204 talks", r.stdout)
            baked = out.read_text()
            self.assertIn("TALK=204", baked)
            self.assertNotIn("GUID=", baked)   # Halfnarp gives no identity at all

    def test_auto_prefers_the_fahrplan_feed_when_one_is_given(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "auto", "--feed", FAHRPLAN, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("140 talks", r.stdout)

    def test_check_writes_nothing(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "halfnarp", "--page", HALF_HTML, "--data", HALF_JSON,
                    "--check", "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("--check: nothing written", r.stdout)
            self.assertFalse(out.exists())

    def test_bad_feed_is_a_real_failure_not_a_silent_empty_bake(self):
        with tempfile.TemporaryDirectory() as d:
            bad = Path(d) / "bad.json"
            bad.write_text("not a schedule")
            out = Path(d) / "s.c"
            r = run("--source", "fahrplan", "--feed", bad, "-o", out)
            self.assertEqual(r.returncode, 1)
            self.assertFalse(out.exists())   # nothing was baked

    def test_bad_halfnarp_payload_is_a_real_failure(self):
        with tempfile.TemporaryDirectory() as d:
            bad = Path(d) / "bad.json"
            bad.write_text("{}")
            out = Path(d) / "s.c"
            r = run("--source", "halfnarp", "--page", HALF_HTML, "--data", bad, "-o", out)
            self.assertEqual(r.returncode, 1)
            self.assertFalse(out.exists())


if __name__ == "__main__":
    unittest.main()
