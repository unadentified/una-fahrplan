"""Tests for the watch wire-format emitter.

The interesting cases are the ones the watch cannot handle for itself: timezone
resolution (including DST), text the generated font cannot draw, and anything that
could forge or desynchronise a line in a line-oriented format.
"""

from __future__ import annotations

import dataclasses
import datetime as dt
import unittest

from fahrplan_bridge.schedule import Schedule, Talk
from fahrplan_bridge.wire import FORMAT_VERSION, emit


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


if __name__ == "__main__":
    unittest.main()
