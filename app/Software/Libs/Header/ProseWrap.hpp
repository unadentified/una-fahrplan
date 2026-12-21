/// Word wrapping for the abstract reader.
///
/// The Detail screen's text band is not a rectangle: it is a stack of line slots
/// inside the Ø216 content circle, so every line on a page has its OWN pixel width
/// (wider in the middle of the circle, narrower at the top and bottom). A fixed-width
/// LVGL WRAP label therefore threw away most of the circle and broke words whenever a
/// glyph landed on the edge; this module lays lines out greedily against the real slot
/// widths, breaking between words and after an existing hyphen in preference to a
/// hard break. A hard break is the last resort, used only when a single word is wider
/// than the slot it is on.
///
/// SDK-free on purpose: the GUI measures widths through a callback and the host test
/// uses a monospace measure, so the rules are proven without a watch or LVGL.

#pragma once

#include <cstddef>
#include <cstdint>

namespace fahrplan {

/// Pixel width of @p text in the caller's font, or 0 when ctx/text is empty.
using ProseMeasure = int32_t (*)(void* ctx, const char* text);

struct ProseWrapStats {
    unsigned lines = 0;
    unsigned pages = 1;
    /// Number of hard breaks inserted inside a word (0 means every break was at a space
    /// or an existing hyphen). Exposed for tests and for judging a new feed's text.
    unsigned hardBreaks = 0;
};

/// Number of pages for @p lines at @p perPage lines a page.
unsigned prosePageCount(unsigned lines, unsigned perPage);

/// First output line belonging to @p page (0-based).
unsigned prosePageStartLine(unsigned page, unsigned lines, unsigned perPage);

/// How many lines @p page actually shows. Normally perPage; when the text would leave
/// a single orphan line on the last page, the penultimate page carries perPage-1 and
/// the last page carries 2, so no page is a lone line - and the page count is unchanged.
unsigned prosePageLineCount(unsigned page, unsigned lines, unsigned perPage);

/// Wrap @p src into lines, each fitting the pixel width for its slot
/// (linesPerPage slots, cycling per page).
///
/// Rules:
///  - corner-case words are never split: fill the current line greedily.
///  - a word too wide for the line may break after its hyphen (keeping the hyphen).
///  - only a word wider than the whole slot is hard-broken, at the widest prefix that fits.
///  - '\n' is a hard paragraph break.
///
/// Output is written to @p out with lines joined by '\n' and a trailing NUL.
/// Returns false (and clears @p out) if the output does not fit @p outCap.
bool wrapProse(const char* src, const int32_t* lineWidthsPx, unsigned linesPerPage,
               ProseMeasure measure, void* ctx,
               char* out, std::size_t outCap, ProseWrapStats* stats);

}  // namespace fahrplan
