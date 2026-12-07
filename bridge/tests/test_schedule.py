"""Tests for the Fahrplan schedule parser.

The last test parses the real 38C3 feed (kept under tests/fixtures/), which is the
only check that proves the parser against data the CCC actually published rather
than against data I wrote to match my own assumptions.
"""

import json
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from fahrplan_bridge.schedule import (  # noqa: E402
    ScheduleError,
    hms_to_minutes,
    parse_schedule,
    schedule_url,
)

FIXTURES = os.path.join(os.path.dirname(__file__), "fixtures")

# Deliberately awkward: one talk has no 'room' (it must fall back to the dict key),
# one has nulls, and the rooms dict is keyed by name as the real feed is.
MINIMAL = {
    "$schema": "https://c3voc.de/schedule/schema.json",
    "generator": {"name": "pretalx", "version": "test"},
    "schedule": {
        "url": "https://example.invalid/schedule/",
        "version": "1.4",
        "base_url": "https://example.invalid",
        "conference": {
            "acronym": "TestCon",
            "title": "TestCon 2026",
            "start": "2026-12-27",
            "end": "2026-12-30",
            "daysCount": 2,
            "timeslot_duration": "00:15",
            "time_zone_name": "Europe/Berlin",
            "rooms": [{"name": "Saal 1"}, {"name": "Saal 2"}],
            "tracks": [{"name": "CCC"}, {"name": "Security"}],
            "days": [
                {
                    "index": 1,
                    "date": "2026-12-27",
                    "day_start": "2026-12-27T10:00:00+01:00",
                    "day_end": "2026-12-28T02:00:00+01:00",
                    "rooms": {
                        "Saal 1": [
                            {
                                "guid": "g-1",
                                "code": "ABC1",
                                "title": "Opening",
                                "date": "",
                                "start": "10:30",
                                "duration": "00:30:00",
                                "room": "Saal 1",
                                "type": "Ceremony",
                                "track": "CCC",
                                "language": "en",
                                "abstract": "Welcome.",
                                "do_not_record": False,
                                "persons": [{"public_name": "Ada L."}, {"public_name": "Bo C."}],
                            },
                            {
                                # no 'room' key at all -> must fall back to the dict key
                                "guid": "g-2",
                                "code": "ABC2",
                                "title": "A Very Long Talk Title That Will Need Trimming",
                                "start": "11:15",
                                "duration": "01:00:00",
                                "type": "Lecture",
                                "track": "Security",
                                "language": "de",
                                "persons": None,
                            },
                        ]
                    },
                },
                {
                    "index": 2,
                    "date": "2026-12-28",
                    "rooms": {
                        "Saal 2": [
                            {
                                "guid": "g-3",
                                "code": "ABC3",
                                "title": None,          # null title must not become 'None'
                                "start": "bad",         # unparsable start
                                "duration": None,
                                "room": "Saal 2",
                            }
                        ]
                    },
                },
            ],
        },
    },
}


class TestParsing(unittest.TestCase):
    def setUp(self):
        self.s = parse_schedule(json.dumps(MINIMAL))

    def test_conference_fields(self):
        self.assertEqual(self.s.acronym, "TestCon")
        self.assertEqual(self.s.time_zone_name, "Europe/Berlin")
        self.assertEqual(self.s.rooms, ["Saal 1", "Saal 2"])
        self.assertEqual(self.s.tracks, ["CCC", "Security"])

    def test_days_and_flattening(self):
        self.assertEqual(self.s.days, ["2026-12-27", "2026-12-28"])
        self.assertEqual(len(self.s.talks), 3)

    def test_room_falls_back_to_dict_key(self):
        t = [x for x in self.s.talks if x.guid == "g-2"][0]
        self.assertEqual(t.room, "Saal 1")

    def test_talk_date_falls_back_to_day(self):
        t = [x for x in self.s.talks if x.guid == "g-1"][0]
        self.assertEqual(t.day, "2026-12-27")

    def test_nulls_do_not_leak_the_string_none(self):
        t = [x for x in self.s.talks if x.guid == "g-3"][0]
        self.assertEqual(t.title, "")
        self.assertEqual(t.duration, "")
        self.assertNotIn("None", (t.title, t.duration, t.abstract))
        self.assertEqual(t.persons, [])

    def test_duration_and_start_helpers(self):
        t = [x for x in self.s.talks if x.guid == "g-2"][0]
        self.assertEqual(t.duration_minutes, 60)
        self.assertEqual(t.starts_at_minute, 11 * 60 + 15)
        bad = [x for x in self.s.talks if x.guid == "g-3"][0]
        self.assertEqual(bad.starts_at_minute, -1)
        self.assertEqual(bad.duration_minutes, 0)

    def test_title_for_watch(self):
        t = [x for x in self.s.talks if x.guid == "g-2"][0]
        out = t.title_for_watch(20)
        self.assertLessEqual(len(out), 20)
        self.assertTrue(out.endswith("\u2026"))
        short = [x for x in self.s.talks if x.guid == "g-1"][0]
        self.assertEqual(short.title_for_watch(20), "Opening")

    def test_queries(self):
        self.assertEqual(len(self.s.talks_on("2026-12-27")), 2)
        self.assertEqual(len(self.s.talks_in("Saal 2")), 1)
        up = self.s.upcoming_after(11 * 60)
        self.assertEqual([t.guid for t in up], ["g-2"])

    def test_rejects_non_schedule(self):
        for bad in ("not json", "{}", '{"schedule": {}}', json.dumps({"schedule": {"conference": 5}})):
            with self.assertRaises(ScheduleError):
                parse_schedule(bad)

    def test_url_pattern(self):
        self.assertIn("/congress/2026/", schedule_url(2026))
        self.assertTrue(schedule_url(2026).endswith("/schedule/export/schedule.json"))


class TestHms(unittest.TestCase):
    def test_values(self):
        self.assertEqual(hms_to_minutes("01:30:00"), 90)
        self.assertEqual(hms_to_minutes("00:45:00"), 45)
        self.assertEqual(hms_to_minutes("02:00:00"), 120)
        self.assertEqual(hms_to_minutes("00:00:59"), 0)   # floors
        self.assertEqual(hms_to_minutes(""), 0)
        self.assertEqual(hms_to_minutes(None), 0)
        self.assertEqual(hms_to_minutes("garbage"), 0)


class TestRealFeed(unittest.TestCase):
    """Parse the real 38C3 schedule published by the CCC."""

    path = os.path.join(FIXTURES, "schedule-38c3.json")

    def setUp(self):
        if not os.path.exists(self.path):
            self.skipTest("real feed fixture not present")
        with open(self.path, "r", encoding="utf-8") as fh:
            self.s = parse_schedule(fh.read())

    def test_matches_the_published_feed(self):
        self.assertEqual(self.s.acronym, "38c3")
        self.assertEqual(self.s.time_zone_name, "Europe/Berlin")
        self.assertEqual(len(self.s.days), 4)
        self.assertEqual(self.s.days[0], "2024-12-27")
        self.assertEqual(len(self.s.rooms), 3)
        # Measured from the live document on 2026-12-07.
        self.assertEqual(len(self.s.talks), 140)

    def test_every_talk_is_usable(self):
        for t in self.s.talks:
            self.assertTrue(t.title, f"empty title: {t.guid}")
            self.assertTrue(t.room, f"empty room: {t.guid}")
            self.assertTrue(t.day)
            self.assertGreaterEqual(t.starts_at_minute, 0, f"bad start: {t.title}")
            self.assertGreater(t.duration_minutes, 0, f"bad duration: {t.title}")

    def test_opening_ceremony_is_first(self):
        first = self.s.upcoming_after(0)[0]
        self.assertIn("Opening", first.title)
        self.assertEqual(first.room, "Saal 1")


if __name__ == "__main__":
    unittest.main(verbosity=2)
