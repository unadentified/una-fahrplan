"""Tests for the watch wire-format emitter.

The interesting cases are the ones the watch cannot handle for itself: timezone
resolution (including DST), text the generated font cannot draw, and anything that
could forge or desynchronise a line in a line-oriented format.
"""

from __future__ import annotations

import dataclasses
import datetime as dt
import re
import unittest
from pathlib import Path

from fahrplan_bridge.schedule import Schedule, Talk, parse_schedule
from fahrplan_bridge.wire import FORMAT_VERSION, emit, kTITLE_MAX


_BASE_TALK = Talk(guid="g", code="ABC", title="A Talk", room="Saal 1",
                  day="2026-12-27", start="11:30", duration="01:00:00")

_BASE_SCHED = Schedule(acronym="40C3", title="Congress", start="2026-12-27T10:00:00",
                       end="2026-12-30T18:00:00", time_zone_name="Europe/Berlin",
                       rooms=["Saal 1", "Saal 2"], tracks=["Security"])


def talk(**kw) -> Talk:
    """dataclasses.replace over a typed base: a bare `Talk(**{...})` splat loses its
    types and Pyright reports every field as a mismatch."""
    return dataclasses.replace(_BASE_TALK, **kw)


def sched(talks, **kw) -> Schedule:
    return dataclasses.replace(_BASE_SCHED, talks=talks, **kw)


def records(text):
    return [line for line in text.splitlines() if line and not line.startswith(FORMAT_VERSION)]


def by_type(text, prefix):
    return [r for r in records(text) if r.startswith(prefix + " ")]


class TestEmit(unittest.TestCase):
    def test_starts_with_the_version_line(self):
        self.assertEqual(emit(sched([])).splitlines()[0], FORMAT_VERSION)

    def test_conf_line_carries_an_epoch_window(self):
        conf = by_type(emit(sched([])), "CONF")
        self.assertEqual(len(conf), 1)
        _, acronym, start, end, tzname = conf[0].split()
        self.assertEqual(acronym, "40C3")
        self.assertEqual(tzname, "Europe/Berlin")
        self.assertTrue(int(end) > int(start) > 1_700_000_000)

    def test_rooms_are_indexed_in_order(self):
        rooms = by_type(emit(sched([])), "ROOM")
        self.assertEqual(rooms, ["ROOM 0 Saal 1", "ROOM 1 Saal 2"])

    def test_talk_line_shape(self):
        line = by_type(emit(sched([talk(room="Saal 2", track="Security", code="XYZ")])), "TALK")[0]
        parts = line.split(" ", 5)
        self.assertEqual(parts[0], "TALK")
        self.assertEqual(int(parts[2]), 60)      # duration minutes
        self.assertEqual(int(parts[3]), 1)       # room index
        self.assertEqual(int(parts[4]), 0)       # track index
        self.assertTrue(parts[5].startswith("XYZ "))

    def test_a_room_the_feed_never_declared_is_minus_one(self):
        line = by_type(emit(sched([talk(room="Nowhere")])), "TALK")[0]
        self.assertEqual(int(line.split()[3]), -1)

    def test_unreadable_start_is_dropped_not_guessed(self):
        # Emitting it at the epoch would sort it before every real talk, making it
        # the "current" one forever.
        text = emit(sched([talk(start=""), talk(code="OK")]))
        talks = by_type(text, "TALK")
        self.assertEqual(len(talks), 1)
        self.assertIn(" OK ", talks[0])

    def test_when_is_a_separate_record_type(self):
        # The whole reason it is not a field on TALK: an older watch must be able to
        # ignore it. A field would be swallowed into the title.
        text = emit(sched([talk(start="11:30")]))
        self.assertEqual(by_type(text, "WHEN"), ["WHEN 0 11:30"])
        self.assertNotIn("11:30", by_type(text, "TALK")[0])

    def test_when_indexes_the_talk_sequence_not_the_feed_order(self):
        # If a talk is dropped, the WHEN index must still line up with the TALKs
        # that were actually emitted.
        text = emit(sched([talk(start=""), talk(start="12:00")]))
        self.assertEqual(by_type(text, "WHEN"), ["WHEN 0 12:00"])

    def test_person_is_a_separate_record_type(self):
        # Same reason as WHEN: an older watch must be able to ignore it rather than
        # swallow a name into a field it thinks it understands.
        text = emit(sched([talk(persons=["Constanze Kurz"])]))
        self.assertEqual(by_type(text, "PERSON"), ["PERSON 0 Constanze Kurz"])
        self.assertNotIn("Constanze", by_type(text, "TALK")[0])

    def test_person_indexes_the_talk_sequence_not_the_feed_order(self):
        # A dropped talk shifts the numbering; PERSON must line up with the TALKs that
        # were actually emitted, exactly as WHEN does.
        text = emit(sched([talk(start=""), talk(persons=["Linus Neumann"])]))
        self.assertEqual(by_type(text, "PERSON"), ["PERSON 0 Linus Neumann"])

    def test_a_talk_with_no_speakers_emits_no_person_line(self):
        # 4 of the 141 talks in the 38C3 fixture list none. An empty record would be
        # worse than none: the watch would draw a blank line and mean nothing by it.
        text = emit(sched([talk(persons=[]), talk(code="OK")]))
        self.assertEqual(by_type(text, "PERSON"), [])

    def test_several_speakers_are_joined_for_one_line(self):
        # 137 of 141 talks in the fixture have two or more. One line per talk, not one
        # per person: the watch shows a name string, not a list.
        text = emit(sched([talk(persons=["erdgeist", "Matthias Marx"])]))
        self.assertEqual(by_type(text, "PERSON"), ["PERSON 0 erdgeist, Matthias Marx"])

    def test_a_runaway_speaker_string_is_bounded(self):
        # The feed is not ours. The biography field alone can run to thousands of
        # characters, so a name list has to have a ceiling.
        long_names = ["Name " + "x" * 40, "Other " + "y" * 40]
        line = by_type(emit(sched([talk(persons=long_names)])), "PERSON")[0]
        self.assertLessEqual(len(line) - len("PERSON 0 "), 64)

    def test_person_names_are_folded_like_every_other_string(self):
        line = by_type(emit(sched([talk(persons=["Jürgen Bering"])])), "PERSON")[0]
        self.assertIn("Juergen Bering", line)
        self.assertTrue(line.isascii())

    def test_a_newline_in_a_name_cannot_forge_a_record(self):
        text = emit(sched([talk(persons=["Innocent\nTALK 1 1 0 0 EVIL Injected"])]))
        self.assertEqual(by_type(text, "EVIL"), [])
        self.assertEqual(len(by_type(text, "TALK")), 1)

    def test_the_repo_fixture_survives_a_round_trip(self):
        # The gap that hid a real bug. Every other test here builds a synthetic Talk
        # with a bare `day`, so nothing exercised a FEED-shaped date
        # ("2024-12-27T10:30:00+01:00"). parse_schedule copied that verbatim into
        # Talk.day, whose contract is YYYY-MM-DD, and emit's guard then read the epoch
        # as 0 and dropped every talk - a header-only file that looks like an empty
        # conference, which is exactly the failure nobody would report.
        path = Path(__file__).parent / "fixtures" / "schedule-38c3.json"
        schedule = parse_schedule(path.read_text(encoding="utf-8"))
        self.assertGreater(len(schedule.talks), 100)

        text = emit(schedule)
        self.assertGreater(len(by_type(text, "TALK")), 100)
        self.assertGreater(len(by_type(text, "PERSON")), 100)
        # And the names must be names, not the 4 KB biographies that sit beside them.
        for line in by_type(text, "PERSON")[:20]:
            self.assertLess(len(line), 90, line[:40])

    def test_empty_schedule_still_parses_as_a_schedule(self):
        text = emit(sched([]))
        self.assertTrue(text.startswith(FORMAT_VERSION))
        self.assertEqual(by_type(text, "TALK"), [])


class TestTimezone(unittest.TestCase):
    def test_epoch_matches_the_conference_wall_clock(self):
        line = by_type(emit(sched([talk(day="2026-12-27", start="11:30")])), "TALK")[0]
        got = int(line.split()[1])
        want = int(dt.datetime(2026, 12, 27, 11, 30,
                               tzinfo=dt.timezone(dt.timedelta(hours=1))).timestamp())
        self.assertEqual(got, want)   # late December = CET, UTC+1

    def test_dst_summer_is_utc_plus_two(self):
        line = by_type(emit(sched([talk(day="2026-07-15", start="11:30")])), "TALK")[0]
        got = int(line.split()[1])
        want = int(dt.datetime(2026, 7, 15, 11, 30,
                               tzinfo=dt.timezone(dt.timedelta(hours=2))).timestamp())
        self.assertEqual(got, want)

    def test_the_dst_change_actually_changes_the_offset(self):
        # The case that justifies doing this in the bridge at all: the same wall-clock
        # time is a different instant either side of the change.
        summer = int(by_type(emit(sched([talk(day="2026-07-15", start="11:30")])), "TALK")[0].split()[1])
        winter = int(by_type(emit(sched([talk(day="2026-12-27", start="11:30")])), "TALK")[0].split()[1])
        # Both are 11:30 local, 165 days apart; the offsets differ, so the gap is not
        # exactly 165 days.
        self.assertNotEqual(summer - winter, -165 * 86400)

    def test_unknown_zone_falls_back_to_utc_rather_than_failing(self):
        text = emit(sched([talk()], time_zone_name="Mars/Olympus_Mons"))
        self.assertEqual(len(by_type(text, "TALK")), 1)
        self.assertIn("Mars/Olympus_Mons", by_type(text, "CONF")[0])

    def test_conf_with_no_window_is_omitted(self):
        # 0..0 would read as "the conference is long over".
        text = emit(sched([], start="", end=""))
        self.assertEqual(by_type(text, "CONF"), [])


class TestTextSafety(unittest.TestCase):
    def test_umlauts_are_folded_to_ascii(self):
        # The generated fonts cover ~0x20-0x7E; an umlaut is a missing-glyph box.
        line = by_type(emit(sched([talk(title="Über Sicherheit und Straße")])), "TALK")[0]
        self.assertIn("Ueber Sicherheit und Strasse", line)
        self.assertTrue(line.isascii())

    def test_smart_punctuation_is_folded(self):
        line = by_type(emit(sched([talk(title="A \u201cquoted\u201d thing \u2014 really\u2026")])), "TALK")[0]
        self.assertIn('A "quoted" thing - really...', line)

    def test_a_newline_in_a_title_cannot_forge_a_record(self):
        # The title is the remainder of the line: an embedded newline would let a
        # feed inject a CONF or TALK record of its own.
        text = emit(sched([talk(title="Innocent\nTALK 1 1 0 0 EVIL Injected")]))
        self.assertEqual(len(by_type(text, "TALK")), 1)
        self.assertEqual(by_type(text, "EVIL"), [])
        self.assertIn("Innocent TALK 1 1 0 0 EVIL Injected", text)

    def test_non_ascii_symbols_become_question_marks_not_boxes(self):
        line = by_type(emit(sched([talk(title="A \u00b7 dot")])), "TALK")[0]
        self.assertIn("A ? dot", line)


class TestTitleCeiling(unittest.TestCase):
    """The title's length is one number, and both ends of the wire must use it.

    The watch's parser folds a title to `kTitleMax`, silently - so a title the bridge sends
    longer than that arrives cut at exactly the place the Detail screen claims to show a talk
    in full. The bridge therefore bounds the title itself, at the watch's ceiling, and marks
    the cut. These tests pin the ceiling to the header and the behaviour to the ceiling.
    """

    def _header_number(self) -> int:
        header = (Path(__file__).resolve().parents[2]
                  / "app" / "Software" / "Libs" / "Header" / "Limits.hpp")
        text = header.read_text(encoding="utf-8")
        match = re.search(r"constexpr int kTitleMax = (\d+);", text)
        self.assertIsNotNone(match, "kTitleMax not found in Limits.hpp")
        assert match is not None
        return int(match.group(1))

    def test_the_ceiling_is_the_watchs_own_number(self):
        self.assertEqual(kTITLE_MAX, self._header_number())

    def test_the_ceiling_covers_the_longest_title_in_the_programme(self):
        # 132 characters, the longest in the committed programme. 144 leaves margin for a
        # slightly longer talk in a late revision - which is why the card asked for it.
        self.assertGreaterEqual(kTITLE_MAX, 144)
        self.assertGreater(kTITLE_MAX, 132)

    def test_a_title_past_the_old_92_is_carried_whole(self):
        # The regression this card is about: 24 of the committed programme's 204 titles are
        # longer than 92, and every one of them used to arrive at the watch already cut.
        title = ("Have you tried turning it off and on again? The rising threat of "
                 "destructive embedded wiper malware against critical infrastructure.")
        self.assertEqual(len(title), 132)
        line = by_type(emit(sched([talk(title=title)])), "TALK")[0]
        self.assertEqual(line.split(" ", 6)[6], title)

    def test_a_title_past_the_ceiling_is_cut_at_the_ceiling_and_marked(self):
        title = "y" * (kTITLE_MAX + 20)
        line = by_type(emit(sched([talk(title=title)])), "TALK")[0]
        carried = line.split(" ", 6)[6]
        self.assertEqual(len(carried), kTITLE_MAX)
        self.assertTrue(carried.endswith("..."))
        self.assertEqual(carried[: kTITLE_MAX - 3], "y" * (kTITLE_MAX - 3))


if __name__ == "__main__":
    unittest.main()
