// Tests for the now/next computation - the part of the app that is actually
// user-visible reasoning rather than plumbing.
//
// The timetable below is worked out by hand so every assertion in this file can be
// checked by reading it. An earlier version of this file used a timeline that did not
// contain the gaps and boundaries it claimed to test - the failures were in the tests,
// not the code, which is worth remembering before "fixing" a computation to satisfy a
// test.
//
//   A  2000 .. 5600   room 0   (60 min, day 1)
//   B  2500 .. 4300   room 1   (30 min, parallel with A, starts later, day 1)
//   C  6000 .. 7800   room 0   (30 min, day 2)   <- gap 5600..6000 in room 0
//   D  8000 .. 9800   room 0   (30 min, day 2)   <- gap 7800..8000
//   CONF window 1000 .. 10000

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "NowNext.hpp"

using namespace fahrplan;

namespace {

const char* kTimetable =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Room Zero\n"
    "ROOM 1 Room One\n"
    "TALK 2000 60 0 0 A Opening\n"
    "TALK 2500 30 1 1 B Parallel\n"
    "TALK 6000 30 0 0 C Middle\n"
    "TALK 8000 30 0 0 D Last\n"
    "DAY 0 1\n"
    "DAY 1 1\n"
    "DAY 2 2\n"
    "DAY 3 2\n"
    "GUID 0 11111111111111111111111111111111\n"
    "GUID 1 22222222222222222222222222222222\n"
    "GUID 2 33333333333333333333333333333333\n"
    "GUID 3 44444444444444444444444444444444\n";

Schedule load() {
    static const char* doc = kTimetable;
    Schedule s;
    s.parse(doc, std::strlen(doc));
    return s;
}

}  // namespace

TEST(nownext, before_first_talk) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 1500, 0);
    EXPECT_EQ(n.current, -1);
    EXPECT_TRUE(n.nothingNow);
    EXPECT_TRUE(!n.beforeConference);
    EXPECT_EQ(n.next, 0);
    // 500 seconds = 8.33 minutes, which must read as "in 9 min", not 8.
    EXPECT_EQ(n.startsInMin, 9);
}

TEST(nownext, during_a_talk) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 3000, 0);
    EXPECT_EQ(n.current, 0);        // A, room 0, 2000..5600
    EXPECT_TRUE(!n.nothingNow);
    EXPECT_EQ(n.progressPct, 27);   // 1000 of 3600 seconds
    EXPECT_EQ(n.remainingMin, 44);  // 2600 s -> 43.33 -> rounded up
    EXPECT_EQ(n.next, 2);           // C, the next thing in room 0
}

TEST(nownext, room_filter_selects_the_other_room) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 3000, 1);
    EXPECT_EQ(n.current, 1);        // B, room 1, 2500..4300
    EXPECT_EQ(n.progressPct, 27);   // 500 of 1800 seconds
    EXPECT_EQ(n.remainingMin, 22);  // 1300 s -> 21.67 -> rounded up
    EXPECT_EQ(n.next, -1);          // nothing else in room 1
}

TEST(nownext, parallel_tracks_are_counted_and_home_walks_them) {
    // "What's on now" has no single answer at a congress: A and B overlap. In the all-talks
    // view we report how many are running AND let the headline walk through them by
    // itself: slots change every kCurrentWalkSeconds, in file order. 3000 and 3020 put
    // the window on A (slot 0); 3010 puts it on B (slot 1).
    Schedule s = load();
    NowNext n0 = computeNowNext(s, 3000, -1);
    EXPECT_EQ(n0.runningNow, 2);
    EXPECT_EQ(n0.current, 0);
    NowNext n1 = computeNowNext(s, 3010, -1);
    EXPECT_EQ(n1.runningNow, 2);
    EXPECT_EQ(n1.current, 1);
    NowNext n2 = computeNowNext(s, 3020, -1);
    EXPECT_EQ(n2.current, 0);
}

TEST(nownext, saved_only_does_not_walk_between_parallel_talks) {
    Schedule s = load();
    UiSettings ui;
    ui.setSaved(s.talk(0).guid, true);
    ui.setSaved(s.talk(1).guid, true);
    NowNext a = computeNowNext(s, 3000, -1, -1, -1, &ui, true);
    NowNext b = computeNowNext(s, 3010, -1, -1, -1, &ui, true);
    EXPECT_EQ(a.runningNow, 2);
    EXPECT_EQ(b.runningNow, 2);
    // Saved only is the wearer's own selection; it keeps the freshest saved talk rather
    // than walking. B (2500) starts later than A (2000).
    EXPECT_EQ(a.current, 1);
    EXPECT_EQ(b.current, 1);
}

// --- Home's DOWN after the congress has started: a manual step along the walk ------------
//
// Before the congress opens DOWN is still the day step (a SET_DAY cycle, not this walk). Once
// it has started, a press shifts the walk's phase by one: the hero moves to the next running
// talk at once, in the same file order the ten-second slot walks, wrapping at the end, and the
// automatic step carries on from the shifted phase. All of it is arithmetic on nowEpoch and
// the offset, so a fixed instant pins every step.

TEST(nownext, a_manual_skip_moves_the_running_walk_one_talk_and_wraps) {
    Schedule s = load();
    // At 3000 the automatic walk shows A (slot 0) with B running beside it. Offset 1 puts the
    // next running talk in file order (B) up; offset 2 is A again (two running, so it wraps).
    NowNext auto0 = computeNowNext(s, 3000, -1, -1, -1, nullptr, false, 0);
    EXPECT_EQ(auto0.current, 0);
    NowNext one = computeNowNext(s, 3000, -1, -1, -1, nullptr, false, 1);
    EXPECT_EQ(one.runningNow, 2);
    EXPECT_EQ(one.current, 1);
    NowNext two = computeNowNext(s, 3000, -1, -1, -1, nullptr, false, 2);
    EXPECT_EQ(two.current, 0);
    NowNext three = computeNowNext(s, 3000, -1, -1, -1, nullptr, false, 3);
    EXPECT_EQ(three.current, 1);
}

TEST(nownext, after_a_manual_skip_the_automatic_walk_carries_on_from_the_new_phase) {
    Schedule s = load();
    // A press at 3000 puts B on screen at once (offset 1). The automatic slot still changes
    // on its ten-second boundary, and the walk continues from the shifted phase:
    // (301 + 1) % 2 = 0 -> A, then (302 + 1) % 2 = 1 -> B.
    NowNext atOnce = computeNowNext(s, 3000, -1, -1, -1, nullptr, false, 1);
    EXPECT_EQ(atOnce.current, 1);
    NowNext tenLater = computeNowNext(s, 3010, -1, -1, -1, nullptr, false, 1);
    EXPECT_EQ(tenLater.current, 0);
    NowNext twentyLater = computeNowNext(s, 3020, -1, -1, -1, nullptr, false, 1);
    EXPECT_EQ(twentyLater.current, 1);
}

TEST(nownext, a_manual_skip_stays_inside_the_active_filters) {
    Schedule s = load();
    // Room 0 admits only A at 3000, so there is no second candidate: every offset lands on A.
    NowNext room0 = computeNowNext(s, 3000, 0, -1, -1, nullptr, false, 1);
    EXPECT_EQ(room0.runningNow, 1);
    EXPECT_EQ(room0.current, 0);
    // Track 1 admits only B (A is track 0).
    NowNext track1 = computeNowNext(s, 3000, -1, 1, -1, nullptr, false, 1);
    EXPECT_EQ(track1.runningNow, 1);
    EXPECT_EQ(track1.current, 1);
    // Day 1 admits both A and B (both are day 1), so the skip works inside the day filter.
    NowNext day1 = computeNowNext(s, 3000, -1, -1, 1, nullptr, false, 1);
    EXPECT_EQ(day1.runningNow, 2);
    EXPECT_EQ(day1.current, 1);
    // Day 2 admits neither at 3000: no running talk for any offset to pick.
    NowNext day2 = computeNowNext(s, 3000, -1, -1, 2, nullptr, false, 1);
    EXPECT_EQ(day2.runningNow, 0);
    EXPECT_EQ(day2.current, -1);
}

TEST(nownext, a_lone_running_talk_wraps_onto_itself) {
    // At 4400 B is over and only A runs: the ring has one entry, so every offset is A.
    Schedule s = load();
    NowNext auto0 = computeNowNext(s, 4400, -1, -1, -1, nullptr, false, 0);
    EXPECT_EQ(auto0.runningNow, 1);
    EXPECT_EQ(auto0.current, 0);
    NowNext skipped = computeNowNext(s, 4400, -1, -1, -1, nullptr, false, 1);
    EXPECT_EQ(skipped.current, 0);
}

TEST(nownext, saved_only_keeps_its_freshest_hero_until_a_manual_skip) {
    Schedule s = load();
    UiSettings ui;
    ui.setSaved(s.talk(0).guid, true);
    ui.setSaved(s.talk(1).guid, true);
    // No press: the saved-only hero is the freshest saved talk (B, 2500) and the clock does
    // not walk it.
    NowNext a = computeNowNext(s, 3000, -1, -1, -1, &ui, true, 0);
    NowNext b = computeNowNext(s, 3010, -1, -1, -1, &ui, true, 0);
    EXPECT_EQ(a.current, 1);
    EXPECT_EQ(b.current, 1);
    // One press steps off B onto the other saved talk running now (A); a second wraps to B.
    // The clock still does not move it by itself.
    NowNext skip1 = computeNowNext(s, 3000, -1, -1, -1, &ui, true, 1);
    EXPECT_EQ(skip1.runningNow, 2);
    EXPECT_EQ(skip1.current, 0);
    NowNext skip1Later = computeNowNext(s, 3010, -1, -1, -1, &ui, true, 1);
    EXPECT_EQ(skip1Later.current, 0);
    NowNext skip2 = computeNowNext(s, 3000, -1, -1, -1, &ui, true, 2);
    EXPECT_EQ(skip2.current, 1);
}

TEST(nownext, a_manual_skip_in_a_gap_or_after_the_conference_has_nothing_to_move) {
    Schedule s = load();
    // 5900 is the gap between A/B and C: nothing is running, so no offset can invent a
    // current talk, and the next upcoming talk is still C.
    NowNext gap = computeNowNext(s, 5900, -1, -1, -1, nullptr, false, 3);
    EXPECT_EQ(gap.runningNow, 0);
    EXPECT_EQ(gap.current, -1);
    EXPECT_EQ(gap.next, 2);
    // After the conference window there is nothing on either.
    NowNext over = computeNowNext(s, 10001, -1, -1, -1, nullptr, false, 3);
    EXPECT_EQ(over.current, -1);
    EXPECT_TRUE(over.conferenceOver);
}

TEST(nownext, all_talks_walk_keeps_the_saved_set_as_a_label_only) {
    Schedule s = load();
    UiSettings ui;
    ui.setSaved(s.talk(0).guid, true);
    NowNext at0 = computeNowNext(s, 3000, -1, -1, -1, &ui, false);
    NowNext at1 = computeNowNext(s, 3010, -1, -1, -1, &ui, false);
    EXPECT_EQ(at0.runningNow, 2);
    EXPECT_EQ(at0.current, 0);
    EXPECT_EQ(at1.current, 1);  // the saved set is a label here, not a filter
}

TEST(nownext, talk_ending_is_exclusive_at_the_boundary) {
    // A runs [2000, 5600). Exactly at 5600 it is over - the end is exclusive so that
    // two back-to-back talks are never both current.
    Schedule s = load();
    NowNext n = computeNowNext(s, 5600, 0);
    EXPECT_TRUE(n.current != 0);   // A is no longer the current talk
    EXPECT_EQ(n.current, -1);      // and nothing else in room 0 has started
    EXPECT_TRUE(n.nothingNow);
    EXPECT_EQ(n.next, 2);
}

TEST(nownext, next_is_strictly_after_now_never_the_current_talk) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 6000, 0);  // C is starting right now
    EXPECT_EQ(n.current, 2);
    EXPECT_EQ(n.next, 3);                    // not C again
}

TEST(nownext, gap_between_talks) {
    // 5900 sits in the 5600..6000 hole, so there is nothing on but something is
    // coming - the state a naive implementation reports as "conference over".
    Schedule s = load();
    NowNext n = computeNowNext(s, 5900, 0);
    EXPECT_EQ(n.current, -1);
    EXPECT_TRUE(n.nothingNow);
    EXPECT_TRUE(!n.conferenceOver);
    EXPECT_EQ(n.next, 2);
    EXPECT_EQ(n.startsInMin, 2);  // 100 s -> 1.67 -> rounded up
}

TEST(nownext, before_the_conference) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 500, 0);
    EXPECT_TRUE(n.beforeConference);
    EXPECT_TRUE(!n.conferenceOver);
    EXPECT_EQ(n.next, 0);
}

TEST(nownext, after_the_conference) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 10001, 0);
    EXPECT_TRUE(n.conferenceOver);
    EXPECT_EQ(n.current, -1);
    EXPECT_EQ(n.next, -1);
}

TEST(nownext, empty_schedule_reports_empty_rather_than_lying) {
    Schedule s;
    const char* doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    NowNext n = computeNowNext(s, 5000, 0);
    EXPECT_TRUE(n.empty);
    EXPECT_EQ(n.current, -1);
    EXPECT_EQ(n.next, -1);
}

TEST(nownext, no_conference_line_still_works) {
    // A file without CONF must not make every timestamp look "before the conference".
    Schedule s;
    const char* doc = "FAHRPLAN 1\nTALK 2000 60 0 0 A Only one\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    NowNext n = computeNowNext(s, 2030, -1);
    EXPECT_TRUE(!n.beforeConference);
    EXPECT_TRUE(!n.conferenceOver);
    EXPECT_EQ(n.current, 0);
}

TEST(nownext, zero_length_talk_reads_as_complete) {
    // A talk with a missing duration is an instant at its start, not an invisible
    // entry: it still has to show as current at the moment it begins.
    Schedule s;
    const char* doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\nTALK 5000 0 0 0 A Instant\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    NowNext n = computeNowNext(s, 5000, 0);
    EXPECT_EQ(n.current, 0);
    EXPECT_EQ(n.progressPct, 100);  // never divide by zero
    EXPECT_EQ(n.remainingMin, 0);
}

TEST(nownext, progress_is_clamped_to_100) {
    // A clock that jumps must not produce a percentage outside 0..100.
    Schedule s = load();
    NowNext n = computeNowNext(s, 2000 + 59 * 60, 0);
    EXPECT_TRUE(n.progressPct >= 0 && n.progressPct <= 100);
}

TEST(nownext, day_filter_selects_earliest_talk_of_that_day) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 1500, -1, -1, 2);
    EXPECT_EQ(n.current, -1);
    EXPECT_TRUE(n.nothingNow);
    EXPECT_EQ(n.next, 2);          // C, earliest talk of day 2, not A (day 1)
    EXPECT_EQ(n.startsInMin, 75);  // 4500 s -> 75 min
}

TEST(nownext, day_filter_minus_one_selects_earliest_talk_overall) {
    Schedule s = load();
    NowNext n = computeNowNext(s, 1500, -1, -1, -1);
    EXPECT_EQ(n.current, -1);
    EXPECT_TRUE(n.nothingNow);
    EXPECT_EQ(n.next, 0);         // A, earliest talk overall
    EXPECT_EQ(n.startsInMin, 9);  // 500 s -> 8.33 -> rounded up
}

TEST(nownext, first_unfinished) {
    Schedule s = load();
    EXPECT_EQ(firstUnfinished(s, 1000, 0), 0);     // A has not started but is next up
    EXPECT_EQ(firstUnfinished(s, 5700, 0), 2);     // A is over, C is next up
    EXPECT_EQ(firstUnfinished(s, 9700, -1), 3);    // only D is left
    EXPECT_EQ(firstUnfinished(s, 99999, -1), -1);  // everything is over
    EXPECT_EQ(firstUnfinished(s, 5700, 1), -1);    // B finished at 4300; room 1 is done
}

TEST(format, until_reads_naturally) {
    char buf[32];
    formatUntil(0, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "now");
    formatUntil(-5, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "now");
    formatUntil(1, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "in 1 min");
    formatUntil(59, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "in 59 min");
    formatUntil(60, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "in 1 h");
    formatUntil(65, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "in 1 h 5 min");
    formatUntil(120, buf, sizeof buf);
    EXPECT_STR_EQ(buf, "in 2 h");
}

TEST(format, until_is_bounded_by_capacity) {
    // snprintf truncates rather than overflowing; prove it stays NUL-terminated.
    char buf[6];
    formatUntil(65, buf, sizeof buf);
    EXPECT_EQ(static_cast<int>(std::strlen(buf)), 5);
    EXPECT_STR_EQ(buf, "in 1 ");
}
