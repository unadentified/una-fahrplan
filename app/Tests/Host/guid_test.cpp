// The identity type. Everything about a saved talk is keyed off this, so the cases that
// matter are the ones that would make two different talks compare equal - or one talk
// compare unequal to itself.

#include "Guid.hpp"
#include "TestHarness.hpp"

#include <cstring>

using fahrplan::Guid;
using fahrplan::kGuidText;
using fahrplan::parseGuid;
using fahrplan::formatGuid;

namespace {

// One identity, written every way a feed or a hand-edit might write it.
const char* const kCanonical = "9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e";

const char* const kRendering[] = {
    "9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e",              // packed, lower case
    "9F1B3C2D4E5A6B7C8D9E0F1A2B3C4D5E",              // packed, upper case
    "9f1b3c2d-4e5a-6b7c-8d9e-0f1a2b3c4d5e",          // canonical
    "9F1B3C2D-4E5A-6B7C-8D9E-0F1A2B3C4D5E",          // canonical, upper
    "{9f1b3c2d-4e5a-6b7c-8d9e-0f1a2b3c4d5e}",        // Microsoft
    "urn:uuid:9f1b3c2d-4e5a-6b7c-8d9e-0f1a2b3c4d5e",// RFC 4122
    "  9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e  ",          // padded with whitespace
};

}  // namespace

TEST(guid, every_standard_rendering_is_the_same_identity) {
    Guid first;
    EXPECT_TRUE(parseGuid(kRendering[0], first));
    for (std::size_t i = 1; i < sizeof kRendering / sizeof kRendering[0]; ++i) {
        Guid other;
        EXPECT_TRUE(parseGuid(kRendering[i], other));
        // The whole point: how it was written cannot change what it is.
        EXPECT_TRUE(first == other);
    }
}

TEST(guid, format_is_canonical_and_round_trips) {
    Guid g;
    EXPECT_TRUE(parseGuid(kRendering[5], g));
    char text[kGuidText + 1];
    formatGuid(g, text);
    EXPECT_STR_EQ(text, kCanonical);  // lower case, no dashes, no prefix
    Guid again;
    EXPECT_TRUE(parseGuid(text, again));
    EXPECT_TRUE(again == g);
}

TEST(guid, a_short_string_is_refused_not_padded) {
    // Zero-padding would invent bits, and then two different short strings would name the
    // same talk. Refusing is the only answer that cannot merge two identities.
    Guid g;
    EXPECT_TRUE(!parseGuid("9f1b", g));
    EXPECT_TRUE(!parseGuid("9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5", g));  // one nibble short
    EXPECT_TRUE(!parseGuid("", g));
}

TEST(guid, anything_non_hex_is_refused) {
    Guid g;
    EXPECT_TRUE(!parseGuid("9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5g", g));  // 'g'
    EXPECT_TRUE(!parseGuid("9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5 ", g));  // space inside
    EXPECT_TRUE(!parseGuid("not-a-guid-at-all", g));
    EXPECT_TRUE(!parseGuid(nullptr, g));
}

TEST(guid, too_long_is_refused_rather_than_truncated) {
    // Truncating is how two identities become one. A longer string is not this guid plus
    // something, it is not this guid.
    Guid g;
    EXPECT_TRUE(!parseGuid("9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e00", g));
}

TEST(guid, punctuation_is_ignored_wherever_it_appears) {
    // Dashes and braces are spelling, not identity, so the parser ignores them rather than
    // treating a brace pair as a wrapper. The alternative rule - `{x}` parses, `{x` does
    // not - fails in the worse direction: a value a feed wrote slightly oddly would lose
    // the talk its identity and make it unsavable, whereas ignoring punctuation cannot
    // invent an identity.
    Guid want, got;
    EXPECT_TRUE(parseGuid(kCanonical, want));
    EXPECT_TRUE(parseGuid("{9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e", got));   // unterminated
    EXPECT_TRUE(got == want);
    EXPECT_TRUE(parseGuid("9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e}", got));   // stray close
    EXPECT_TRUE(got == want);
    EXPECT_TRUE(parseGuid("{9f1b-3c2d-4e5a-6b7c-8d9e-0f1a2b3c4d5e}", got));
    EXPECT_TRUE(got == want);
}

TEST(guid, null_is_its_own_state) {
    Guid g;
    EXPECT_TRUE(g.isNull());  // default-constructed
    EXPECT_TRUE(parseGuid(kCanonical, g));
    EXPECT_TRUE(!g.isNull());
    // And an all-zero string is a valid parse that is still null: the two questions are
    // different, which is why isNull() is separate from "did it parse".
    Guid zero;
    EXPECT_TRUE(parseGuid("00000000000000000000000000000000", zero));
    EXPECT_TRUE(zero.isNull());
}

TEST(guid, different_identities_are_not_equal) {
    Guid a, b;
    EXPECT_TRUE(parseGuid(kCanonical, a));
    EXPECT_TRUE(parseGuid("00000000000000000000000000000001", b));
    EXPECT_TRUE(a != b);
}
