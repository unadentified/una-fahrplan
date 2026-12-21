// The abstract reader's line breaking and paging.
//
// The rules matter because the watch has no way to reflow prose: the line breaks are
// decided once, in wrapProse(), and written to the screen as fixed lines. The synthetic
// cases pin the rules (greedy fill, hyphen break before hard break, hard break only for
// an over-wide word, per-slot widths, a bounded output buffer); the corpus case walks
// every baked abstract with the Detail screen's own slot widths and proves the rules
// hold on the real programme - including the 555-byte talk that used to take ten pages.

#include "ProseWrap.hpp"
#include "AbstractStore.hpp"
#include "TestHarness.hpp"

#include <cstdio>
#include <cstring>
#include <string>

extern "C" {
extern const unsigned int fahrplan_abstract_count;
}

namespace {

// hack_regular_16: adv_w 154 in 16ths, rounded per glyph by LVGL as (154 + 8) >> 4 = 10 px.
// Every glyph, including the space, advances 10 px, so this is the real watch measure.
int32_t mono10(void*, const char* text)
{
    return text == nullptr ? 0 : static_cast<int32_t>(std::strlen(text)) * 10;
}

// Real Detail-screen reading slots: circle chord at y=73,94,115,136,157,178 px with a
// 2 px margin each side inside the Ø216 content circle. Kept equal to the constants in
// DetailScreen.cpp; the corpus test below proves the wrapped lines fit them on display.
const int32_t kSlotsPx[6] = {190, 204, 210, 200, 180, 146};
const int kSlotsChars[6] = {19, 20, 21, 20, 18, 14};

std::string wrapTo(const char* text, const int32_t* widths, unsigned perPage,
                   fahrplan::ProseWrapStats* stats, bool* ok)
{
    char out[4096];
    fahrplan::ProseWrapStats local{};
    if (stats == nullptr) {
        stats = &local;
    }
    *ok = fahrplan::wrapProse(text, widths, perPage, &mono10, nullptr,
                              out, sizeof out, stats);
    return std::string(out);
}

// The wrap output joins lines with '\n' and drops the space a line break replaced,
// so two lines alone cannot tell "wordA wordB" (a break between words) from
// "wordAwordB" (a break inside a word). Matching the wrapped lines back against the
// whitespace-normalised SOURCE can: after a line ends, either the source has a space
// there (word break), the line ended with a hyphen (a legal hyphen break), or a word
// is genuinely wider than the slot the line was laid out in (the one allowed hard break).
std::string normaliseWhitespace(const char* text)
{
    std::string out;
    bool space = false;
    for (const char* p = text; *p != '\0'; ++p) {
        const char c = *p;
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') {
            if (!out.empty()) {
                space = true;
            }
            continue;
        }
        if (space) {
            out.push_back(' ');
            space = false;
        }
        out.push_back(c);
    }
    return out;
}

bool breaksFallBetweenWords(const char* source, const std::string& wrapped,
                            const int32_t* slots, unsigned perPage)
{
    const std::string norm = normaliseWhitespace(source);
    std::size_t cursor = 0;
    std::size_t at = 0;
    unsigned lineIndex = 0;
    while (true) {
        const std::size_t nl = wrapped.find('\n', at);
        const std::size_t len = (nl == std::string::npos ? wrapped.size() : nl) - at;
        if (len != 0u) {
            if (cursor < norm.size() && norm[cursor] == ' ' && cursor != 0u) {
                ++cursor;                       // the space this line break replaced
            }
            if (norm.compare(cursor, len, wrapped, at, len) != 0) {
                return false;                   // wrapped text does not match the source
            }
            cursor += len;
            if (nl != std::string::npos && cursor < norm.size() && norm[cursor] != ' ') {
                const bool hyphenBreak = (wrapped[at + len - 1u] == '-');
                if (!hyphenBreak) {
                    std::size_t ws = cursor;
                    while (ws > 0u && norm[ws - 1u] != ' ') {
                        --ws;
                    }
                    std::size_t we = cursor;
                    while (we < norm.size() && norm[we] != ' ') {
                        ++we;
                    }
                    const int32_t wordPx = static_cast<int32_t>(we - ws) * 10;
                    if (wordPx <= slots[lineIndex % perPage]) {
                        return false;           // a normal word was split mid-word
                    }
                }
            }
        }
        ++lineIndex;
        if (nl == std::string::npos) {
            break;
        }
        at = nl + 1u;
    }
    return cursor == norm.size();
}

}  // namespace

TEST(prosewrap, fills_greedily_between_words) {
    const int32_t w[3] = {100, 100, 100};   // 10 characters
    fahrplan::ProseWrapStats st{};
    bool ok = false;
    const std::string out = wrapTo("aaaa bbbb cccc dddd", w, 3, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_STR_EQ(out.c_str(), "aaaa bbbb\ncccc dddd");
    EXPECT_EQ(st.lines, 2u);
    EXPECT_EQ(st.pages, 1u);
}

TEST(prosewrap, prefers_a_hyphen_break_inside_a_word) {
    const int32_t w[2] = {130, 130};        // 13 characters
    fahrplan::ProseWrapStats st{};
    bool ok = false;
    const std::string out = wrapTo("die Software-Entwickelnden auf", w, 2, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_STR_EQ(out.c_str(), "die Software-\nEntwickelnden\nauf");
    EXPECT_EQ(st.lines, 3u);
}

TEST(prosewrap, hard_breaks_only_a_word_wider_than_the_slot) {
    const int32_t w[2] = {100, 100};        // 10 characters
    fahrplan::ProseWrapStats st{};
    bool ok = false;
    const std::string out = wrapTo("Personaleinsparungsphantasien", w, 2, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_EQ(st.lines, 3u);                // 30 chars -> 10 + 10 + 10
    std::string joined;
    for (char c : out) {
        if (c != '\n') joined.push_back(c);
    }
    EXPECT_STR_EQ(joined.c_str(), "Personaleinsparungsphantasien");

    const int32_t wide[1] = {140};          // 14 characters: "Werkzeugkasten" fits whole
    const std::string fits = wrapTo("Werkzeugkasten", wide, 1, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_STR_EQ(fits.c_str(), "Werkzeugkasten");
    EXPECT_EQ(st.lines, 1u);
}

TEST(prosewrap, each_line_uses_its_own_slot_width) {
    const int32_t w[2] = {30, 100};         // 3 then 10 characters
    fahrplan::ProseWrapStats st{};
    bool ok = false;
    const std::string out = wrapTo("aa bb ccc", w, 2, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_STR_EQ(out.c_str(), "aa\nbb ccc");
    EXPECT_EQ(st.lines, 2u);
}

TEST(prosewrap, newline_is_a_paragraph_break) {
    const int32_t w[2] = {100, 100};
    fahrplan::ProseWrapStats st{};
    bool ok = false;
    const std::string out = wrapTo("one two\n\nthree", w, 2, &st, &ok);
    EXPECT_TRUE(ok);
    EXPECT_STR_EQ(out.c_str(), "one two\n\nthree");
    EXPECT_EQ(st.lines, 3u);
}

TEST(prosewrap, refuses_an_output_buffer_that_cannot_hold_the_text) {
    const int32_t w[1] = {100};
    char out[5] = "xxxx";
    fahrplan::ProseWrapStats st{};
    const bool ok = fahrplan::wrapProse("aaaa bbbb cccc", w, 1, &mono10, nullptr,
                                        out, sizeof out, &st);
    EXPECT_TRUE(!ok);
    EXPECT_EQ(out[0], '\0');
    EXPECT_EQ(st.lines, 0u);
}

TEST(prosewrap, pages_never_end_with_a_single_orphan_line) {
    // 13 lines at 6 a page would be 6 + 6 + 1; the balancing rule makes it 6 + 5 + 2.
    EXPECT_EQ(fahrplan::prosePageCount(13, 6), 3u);
    EXPECT_EQ(fahrplan::prosePageStartLine(0, 13, 6), 0u);
    EXPECT_EQ(fahrplan::prosePageLineCount(0, 13, 6), 6u);
    EXPECT_EQ(fahrplan::prosePageStartLine(1, 13, 6), 6u);
    EXPECT_EQ(fahrplan::prosePageLineCount(1, 13, 6), 5u);
    EXPECT_EQ(fahrplan::prosePageStartLine(2, 13, 6), 11u);
    EXPECT_EQ(fahrplan::prosePageLineCount(2, 13, 6), 2u);

    // A fuller last page is left alone: 12 lines -> 6 + 6, 7 lines -> 5 + 2.
    EXPECT_EQ(fahrplan::prosePageStartLine(1, 12, 6), 6u);
    EXPECT_EQ(fahrplan::prosePageLineCount(1, 12, 6), 6u);
    EXPECT_EQ(fahrplan::prosePageStartLine(0, 7, 6), 0u);
    EXPECT_EQ(fahrplan::prosePageLineCount(0, 7, 6), 5u);
    EXPECT_EQ(fahrplan::prosePageStartLine(1, 7, 6), 5u);
    EXPECT_EQ(fahrplan::prosePageLineCount(1, 7, 6), 2u);

    // 36 lines (the 555-byte talk) is six full pages, untouched.
    EXPECT_EQ(fahrplan::prosePageCount(36, 6), 6u);
    EXPECT_EQ(fahrplan::prosePageLineCount(5, 36, 6), 6u);
}

TEST(prosewrap, talk_with_the_555_byte_abstract_fits_six_pages_without_midword_breaks) {
    fahrplan::AbstractStore store;
    const auto t = store.text(2);
    EXPECT_EQ(int(t.status), int(fahrplan::AbstractStore::Status::Ok));
    EXPECT_EQ(t.size, static_cast<std::size_t>(555));

    char out[4096];
    fahrplan::ProseWrapStats st{};
    const bool ok = fahrplan::wrapProse(t.data, kSlotsPx, 6, &mono10, nullptr,
                                        out, sizeof out, &st);
    EXPECT_TRUE(ok);
    EXPECT_TRUE(st.lines > 0u);
    EXPECT_TRUE(st.pages <= 6u);
    EXPECT_EQ(st.pages, 6u);

    // Every break in the body falls at a space or after an existing hyphen, except
    // where a single word is wider than the slot it was on: this abstract has two such
    // compounds ("Personaleinsparungsphantasien", "Betriebsverfassungsgesetz"), both
    // wider than the widest 210 px slot, so those hard breaks are allowed and the rest
    // must not split a word.
    EXPECT_EQ(st.hardBreaks, 2u);
    EXPECT_TRUE(breaksFallBetweenWords(t.data, out, kSlotsPx, 6));
}

TEST(prosewrap, every_baked_abstract_wraps_cleanly_and_fits_its_rendered_slot) {
    fahrplan::AbstractStore store;
    unsigned checked = 0;
    for (unsigned i = 0; i < fahrplan_abstract_count; ++i) {
        const auto t = store.text(static_cast<unsigned short>(i));
        if (t.status != fahrplan::AbstractStore::Status::Ok) {
            continue;                       // no text in the feed for this talk
        }
        char out[4096];
        fahrplan::ProseWrapStats st{};
        const bool ok = fahrplan::wrapProse(t.data, kSlotsPx, 6, &mono10, nullptr,
                                            out, sizeof out, &st);
        EXPECT_TRUE(ok);
        EXPECT_TRUE(st.lines > 0u);
        EXPECT_EQ(st.pages, fahrplan::prosePageCount(st.lines, 6));

        // Split once into line views, then check the balanced page walk.
        const char* starts[512];
        unsigned len[512];
        unsigned n = 0;
        const char* p = out;
        while (*p != '\0' && n < 512) {
            const char* e = p;
            while (*e != '\0' && *e != '\n') ++e;
            starts[n] = p;
            len[n] = static_cast<unsigned>(e - p);
            ++n;
            p = (*e == '\n') ? e + 1 : e;
        }
        EXPECT_EQ(n, st.lines);

        // Line widths must fit the slot they were wrapped into.
        for (unsigned li = 0; li < n; ++li) {
            EXPECT_TRUE(static_cast<int32_t>(len[li]) * 10 <= kSlotsPx[li % 6]);
        }

        // No mid-word break unless the word is genuinely wider than the slot it was on.
        EXPECT_TRUE(breaksFallBetweenWords(t.data, out, kSlotsPx, 6));

        // In the balanced page layout every line, as rendered, fits its displayed slot.
        const unsigned pages = st.pages;
        for (unsigned page = 0; page < pages; ++page) {
            const unsigned start = fahrplan::prosePageStartLine(page, n, 6);
            const unsigned count = fahrplan::prosePageLineCount(page, n, 6);
            EXPECT_TRUE(start + count <= n);
            for (unsigned s = 0; s < count; ++s) {
                EXPECT_TRUE(static_cast<int32_t>(len[start + s]) * 10 <= kSlotsPx[s]);
            }
        }
        ++checked;
    }
    EXPECT_TRUE(checked > 150u);
}
