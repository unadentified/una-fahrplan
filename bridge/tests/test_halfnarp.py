"""Tests for the Halfnarp source adapter.

The fixture is the real payload (the page and its `/-/talkpreferences` JSON, both
fetched 2026-12-08), so the parse is checked against data the CCC actually serves. The
last tests walk the committed fixture through the real emitter, which is the only thing
that proves a Halfnarp programme carries NO identity - the property that makes its talks
unsaveable on the watch.
"""

from __future__ import annotations

import os
import sys
import unittest
from collections import Counter
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from fahrplan_bridge.halfnarp import (  # noqa: E402
    HalfnarpError,
    parse_halfnarp,
    parse_tracks,
)
from fahrplan_bridge.wire import emit  # noqa: E402

FIXTURES = Path(__file__).parent / "fixtures"
PAGE = FIXTURES / "halfnarp-40c3.html"
DATA = FIXTURES / "halfnarp-40c3.json"


class TestTracks(unittest.TestCase):
    def test_the_legend_yields_the_track_names(self):
        tracks = parse_tracks(PAGE.read_bytes())
        self.assertEqual(tracks[53], "Security")
        self.assertEqual(tracks[58], "Ethics, Society & Politics")  # &amp; unescaped
        self.assertEqual(tracks[54], "Hardware & Making")
        self.assertEqual(len(tracks), 7)
        self.assertNotIn(999, tracks)     # the commented-out id="999" entry
        self.assertNotIn(378, tracks)     # the .legend block

    def test_an_empty_page_yields_no_tracks_rather_than_raising(self):
        self.assertEqual(parse_tracks("<html></html>"), {})


class TestParse(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tracks = parse_tracks(PAGE.read_bytes())
        cls.s = parse_halfnarp(DATA.read_bytes(), cls.tracks)

    def test_parses_the_whole_published_programme(self):
        self.assertEqual(len(self.s.talks), 204)
        self.assertEqual(self.s.acronym, "40C3")
        self.assertEqual(self.s.time_zone_name, "Europe/Berlin")
        self.assertEqual(self.s.days, ["2026-12-27", "2026-12-28", "2026-12-29", "2026-12-30"])

    def test_fields_of_a_known_talk(self):
        t = [x for x in self.s.talks if x.code == "3378LW"][0]
        self.assertEqual(t.title, "Model Citizen iPhone \u2013 Wie der Staat bei Apple zur Miete wohnt")
        self.assertEqual(t.track, "Ethics, Society & Politics")
        self.assertEqual(t.day, "2026-12-29")
        self.assertEqual(t.start, "11:30")
        self.assertEqual(t.duration, "00:40:00")   # 2400 seconds
        self.assertEqual(t.duration_minutes, 40)
        self.assertEqual(t.language, "de")
        self.assertEqual(t.persons, ["Constantin"])

    def test_no_identity_is_invented(self):
        # The crux: Halfnarp has no unique identity, so the adapter must give none. A
        # guid here would be a key that could COLLIDE across a revision (codes/ids are
        # not unique per talk in pretalx data), silently merging two saved talks.
        for t in self.s.talks:
            self.assertEqual(t.guid, "", f"invented identity on {t.code}")

    def test_the_event_id_is_carried_only_as_a_fallback(self):
        # It travels in `code` so the app can use it as a non-primary fallback, but it is
        # NOT the key. On this snapshot the ids happen not to repeat (204 ids, 204 rows) -
        # recorded, not relied on, because the snippet's own evidence is that the related
        # feed `code` DOES repeat across slots.
        ids = [t.code for t in self.s.talks]
        self.assertEqual(len(set(ids)), len(ids))
        self.assertEqual(Counter(len(i) for i in ids), Counter({6: 204}))

    def test_no_room_data_anywhere_and_rooms_are_tolerated(self):
        self.assertEqual(self.s.rooms, [])
        self.assertTrue(all(t.room == "" for t in self.s.talks))
        self.assertEqual(len(self.s.talks_in("Nowhere")), 0)

    def test_every_talk_has_a_title_and_a_usable_start(self):
        for t in self.s.talks:
            self.assertTrue(t.title, f"empty title: {t.code}")
            self.assertTrue(t.day)
            self.assertGreaterEqual(t.starts_at_minute, 0, f"bad start: {t.title}")

    def test_the_track_legend_is_attached_to_the_talks(self):
        # Sorted by track id (the page lists them out of id order): 53..59.
        self.assertEqual(self.s.tracks, [
            "Security", "Hardware & Making", "Chaos Community Creations",
            "Entertainment", "Art & Beauty", "Ethics, Society & Politics", "Science",
        ])
        used = {t.track for t in self.s.talks}
        self.assertTrue(used <= set(self.s.tracks))
        self.assertNotIn("", used)

    def test_rejects_a_payload_that_is_not_a_list(self):
        for bad in ("not json", b"{}", '{"a": 1}'):
            with self.assertRaises(HalfnarpError):
                parse_halfnarp(bad)

    def test_an_empty_list_is_a_valid_empty_programme(self):
        self.assertEqual(parse_halfnarp([], self.tracks).talks, [])


class TestRoundTripThroughTheWire(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.s = parse_halfnarp(DATA.read_bytes(), parse_tracks(PAGE.read_bytes()))
        cls.text = emit(cls.s)

    def _lines(self, prefix):
        return [ln for ln in self.text.splitlines() if ln.startswith(prefix + " ")]

    def test_the_emitted_programme_carries_every_talk(self):
        self.assertEqual(len(self._lines("TALK")), 204)

    def test_no_guid_records_are_emitted(self):
        # No identity at all: every TALK line carries an empty guid, so the watch refuses
        # to save any of them. One GUID record here and the app would try to save by guid.
        self.assertEqual(self._lines("GUID"), [])

    def test_no_room_records_and_talks_point_at_no_room(self):
        self.assertEqual(self._lines("ROOM"), [])
        for ln in self._lines("TALK"):
            self.assertEqual(int(ln.split()[3]), -1)     # roomIdx -1, not a room

    def test_the_conference_window_survives(self):
        conf = self._lines("CONF")
        self.assertEqual(len(conf), 1)
        self.assertEqual(conf[0].split()[1], "40C3")

    def test_the_emitted_title_is_present_for_a_saved_lookup(self):
        # The title is the key, so it must survive the wire's folding intact enough to
        # match. Check a known talk's title appears on its TALK line.
        line = [ln for ln in self._lines("TALK") if " 3378LW " in ln + " "][0]
        self.assertIn("Model Citizen iPhone", line)


if __name__ == "__main__":
    unittest.main()
