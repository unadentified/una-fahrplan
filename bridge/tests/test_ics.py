"""Tests for the ical source adapter.

The fixture is three real VEVENTs from the 40C3 export (fetched 2026-12-12):

  - the Opening Ceremony, `official` on a stage, track `Chaos Community Creations`
  - Science Pub Quiz, whose CATEGORIES start with `not recorded` - the trap that made
    an earlier filter drop eleven talks
  - an assembly in `NixOS Assembly`, which is official but not part of the programme

Four properties are load-bearing and each has a test below: the assembly is filtered,
the `not recorded` talk is not, a track spelled with an escaped comma survives whole,
and UTC instants become Hamburg wall-clock times.
"""

from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from fahrplan_bridge.ics import IcsError, parse_ics  # noqa: E402
from fahrplan_bridge.schedule import Schedule, Talk  # noqa: E402

FIXTURE = Path(__file__).parent / "fixtures" / "40c3.ics"


class ParseIcsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schedule = parse_ics(FIXTURE.read_bytes(), year=2026)

    def test_only_the_programme_on_a_stage_survives(self):
        titles = [t.title for t in self.schedule.talks]
        self.assertEqual(2, len(titles))
        self.assertIn("40C3: Opening Ceremony", titles)
        self.assertNotIn("NixOS Assembly", " ".join(t.room for t in self.schedule.talks))

    def test_a_talk_whose_categories_start_with_not_recorded_is_kept(self):
        # Eleven talks were lost this way: `not recorded,official,Entertainment` was
        # read as "not official" because the code looked at the first category only.
        self.assertIn("Science Pub Quiz", [t.title for t in self.schedule.talks])

    def test_utc_becomes_hamburg_wall_clock(self):
        opening = next(t for t in self.schedule.talks if "Opening" in t.title)
        self.assertEqual("11:00", opening.start)      # 10:00Z in December is CET+1
        self.assertEqual("2026-12-27", opening.day)
        self.assertEqual("00:30:00", opening.duration)
        self.assertEqual(30, opening.duration_minutes)

    def test_a_late_evening_talk_moves_to_the_next_local_day(self):
        # 23:25Z on the 28th is 00:25 on the 29th in Hamburg. Reading the UTC date
        # instead would list it on the wrong day, one hour out of place.
        quiz = next(t for t in self.schedule.talks if t.title == "Science Pub Quiz")
        self.assertEqual("2026-12-29", quiz.day)
        self.assertEqual("00:25", quiz.start)

    def test_the_hub_uid_becomes_the_guid(self):
        opening = next(t for t in self.schedule.talks if "Opening" in t.title)
        self.assertEqual("67fc59ed-a487-5e7c-97bf-1a508a460e10", opening.guid)

    def test_track_survives_an_escaped_comma(self):
        opening = next(t for t in self.schedule.talks if "Opening" in t.title)
        self.assertEqual("Chaos Community Creations", opening.track)

    def test_a_track_that_contains_a_comma_stays_one_track(self):
        # `Ethics\, Society and Politics` was split into three and vanished from the
        # track table, so those talks showed no track at all.
        fixture = FIXTURE.read_text(encoding="utf-8")
        document = fixture.replace(
            "CATEGORIES:official,Chaos Community Creations",
            "CATEGORIES:official,Ethics\\, Society and Politics", 1)
        schedule = parse_ics(document, year=2026)
        self.assertIn("Ethics, Society and Politics", schedule.tracks)

    def test_durations_are_well_formed(self):
        import re
        for talk in self.schedule.talks:
            self.assertRegex(talk.duration, r"^\d{2}:[0-5]\d:[0-5]\d$")


class PersonsJoinTest(unittest.TestCase):
    def test_speakers_are_joined_on_title_day_and_start(self):
        page = Schedule(
            acronym="40C3", title="40C3", start="2026-12-27T11:00", end="2026-12-27T11:30",
            time_zone_name="Europe/Berlin", days=["2026-12-27"],
            rooms=["access"], tracks=[],
            talks=[Talk(guid="x", code="X", title="40C3: Opening Ceremony", room="access",
                        day="2026-12-27", start="11:00", duration="00:30:00",
                        persons=["tomate", "LJ"])],
        )
        schedule = parse_ics(FIXTURE.read_bytes(), year=2026, persons_from=page)
        opening = next(t for t in schedule.talks if "Opening" in t.title)
        self.assertEqual(["tomate", "LJ"], opening.persons)

    def test_a_talk_without_a_page_match_keeps_no_speakers(self):
        schedule = parse_ics(FIXTURE.read_bytes(), year=2026)
        self.assertTrue(all(t.persons == [] for t in schedule.talks))

    def test_an_empty_calendar_is_refused(self):
        with self.assertRaises(IcsError):
            parse_ics("BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n", year=2026)


if __name__ == "__main__":
    unittest.main()
