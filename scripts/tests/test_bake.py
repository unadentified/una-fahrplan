"""Tests for the bake driver's source selection.

Run as the sibling build-tooling tests are:

    python3 -m unittest discover -s scripts/tests -t scripts

Most tests drive the real script through subprocess with local fixtures, so nothing here
touches the network and the exit codes and reported counts are the ones CI would see.

`NetworkCase` imports the script instead, because the two outcomes that matter most for
`auto` are decided by how the FETCH fails - a 404 (normal, keep the committed programme)
versus a page that arrives and cannot be parsed (a defect, stop the bake) - and there is no
way to serve a 404 from a file fixture.
"""

from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
import urllib.error
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "scripts" / "bake-schedule.py"
FIXTURES = ROOT / "bridge" / "tests" / "fixtures"

FAHRPLAN = FIXTURES / "schedule-38c3.json"
HALF_JSON = FIXTURES / "halfnarp-40c3.json"
HALF_HTML = FIXTURES / "halfnarp-40c3.html"
ICS = FIXTURES / "40c3.ics"
PAGE = FIXTURES / "fahrplan40c3.html"
EVENTS = FIXTURES / "fahrplan40c3.v2.json"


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

    def test_ics_source_joins_the_speakers_from_the_page(self):
        # The end-to-end shape of the bake CI runs: calendar for identity, page for names.
        # A programme with no speakers must not come out of this, and the count is printed
        # so a regression is visible in the log and not only in the generated header.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "ics", "--ics", ICS, "--html", PAGE, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("GUID=2", out.read_text())     # the calendar fixture's UIDs
            self.assertIn("PERSON=2", out.read_text())   # ...and the page's names
            self.assertIn("speakers", r.stdout)
            self.assertNotIn("0 speakers", r.stdout)

    def test_halfnarp_source_from_local_page_and_payload(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "halfnarp", "--page", HALF_HTML, "--data", HALF_JSON, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("204 talks", r.stdout)
            baked = out.read_text()
            self.assertIn("TALK=204", baked)
            self.assertNotIn("GUID=", baked)   # Halfnarp gives no identity at all

    def test_events_json_source_from_a_local_file(self):
        # The primary source, end to end, with no network: identity, speakers, rooms and
        # tracks all come out of one document, and the acronym is the feed's own.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "events-json", "--events", EVENTS, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("204 talks", r.stdout)
            self.assertIn("288 speakers", r.stdout)     # distinct people, not records
            baked = out.read_text()
            self.assertIn("TALK=204", baked)
            self.assertIn("PERSON=202", baked)          # two slots really are uncredited
            self.assertIn("GUID=204", baked)
            self.assertIn("CONF 40C3 ", baked)          # the feed's acronym, not 26C3
            self.assertNotIn("26C3", baked)

    def test_a_v2_programme_whose_speakers_did_not_join_is_refused(self):
        # The P0 guard, on the new source: a readable document whose talks credit nobody
        # must not bake. Without this, a v2 rewrite that drops `participants` would ship a
        # speaker-less programme and exit 0, which is exactly the defect P0 fixed.
        doc = {
            "schedule": {
                "conference": {"acronym": "40c3", "timeZone": {"name": "Europe/Berlin"},
                               "rooms": [{"name": "access"}], "tracks": []},
                "events": [{
                    "guid": "67fc59ed-a487-5e7c-97bf-1a508a460e10",
                    "title": "A talk nobody is credited for",
                    "start": "2026-12-27T11:00:00+01:00",
                    "end": "2026-12-27T11:30:00+01:00",
                    "room": {"name": "access"},
                    "track": {"slug": "science"},
                    "participants": [],
                }],
                "persons": [],
            }
        }
        with tempfile.TemporaryDirectory() as d:
            bad = Path(d) / "speakerless.json"
            bad.write_text(json.dumps(doc), encoding="utf-8")
            out = Path(d) / "s.c"
            r = run("--source", "events-json", "--events", bad, "-o", out)
            self.assertEqual(r.returncode, 1, r.stdout)
            self.assertFalse(out.exists())
            self.assertIn("0 speakers", r.stderr)

    def test_a_truncated_events_json_file_is_a_real_failure(self):
        # Half a document parses as nothing. It must not become a programme with talks
        # missing, and it must not fall through to another source either.
        with tempfile.TemporaryDirectory() as d:
            bad = Path(d) / "half.json"
            bad.write_bytes(EVENTS.read_bytes()[: EVENTS.stat().st_size // 2])
            out = Path(d) / "s.c"
            r = run("--source", "events-json", "--events", bad, "-o", out)
            self.assertEqual(r.returncode, 1)
            self.assertFalse(out.exists())

    def test_auto_prefers_the_fahrplan_feed_when_one_is_given(self):
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            r = run("--source", "auto", "--events", EVENTS, "-o", out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("204 talks", r.stdout)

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


class NetworkCase(unittest.TestCase):
    """`auto`, with the network replaced by whatever the test needs the fetch to do.

    The two cases below are the ones that were indistinguishable before: a 404 from the
    page and a page this module cannot read both ended as "no speakers", and `auto` then
    wrote a 32,568-byte programme and exited 0.
    """

    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("bake_schedule_under_test", SCRIPT)
        cls.bake = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.bake)

    @staticmethod
    def _response(body: bytes):
        stream = io.BytesIO(body)
        stream.__enter__ = lambda: stream          # urlopen's result is used as a context
        stream.__exit__ = lambda *a: False
        return stream

    def _run(self, *, page, out, events=None, ics_error=None):
        """Run `auto` with a fake network. Returns (rc, stdout, stderr).

        `events=None` makes the v2 export answer 404, i.e. not published - which keeps the
        tests written before it existed aimed at the sources below it.
        """
        def fake_urlopen(req, timeout=None):
            url = getattr(req, "full_url", str(req))
            if "ical/events" in url:
                if ics_error is not None:
                    raise ics_error
                return self._response(ICS.read_bytes())
            if "fahrplan.v2.json" in url:
                if isinstance(events, Exception):
                    raise events
                if events is None:
                    raise urllib.error.HTTPError(url, 404, "Not Found", None, None)
                return self._response(events)
            if "fahrplan" in url and url.rstrip("/").endswith("fahrplan"):
                if isinstance(page, Exception):
                    raise page
                return self._response(page)
            raise urllib.error.HTTPError(url, 404, "Not Found", None, None)

        stdout, stderr = io.StringIO(), io.StringIO()
        with mock.patch("urllib.request.urlopen", fake_urlopen), \
                contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            rc = self.bake.main(["--source", "auto", "-o", str(out)])
        return rc, stdout.getvalue(), stderr.getvalue()

    def test_the_v2_json_is_baked_first_and_nothing_below_it_is_touched(self):
        # The whole point of the order: when the official export is published, the export
        # is the programme - no calendar, no page, no join.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            rc, stdout, stderr = self._run(page=PAGE.read_bytes(),
                                           events=EVENTS.read_bytes(), out=out)
            self.assertEqual(0, rc, stderr)
            self.assertIn("204 talks", stdout)
            self.assertIn("288 speakers", stdout)
            self.assertIn("CONF 40C3 ", out.read_text())
            self.assertNotIn("ical export", stdout)
            self.assertNotIn("Fahrplan page", stdout)

    def test_a_v2_feed_that_arrives_and_cannot_be_parsed_stops_the_bake(self):
        # 200, and the body is not the export. Falling through would bake the calendar and
        # replace a guid-keyed programme with a speaker-less one, silently.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            rc, stdout, stderr = self._run(page=PAGE.read_bytes(),
                                           events=b'{"schedule": {"conference": {}}}',
                                           out=out)
            self.assertEqual(1, rc, stdout)
            self.assertFalse(out.exists(), "a defective programme was written")
            self.assertIn("FAILED", stderr)
            self.assertIn("v2 JSON", stderr)
            self.assertNotIn("ical export", stdout)

    def test_nothing_published_anywhere_keeps_the_committed_programme(self):
        # Every source 404s: the pre-event state. Exit 0, write nothing, say so.
        gone = urllib.error.HTTPError("https://x/", 404, "Not Found", None, None)
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            rc, stdout, stderr = self._run(page=gone, ics_error=gone, out=out)
            self.assertEqual(0, rc, stderr)
            self.assertIn("nothing published", stdout)
            self.assertFalse(out.exists())

    def test_a_404_page_bakes_the_calendar_and_says_it_has_no_speakers_by_design(self):
        # A year whose programme is not out: the page 404s, the calendar does not. That is
        # normal, so it exits 0 - and it must SAY the programme has no speakers rather than
        # leave the reader to notice.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            rc, stdout, _ = self._run(page=urllib.error.HTTPError(
                "https://x/fahrplan/", 404, "Not Found", None, None), out=out)
            self.assertEqual(0, rc, stdout)
            self.assertIn("0 speakers", stdout)
            self.assertIn("by design", stdout)
            self.assertTrue(out.exists())

    def test_a_page_that_cannot_be_parsed_stops_the_bake(self):
        # The page is THERE (200) and the parse finds nothing in it. The calendar would
        # still bake, with every talk speaker-less - the silent programme this card is
        # about. It must fail, loudly, and it must not fall through to Halfnarp either.
        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            rc, stdout, stderr = self._run(
                page=b"<html><body><p>nothing here</p></body></html>", out=out)
            self.assertEqual(1, rc, stdout)
            self.assertFalse(out.exists(), "a defective programme was written")
            self.assertIn("FAILED", stderr)
            self.assertIn("speakers", stderr)
            self.assertNotIn("trying Halfnarp", stdout)

    def test_the_guard_refuses_a_readable_source_with_no_speakers(self):
        # The page parses, but to talks with no people in them (the join finds nothing).
        # Nothing downstream reads the PERSON count, so the refusal has to happen here.
        import fahrplan_bridge.fahrplan_html as fahrplan_html
        from fahrplan_bridge import ics as ics_module

        empty = ics_module.parse_ics(ICS.read_bytes(), year=2026)   # no page -> no names
        self.assertFalse(any(t.persons for t in empty.talks))

        with tempfile.TemporaryDirectory() as d:
            out = Path(d) / "s.c"
            with mock.patch.object(fahrplan_html, "parse_page", return_value=empty):
                rc, stdout, stderr = self._run(page=PAGE.read_bytes(), out=out)
            self.assertEqual(1, rc, stdout)
            self.assertFalse(out.exists())
            self.assertIn("0 speakers", stderr)


if __name__ == "__main__":
    unittest.main()
