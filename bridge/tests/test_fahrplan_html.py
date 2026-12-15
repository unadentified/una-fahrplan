"""Tests for the Fahrplan-page source adapter.

THE FIXTURE IS THE WHOLE LIVE PAGE, not a hand-trimmed excerpt, and that is the point of
this file now. The trimmed fixture this suite used to carry kept matching after the real
page changed shape, so every test passed while the bake shipped a programme with
`PERSON 202 -> 0` in it. A fixture that cannot disagree with the page cannot catch that.

So: `fixtures/fahrplan40c3.html` is the page as served (879,446 B, fetched 2026-12-15),
and the tests below assert the things whose absence is silent - the speaker count above
all, and the number of talks. `ShapeTest` carries the earlier anchor shape inline, so a
parser that only understands today's markup fails there.

The last test walks a parsed programme through the real emitter, which is what proves the
identity this adapter invents is one the watch can accept: a GUID record the app's parser
rejects would leave every talk unsaveable while the counts looked right.
"""

from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from fahrplan_bridge.fahrplan_html import (  # noqa: E402
    FahrplanHtmlError,
    parse_page,
)
from fahrplan_bridge import wire  # noqa: E402

FIXTURE = Path(__file__).parent / "fixtures" / "fahrplan40c3.html"

#: The 40C3 programme as published: four days, five rooms, seven tracks, 204 talks.
EXPECTED_TALKS = 204
EXPECTED_ROOMS = ["access", "distribute", "fork", "inspect", "modify"]
EXPECTED_DAYS = ["2026-12-27", "2026-12-28", "2026-12-29", "2026-12-30"]

#: The old shape: href first, class after, slot on the ANCHOR. Inline rather than a
#: fixture, because what is being checked is the parser's tolerance and not the page.
OLD_SHAPE = """<html><body><h1>40C3</h1>
<a href="/congress/2026/fahrplan/event/40c3-opening-ceremony/"
   class="grid overflow-hidden event text-inherit fp-track-chaos-community-creations"
   style="grid-row-start: slice-2026-12-27_11-00; grid-column: room-0; grid-row-end: slice-2026-12-27_11-30">
  <div><h3 class="font-semibold">40C3: Opening Ceremony</h3>
  <p class="mt-1 text-sm leading-snug text-body">tomate, LJ</p></div>
  <div><span class="flex-grow font-medium track-fg">Chaos Community Creations</span>
  <span class="ml-auto fp-room text-body-subtle">access</span></div>
</a>
<a href="/congress/2026/fahrplan/event/not-scheduled/" class="event"><h3>Not scheduled</h3></a>
</body></html>"""

#: The shape the page serves now: class first, href on the next line, and the slot on the
#: wrapper div rather than the anchor. This is the shape that broke the old regex.
NEW_SHAPE = """<html><body><h1>40C3</h1>
<div class="overflow-hidden relative"
     data-event-schedule="fahrplan"
     data-event-slug="40c3-opening-ceremony"
     style="grid-row-start: slice-2026-12-27_11-00; grid-column: room-0; grid-row-end: slice-2026-12-27_11-30">
  <div class="relative grid h-full event fp-track-chaos-community-creations">
    <button class="absolute top-1 right-1" type="button"><i class="bi bi-bookmark"></i></button>
    <a class="contents hover:no-underline text-inherit"
       href="/congress/2026/fahrplan/event/40c3-opening-ceremony/">
      <div class="flex flex-col"><div class="font-semibold">11:00</div></div>
      <div class="flex overflow-hidden flex-col">
        <h3 class="pr-6 font-semibold leading-snug">40C3: Opening Ceremony</h3>
        <p class="mt-1 text-sm leading-snug text-body">tomate, LJ</p>
        <div class="flex footer">
          <span class="flex-grow font-medium track-fg">Chaos Community Creations</span>
          <span class="ml-auto fp-room text-body-subtle">access</span>
        </div>
      </div>
    </a>
  </div>
</div>
</body></html>"""


class ParsePageTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.schedule = parse_page(FIXTURE.read_bytes(), year=2026)

    def test_reads_every_scheduled_talk(self):
        self.assertEqual(EXPECTED_TALKS, len(self.schedule.talks))

    def test_the_programme_carries_its_speakers(self):
        # THE TEST THIS FILE EXISTS FOR. The page names its speakers in a <p class="...
        # text-body">; when the markup moved, that paragraph was not found and every talk
        # baked with no speakers while the suite stayed green.
        total = sum(len(t.persons) for t in self.schedule.talks)
        self.assertGreater(total, 250, f"only {total} speaker slots were read")
        self.assertLessEqual(
            sum(1 for t in self.schedule.talks if not t.persons), 5,
            "talks with no speakers at all - the page has a few, but not many",
        )
        self.assertEqual(["tomate", "LJ"], self.schedule.talks[0].persons)

    def test_rooms_are_ordered_by_their_column_not_by_first_sighting(self):
        self.assertEqual(EXPECTED_ROOMS, self.schedule.rooms)

    def test_days_are_unique_and_sorted(self):
        self.assertEqual(EXPECTED_DAYS, self.schedule.days)

    def test_duration_lands_in_minutes_not_seconds(self):
        # The first talk is a 30 minute slot. A `00:00:30` duration parses to zero
        # minutes on the watch, which is how this went wrong the first time.
        first = self.schedule.talks[0]
        self.assertEqual("00:30:00", first.duration)
        self.assertEqual(30, first.duration_minutes)

    def test_the_first_talk_is_where_the_page_puts_it(self):
        first = self.schedule.talks[0]
        self.assertEqual("40C3: Opening Ceremony", first.title)
        self.assertEqual("access", first.room)
        self.assertEqual("2026-12-27", first.day)
        self.assertEqual("11:00", first.start)

    def test_entities_are_decoded_and_tags_are_gone(self):
        for talk in self.schedule.talks:
            self.assertNotIn("&amp;", talk.title)
            self.assertNotIn("<", talk.title)
            for person in talk.persons:
                self.assertNotIn("<", person)

    def test_identity_is_a_32_hex_uuid_the_watch_can_parse(self):
        for talk in self.schedule.talks:
            self.assertEqual(32, len(talk.guid))
            int(talk.guid, 16)          # raises if it is not hex

    def test_identity_is_stable_across_parses(self):
        again = parse_page(FIXTURE.read_bytes(), year=2026)
        self.assertEqual(
            [t.guid for t in self.schedule.talks], [t.guid for t in again.talks]
        )

    def test_the_code_field_is_never_empty(self):
        # An empty code would make the watch's tokeniser read the first word of the
        # title as the code. The page publishes no codes, so it is derived - but present.
        for talk in self.schedule.talks:
            self.assertTrue(talk.code)
            self.assertEqual(talk.guid[:6].upper(), talk.code)

    def test_a_page_without_slots_is_refused(self):
        with self.assertRaises(FahrplanHtmlError):
            parse_page(b"<html><body><h1>404</h1></body></html>", year=2026)


class ShapeTest(unittest.TestCase):
    """Both anchor shapes the page has served, parsed the same way.

    The slot is on the anchor in one and on a wrapping div in the other, and `href` is on
    the first line in one and the second in the other. A parser keyed on a byte prefix
    passes one of these and finds nothing at all in the other - which is precisely how a
    speaker-less programme was baked.
    """

    def check(self, document: str, talks: int = 1):
        schedule = parse_page(document, year=2026)
        self.assertEqual(talks, len(schedule.talks))
        talk = schedule.talks[0]
        self.assertEqual("40C3: Opening Ceremony", talk.title)
        self.assertEqual(["tomate", "LJ"], talk.persons)
        self.assertEqual("access", talk.room)
        self.assertEqual("Chaos Community Creations", talk.track)
        self.assertEqual("00:30:00", talk.duration)
        self.assertEqual("2026-12-27", talk.day)
        self.assertEqual("11:00", talk.start)
        return talk

    def test_the_old_shape_with_the_slot_on_the_anchor(self):
        # One talk, not two: the "Not scheduled" anchor has no slot and is skipped.
        self.check(OLD_SHAPE, talks=1)

    def test_the_new_shape_with_the_slot_on_the_wrapper(self):
        self.check(NEW_SHAPE, talks=1)

    def test_both_shapes_produce_the_same_identity(self):
        old = self.check(OLD_SHAPE)
        new = self.check(NEW_SHAPE)
        self.assertEqual(old.guid, new.guid)

    def test_an_anchor_with_no_slot_in_sight_is_not_a_talk(self):
        only_links = NEW_SHAPE.split("<div class=\"overflow-hidden relative\"")[0] + \
            '<a class="contents" href="/congress/2026/fahrplan/event/x/">' \
            "<h3>Related talk</h3></a></body></html>"
        with self.assertRaises(FahrplanHtmlError):
            parse_page(only_links, year=2026)


class EmitTest(unittest.TestCase):
    def test_the_emitted_programme_carries_guid_records(self):
        schedule = parse_page(FIXTURE.read_bytes(), year=2026)
        text = wire.emit(schedule)
        guids = [ln for ln in text.splitlines() if ln.startswith("GUID ")]
        self.assertEqual(len(schedule.talks), len(guids))
        for guid in guids:
            self.assertEqual(32, len(guid.split()[-1]))

    def test_the_emitted_programme_carries_person_records(self):
        # The count the broken bake reported as 0 in a file nobody reads.
        schedule = parse_page(FIXTURE.read_bytes(), year=2026)
        text = wire.emit(schedule)
        persons = [ln for ln in text.splitlines() if ln.startswith("PERSON ")]
        self.assertGreater(len(persons), 150)
        self.assertEqual(204, len([ln for ln in text.splitlines() if ln.startswith("TALK ")]))


if __name__ == "__main__":
    unittest.main()
