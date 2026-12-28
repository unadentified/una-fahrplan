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
#include "RelativeTime.hpp"
#include "SnapshotBuilder.hpp"
#include "UiSettings.hpp"

using namespace fahrplan;
using fahrplan::Message::Snapshot;
using fahrplan::Message::ListPage;
using fahrplan::Message::Detail;

namespace {

// Same timeline as the now/next tests, so the two files can be read together:
//   A 2000..5600 room 0 | B 2500..4300 room 1 | C 6000..7800 room 0 | D 8000..9800 room 0
// Each talk carries a GUID: the saved set is keyed by identity, so a saved-mode test
// without guids would be a test of nothing. The guids are distinct and the last two
// digits name the talk, which is what guidHexOf() below relies on.
const char* kDoc =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal 2\n"
    "TALK 2000 60 0 0 ABC Opening Keynote\n"
    "TALK 2500 30 1 0 DEF Parallel Track\n"
    "TALK 6000 30 0 0 GHI After The Break\n"
    "TALK 8000 30 0 0 JKL Closing\n"
    "GUID 0 11111111111111111111111111111111\n"
    "GUID 1 22222222222222222222222222222222\n"
    "GUID 2 33333333333333333333333333333333\n"
    "GUID 3 44444444444444444444444444444444\n";

Schedule load(const char* doc = kDoc) {
    Schedule s;
    s.parse(doc, std::strlen(doc));
    return s;
}

// An empty saved set, for the tests that are about something else. A function rather
// than one shared object so the saved-set tests cannot leak a mark into them.
UiSettings noSaved() { return UiSettings(); }

}  // namespace

TEST(snapshot, during_a_talk_carries_everything_the_screen_draws) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 7, snap, fahrplan::Message::kAllTracks);

    EXPECT_EQ(snap.rev, 7u);
    EXPECT_EQ(snap.generatedEpoch, 3000u);
    EXPECT_EQ(snap.current, 0);          // A is slot 0 of the all-talks walk at 3000
    EXPECT_EQ(snap.runningNow, 2);       // but both are running
    EXPECT_EQ(snap.progressPct, 27);
    EXPECT_EQ(snap.remainingMin, 44);
    EXPECT_STR_EQ(snap.currentTitle, "Opening Keynote");
    EXPECT_STR_EQ(snap.currentRoom, "Saal 1");
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_NOTHING_NOW) == 0);
}

TEST(snapshot, in_a_gap_there_is_nothing_now_but_something_next) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 5900, 0, false, false, 1, snap, fahrplan::Message::kAllTracks);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, 2);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_CONF_OVER) == 0);
    EXPECT_EQ(snap.startsInMin, 2);
    EXPECT_STR_EQ(snap.nextTitle, "After The Break");
    EXPECT_STR_EQ(snap.currentTitle, "");  // and no stale text where a talk used to be
}

TEST(snapshot, a_start_sixty_days_out_does_not_wrap_and_prints_the_right_relative_time) {
    // 60 days = 86400 minutes, past the 65535 that a uint16 field wrapped at (45.5 days).
    // Before the field was widened, 86400 & 0xFFFF became 20864 min and Home printed
    // "in 14 days" for a talk two months away.
    const int64_t now = 1000000;
    const int64_t start = now + 60LL * 24 * 60 * 60;
    const std::string doc = "FAHRPLAN 1\nROOM 0 Saal 1\nTALK " +
                            std::to_string(start) + " 60 0 0 ABC Far Ahead\n";
    Schedule s = load(doc.c_str());

    Snapshot snap;
    buildSnapshot(s, now, fahrplan::Message::kAllRooms, false, false, 1, snap,
                  fahrplan::Message::kAllTracks);

    EXPECT_EQ(snap.next, 0);
    EXPECT_EQ(snap.startsInMin, 86400u);  // exactly 60 days, not 20864 (the old wrap)
    char rel[kRelativeTimeMax];
    formatAhead(rel, sizeof rel, snap.startsInMin);
    EXPECT_STR_EQ(rel, "in 60 days");
}

TEST(snapshot, before_and_after_the_conference_are_distinguishable) {
    Schedule s = load();

    Snapshot before;
    buildSnapshot(s, 500, fahrplan::Message::kAllRooms, false, false, 1, before, fahrplan::Message::kAllTracks);
    EXPECT_TRUE((before.flags & fahrplan::Message::FLAG_BEFORE_CONF) != 0);
    EXPECT_TRUE((before.flags & fahrplan::Message::FLAG_CONF_OVER) == 0);

    Snapshot after;
    buildSnapshot(s, 10001, fahrplan::Message::kAllRooms, false, false, 1, after, fahrplan::Message::kAllTracks);
    EXPECT_TRUE((after.flags & fahrplan::Message::FLAG_CONF_OVER) != 0);
    EXPECT_EQ(after.current, -1);
    EXPECT_EQ(after.next, -1);
}

TEST(snapshot, empty_schedule_says_so_rather_than_showing_nothing) {
    Schedule s;
    const char* doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    s.parse(doc, std::strlen(doc));
    Snapshot snap;
    buildSnapshot(s, 5000, fahrplan::Message::kAllRooms, false, false, 1, snap, fahrplan::Message::kAllTracks);
    EXPECT_TRUE((snap.flags & fahrplan::Message::FLAG_EMPTY) != 0);
    EXPECT_EQ(snap.talkCount, 0);
}

TEST(snapshot, room_filter_changes_the_answer) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, 1, false, false, 1, snap, fahrplan::Message::kAllTracks);
    EXPECT_EQ(snap.current, 1);
    EXPECT_EQ(snap.runningNow, 1);
    EXPECT_EQ(snap.next, -1);  // nothing else in Saal 2
    EXPECT_STR_EQ(snap.currentRoom, "Saal 2");
}

TEST(snapshot, provenance_flags_are_passed_through_not_guessed) {
    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, true, true, 1, snap, fahrplan::Message::kAllTracks);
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
    buildSnapshot(s, 2030, fahrplan::Message::kAllRooms, false, false, 1, snap, fahrplan::Message::kAllTracks);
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
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, snap, fahrplan::Message::kAllTracks);
    EXPECT_STR_EQ(snap.currentTitle, "Opening Keynote");

    buildSnapshot(s, 5900, 0, false, false, 2, snap, fahrplan::Message::kAllTracks);  // now in the gap
    EXPECT_STR_EQ(snap.currentTitle, "");
    EXPECT_STR_EQ(snap.currentRoom, "");
    EXPECT_EQ(snap.progressPct, 0);
    EXPECT_EQ(snap.remainingMin, 0);
}

TEST(snapshot, a_talk_with_no_room_renders_as_no_room_not_as_room_255) {
    Schedule s = load("FAHRPLAN 1\nTALK 2000 60 -1 0 ABC Roomless\n");
    Snapshot snap;
    buildSnapshot(s, 2030, fahrplan::Message::kAllRooms, false, false, 1, snap, fahrplan::Message::kAllTracks);
    EXPECT_EQ(snap.current, 0);
    EXPECT_STR_EQ(snap.currentRoom, "");
}

// ---------------------------------------------------------------- list pages

TEST(listpage, first_page_reports_the_total_not_just_what_fits) {
    // The GUI sizes its scrollbar from `total`; reporting the page size instead would
    // make every programme look like it fits on one screen.
    Schedule s = load();
    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);
    // The page holds kListPageItems - 2, so that a row can carry a WHOLE title (70 chars)
    // inside the 216-byte pool. `total` is unaffected: it reports how many talks the filter
    // matches, not how many fit on a page.
    EXPECT_EQ(page.count, fahrplan::Message::kListPageItems);
    EXPECT_EQ(page.total, 4);
    EXPECT_EQ(page.first, 0);
    EXPECT_STR_EQ(page.items[0].title, "Opening Keynote");
    EXPECT_STR_EQ(page.items[1].title, "Parallel Track");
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
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);
    EXPECT_EQ(page.count, 2);
    EXPECT_EQ(page.items[0].whenMin, 11u * 60 + 30);
    EXPECT_EQ(page.items[1].whenMin, fahrplan::Message::kWhenNone);  // none sent
}

TEST(listpage, filtering_renumbers_the_sequence) {
    // `first` indexes the filtered list, so page 2 of "Saal 1" must not skip the way it
    // would if it indexed the raw schedule.
    Schedule s = load();
    ListPage page;
    buildListPage(s, noSaved(), 0, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 1, 1, page);  // Saal 1, starting at the second matching talk
    EXPECT_EQ(page.total, 3);         // A, C, D are in room 0; B is not
    EXPECT_EQ(page.count, 2);
    EXPECT_STR_EQ(page.items[0].title, "After The Break");
    EXPECT_STR_EQ(page.items[1].title, "Closing");
}

TEST(listpage, a_page_past_the_end_is_empty_not_garbage) {
    Schedule s = load();
    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 100, 1, page);
    EXPECT_EQ(page.count, 0);
    EXPECT_EQ(page.total, 4);
}

TEST(listpage, long_and_missing_fields_are_handled) {
    std::string doc = "FAHRPLAN 1\nROOM 0 R\nTALK 2000 60 0 0 ABC ";
    doc += std::string(200, 'y');
    doc += "\nTALK 6000 0 -1 0 DEF NoRoom\n";
    Schedule s = load(doc.c_str());

    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);
    EXPECT_EQ(page.count, 2);
    const std::size_t len = std::strlen(page.items[0].title);
    EXPECT_TRUE(len > 0 && len < fahrplan::Message::kItemTitleChars);
    EXPECT_EQ(page.items[1].roomIdx, 0);   // -1 -> 0, never 255 (which means "all rooms")
    EXPECT_EQ(page.items[1].durMin, 0);
}

// --- the detail message: the one-talk answer the page has no room to carry ---
//
// These pin down the property the whole message exists for. The list page is capped at
// 216 bytes by the pool, so five titles fit only at 22 characters each; the detail
// message carries ONE talk, so it can carry it whole. If someone later "optimises" this
// back into the page, these tests are what should stop them.

TEST(detail, a_long_title_arrives_whole_where_the_page_had_to_cut_it_short) {
    std::string doc = "FAHRPLAN 1\nROOM 0 Saal 3\nTALK 2000 60 0 0 ABC ";
    doc += std::string(35, 'x');   // longer than the page's 22-char field
    doc += "\n";
    Schedule s = load(doc.c_str());

    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);

    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));

    // Both carry the WHOLE title now. This assertion used to be the opposite - it
    // compared a truncated page title against the full detail title, because the page
    // was capped at 22 characters. The cap is gone (kItemTitleChars == 40, which is what
    // the pool allows at 3 items per page), so the page and the detail now agree, and
    // that agreement is the property worth pinning: a title must not be cut to fit a row.
    EXPECT_EQ(std::strlen(page.items[0].title), 35);
    EXPECT_EQ(std::strlen(d.title), 35);
    EXPECT_EQ(static_cast<int>(std::strcmp(d.title, page.items[0].title)), 0);

    // The detail's remaining advantage is what the page has no room for at all: the
    // room's NAME (the page carries only an index) and the duration.
    EXPECT_TRUE(std::strlen(d.room) > 0);
}

TEST(detail, carries_the_room_name_the_page_only_had_an_index_for) {
    Schedule s = load();

    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);

    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));

    // kDoc's first talk is in room 0, which it names "Saal 1".
    EXPECT_EQ(page.items[0].roomIdx, 0);
    EXPECT_STR_EQ(d.room, "Saal 1");
}

TEST(detail, indexes_the_FILTERED_sequence_like_the_page_it_answers) {
    Schedule s = load();

    // kDoc: A room 0, B room 1, C room 0, D room 0 - so filtering to room 1 leaves
    // only B, and index 0 of that filter must be B, not A.
    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), 1, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_TRUE(std::strstr(d.title, "Parallel") != nullptr);
    EXPECT_EQ(d.roomIdx, 1);
    EXPECT_STR_EQ(d.room, "Saal 2");
}

TEST(detail, past_the_end_is_false_and_leaves_nothing_to_show) {
    Schedule s = load();

    Detail d;
    // Fill it with something recognisable first: the failure must CLEAR the message,
    // not leave the caller's previous contents on screen.
    d.title[0] = 'Z';
    d.room[0]  = 'Z';

    EXPECT_TRUE(!buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 100, 1, d));
    EXPECT_EQ(static_cast<int>(d.title[0]), 0);
    EXPECT_EQ(static_cast<int>(d.room[0]), 0);
}

TEST(detail, a_roomless_talk_reports_no_room_rather_than_the_first_one) {
    Schedule s = load("FAHRPLAN 1\nROOM 0 Saal 1\nTALK 2000 60 -1 0 ABC Roomless\n");

    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_STR_EQ(d.title, "Roomless");
    EXPECT_EQ(static_cast<int>(d.room[0]), 0);   // empty, not "Saal 1"
}

// --- the TRACK filter -----------------------------------------------------------
//
// The track axis is independent of the room axis, and both are applied by the same
// passesFilter(), so the real risk is that a talk admitted to the LIST is excluded from
// the DETAIL - buildDetail indexes the FILTERED sequence, and a disagreement would open
// the wrong talk. These tests pin the filtering and the list/detail agreement together.
//
// Tracks: 0 = CCC, 5 = Security.
const char* kTrackDoc =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal 2\n"
    "TRACK 0 CCC\n"
    "TRACK 5 Security\n"
    "TALK 2000 60 0 0 ABC Opening Keynote\n"
    "TALK 3000 60 0 5 DEF Breaking The Cipher\n"
    "TALK 4000 60 1 0 GHI Closing Words\n";

TEST(snapshotTrack, filters_the_list_to_one_track)
{
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    ListPage page;
    // Filter to track 0 (CCC): the keynote and the closing words - the security talk is
    // excluded. kAllTracks here would mean NO filter, which is the separate test below.
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, 0, fahrplan::Message::kListModeAll, 0, 1, page);

    EXPECT_EQ(page.count, 2);
    EXPECT_EQ(page.total, 2);
    EXPECT_TRUE(strcmp(page.items[0].title, "Opening Keynote") == 0);
    EXPECT_TRUE(strcmp(page.items[1].title, "Closing Words") == 0);
}

TEST(snapshotTrack, kAllTracks_is_no_filter_at_all)
{
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, page);

    // Both talks that fit on a page, from every track. This is the assertion that caught
    // the sentinel being the same value as a real index.
    EXPECT_EQ(page.count, fahrplan::Message::kListPageItems);
    EXPECT_EQ(page.total, 3);
}

TEST(snapshotTrack, the_list_and_the_detail_agree)
{
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, 5, fahrplan::Message::kListModeAll, 0, 1, page);
    EXPECT_EQ(page.count, 1);

    // Index 0 of the FILTERED sequence is the security talk, not the first talk in the
    // file. This is the assertion that fails if the list and the detail disagree.
    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, 5, fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_TRUE(strcmp(d.title, "Breaking The Cipher") == 0);
}

TEST(snapshotTrack, both_axes_combine)
{
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    ListPage page;
    // Track 0 AND room 0: the keynote only - "Closing Words" is track 0 but Saal 2.
    buildListPage(s, noSaved(), 0, 0, fahrplan::Message::kListModeAll, 0, 1, page);
    EXPECT_EQ(page.count, 1);
    EXPECT_TRUE(strcmp(page.items[0].title, "Opening Keynote") == 0);
}

TEST(snapshotTrack, the_detail_carries_the_day_and_the_track)
{
    // A multi-day programme: the bridge sends DAY, and the detail must carry both it and
    // the track, or the screen shows a time of day with nothing saying which of four days
    // it means. Both fields were added to Detail and both were dropped by copyDetail on
    // arrival - this pins the message side of that.
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38C3 1000 99000 Europe/Berlin\n"
        "ROOM 0 Saal 1\n"
        "TRACK 0 CCC\n"
        "TALK 2000 60 0 0 ABC Opening Keynote\n"
        "TALK 90000 60 0 0 DEF Second Day Talk\n"
        "DAY 0 1\n"
        "DAY 1 2\n";
    Schedule s;
    s.parse(doc, std::strlen(doc));

    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_EQ(d.day, 1);
    // The track word is no longer on this message: its bytes are the title's (see
    // kDetailTrackChars). Pinned so the loss is a decision with a test, not an accident.
    EXPECT_STR_EQ(d.track, "");

    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 1, 1, d));
    EXPECT_EQ(d.day, 2);
}

// The page has to STATE its filter, not only apply it.
//
// This is the assertion the others could not make. Every count above was already right
// while the field itself stayed at the message's default, so the GUI read kAllTracks for
// every page and the list could not name the track it was showing. It compiled, and the
// rest of this file passed. Pin the field down so it cannot rot again.
// --- The speaker credit ---------------------------------------------------------
//
// Two numberings meet here and confusing them is silent: buildDetail (and every list row)
// counts the FILTERED sequence, while a PERSON record in the file is keyed by the talk's
// position in the PROGRAMME. A talk opened from a filtered list would otherwise be
// credited to whoever happens to sit at that position in the whole file - a wrong name,
// drawn confidently.
TEST(snapshotSpeakers, the_filtered_index_resolves_to_the_file_index) {
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    // Track 5 filtered: index 0 of the filtered sequence is the security talk, which is
    // the SECOND talk in the file.
    int global = -1;
    EXPECT_TRUE(resolveTalkIndex(s, fahrplan::Message::kAllRooms, 5, 0, &global));
    EXPECT_EQ(global, 1);

    // buildDetail agrees about which talk that index is - this is the assertion that fails
    // if the translation and the builder ever disagree about the numbering.
    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, 5,
                            fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_STR_EQ(d.title, "Breaking The Cipher");
    EXPECT_STR_EQ(s.talk(global).title, "Breaking The Cipher");

    // Past the end of the filtered sequence: no index, and -1 rather than a stale one.
    EXPECT_TRUE(!resolveTalkIndex(s, fahrplan::Message::kAllRooms, 5, 1, &global));
    EXPECT_EQ(global, -1);
}

TEST(snapshotSpeakers, the_names_are_the_services_to_fill_not_the_builders) {
    // The builder is pure - no filesystem - so it cannot read the names; it only has to
    // make sure a REUSED message does not answer with the previous talk's speakers.
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    Detail d;
    std::strncpy(d.speakers, "Someone Else", sizeof d.speakers - 1);
    d.speakers[sizeof d.speakers - 1] = '\0';

    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms,
                            fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_STR_EQ(d.speakers, "");
}

TEST(snapshotTrack, the_page_reports_the_filter_it_was_built_with)
{
    Schedule s;
    s.parse(kTrackDoc, std::strlen(kTrackDoc));

    ListPage filtered;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, 0, fahrplan::Message::kListModeAll, 0, 1, filtered);
    EXPECT_EQ(filtered.trackFilter, 0);

    ListPage everything;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, everything);
    EXPECT_EQ(everything.trackFilter, fahrplan::Message::kAllTracks);

    // The room axis travels the same way, so a caller comparing one field against the
    // other - the list's stale-page guard does exactly that - is comparing like with like.
    ListPage oneRoom;
    buildListPage(s, noSaved(), 1, fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll, 0, 1, oneRoom);
    EXPECT_EQ(oneRoom.roomFilter, 1);
}

// ------------------------------------------------------------ the user's own set
//
// "My day" is a second view over the programme, not a separate world: the saved talks
// are a SELECTION from the schedule, so they keep the programme's order and the
// programme's identity, and the same talk can be reached from either view.
//
// Timeline (kDoc): 0 A 2000-2060 | 1 B 2500-2530 | 2 C 6000-6030 | 3 D 8000-8030

namespace {

/// The guid kDoc stamps on talk @p i, as its 32-hex form. A table rather than a helper
/// that formats a number, so the test file and kDoc cannot drift: both spell the identity
/// out. Out of range is the empty string, which parses to a null guid and can never be
/// saved - a bad index in a test then fails loudly instead of silently matching talk 0.
const char* guidHexOf(int i) {
    static const char* const kGuids[] = {
        "11111111111111111111111111111111",
        "22222222222222222222222222222222",
        "33333333333333333333333333333333",
        "44444444444444444444444444444444",
    };
    return (i >= 0 && i < 4) ? kGuids[i] : "";
}

Guid guidOf(int i) {
    Guid g;
    parseGuid(guidHexOf(i), g);
    return g;
}

/// A saved set holding the guids of the named talks - the user's marks, expressed as
/// the identities the store actually keeps.
UiSettings savedTalks(std::initializer_list<int> indexes) {
    UiSettings ui;
    for (int i : indexes) {
        ui.setSaved(guidOf(i), true);
    }
    return ui;
}

}  // namespace

TEST(saved, my_day_lists_only_the_saved_talks_in_programme_order) {
    Schedule s = load();
    UiSettings ui = savedTalks({3, 1});   // saved out of order, as a user would
    ListPage page;
    buildListPage(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);

    EXPECT_EQ(page.total, 2);
    EXPECT_EQ(page.count, 2);
    // Programme order, not the order they were saved: the day has to read in time order
    // or it is not a day.
    EXPECT_STR_EQ(page.items[0].title, "Parallel Track");
    EXPECT_STR_EQ(page.items[1].title, "Closing");
}

TEST(saved, an_empty_day_is_empty_rather_than_falling_back_to_the_programme) {
    // The failure this guards against is a mode that is IGNORED and silently shows
    // everything: a user who has saved nothing must not be handed the whole congress
    // and told it is their day.
    Schedule s = load();
    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);
    EXPECT_EQ(page.total, 0);
    EXPECT_EQ(page.count, 0);
}

TEST(saved, a_saved_talk_is_marked_in_the_whole_programme_too) {
    // The mark travels with the talk rather than with the view, so the programme can show
    // the user which of the talks in front of them they have already picked.
    Schedule s = load();
    // Talk 1 is the second row on a two-row page; talk 2 would be the third and no longer
    // fits, which is the point of the page being 2 - the rows carry whole titles instead.
    UiSettings ui = savedTalks({1});
    ListPage page;
    buildListPage(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, page);

    EXPECT_EQ(page.count, fahrplan::Message::kListPageItems);
    EXPECT_TRUE((page.items[0].flags & fahrplan::Message::ITEM_SAVED) == 0);
    EXPECT_TRUE((page.items[1].flags & fahrplan::Message::ITEM_SAVED) != 0);
}

TEST(saved, the_page_reports_which_set_it_is_walking) {
    // Same reason the filters are reported: a page that filters by a field has to state
    // it as well as use it, or the screen cannot say which view it is drawing.
    Schedule s = load();
    ListPage page;
    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);
    EXPECT_EQ(page.mode, fahrplan::Message::kListModeSaved);

    buildListPage(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, page);
    EXPECT_EQ(page.mode, fahrplan::Message::kListModeAll);
}

TEST(saved, the_saved_set_is_narrowed_by_the_programme_filters) {
    // Saved answers WHICH talks; the filters answer WHICH PART of the programme, and the
    // user wants both: "when saved only is selected, i dont see any categories anymore".
    // Picking a track inside the saved set has to mean something, so the two compose. What
    // keeps that honest is the empty state naming the filter (see ListScreen), not ignoring
    // the filter - which is what an earlier release did, after a day left on D3 emptied a
    // saved list with nothing on screen saying why.
    Schedule s = load();
    UiSettings ui = savedTalks({1});          // talk 1, "Parallel Track", is in room 1
    ListPage page;

    buildListPage(s, ui, 1 /* Saal 2, the room it is in */, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);
    EXPECT_EQ(page.total, 1);
    EXPECT_STR_EQ(page.items[0].title, "Parallel Track");

    // A room it is NOT in: the filter excludes it, exactly as it does in the programme.
    buildListPage(s, ui, 0 /* Saal 1 */, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);
    EXPECT_EQ(page.total, 0);
}

TEST(saved, the_detail_carries_the_talks_own_index_and_whether_it_is_saved) {
    // The filtered `index` is where the talk sits in the list; `talkIdx` is WHICH talk it
    // is. Saving needs the second, because the first moves when the saved set changes.
    Schedule s = load();
    UiSettings ui = savedTalks({2});
    Detail d;
    EXPECT_TRUE(buildDetail(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 2, 9, d));
    EXPECT_EQ(d.index, 2);
    EXPECT_EQ(d.talkIdx, 2);
    EXPECT_EQ(d.rev, 9u);
    EXPECT_TRUE((d.flags & fahrplan::Message::ITEM_SAVED) != 0);

    EXPECT_TRUE(buildDetail(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_EQ(d.talkIdx, 0);
    EXPECT_TRUE((d.flags & fahrplan::Message::ITEM_SAVED) == 0);
}

TEST(saved, the_detail_of_a_saved_talk_answers_in_the_days_numbering) {
    // The service answers a save by ADDRESS, and has to say where the talk now sits, so
    // the screen and the list agree the next time it pages.
    Schedule s = load();
    UiSettings ui = savedTalks({1, 3});
    Detail d;
    EXPECT_TRUE(buildDetailAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeSaved, 3, 1, d));
    EXPECT_EQ(d.talkIdx, 3);
    EXPECT_EQ(d.index, 1);           // second of the two saved talks
    EXPECT_STR_EQ(d.title, "Closing");
}

TEST(saved, unsaving_in_my_day_leaves_the_talk_with_no_place_in_the_list) {
    // The user can unsave the talk they are looking at, which takes it out of the view
    // they are looking at it FROM. Saying so is the point: index 0 would be a different
    // talk, and a screen told "0" would highlight the wrong row.
    Schedule s = load();
    UiSettings ui = savedTalks({1, 3});
    ui.setSaved(guidOf(3), false);           // unsaved from this very screen

    Detail d;
    EXPECT_TRUE(buildDetailAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeSaved, 3, 1, d));
    EXPECT_EQ(d.talkIdx, 3);                             // still the same talk
    EXPECT_EQ(d.index, fahrplan::Message::kNotInSequence);
    EXPECT_STR_EQ(d.title, "Closing");                   // and still described in full
    EXPECT_TRUE((d.flags & fahrplan::Message::ITEM_SAVED) == 0);
}

TEST(saved, saving_from_the_programme_view_keeps_the_index_it_was_opened_at) {
    // In the whole-programme view a save changes nothing about the numbering, so the
    // answer must not go looking for a different one.
    Schedule s = load();
    UiSettings ui;
    Detail d;
    EXPECT_TRUE(buildDetailAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeAll, 2, 1, d));
    EXPECT_EQ(d.index, 2);

    ui.setSaved(guidOf(2), true);
    EXPECT_TRUE(buildDetailAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeAll, 2, 2, d));
    EXPECT_EQ(d.index, 2);
    EXPECT_TRUE((d.flags & fahrplan::Message::ITEM_SAVED) != 0);
}

TEST(saved, an_index_past_the_end_of_the_programme_is_not_a_talk) {
    // The user cannot produce this - the save names a talk they were shown - but a
    // stale save, or a programme that shrank between the message and the answer, can.
    Schedule s = load();
    Detail d;
    EXPECT_TRUE(!buildDetailAt(s, noSaved(), fahrplan::Message::kAllRooms,
                               fahrplan::Message::kAllTracks, fahrplan::Message::kListModeAll,
                               99, 1, d));
    EXPECT_STR_EQ(d.title, "");
    EXPECT_EQ(d.talkIdx, 99);
    EXPECT_EQ(d.index, fahrplan::Message::kNotInSequence);
}

TEST(saved, the_position_and_the_talk_are_two_views_of_one_sequence) {
    // talkIndexAt and filteredIndexOf have to be inverses, or the list and the detail
    // disagree about which talk a row is - and the row would open the wrong talk.
    Schedule s = load();
    UiSettings ui = savedTalks({0, 2});

    EXPECT_EQ(talkIndexAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                          fahrplan::Message::kListModeSaved, 1), 2);
    EXPECT_EQ(filteredIndexOf(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeSaved, 2), 1);

    // ...and a talk outside the view has no position in it.
    EXPECT_EQ(filteredIndexOf(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeSaved, 1), -1);
    EXPECT_EQ(talkIndexAt(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                          fahrplan::Message::kListModeSaved, 9), -1);
}

TEST(saved, the_mark_follows_the_guid_across_a_programme_that_dropped_a_talk) {
    // The whole reason the saved set is keyed by identity. The user saved "After The
    // Break" (talk 2); a revision drops the first talk, so every later talk shifts up a
    // slot. An index-keyed mark would now point at "Closing" - a different talk,
    // silently, with nothing on screen to say so. The guid keeps it on the talk chosen.
    UiSettings ui;
    ui.setSaved(guidOf(2), true);   // guidOf(2) is kDoc's "After The Break"

    const char* revised =
        "FAHRPLAN 1\n"
        "CONF 38c3 1000 10000 Europe/Berlin\n"
        "ROOM 0 Saal 1\n"
        "ROOM 1 Saal 2\n"
        "TALK 2500 30 1 0 DEF Parallel Track\n"
        "TALK 6000 30 0 0 GHI After The Break\n"   // now index 1, not 2
        "TALK 8000 30 0 0 JKL Closing\n"
        "GUID 0 22222222222222222222222222222222\n"
        "GUID 1 33333333333333333333333333333333\n"
        "GUID 2 44444444444444444444444444444444\n";
    Schedule s = load(revised);

    ListPage page;
    buildListPage(s, ui, fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page);
    EXPECT_EQ(page.total, 1);                            // exactly the one saved talk
    EXPECT_STR_EQ(page.items[0].title, "After The Break");  // and it is the right one
    EXPECT_TRUE((page.items[0].flags & fahrplan::Message::ITEM_SAVED) != 0);
}

TEST(detail, the_message_trades_the_track_for_the_title_and_still_fits) {
    // The pool ceiling is the whole reason every field's width is a named constant, and this
    // card spent the track's and most of the credit's on the title. The static_assert in
    // Messages.hpp is the compile-time tripwire; this pins the numbers it derived, so a
    // future change shows up as a failing test rather than only as a cut on the watch.
    EXPECT_TRUE(sizeof(fahrplan::Message::Detail) <= 216);
    EXPECT_EQ(static_cast<int>(fahrplan::Message::kDetailTitleChars), 144);
    // 1, i.e. empty: the screen no longer draws a track word, and its 16 bytes are 16 of the
    // 52 the title gained. See kDetailTrackChars.
    EXPECT_EQ(static_cast<int>(fahrplan::Message::kDetailTrackChars), 1);
}

TEST(detail, the_track_word_is_given_up_so_the_title_can_be_whole) {
    // The Detail used to carry 16 characters of the strand and the screen drew one word of
    // it ("Ethics"). That word is now the price of a whole title: the same fact is on the
    // list header (the filter in force) and in the picker (every track by name), so this
    // field is empty by design and the screen omits the line rather than printing a stub.
    const char* doc =
        "FAHRPLAN 1\n"
        "ROOM 0 Saal 1\n"
        "TRACK 0 Ethics, Society & Politics\n"
        "TALK 2000 60 0 0 ABC Some Talk\n";
    Schedule s;
    s.parse(doc, std::strlen(doc));

    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_STR_EQ(d.track, "");
    // The title is untouched, which is what the field was spent on.
    EXPECT_STR_EQ(d.title, "Some Talk");
}

TEST(detail, a_ninety_character_title_arrives_whole) {
      // "Reclaiming handwriting: from AI politics to Calligraphy Hacking and Humanities Maker
      // Labs" is 90 characters. At the old 84-character cap it was cut before the layout saw
      // it, which is why a marquee that only reacts to layout never appeared to run.
      const char* doc =
          "FAHRPLAN 1\n"
          "ROOM 0 R\n"
          "TALK 2000 40 0 0 ABC Reclaiming handwriting: from AI politics to Calligraphy Hacking and Humanities Maker Labs\n";
      Schedule s;
      s.parse(doc, std::strlen(doc));
      Detail d;
      EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeAll, 0, 1, d));
      EXPECT_STR_EQ(d.title, "Reclaiming handwriting: from AI politics to Calligraphy Hacking and Humanities Maker Labs");
  }

  TEST(detail, a_title_longer_than_the_old_64_arrives_whole) {
    // The watch showed this title cut at 64 characters with dots - the truncation happened
    // in the MESSAGE, not in the layout. The sentence is 74 characters.
    const char* doc =
        "FAHRPLAN 1\n"
        "ROOM 0 R\n"
        "TALK 2000 60 0 0 ABC KI-Bullshit im Beruf und was man als Betriebsrat dagegen tun kann\n";
    Schedule s;
    s.parse(doc, std::strlen(doc));
    Detail d;
    EXPECT_TRUE(buildDetail(s, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, d));
    EXPECT_TRUE(std::strlen(d.title) > 64);
    EXPECT_STR_EQ(d.title, "KI-Bullshit im Beruf und was man als Betriebsrat dagegen tun kann");
    }

TEST(saved, a_talk_with_no_identity_is_never_marked_saved) {
    // The saved set is keyed by GUID, and a talk the bridge gave none cannot be in it. The
    // screen draws its pill from the detail's flag, so the builder must report such a talk
    // as unsaved however it is asked - not invent an identity for it.
    const char* noIdent = "FAHRPLAN 1\nROOM 0 R\nTALK 2000 60 0 0 ABC No Identity\n";
    Schedule ng = load(noIdent);
    Detail d2;
    EXPECT_TRUE(buildDetail(ng, noSaved(), fahrplan::Message::kAllRooms, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, d2));
    EXPECT_STR_EQ(d2.title, "No Identity");
    EXPECT_TRUE((d2.flags & fahrplan::Message::ITEM_SAVED) == 0);
}

// ------------------------------------------------- Home's hero under "Saved only"
//
// The switch on the filter picks WHICH TALKS Home walks. With Saved only on, the hero is
// the saved talk running now, or the next saved talk ahead, narrowed by the same room,
// track and day filters as everything else. All-talks mode keeps the rule that a save is a
// LABEL and never reorders the programme: saving a later talk does not move the hero.
//
// Timeline (kDoc): A 0 2000..5600 r0 | B 1 2500..4300 r1 | C 2 6000..7800 r0 | D 3 8000..9800 r0
// The TALK duration is minutes: 60 = 3600 s, 30 = 1800 s.

TEST(savedhero, the_saved_talk_running_now_is_the_hero_not_an_unsaved_one_beside_it) {
    Schedule s = load();
    UiSettings ui = savedTalks({0});   // A; B runs in parallel and is NOT saved
    Snapshot snap;
    buildSnapshot(s, 3000, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeSaved);

    EXPECT_EQ(snap.listMode, Message::kListModeSaved);
    EXPECT_EQ(snap.current, 0);
    EXPECT_EQ(snap.runningNow, 1);     // only the saved one counts under the saved-only set
    EXPECT_STR_EQ(snap.currentTitle, "Opening Keynote");
    EXPECT_STR_EQ(snap.currentRoom, "Saal 1");
    EXPECT_EQ(snap.progressPct, 27);
    EXPECT_EQ(snap.remainingMin, 44);
    EXPECT_EQ(snap.next, -1);          // C is later but unsaved: nothing saved ahead
    // dayTalkCount counts the ACTIVE SET, ignoring the clock - one saved talk, not four.
    EXPECT_EQ(snap.dayTalkCount, 1);
    EXPECT_EQ(snap.savedCount, 1);
}

TEST(savedhero, all_talks_mode_is_unchanged_when_a_saved_set_is_present) {
    // The same programme and the same saved set in all-talks mode: the hero is the freshest
    // running talk (B), saved or not, and the count is the whole filtered programme. A mode
    // that leaked into the all-talks path would break the promise that saving never moves
    // the hero.
    Schedule s = load();
    UiSettings ui = savedTalks({0});
    Snapshot snap;
    buildSnapshot(s, 3000, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeAll);

    EXPECT_EQ(snap.listMode, Message::kListModeAll);
    EXPECT_EQ(snap.current, 0);          // all-talks walk slot 0 at 3000; a saved set does not move it
    EXPECT_EQ(snap.runningNow, 2);
    EXPECT_STR_EQ(snap.currentTitle, "Opening Keynote");
    EXPECT_EQ(snap.next, 2);
    EXPECT_EQ(snap.dayTalkCount, 4);
    EXPECT_EQ(snap.savedCount, 1);     // the count still reports the stored set
}

TEST(savedhero, an_unsaved_talk_is_skipped_for_the_next_saved_one_ahead) {
    Schedule s = load();
    UiSettings ui = savedTalks({3});   // D at 8000, the last talk
    Snapshot snap;
    buildSnapshot(s, 5900, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeSaved);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, 3);           // not C, which starts sooner and is unsaved
    EXPECT_STR_EQ(snap.nextTitle, "Closing");
    EXPECT_EQ(snap.startsInMin, 35u);  // 2100 s -> 35 min
    EXPECT_TRUE((snap.flags & Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_EQ(snap.dayTalkCount, 1);

    // And the all-talks snapshot at the same instant still says C (unchanged).
    Snapshot all;
    buildSnapshot(s, 5900, Message::kAllRooms, false, false, 1, all, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeAll);
    EXPECT_EQ(all.next, 2);
    EXPECT_STR_EQ(all.nextTitle, "After The Break");
    EXPECT_EQ(all.dayTalkCount, 4);
}

TEST(savedhero, with_nothing_saved_the_saved_only_hero_is_empty_not_the_programme) {
    // The failure this guards: a saved-only hero that silently falls back to the whole
    // programme and calls an unsaved talk the wearer's. It is EMPTY (nothing-now), not
    // FLAG_EMPTY: the programme loaded fine, the set is simply empty.
    Schedule s = load();
    UiSettings none;
    Snapshot snap;
    buildSnapshot(s, 3000, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &none, Message::kListModeSaved);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, -1);
    EXPECT_TRUE((snap.flags & Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_TRUE((snap.flags & Message::FLAG_EMPTY) == 0);
    EXPECT_EQ(snap.dayTalkCount, 0);
    EXPECT_EQ(snap.savedCount, 0);
}

TEST(savedhero, with_no_saved_talk_on_or_ahead_the_count_still_names_the_set) {
    // A saved talk that has already finished: nothing on now and nothing ahead, but the set
    // is not empty - dayTalkCount > 0 is what lets Home say "Nothing more saved" instead of
    // "Nothing saved yet".
    Schedule s = load();
    UiSettings ui = savedTalks({0});   // A, over at 5600
    Snapshot snap;
    buildSnapshot(s, 9900, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeSaved);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, -1);
    EXPECT_TRUE((snap.flags & Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_EQ(snap.dayTalkCount, 1);
    EXPECT_EQ(snap.savedCount, 1);

    // The same clock in all-talks mode counts the whole programme (unchanged rule).
    Snapshot all;
    buildSnapshot(s, 9900, Message::kAllRooms, false, false, 1, all, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeAll);
    EXPECT_EQ(all.dayTalkCount, 4);
}

TEST(savedhero, a_stored_guid_missing_from_the_programme_is_counted_not_forgotten) {
    // A guid kept from a revised programme ("N saved, gone"): the stored count is 1, none
    // of the loaded programme matches it, so the hero has no talk while savedCount proves
    // the mark exists. Home must not fall through to "Nothing saved yet".
    UiSettings ui;
    Guid gone;
    parseGuid("99999999999999999999999999999999", gone);
    ui.setSaved(gone, true);

    Schedule s = load();
    Snapshot snap;
    buildSnapshot(s, 3000, Message::kAllRooms, false, false, 1, snap, Message::kAllTracks,
                  Message::kAllDays, &ui, Message::kListModeSaved);

    EXPECT_EQ(snap.current, -1);
    EXPECT_EQ(snap.next, -1);
    EXPECT_EQ(snap.savedCount, 1);
    EXPECT_EQ(snap.dayTalkCount, 0);
}

TEST(savedhero, the_room_filter_narrows_the_saved_hero_too) {
    Schedule s = load();
    UiSettings ui = savedTalks({0, 1});   // A in Saal 1 and B in Saal 2 both saved

    Snapshot r0;
    buildSnapshot(s, 3000, 0, false, false, 1, r0, Message::kAllTracks, Message::kAllDays,
                  &ui, Message::kListModeSaved);
    EXPECT_EQ(r0.current, 0);
    EXPECT_EQ(r0.runningNow, 1);
    EXPECT_STR_EQ(r0.currentTitle, "Opening Keynote");

    Snapshot r1;
    buildSnapshot(s, 3000, 1, false, false, 1, r1, Message::kAllTracks, Message::kAllDays,
                  &ui, Message::kListModeSaved);
    EXPECT_EQ(r1.current, 1);
    EXPECT_EQ(r1.runningNow, 1);
    EXPECT_STR_EQ(r1.currentTitle, "Parallel Track");
}

namespace {

// A four-talk, three-day programme with tracks, so saved-only can be composed with the day
// and track axes. Timeline:
//   0 A 2000..5600   day 1  track 0 (Ethics)    room 0
//   1 B 7000..10600  day 2  track 1 (Security)  room 1
//   2 C 12000..15600 day 2  track 1 (Security)  room 0
//   3 D 20000..23600 day 3  track 0 (Ethics)    room 1
const char* kDaysDoc =
    "FAHRPLAN 1\n"
    "CONF 40c3 1000 40000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal 2\n"
    "TRACK 0 Ethics\n"
    "TRACK 1 Security\n"
    "TALK 2000 60 0 0 AAA Day One Keynote\n"
    "TALK 7000 60 1 1 BBB Day Two Security\n"
    "TALK 12000 60 0 1 CCC Day Two Panel\n"
    "TALK 20000 60 1 0 DDD Day Three Ethics\n"
    "DAY 0 1\n"
    "DAY 1 2\n"
    "DAY 2 2\n"
    "DAY 3 3\n"
    "GUID 0 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
    "GUID 1 bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\n"
    "GUID 2 cccccccccccccccccccccccccccccccc\n"
    "GUID 3 dddddddddddddddddddddddddddddddd\n";

Guid daysGuid(int i) {
    static const char* const kGuids[] = {
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",
        "cccccccccccccccccccccccccccccccc",
        "dddddddddddddddddddddddddddddddd",
    };
    Guid g;
    parseGuid((i >= 0 && i < 4) ? kGuids[i] : "", g);
    return g;
}

UiSettings savedDays(std::initializer_list<int> indexes) {
    UiSettings ui;
    for (int i : indexes) {
        ui.setSaved(daysGuid(i), true);
    }
    return ui;
}

}  // namespace

TEST(savedhero, the_saved_set_composes_with_the_day_and_track_filters) {
    Schedule s = load(kDaysDoc);
    UiSettings ui = savedDays({0, 2});   // day 1 / Ethics, and day 2 / Security

    // Day 2 narrows the saved set to talk 2: talk 1 is also on day 2 and starts earlier, but
    // it is NOT saved, so a saved-only hero that ignored the mode (or the day) would pick it.
    Snapshot d2;
    buildSnapshot(s, 6500, Message::kAllRooms, false, false, 1, d2, Message::kAllTracks,
                  2, &ui, Message::kListModeSaved);
    EXPECT_EQ(d2.current, -1);
    EXPECT_EQ(d2.next, 2);
    EXPECT_STR_EQ(d2.nextTitle, "Day Two Panel");
    EXPECT_EQ(d2.dayFilter, 2);
    EXPECT_EQ(d2.dayTalkCount, 1);
    EXPECT_EQ(d2.savedCount, 2);

    // Track 1 (Security), day off: talk 2 is the only saved Security talk. Talk 0 is saved but
    // in Ethics; talk 1 is Security but unsaved.
    Snapshot tr;
    buildSnapshot(s, 1500, Message::kAllRooms, false, false, 1, tr, 1, Message::kAllDays,
                  &ui, Message::kListModeSaved);
    EXPECT_EQ(tr.next, 2);
    EXPECT_STR_EQ(tr.nextTitle, "Day Two Panel");
    EXPECT_EQ(tr.trackFilter, 1);
    EXPECT_EQ(tr.dayTalkCount, 1);

    // Day 1 + track 1: saved talk 0 is day 1 but Ethics, so nothing admits under both axes.
    // The snapshot states the count (2 saved) and both filters, so Home can name them.
    Snapshot empty;
    buildSnapshot(s, 1500, Message::kAllRooms, false, false, 1, empty, 1, 1, &ui,
                  Message::kListModeSaved);
    EXPECT_EQ(empty.current, -1);
    EXPECT_EQ(empty.next, -1);
    EXPECT_TRUE((empty.flags & Message::FLAG_NOTHING_NOW) != 0);
    EXPECT_EQ(empty.dayTalkCount, 0);
    EXPECT_EQ(empty.savedCount, 2);
    EXPECT_EQ(empty.dayFilter, 1);
    EXPECT_EQ(empty.trackFilter, 1);
}

// ------------------------------------------------- Hide past: default on, filter off

TEST(listpage, hide_past_hides_ended_talks_by_default_and_off_shows_them) {
    Schedule s = load();
    UiSettings on;                       // the default
    EXPECT_TRUE(on.hidePast());
    ListPage visible;
    buildListPage(s, on, fahrplan::Message::kAllRooms,
                  fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, visible, 6000);
    // A ended at 5600 and B at 4300; C has just started and D is ahead.
    EXPECT_EQ(visible.total, 2);
    EXPECT_EQ(visible.count, 2);
    EXPECT_STR_EQ(visible.items[0].title, "After The Break");
    EXPECT_STR_EQ(visible.items[1].title, "Closing");

    UiSettings off = on;
    off.setHidePast(false);
    ListPage whole;
    buildListPage(s, off, fahrplan::Message::kAllRooms,
                  fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, whole, 6000);
    EXPECT_EQ(whole.total, 4);
    EXPECT_EQ(whole.count, 2);
    EXPECT_STR_EQ(whole.items[0].title, "Opening Keynote");
}

TEST(listpage, hide_past_is_exclusive_at_a_talks_end_and_keeps_the_one_running) {
    Schedule s = load();
    UiSettings ui;                       // on
    // At exactly A's end (5600) it is past; B ended too; C is not yet on. The filter
    // counts what is still on/upcoming, so nothing is visible yet.
    ListPage atEnd;
    buildListPage(s, ui, fahrplan::Message::kAllRooms,
                  fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, atEnd, 5600);
    EXPECT_EQ(atEnd.total, 2);           // C (6000) and D (8000) remain
    EXPECT_STR_EQ(atEnd.items[0].title, "After The Break");
    // At 5599 A is still running and stays first.
    ListPage running;
    buildListPage(s, ui, fahrplan::Message::kAllRooms,
                  fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeAll, 0, 1, running, 5599);
    EXPECT_EQ(running.total, 3);
    EXPECT_STR_EQ(running.items[0].title, "Opening Keynote");
}

TEST(listpage, hide_past_keeps_row_positions_and_details_in_the_same_sequence) {
    Schedule s = load();
    UiSettings ui;                       // on
    fahrplan::Message::Detail d;
    EXPECT_TRUE(buildDetail(s, ui, fahrplan::Message::kAllRooms,
                            fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, d, 6000));
    EXPECT_STR_EQ(d.title, "After The Break");
    EXPECT_EQ(talkIndexAt(s, ui, fahrplan::Message::kAllRooms,
                          fahrplan::Message::kAllTracks,
                          fahrplan::Message::kListModeAll, 0, 6000), 2);
    EXPECT_EQ(filteredIndexOf(s, ui, fahrplan::Message::kAllRooms,
                              fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeAll, 0, 6000), -1);
    EXPECT_EQ(filteredIndexOf(s, ui, fahrplan::Message::kAllRooms,
                              fahrplan::Message::kAllTracks,
                              fahrplan::Message::kListModeAll, 2, 6000), 0);

    // With the preference off the same row and detail point at A again.
    UiSettings off = ui;
    off.setHidePast(false);
    fahrplan::Message::Detail whole;
    EXPECT_TRUE(buildDetail(s, off, fahrplan::Message::kAllRooms,
                            fahrplan::Message::kAllTracks,
                            fahrplan::Message::kListModeAll, 0, 1, whole, 6000));
    EXPECT_STR_EQ(whole.title, "Opening Keynote");
    EXPECT_EQ(talkIndexAt(s, off, fahrplan::Message::kAllRooms,
                          fahrplan::Message::kAllTracks,
                          fahrplan::Message::kListModeAll, 0, 6000), 0);
}

TEST(snapshot, hide_past_state_and_past_count_travel_to_the_gui) {
    Schedule s = load();
    UiSettings notYet;
    notYet.setSaved(s.talk(0).guid, true);
    fahrplan::Message::Snapshot open;
    buildSnapshot(s, 6000, fahrplan::Message::kAllRooms, false, false, 1, open,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &notYet, fahrplan::Message::kListModeAll);
    EXPECT_EQ(open.hidePast, 1);
    EXPECT_EQ(open.pastListCount, 2);    // A and B ended, and are hidden
    EXPECT_EQ(open.dayTalkCount, 4);     // the empty-state denominator still sees all four

    UiSettings off;
    off.setHidePast(false);
    fahrplan::Message::Snapshot shown;
    buildSnapshot(s, 6000, fahrplan::Message::kAllRooms, false, false, 1, shown,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &off, fahrplan::Message::kListModeAll);
    EXPECT_EQ(shown.hidePast, 0);
    EXPECT_EQ(shown.pastListCount, 0);
    EXPECT_EQ(shown.dayTalkCount, 4);
}

TEST(saved, past_saved_talks_are_counted_when_hide_past_empties_the_list) {
    Schedule s = load();
    UiSettings ui;
    ui.setSaved(s.talk(1).guid, true);
    fahrplan::Message::Snapshot snap;
    buildSnapshot(s, 10000, fahrplan::Message::kAllRooms, false, false, 1, snap,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &ui, fahrplan::Message::kListModeSaved);
    EXPECT_EQ(snap.savedCount, 1);
    EXPECT_EQ(snap.pastListCount, 1);
    EXPECT_EQ(snap.dayTalkCount, 1);
    fahrplan::Message::ListPage page;
    buildListPage(s, ui, fahrplan::Message::kAllRooms,
                  fahrplan::Message::kAllTracks,
                  fahrplan::Message::kListModeSaved, 0, 1, page, 10000);
    EXPECT_EQ(page.total, 0);
    EXPECT_EQ(page.savedTotal, 1);
}

// ------------------------------------------------- Home's DOWN: a manual step along the walk
//
// After the congress has started, Home's DOWN advances the hero to the next running talk
// without waiting for the ten-second slot. In the snapshot that is `current` (and its title,
// room, day, progress) moving to the next talk of the same file-order ring the automatic walk
// walks; `next` - the "then ..." line - is not the skip's business, and neither is the day
// filter. Before the start, in a gap, or after the window there is nothing running to step
// to, so every offset leaves the snapshot exactly as the automatic walk has it.

TEST(snapshot, a_manual_skip_moves_the_current_talk_and_leaves_the_rest_alone) {
    Schedule s = load();

    Snapshot base;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, base,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 0);
    EXPECT_EQ(base.current, 0);          // A, slot 0 at 3000
    EXPECT_EQ(base.runningNow, 2);
    EXPECT_STR_EQ(base.currentTitle, "Opening Keynote");

    Snapshot next;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 2, next,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(next.current, 1);          // B, the next talk running now in file order
    EXPECT_STR_EQ(next.currentTitle, "Parallel Track");
    EXPECT_STR_EQ(next.currentRoom, "Saal 2");
    EXPECT_EQ(next.currentDay, base.currentDay);
    EXPECT_EQ(next.runningNow, 2);
    EXPECT_EQ(next.next, base.next);     // the then-line did not move
    EXPECT_EQ(next.dayFilter, fahrplan::Message::kAllDays);  // and neither did the day filter
    EXPECT_EQ(next.progressPct, 27);     // B: 500 of 1800 seconds

    Snapshot wrapped;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 3, wrapped,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 2);
    EXPECT_EQ(wrapped.current, 0);       // two running talks, so the second press wraps to A
    EXPECT_STR_EQ(wrapped.currentTitle, "Opening Keynote");
}

TEST(snapshot, a_manual_skip_respects_the_room_track_and_day_filters) {
    Schedule s = load();
    // Room 0 at 3000 admits only A, so a skip has nowhere to go.
    Snapshot room0;
    buildSnapshot(s, 3000, 0, false, false, 1, room0,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(room0.runningNow, 1);
    EXPECT_EQ(room0.current, 0);
    // Room 1 admits only B: still one candidate, so the skip leaves it on B.
    Snapshot room1;
    buildSnapshot(s, 3000, 1, false, false, 1, room1,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(room1.runningNow, 1);
    EXPECT_EQ(room1.current, 1);
    // Both kDoc talks are track 0, so track 0 keeps the two-talk ring the skip moves on...
    Snapshot track0;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, track0,
                  0, fahrplan::Message::kAllDays, nullptr,
                  fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(track0.runningNow, 2);
    EXPECT_EQ(track0.current, 1);
    // ...and track 1 admits neither talk running now.
    Snapshot track1;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, track1,
                  1, fahrplan::Message::kAllDays, nullptr,
                  fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(track1.runningNow, 0);
    EXPECT_EQ(track1.current, -1);
    // kDoc carries no DAY records (every talk is day 0), so day 1 admits no talk: the skip
    // cannot invent a candidate the day filter excludes, and the day it reports is the one
    // the snapshot was built for.
    Snapshot day1;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, day1,
                  fahrplan::Message::kAllTracks, 1, nullptr,
                  fahrplan::Message::kListModeAll, 1);
    EXPECT_EQ(day1.runningNow, 0);
    EXPECT_EQ(day1.current, -1);
    EXPECT_EQ(day1.dayFilter, 1);
}

TEST(snapshot, a_manual_skip_walks_the_saved_set_once_asked) {
    Schedule s = load();
    UiSettings ui = savedTalks({0, 1});   // A and B running now, both saved

    // No press: saved only keeps its freshest saved talk (B, started 2500) and the clock does
    // not walk it.
    Snapshot base;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, base,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &ui, fahrplan::Message::kListModeSaved, 0);
    EXPECT_EQ(base.current, 1);
    EXPECT_EQ(base.runningNow, 2);
    EXPECT_EQ(base.listMode, fahrplan::Message::kListModeSaved);

    // One press steps to the other saved talk running now; a second wraps back to B.
    Snapshot skip1;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, skip1,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &ui, fahrplan::Message::kListModeSaved, 1);
    EXPECT_EQ(skip1.current, 0);
    EXPECT_STR_EQ(skip1.currentTitle, "Opening Keynote");
    Snapshot skip2;
    buildSnapshot(s, 3000, fahrplan::Message::kAllRooms, false, false, 1, skip2,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  &ui, fahrplan::Message::kListModeSaved, 2);
    EXPECT_EQ(skip2.current, 1);
    EXPECT_STR_EQ(skip2.currentTitle, "Parallel Track");
}

TEST(snapshot, a_manual_skip_before_the_start_in_a_gap_or_when_done_changes_nothing) {
    Schedule s = load();
    // Before the conference: nothing runs; the hero is still the first upcoming talk and the
    // snapshot still says the congress has not started (so Home keeps the day-step hint).
    Snapshot before;
    buildSnapshot(s, 500, fahrplan::Message::kAllRooms, false, false, 1, before,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 2);
    EXPECT_TRUE((before.flags & fahrplan::Message::FLAG_BEFORE_CONF) != 0);
    EXPECT_EQ(before.current, -1);
    EXPECT_EQ(before.next, 0);
    EXPECT_STR_EQ(before.nextTitle, "Opening Keynote");

    // A gap: nothing runs, and the next upcoming talk is already the hero.
    Snapshot gap;
    buildSnapshot(s, 5900, fahrplan::Message::kAllRooms, false, false, 1, gap,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 2);
    EXPECT_EQ(gap.current, -1);
    EXPECT_EQ(gap.next, 2);
    EXPECT_STR_EQ(gap.nextTitle, "After The Break");

    // After the window: no current and no next, for any offset.
    Snapshot over;
    buildSnapshot(s, 10001, fahrplan::Message::kAllRooms, false, false, 1, over,
                  fahrplan::Message::kAllTracks, fahrplan::Message::kAllDays,
                  nullptr, fahrplan::Message::kListModeAll, 2);
    EXPECT_TRUE((over.flags & fahrplan::Message::FLAG_CONF_OVER) != 0);
    EXPECT_EQ(over.current, -1);
    EXPECT_EQ(over.next, -1);
}
