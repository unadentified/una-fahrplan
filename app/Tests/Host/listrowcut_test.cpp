// The list row's cut is VISIBLE. A row shows about 63 characters of a 70-character title, and
// the characters it drops used to go without a word: the row ended mid-sentence
// ("KI-Bullshit im Beruf - und was man als Betriebsrat") and read as a complete title.
//
// The rule under test is fahrplan::wrapRowTitle, the same function ListScreen draws with, on
// the same budgets: 21 characters for the cursor row's bold face, three lines.

#include <cstring>

#include "Messages.hpp"
#include "TestHarness.hpp"

using namespace fahrplan;

namespace {
constexpr std::size_t kCursorChars = 21;   // kCenterChars in ListScreen
constexpr int           kCursorLines = 3;
}  // namespace

TEST(listrowcut, a_title_that_fits_is_not_marked) {
    char out[128];
    const std::size_t lines = wrapRowTitle(out, sizeof out, "Notes from AI Hell",
                                           kCursorChars, kCursorLines);
    EXPECT_EQ(static_cast<int>(lines), 1);
    EXPECT_STR_EQ(out, "Notes from AI Hell");
}

TEST(listrowcut, a_title_that_needs_every_line_and_fits_exactly_is_not_marked) {
    // 21 + 21 + 21 is the budget; a title inside it must come back untouched, or the marker
    // would say "more" about a title the row is showing in full.
    const char* fits = "aaaaaaaaaaaaaaaaaaaaa bbbbbbbbbbbbbbbbbbbbb ccccccccccccccccccccc";
    char out[128];
    wrapRowTitle(out, sizeof out, fits, kCursorChars, kCursorLines);
    EXPECT_TRUE(std::strlen(fits) <= 3 * kCursorChars + 2);
    // The wrap is expected - three full lines - but nothing may be marked.
    EXPECT_STR_EQ(out,
                  "aaaaaaaaaaaaaaaaaaaaa\nbbbbbbbbbbbbbbbbbbbbb\nccccccccccccccccccccc");
}

TEST(listrowcut, a_title_too_long_for_the_row_ends_in_dots) {
    // The real title from the committed programme - the one the user saw cut mid-word.
    const char* longTitle =
        "KI-Bullshit im Beruf - und was man als Betriebsrat dagegen tun kann";
    char out[128];
    const std::size_t lines = wrapRowTitle(out, sizeof out, longTitle, kCursorChars,
                                           kCursorLines);
    EXPECT_EQ(static_cast<int>(lines), kCursorLines);

    const std::size_t n = std::strlen(out);
    EXPECT_TRUE(n > 3);
    EXPECT_STR_EQ(out + n - 3, "...");
    // The marker REPLACES characters instead of being appended past the budget: a marked row
    // that grew would re-wrap and push the time line out of the slot.
    EXPECT_TRUE(n <= 3 * kCursorChars + 2);
    // And the marker is on the LAST line, which is where the text stops.
    EXPECT_TRUE(std::strchr(out, '\n') != nullptr);
}

TEST(listrowcut, the_short_row_face_is_marked_too) {
    // The rows around the cursor are two lines of 24 - a different budget, the same rule.
    const char* longTitle =
        "Have you tried turning it off and on again? The rising threat of destructive "
        "embedded wiper malware against critical infrastructure.";
    char out[128];
    wrapRowTitle(out, sizeof out, longTitle, 24, 2);
    const std::size_t n = std::strlen(out);
    EXPECT_TRUE(n > 3);
    EXPECT_STR_EQ(out + n - 3, "...");
    EXPECT_TRUE(n <= 2 * 24 + 1);
}

TEST(listrowcut, the_message_field_marks_a_cut_the_same_way) {
    // One rule, two places: the field copy in the message builder and the row wrap in the GUI
    // must mark identically, or the same talk reads differently on Home and in the list.
    char field[12];
    copyTruncMarked(field, sizeof field, "a title far too long for twelve bytes");
    EXPECT_STR_EQ(field + std::strlen(field) - 3, "...");
    EXPECT_TRUE(std::strlen(field) <= sizeof field - 1);

    char untouched[32];
    copyTruncMarked(untouched, sizeof untouched, "short");
    EXPECT_STR_EQ(untouched, "short");
}
