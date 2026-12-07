// Tests for the message-building layer: what the service actually pushes to the GUI.
//
// This is where the app's user-visible decisions get pinned down - what "now" shows
// during a gap, what happens to a title too long for the field, whether a reused
// message object can leak the previous talk's text onto the screen. All of it runs on
// the host in milliseconds because buildSnapshot takes the time as a parameter.

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "Messages.hpp"
#include "SnapshotBuilder.hpp"

using namespace fahrplan;
using fahrplan::Message::Snapshot;
using fahrplan::Message::ListPage;

namespace {

// Same timeline as the now/next tests, so the two files can be read together:
//   A 2000..5600 room 0 | B 2500..4300 room 1 | C 6000..7800 room 0 | D 8000..9800 room 0
const char* kDoc =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal 2\n"
    "TALK 2000 60 0 0 ABC Opening Keynote\n"
    "TALK 2500 30 1 0 DEF Parallel Track\n"
    "TALK 6000 30 0 0 GHI After The Break\n"
    "TALK 8000 30 0 0 JKL Closing\n";

Schedule load(const char* doc = kDoc) {
    Schedule s;
    s.parse(doc, std::strlen(doc));
    return s;
}

}  // namespace

TEST(snapshot, during_a_talk_carries_everything_the_screen_draws) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 7, snap);

    EXPECT_EQ(snap.rev, 7u);
    EXPECT_EQ(snap.generatedEpoch, 3000u);
    EXPECT_EQ(snap.current, 1);          // B started later than A, so it is the headline
    EXPECT_EQ(snap.runningNow, 2);       // but both are running
    EXPECT_EQ(snap.progressPct, 27);
    EXPECT_EQ(snap.remainingMin, 22);
    EXPECT_STR_EQ(snap.currentTitle, "Parallel Track");
    EXPECT_STR_EQ(snap.currentRoom, "Saal 2");
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_NOTHING_NOW) == 0);
}

TEST(snapshot, in_a_gap_there_is_nothing_now_but_something_next) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 5900, 0, false, false, 1, snap);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, 2);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_CONF_OVER) == 0);
    EXPECT_EQ(snap.startsInMin, 2);
    EXPECT_STR_EQ(snap.nextTitle, "After The Break");
    EXPECT_STR_EQ(snap.currentTitle, "");  // and no stale text where a talk used to be
}

TEST(snapshot, before_and_after_the_conference_are_distinguishable) {
    Schedule s = load();

    Snapshot before;
    buildSnapshot(s, 500, fahrplan::Message::kAllRooms, false, false, 1, before);
    EXPECT_TRUE((before.flags & fahrplan::Message::FLAG_BEFORE_CONF) != 0);
    EXPECT_TRUE((before.flags & fahrplan::Message::FLAG_CONF_OVER) == 0);

    Snapshot after;
    buildSnapshot(s, 10001, fahrplan::Message::kAllRooms, false, false, 1, after);
    EXPECT_TRUE((after.flags & fahrplan::Message::FLAG_CONF_OVER) != 0);
    EXPECT_EQ(after.current, -1);
    EXPECT_EQ(after.next, -1);
}

TEST(snapshot, empty_schedule_says_so_rather_than_showing_nothing) {
    Schedule s;
    const char* doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    s.parse(doc, std::strlen(doc));
    Snapshot snap;
    buildSnapshot(s, 5000, fahrplan::Message::kAllRooms, false, false, 1, snap);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_EMPTY) != 0);
    EXPECT_EQ(snap.talkCount, 0);
}

TEST(snapshot, room_filter_changes_the_answer) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, 1, false, false, 1, snap);
    EXPECT_EQ(snap.current, 1);
    EXPECT_EQ(snap.runningNow, 1);
    EXPECT_EQ(snap.next, -1);  // nothing else in Saal 2
    EXPECT_STR_EQ(snap.currentRoom, "Saal 2");
}

TEST(snapshot, provenance_flags_are_passed_through_not_guessed) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, true, true, 1, snap);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_INPUT_TRUNCATED) != 0);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_STALE) != 0);
}

TEST(snapshot, a_long_title_is_truncated_and_still_terminated) {
    // Titles come from a feed we do not control. This is the case that writes past a
    // buffer if the copy is not bounded.
    std::string longTitle(400, 'x');
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\nROOM 0 R\nTALK 2000 60 0 0 ABC ";
    doc += longTitle;
    doc += "\n";
    Schedule s = load(doc.c_str());

    Snapshot snap;
    buildSnapshot(s, 2030, fahrplan::Message::kAllRooms, false, false, 1, snap);
    const std::size_t len = std::strlen(snap.currentTitle);
    EXPECT_TRUE(len > 0);
    EXPECT_TRUE(len < fahrplan::Message::kTitleChars);  // room for the terminator
}

TEST(snapshot, a_reused_message_does_not_leak_the_previous_talk) {
    // The service reuses one message object rather than allocating per push. If the
    // builder only wrote the fields it happens to set, the old title would still be
    // there - and the screen would show a talk that ended an hour ago.
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, snap);
    EXPECT_STR_EQ(snap.currentTitle, "Parallel Track");

    buildSnapshot(s, 5900, 0, false, false, 2, snap);  // now in the gap
    EXPECT_STR_EQ(snap.currentTitle, "");
    EXPECT_STR_EQ(snap.currentRoom, "");
    EXPECT_EQ(snap.progressPct, 0);
    EXPECT_EQ(snap.remainingMin, 0);
}

TEST(snapshot, a_talk_with_no_room_renders_as_no_room_not_as_room_255) {
    Schedule s = load("FAHRPLAN 1\nTALK 2000 60 -1 0 ABC Roomless\n");
    Snapshot snap;
    buildSnapshot(s, 2030, fahrplan::Message::kAllRooms, false, false, 1, snap);
    EXPECT_EQ(snap.current, 0);
    EXPECT_STR_EQ(snap.currentRoom, "");
}

// ---------------------------------------------------------------- list pages

TEST(listpage, first_page_reports_the_total_not_just_what_fits) {
    // The GUI sizes its scrollbar from `total`; reporting the page size instead would
    // make every programme look like it fits on one screen.
    Schedule s = load();
    ListPage page;
    buildListPage(s, fahrplan::Message::kAllRooms, 0, 1, page);
    EXPECT_EQ(page.count, 4);
    EXPECT_EQ(page.total, 4);
    EXPECT_EQ(page.first, 0);
    EXPECT_STR_EQ(page.items[0].title, "Opening Keynote");
    EXPECT_STR_EQ(page.items[2].title, "After The Break");
}

TEST(listpage, the_display_time_travels_to_the_gui) {
    // The GUI cannot format a local time - the watch has no tz database - so the
    // string the bridge sent has to arrive in the message intact, on the right item.
    const char* doc =
        "FAHRPLAN 1\n"
        "TALK 2000 60 0 0 ABC Opening Keynote\n"
        "TALK 2500 30 1 0 DEF Parallel Track\n"
        "WHEN 0 11:30\n";
    Schedule s = load(doc);
    ListPage page;
    buildListPage(s, fahrplan::Message::kAllRooms, 0, 1, page);
    EXPECT_EQ(page.count, 2);
    EXPECT_EQ(page.items[0].whenMin, 11u * 60 + 30);
    EXPECT_EQ(page.items[1].whenMin, fahrplan::Message::kWhenNone);  // none sent
}

TEST(listpage, filtering_renumbers_the_sequence) {
    // `first` indexes the filtered list, so page 2 of "Saal 1" must not skip the way it
    // would if it indexed the raw schedule.
    Schedule s = load();
    ListPage page;
    buildListPage(s, 0, 1, 1, page);  // Saal 1, starting at the second matching talk
    EXPECT_EQ(page.total, 3);         // A, C, D are in room 0; B is not
    EXPECT_EQ(page.count, 2);
    EXPECT_STR_EQ(page.items[0].title, "After The Break");
    EXPECT_STR_EQ(page.items[1].title, "Closing");
}

TEST(listpage, a_page_past_the_end_is_empty_not_garbage) {
    Schedule s = load();
    ListPage page;
    buildListPage(s, fahrplan::Message::kAllRooms, 100, 1, page);
    EXPECT_EQ(page.count, 0);
    EXPECT_EQ(page.total, 4);
}

TEST(listpage, long_and_missing_fields_are_handled) {
    std::string doc = "FAHRPLAN 1\nROOM 0 R\nTALK 2000 60 0 0 ABC ";
    doc += std::string(200, 'y');
    doc += "\nTALK 6000 0 -1 0 DEF NoRoom\n";
    Schedule s = load(doc.c_str());

    ListPage page;
    buildListPage(s, fahrplan::Message::kAllRooms, 0, 1, page);
    EXPECT_EQ(page.count, 2);
    const std::size_t len = std::strlen(page.items[0].title);
    EXPECT_TRUE(len > 0 && len < fahrplan::Message::kItemTitleChars);
    EXPECT_EQ(page.items[1].roomIdx, 0);   // -1 -> 0, never 255 (which means "all rooms")
    EXPECT_EQ(page.items[1].durMin, 0);
}
