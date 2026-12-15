// The Detail shows the WHOLE title - for every talk in the committed programme, not just the
// one that happened to be on screen when it was fixed.
//
// The failure this guards is the one the card was written for: kDetailTitleChars was 92 and
// the parser folded at 92, so a 132-character title arrived already cut, and the cut looked
// like the end of the title. This walks the baked programme, builds a Detail through the REAL
// builder for every talk, and asserts the message carries every character the schedule holds.
//
// It reads Generated/ScheduleData.c, i.e. the programme that ships. Re-baking that file is the
// next card's job; this test is what will tell that card if the new feed carries a title the
// message cannot hold.

#include <cstring>

#include "Messages.hpp"
#include "Schedule.hpp"
#include "SnapshotBuilder.hpp"
#include "TestHarness.hpp"
#include "UiSettings.hpp"

// The baked programme, as the service sees it (see ScheduleStore.cpp).
extern const char fahrplan_schedule_baked[];
extern const unsigned int fahrplan_schedule_baked_len;

using namespace fahrplan;

namespace {

// Parsed once: the programme is ~48 KB of text and every test in this file wants it.
const Schedule& baked()
{
    static Schedule s;
    static const bool loaded = s.parse(fahrplan_schedule_baked, fahrplan_schedule_baked_len);
    if (!loaded) {
        std::fprintf(stderr, "    the baked programme did not parse\n");
    }
    return s;
}

}  // namespace

TEST(detailtitle, the_message_has_the_room_the_card_asked_for) {
    // 144 was the card's floor: the longest title in the programme (132) plus margin for a
    // late revision. Pinned here so a future shrink has to argue with a failing test.
    EXPECT_TRUE(Message::kDetailTitleChars >= 144);
    // And the PARSER must not fold first: a schedule field smaller than the message field
    // would cut the title before the Detail ever saw it - which is exactly what 92/92 did.
    EXPECT_TRUE(kTitleMax >= Message::kDetailTitleChars);
}

TEST(detailtitle, the_message_still_fits_the_pool) {
    // The header's static_assert is the real gate; this names the number in a test so a
    // reader of the test output sees what the arithmetic bought.
    EXPECT_TRUE(sizeof(Message::Detail) <= 216);
}

TEST(detailtitle, every_talk_in_the_committed_programme_reaches_the_detail_whole) {
    const Schedule& s = baked();
    EXPECT_TRUE(s.talkCount() > 150);          // the programme, not an empty parse

    UiSettings ui;                             // no saves: the "all talks" sequence
    Message::Detail d;
    int truncated = 0;
    int longest   = 0;
    int overOldCap = 0;

    for (int i = 0; i < s.talkCount(); ++i) {
        // buildDetail indexes the FILTERED sequence; with no filters that is the schedule, so
        // index i is talk i and the two titles can be compared directly.
        EXPECT_TRUE(buildDetail(s, ui, Message::kAllRooms, Message::kAllTracks,
                                Message::kListModeAll, static_cast<uint16_t>(i), 1, d));

        const std::size_t want = std::strlen(s.talk(i).title);
        const std::size_t got  = std::strlen(d.title);
        if (got < want) {
            ++truncated;
            std::fprintf(stderr, "    talk %d cut: %zu of %zu characters\n", i, got, want);
        }
        if (static_cast<int>(want) > longest) {
            longest = static_cast<int>(want);
        }
        if (want > 92) {
            ++overOldCap;                      // the population that used to be cut
        }
    }

    // The whole point: no title is shortened on the way to the screen that shows it in full.
    EXPECT_EQ(truncated, 0);
    // And the data still exercises the case: there ARE titles past the old 92-character cap,
    // so a regression to 92 would fail here rather than pass on a quiet programme.
    EXPECT_TRUE(overOldCap > 0);
    EXPECT_TRUE(longest > 92);
    EXPECT_TRUE(longest < Message::kDetailTitleChars);
}

TEST(detailtitle, a_reused_message_does_not_answer_with_the_previous_talks_title) {
    // The service reuses one message object per push; a field that is not cleared would show
    // the last talk's title for a talk whose title is shorter.
    const Schedule& s = baked();
    UiSettings ui;
    Message::Detail d;

    int longest = 0;
    for (int i = 0; i < s.talkCount(); ++i) {
        if (static_cast<int>(std::strlen(s.talk(i).title)) > longest) {
            longest = i;
        }
    }
    EXPECT_TRUE(buildDetail(s, ui, Message::kAllRooms, Message::kAllTracks,
                            Message::kListModeAll, static_cast<uint16_t>(longest), 1, d));
    EXPECT_TRUE(buildDetail(s, ui, Message::kAllRooms, Message::kAllTracks,
                            Message::kListModeAll, 0, 2, d));
    EXPECT_STR_EQ(d.title, s.talk(0).title);
}
