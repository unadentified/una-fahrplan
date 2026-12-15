"""Tests for the v2 JSON source adapter - the PRIMARY programme.

THE FIXTURE IS THE WHOLE LIVE DOCUMENT, for the same reason the page fixture is: a
hand-trimmed excerpt keeps passing after the real export is rewritten. `fixtures/
fahrplan40c3.v2.json` is `.../schedules/fahrplan.v2.json` as served (1,046,924 B, fetched
2026-12-15), and the counts below are read off it rather than guessed.

The properties that would fail SILENTLY if this adapter broke, and that each has a test:

  * the speaker join - a broken join bakes a programme that looks complete and credits
    nobody, which is the P0 defect this repo just fixed for the page source;
  * the acronym comes from the feed and not from the year - the committed programme said
    `26C3` for a congress the feed calls 40C3;
  * a truncated body - `json.loads` must refuse it, because a partial parse would bake as
    a programme with talks quietly missing;
  * the day a talk falls on is decided after converting to the conference timezone, not
    by reading the date off the raw ISO string.
"""

from __future__ import annotations

import json
import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from fahrplan_bridge import wire  # noqa: E402
from fahrplan_bridge.events_json import (  # noqa: E402
    EventsJsonError,
    EventsJsonNotFound,
    events_url,
    parse,
)

FIXTURE = Path(__file__).parent / "fixtures" / "fahrplan40c3.v2.json"

#: What the live 40C3 export carries, measured on the fixture below.
EXPECTED_TALKS = 204
EXPECTED_PEOPLE = 288
EXPECTED_ROOMS = ["access", "distribute", "fork", "inspect", "modify"]
EXPECTED_TRACKS = [
    "Hardware",
    "Chaos Community Creations",
    "Art, Culture and Beauty",
    "Ethics, Society and Politics",
    "Science",
    "Security and Hacking",
    "Entertainment",
]
EXPECTED_DAYS = ["2026-12-27", "2026-12-28", "2026-12-29", "2026-12-30"]

#: The longest title the feed publishes, by character count.
LONGEST_TITLE = (
    "Have you tried turning it off and on again? The rising threat of destructive "
    "embedded wiper malware against critical infrastructure."
)


def _fixture() -> dict:
    return json.loads(FIXTURE.read_text(encoding="utf-8"))


def _minimal(**overrides) -> dict:
    """A one-talk v2 document, so a test can change one thing and nothing else."""
    doc = {
        "schedule": {
            "conference": {
                "acronym": "40c3",
                "title": "40th Chaos Communication Congress",
                "timeZone": {"name": "Europe/Berlin"},
                "rooms": [{"name": "access", "slug": "access"}],
                "tracks": [{"slug": "science", "name": "Science"}],
            },
            "events": [
                {
                    "guid": "67fc59ed-a487-5e7c-97bf-1a508a460e10",
                    "title": "A talk",
                    "start": "2026-12-27T11:00:00+01:00",
                    "end": "2026-12-27T11:30:00+01:00",
                    "room": {"name": "access", "slug": "access"},
                    "track": {"slug": "science"},
                    "participants": [
                        {"role": "SPEAKER", "guid": "a" * 8, "name": "Ada"},
                    ],
                }
            ],
            "persons": [{"guid": "a" * 8, "name": "Ada"}],
        }
    }
    for path, value in overrides.items():
        node = doc["schedule"]
        keys = path.split(".")
        for key in keys[:-1]:
            node = node[key]
        node[keys[-1]] = value
    return doc


class ProgrammeTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schedule = parse(FIXTURE.read_bytes())
        cls.raw = _fixture()["schedule"]

    def test_the_counts_are_the_published_ones(self):
        self.assertEqual(EXPECTED_TALKS, len(self.schedule.talks))
        self.assertEqual(EXPECTED_ROOMS, self.schedule.rooms)
        self.assertEqual(EXPECTED_TRACKS, self.schedule.tracks)
        self.assertEqual(EXPECTED_DAYS, self.schedule.days)

    def test_every_person_in_the_feed_is_credited_somewhere(self):
        # The number a reader compares with the feed: 288 people in `persons`, and all 288
        # are named by at least one event. A join that matched on the wrong key would show
        # up here as a number below 288, or as an empty PERSON line on the wire.
        credited = {name for talk in self.schedule.talks for name in talk.persons}
        self.assertEqual(EXPECTED_PEOPLE, len(self.raw["persons"]))
        self.assertEqual(EXPECTED_PEOPLE, len(credited))

    def test_the_speakers_are_joined_by_guid_in_the_feed_order(self):
        opening = next(t for t in self.schedule.talks if "Opening Ceremony" in t.title)
        self.assertEqual(["tomate", "LJ"], opening.persons)

    def test_a_five_speaker_talk_keeps_every_name_in_order(self):
        talk = next(t for t in self.schedule.talks if t.title.startswith("CCC-Jahres"))
        self.assertEqual(["kantorkel", "khaleesi", "Constanze Kurz", "Linus Neumann",
                          "erdgeist"], talk.persons)

    def test_two_talks_have_no_speakers_and_that_is_the_feed_too(self):
        # Not a parse failure: the two Einfuehrung slots really are uncredited. The bake's
        # guard counts DISTINCT speakers, so this cannot fake a speaker-less programme.
        self.assertEqual(2, sum(1 for t in self.schedule.talks if not t.persons))

    def test_the_track_slug_becomes_its_display_name(self):
        opening = next(t for t in self.schedule.talks if "Opening Ceremony" in t.title)
        self.assertEqual("Chaos Community Creations", opening.track)
        # Every talk's track is a name the conference declares, never a bare slug.
        self.assertLessEqual({t.track for t in self.schedule.talks}, set(EXPECTED_TRACKS))

    def test_a_talk_carries_the_identity_and_the_slot_the_app_keys_on(self):
        opening = next(t for t in self.schedule.talks if "Opening Ceremony" in t.title)
        self.assertEqual("67fc59ed-a487-5e7c-97bf-1a508a460e10", opening.guid)
        self.assertEqual("67FC59", opening.code)
        self.assertEqual(("2026-12-27", "11:00"), (opening.day, opening.start))
        self.assertEqual("00:30:00", opening.duration)
        self.assertEqual("access", opening.room)

    def test_the_timezone_is_the_feeds_own(self):
        self.assertEqual("Europe/Berlin", self.schedule.time_zone_name)

    def test_the_window_spans_the_programme(self):
        self.assertEqual("2026-12-27T11:00", self.schedule.start)
        self.assertEqual("2026-12-30T17:00", self.schedule.end)

    def test_the_longest_title_is_carried_whole(self):
        longest = max(self.schedule.talks, key=lambda t: len(t.title))
        self.assertEqual(132, len(LONGEST_TITLE))
        self.assertEqual(LONGEST_TITLE, longest.title)
        # And the emitter must not cut it: kTitleMax is the watch's ceiling, and the feed
        # must fit inside it or the Detail screen would lie about showing a talk whole.
        self.assertLessEqual(len(longest.title), wire.kTITLE_MAX)
        text = wire.emit(self.schedule)
        self.assertIn(f" {LONGEST_TITLE}\n", text)


class TimeZoneTest(unittest.TestCase):
    def test_a_utc_stamp_lands_on_the_hamburg_day(self):
        # 23:25Z on the 28th is 00:25 on the 29th in Hamburg. Reading the date off the raw
        # string would list the talk on the wrong day, an hour out of place.
        doc = _minimal()
        event = doc["schedule"]["events"][0]
        event["start"] = "2026-12-28T23:25:00+00:00"
        event["end"] = "2026-12-29T00:55:00+00:00"
        talk = parse(doc).talks[0]
        self.assertEqual(("2026-12-29", "00:25"), (talk.day, talk.start))
        self.assertEqual("01:30:00", talk.duration)

    def test_a_conference_timezone_the_host_does_not_know_still_parses(self):
        doc = _minimal(**{"conference.timeZone": {"name": "Mars/Olympus"}})
        schedule = parse(doc)
        self.assertEqual("Mars/Olympus", schedule.time_zone_name)
        self.assertEqual(1, len(schedule.talks))


class AcronymTest(unittest.TestCase):
    """The acronym is the FEED's, never the year's - the `26C3` regression."""

    def test_the_acronym_is_uppercased_for_display(self):
        self.assertEqual("40C3", parse(FIXTURE.read_bytes()).acronym)

    def test_a_2024_feed_cannot_say_26c3(self):
        # A 2024 export: the URL year is 2024, the congress is 38C3. Deriving the label
        # from the year is exactly how the committed programme came to say 26C3 for 40C3.
        doc = _minimal(**{"conference.acronym": "38c3"})
        schedule = parse(doc, year=2024)
        self.assertEqual("38C3", schedule.acronym)
        self.assertNotIn("26C3", schedule.acronym)

    def test_passing_the_year_does_not_change_the_acronym(self):
        for year in (2024, 2025, 2026, 2031):
            self.assertEqual("40C3", parse(FIXTURE.read_bytes(), year=year).acronym)

    def test_the_conference_title_is_kept(self):
        self.assertEqual("40th Chaos Communication Congress",
                         parse(FIXTURE.read_bytes()).title)

    def test_a_feed_with_no_acronym_says_nothing_rather_than_inventing_one(self):
        doc = _minimal(**{"conference.acronym": None})
        self.assertEqual("", parse(doc).acronym)


class SpeakerJoinTest(unittest.TestCase):
    def test_a_participant_missing_from_persons_keeps_the_events_own_name(self):
        # A thin `persons` list must not empty a talk: the event carries the name too.
        doc = _minimal(**{"persons": []})
        self.assertEqual(["Ada"], parse(doc).talks[0].persons)

    def test_the_role_is_not_used_to_reorder_or_filter(self):
        # The feed is the authority on the order it credits people in. A moderator listed
        # first reads first; nothing here sorts by role or by name.
        doc = _minimal(**{
            "persons": [
                {"guid": "a" * 8, "name": "Zoe"},
                {"guid": "b" * 8, "name": "Ada"},
            ],
            "events": [{
                **_minimal()["schedule"]["events"][0],
                "participants": [
                    {"role": "MODERATOR", "guid": "a" * 8, "name": "Zoe"},
                    {"role": "SPEAKER", "guid": "b" * 8, "name": "Ada"},
                ],
            }],
        })
        self.assertEqual(["Zoe", "Ada"], parse(doc).talks[0].persons)

    def test_the_biography_never_becomes_a_display_name(self):
        doc = _minimal(**{"persons": [
            {"guid": "a" * 8, "name": "Ada", "biography": "x" * 4000},
        ]})
        self.assertEqual(["Ada"], parse(doc).talks[0].persons)

    def test_a_duplicated_participant_is_credited_once(self):
        person = {"role": "SPEAKER", "guid": "a" * 8, "name": "Ada"}
        doc = _minimal(**{"events": [
            {**_minimal()["schedule"]["events"][0],
             "participants": [person, dict(person)]},
        ]})
        self.assertEqual(["Ada"], parse(doc).talks[0].persons)


class RefusalTest(unittest.TestCase):
    """What must FAIL rather than yield a partial programme."""

    def test_a_truncated_body_fails(self):
        raw = FIXTURE.read_bytes()
        for cut in (len(raw) // 2, len(raw) - 1, 1000):
            with self.assertRaises(EventsJsonError, msg=f"cut at {cut}"):
                parse(raw[:cut])

    def test_a_truncated_events_array_fails(self):
        # Truncated just after the events list opens: still valid JSON, no events in it.
        doc = _minimal(events=[])
        with self.assertRaises(EventsJsonError):
            parse(doc)

    def test_an_event_with_no_usable_start_is_dropped_not_guessed(self):
        doc = _minimal()
        doc["schedule"]["events"][0]["start"] = "soon"
        with self.assertRaises(EventsJsonError):
            parse(doc)                      # the only talk was unplaceable

    def test_a_document_that_is_not_the_export_fails(self):
        for body in (b"", b"{}", b"[]", b"not json at all",
                     b'{"schedule": {}}',
                     b'{"schedule": {"conference": {}, "events": []}}'):
            with self.assertRaises(EventsJsonError, msg=body):
                parse(body)

    def test_a_404_is_its_own_condition(self):
        # The bake treats this one as "not published yet", every other error as a defect.
        self.assertTrue(issubclass(EventsJsonNotFound, EventsJsonError))

    def test_the_url_is_the_v2_path(self):
        self.assertTrue(events_url(2026).endswith(
            "/congress/2026/schedules/fahrplan.v2.json"))


class AcceptsTest(unittest.TestCase):
    def test_text_bytes_and_dict_all_parse_the_same(self):
        raw = FIXTURE.read_bytes()
        a = parse(raw)
        b = parse(raw.decode("utf-8"))
        c = parse(json.loads(raw))
        self.assertEqual([t.guid for t in a.talks], [t.guid for t in b.talks])
        self.assertEqual([t.guid for t in a.talks], [t.guid for t in c.talks])

    def test_the_emitted_programme_has_one_record_per_talk(self):
        schedule = parse(FIXTURE.read_bytes())
        text = wire.emit(schedule)
        counts = {}
        for line in text.splitlines():
            counts[line.split()[0]] = counts.get(line.split()[0], 0) + 1
        self.assertEqual(EXPECTED_TALKS, counts["TALK"])
        self.assertEqual(EXPECTED_TALKS, counts["GUID"])
        self.assertEqual(EXPECTED_TALKS - 2, counts["PERSON"])


if __name__ == "__main__":
    unittest.main()
