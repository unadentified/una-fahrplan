"""Tests for the abstract bake: the prose the Detail screen has no message to carry.

Run as the sibling tests are:

    python3 -m unittest discover -s scripts/tests -t scripts

The important property is not the ratio but the JOIN: record N must be the text of talk N,
because the app looks it up by position and never by identity. So these tests decode every
record out of the generated C and compare it with the feed, using the GUID records in the
programme as the map - exactly the one-way trip the watch makes, minus the C.
"""

from __future__ import annotations

import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BAKE = ROOT / "scripts" / "bake-schedule.py"
EMBED = ROOT / "scripts" / "embed-abstracts.py"
EVENTS = ROOT / "bridge" / "tests" / "fixtures" / "fahrplan40c3.v2.json"

RECORD = re.compile(r"\{\s*(\d+)u,\s*(\d+)u,\s*(\d+)u\s*\}")
C_BYTES = re.compile(r'"((?:[^"\\]|\\.)*)"')


def load_embed():
    spec = importlib.util.spec_from_file_location("embed_abstracts_under_test", EMBED)
    assert spec is not None and spec.loader is not None, "cannot load embed-abstracts.py"
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def unescape(literal: str) -> bytes:
    """The C string literal back to bytes: octal escapes and all."""
    out = bytearray()
    i = 0
    while i < len(literal):
        ch = literal[i]
        if ch == "\\":
            nxt = literal[i + 1]
            if nxt in "01234567":
                out.append(int(literal[i + 1:i + 4], 8))
                i += 4
                continue
            out.append({"n": 10, "\\": 92, '"': 34}.get(nxt, ord(nxt)))
            i += 2
            continue
        out.extend(ch.encode("utf-8"))
        i += 1
    return bytes(out)


class AbstractBake(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name) / "ScheduleData.c"
        cls.run_once()

    @classmethod
    def run_once(cls):
        return subprocess.run(
            [sys.executable, str(BAKE), "--source", "events-json",
             "--events", str(EVENTS), "-o", str(cls.out)],
            capture_output=True, text=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_the_bake_writes_the_text_beside_the_programme(self):
        result = self.run_once()
        self.assertEqual(result.returncode, 0, result.stderr)
        text = (self.out.parent / "AbstractData.c").read_text(encoding="utf-8")
        self.assertIn("fahrplan_abstract_count", text)
        self.assertIn("204 talks", result.stdout)

    def test_the_window_is_recorded_and_the_store_asserts_it(self):
        self.run_once()
        text = (self.out.parent / "AbstractData.c").read_text(encoding="utf-8")
        self.assertIn("fahrplan_abstract_window_bits = 10u", text)

    def test_record_n_is_talk_n(self):
        self.run_once()
        programme = self.out.read_text(encoding="utf-8")
        abstracts = (self.out.parent / "AbstractData.c").read_text(encoding="utf-8")

        guids = [g for _, g in sorted(
            (int(i), g) for i, g in re.findall(r"GUID (\d+) ([0-9a-f]{32})", programme))]
        blob = b"".join(unescape(lit) for lit in C_BYTES.findall(abstracts))
        records = [(int(o), int(c), int(r)) for o, c, r in RECORD.findall(abstracts)]

        self.assertEqual(len(guids), len(records))
        feed = {e["guid"].replace("-", "").lower(): (e.get("abstract") or "").strip()
                for e in json.loads(EVENTS.read_text(encoding="utf-8"))["schedule"]["events"]}

        mismatches = []
        for idx, (guid, (off, clen, rlen)) in enumerate(zip(guids, records)):
            raw = zlib.decompress(blob[off:off + clen], -15) if clen else b""
            self.assertEqual(len(raw), rlen, f"talk {idx}: declared length disagrees")
            # The bake strips Markdown, so the comparison is against the plaintext of the
            # same feed: the property under test is the JOIN, not the stripping.
            if raw.decode("utf-8") != load_embed().plain(feed[guid]):
                mismatches.append(idx)
        self.assertEqual(mismatches, [], "records do not match the feed's text")

    def test_the_blob_is_deterministic(self):
        self.run_once()
        first = (self.out.parent / "AbstractData.c").read_bytes()
        self.run_once()
        second = (self.out.parent / "AbstractData.c").read_bytes()
        self.assertEqual(first, second, "the same feed must bake to the same bytes")

    def test_an_empty_programme_still_emits_something_that_compiles(self):
        # A feed that published nothing bakes too, and a C array with an empty initialiser
        # does not compile - which would break the build on a quiet day, not on a busy one.
        ea = load_embed()
        text, stats = ea.generate([], {}, "nothing")
        self.assertEqual(stats["talks"], 0)
        self.assertIn("0", text.split("fahrplan_abstract_blob")[1].split(";")[0])
        self.assertIn("fahrplan_abstract_count", text)


if __name__ == "__main__":
    unittest.main()


class PlainText(unittest.TestCase):
    """The feed's Markdown, out. Baked as-is it printed its own asterisks on the glass."""

    @classmethod
    def setUpClass(cls):
        cls.ea = load_embed()

    def test_markdown_markers_are_gone_and_words_are_kept(self):
        p = self.ea.plain
        self.assertEqual(p("ysf stellt **Purpose** vor: **404: PURPOSE NOT FOUND**."),
                         "ysf stellt Purpose vor: 404: PURPOSE NOT FOUND.")
        self.assertEqual(p("Siehe [den Talk](https://example.org/x)."), "Siehe den Talk.")
        self.assertEqual(p("Ein `code` Wort"), "Ein code Wort")
        self.assertEqual(p("A &amp; B, <b>fett</b> und <https://x.y>"), "A & B, fett und")

    def test_lists_keep_a_marker_and_paragraphs_keep_their_breaks(self):
        # A bullet without a marker is an unmarked run-on line, and a paragraph run into the
        # one above it is invisible structure - both were part of "it reads as one block".
        self.assertEqual(self.ea.plain("- eins\n- zwei\n\nDrei"), "· eins\n· zwei\n\nDrei")

    def test_no_marker_survives_the_whole_corpus(self):
        import json, re
        feed = json.loads(EVENTS.read_text(encoding="utf-8"))["schedule"]["events"]
        leftovers = []
        for e in feed:
            out = self.ea.plain(e.get("abstract") or "")
            if "**" in out or "](" in out or re.search(r"<[a-zA-Z/]", out):
                leftovers.append(e["guid"])
        self.assertEqual(leftovers, [], "markers still reach the watch")
