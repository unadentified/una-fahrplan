// The title normalisation that makes a Halfnarp save matchable. The property that
// matters is STABILITY: the same talk written with different case, accents or punctuation
// must key the same, or a save silently stops matching its talk.

#include "SavedTitle.hpp"
#include "TestHarness.hpp"

using namespace fahrplan;

namespace {

// Normalise into a caller-owned buffer. A shared static buffer would make an assertion
// that compares two keys compare a buffer with itself - a test that cannot fail.
const char* keyOf(const char* title, char* buf, int cap) {
    normaliseTitle(title, buf, cap);
    return buf;
}

int keyLen(const char* title) {
    char buf[kTitleKeyMax + 1];
    return normaliseTitle(title, buf, sizeof buf);
}

}  // namespace

TEST(savedtitle, lowercases_and_collapses_whitespace_and_punctuation) {
    char got[kTitleKeyMax + 1];
    char want[kTitleKeyMax + 1];
    keyOf("A  Talk!!", got, sizeof got);
    keyOf("a talk", want, sizeof want);
    EXPECT_STR_EQ(got, want);
    EXPECT_STR_EQ(got, "a talk");
}

TEST(savedtitle, strips_diacritics) {
    char got[kTitleKeyMax + 1];
    char want[kTitleKeyMax + 1];
    keyOf("Caf\u00e9", got, sizeof got);       // Café
    keyOf("Cafe", want, sizeof want);
    EXPECT_STR_EQ(got, want);
    EXPECT_STR_EQ(got, "cafe");
}

TEST(savedtitle, transliterates_german_the_way_the_bridge_does) {
    // The bridge folds a title for the wire with ä->ae etc. The fold here must agree, so
    // a title that reaches the app raw keys the same as one the bridge already folded.
    char got[kTitleKeyMax + 1];
    char want[kTitleKeyMax + 1];
    keyOf("\u00dcber Sicherheit", got, sizeof got);   // Über Sicherheit
    keyOf("ueber sicherheit", want, sizeof want);
    EXPECT_STR_EQ(got, want);
}

TEST(savedtitle, the_same_talk_in_two_spellings_keys_the_same) {
    char a[kTitleKeyMax + 1];
    char b[kTitleKeyMax + 1];
    keyOf("  Caf\u00e9 \u2014 A Talk! ", a, sizeof a);   // punctuation + spaces
    keyOf("cafe a talk", b, sizeof b);
    EXPECT_STR_EQ(a, b);
    EXPECT_STR_EQ(a, "cafe a talk");
}

TEST(savedtitle, keeps_digits_and_collapses_the_rest) {
    char got[kTitleKeyMax + 1];
    keyOf("Saal 1 / Saal 2", got, sizeof got);
    EXPECT_STR_EQ(got, "saal 1 saal 2");
}

TEST(savedtitle, an_empty_or_separator_only_title_keys_to_nothing) {
    EXPECT_EQ(keyLen(""), 0);
    EXPECT_EQ(keyLen("   "), 0);
    EXPECT_EQ(keyLen("!!! ???"), 0);
    EXPECT_EQ(keyLen(nullptr), 0);
}

TEST(savedtitle, an_empty_key_never_matches) {
    EXPECT_TRUE(!titleKeysEqual("", ""));
    EXPECT_TRUE(!titleKeysEqual("a", ""));
    EXPECT_TRUE(!titleKeysEqual("", "a"));
    EXPECT_TRUE(titleKeysEqual("a talk", "a talk"));
    EXPECT_TRUE(!titleKeysEqual("a talk", "b talk"));
    EXPECT_TRUE(!titleKeysEqual("a talk", "a tal"));
}

TEST(savedtitle, a_punctuation_only_difference_does_not_match_two_keys) {
    // Sanity: punctuation is a separator, so "a b" and "ab" are DIFFERENT keys - the fold
    // collapses runs, it does not delete them.
    char a[kTitleKeyMax + 1];
    char b[kTitleKeyMax + 1];
    keyOf("a-b", a, sizeof a);
    keyOf("ab", b, sizeof b);
    EXPECT_TRUE(!titleKeysEqual(a, b));
    EXPECT_STR_EQ(a, "a b");
    EXPECT_STR_EQ(b, "ab");
}

TEST(savedtitle, a_very_long_title_is_bounded) {
    char longTitle[200];
    for (int i = 0; i < 199; ++i) {
        longTitle[i] = "abc "[i % 4];
    }
    longTitle[199] = '\0';
    const int n = normaliseTitle(longTitle, (char*)nullptr, 0);   // null out: returns 0
    EXPECT_EQ(n, 0);
    char buf[kTitleKeyMax + 1];
    const int written = normaliseTitle(longTitle, buf, sizeof buf);
    EXPECT_TRUE(written <= kTitleKeyMax);
    EXPECT_TRUE(buf[written] == '\0');
}
