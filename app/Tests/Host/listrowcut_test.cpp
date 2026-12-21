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

// --- the saved mark on a row whose title needs the third line -------------------------
//
// A three-line title has no room for the tip line beneath it (the wheel puts the tip where
// the third line already sits, so ListScreen drops the tip). The saved mark used to be
// dropped with it, and a saved talk with a long title read as unsaved on the list. The mark
// rides in the title instead, and pays for itself out of the last line's budget.

TEST(listrowcut, a_saved_three_line_title_carries_the_mark_inside_the_row_budget) {
    const char* longTitle =
        "KI-Bullshit im Beruf - und was man als Betriebsrat dagegen tun kann";
    char plain[128];
    const std::size_t plainLines =
        wrapCursorRowTitle(plain, sizeof plain, longTitle, kCursorChars, false);
    EXPECT_EQ(static_cast<int>(plainLines), kCursorLines);
    EXPECT_TRUE(std::strstr(plain, "saved") == nullptr);

    char saved[128];
    const std::size_t savedLines =
        wrapCursorRowTitle(saved, sizeof saved, longTitle, kCursorChars, true);
    EXPECT_EQ(static_cast<int>(savedLines), kCursorLines);
    const std::size_t n = std::strlen(saved);
    EXPECT_TRUE(n > 6);
    EXPECT_STR_EQ(saved + n - 6, " saved");

    // Every line still fits the glass: the suffix did not grow the row.
    const char* p = saved;
    while (*p != '\0') {
        const char* nl = std::strchr(p, '\n');
        const std::size_t lineLen = (nl != nullptr) ? static_cast<std::size_t>(nl - p)
                                                    : std::strlen(p);
        EXPECT_TRUE(lineLen <= kCursorChars);
        if (nl == nullptr) {
            break;
        }
        p = nl + 1;
    }
}

TEST(listrowcut, a_two_line_title_keeps_its_mark_in_the_tip_not_the_title) {
    // Only a three-line title loses its tip. A short title still carries " - saved" in the
    // tip, so the title must come back untouched or the mark would print twice.
    char out[128];
    const std::size_t lines =
        wrapCursorRowTitle(out, sizeof out, "Notes from AI Hell", kCursorChars, true);
    EXPECT_EQ(static_cast<int>(lines), 1);
    EXPECT_STR_EQ(out, "Notes from AI Hell");
}

TEST(listrowcut, a_saved_three_line_title_that_fits_keeps_every_word_and_the_mark) {
    // 21 + 21 + 11 characters: three lines, no cut. With the suffix taking 6 characters out
    // of the last line's 21, the 11-character ending still fits whole - nothing is dropped
    // to make room for the mark.
    const char* fits = "aaaaaaaaaaaaaaaaaaaaa bbbbbbbbbbbbbbbbbbbbb ccccccccccc";
    char out[128];
    const std::size_t lines = wrapCursorRowTitle(out, sizeof out, fits, kCursorChars, true);
    EXPECT_EQ(static_cast<int>(lines), 3);
    EXPECT_STR_EQ(out,
                  "aaaaaaaaaaaaaaaaaaaaa\nbbbbbbbbbbbbbbbbbbbbb\nccccccccccc saved");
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
