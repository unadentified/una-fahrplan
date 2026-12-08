"""Tests for the title splitter.

Run as the sibling test modules are:  python3 -m unittest discover -s bridge/tests -t bridge

Deliberately stdlib-only, like test_schedule.py and test_wire.py. The bridge has no
declared dependencies and CI installs none, so a test that needs pytest would pass
on a machine that happened to have it and fail everywhere else - which is exactly
what happened when this file was first written.

The important test is the first: `split_title` must never lose or reorder a
character. Everything else about the split is a matter of taste a reviewer can
argue with; losing a fragment of a talk's name is a defect.
"""

from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

# This module is build tooling, not part of the wire-format package, so the paths are set
# here rather than relying on the layout of a package it deliberately does not belong to.
# The fixture it reads is the bridge's, because that is where the real 38C3 feed lives.
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "bridge"))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from fahrplan_bridge import schedule as S  # noqa: E402
import titles as T                          # noqa: E402

# The real 38C3 feed, which lives with the bridge: it is the fixture for the wire format
# and this test reads it rather than keeping a second copy that could drift.
FIXTURE = (Path(__file__).resolve().parents[2] / "bridge" / "tests" / "fixtures"
           / "schedule-38c3.json")


class TitleSplitTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = json.loads(FIXTURE.read_text())
        cls.titles = [t.title for t in S.parse_schedule(d).talks]

    # -- the property that makes a split safe to ship ----------------------

    def test_reassembly_is_lossless_over_a_real_schedule(self):
        """<big> <space> <lower> must reproduce the title, for every talk.

        A wrong reading is still readable; a dropped fragment is a wrong title on
        the wearer's wrist, and nothing else in the pipeline would notice.
        """
        broken = []
        for t in self.titles:
            big, lower = T.split_title(t)
            if (f"{big} {lower}" if lower else big) != " ".join(t.split()):
                broken.append((t, big, lower))
        self.assertEqual(broken, [], f"{len(broken)} title(s) did not reassemble")

    def test_every_talk_gets_some_headline(self):
        """A blank screen is worse than an ugly one."""
        for t in self.titles:
            self.assertTrue(T.split_title(t)[0], f"empty headline for {t!r}")

    # -- the shapes the source data actually contains ----------------------

    def test_the_conference_prefix_stays_with_the_headline(self):
        self.assertEqual(T.split_title("38C3: Opening Ceremony"),
                         ("38C3:", "Opening Ceremony"))
        self.assertEqual(T.split_title("Police 2.0: Peaceful activism"),
                         ("Police 2.0:", "Peaceful activism"))

    def test_a_preposition_belongs_to_the_lower_text(self):
        # "Liberating Wi-Fi on" / "the ESP32" reads badly; the preposition starts
        # the second line.
        self.assertEqual(T.split_title("Liberating Wi-Fi on the ESP32"),
                         ("Liberating Wi-Fi", "on the ESP32"))

    def test_a_quoted_subtitle_opens_the_lower_text(self):
        self.assertEqual(
            T.split_title('Correctiv-Recherche "Geheimplan gegen Deutschland"'),
            ("Correctiv-Recherche", '"Geheimplan gegen Deutschland"'))

    def test_a_dash_separates_and_stays_with_the_headline(self):
        self.assertEqual(
            T.split_title('"Natürlich bin ich 18!" - Altersprüfungen im Netz'),
            ('"Natürlich bin ich 18!" -', "Altersprüfungen im Netz"))

    def test_the_weak_rules_never_override_a_colon(self):
        """A long colon split is still taken; it must not fall through.

        Falling through to the preposition rule is what once turned
        "We've not been trained for this: ..." into "We've not been trained for" /
        "this: ...", which cuts the title in the middle of its own clause.
        """
        big, lower = T.split_title("We've not been trained for this: life after the Newag DRM")
        self.assertEqual(big, "We've not been trained for this:")
        self.assertEqual(lower, "life after the Newag DRM")

    # -- the negative cases -------------------------------------------------

    def test_a_short_title_is_left_whole(self):
        for t in ("KLARHEIT ALS WAFFE", "Liberating Wi-Fi", "Feelings are Facts"):
            self.assertEqual(T.split_title(t), (t, ""))

    def test_a_split_only_happens_at_a_separator(self):
        for t in ("Investigating the Iridium Satellite Network", "Was lange währt"):
            big, lower = T.split_title(t)
            if lower:
                self.assertEqual(f"{big} {lower}", t)
                self.assertTrue(t.startswith(big))

    def test_an_override_wins(self):
        overrides = {"Anything At All": ("Anything", "At All")}
        self.assertEqual(T.render("Anything At All", overrides), ("Anything", "At All"))
        self.assertEqual(T.render("Anything At All", {}), T.split_title("Anything At All"))

    def test_a_bare_colon_is_not_a_separator(self):
        """A trailing colon with nothing after it must not produce an empty lower."""
        self.assertEqual(T.split_title("Everything:"), ("Everything:", ""))


if __name__ == "__main__":
    unittest.main()
