/// Where a talk title breaks into a headline and a subtitle.
///
/// The detail screen used to break the title by MEASURED WIDTH: it took the longest prefix
/// that fitted the hero line and pushed the rest down. That is why the watch showed
/// "…vor dem Algorithm" and "KI-Bullshit im Beruf - und was man als Betriebsrat dagegen t…":
/// the break landed wherever the pixels ran out, which is almost never where the title means
/// something. The wearer asked for the opposite - break it where it makes sense, h1 then h2.
///
/// The rules are ordered by how strongly the punctuation marks a real boundary:
///
///   1. " - " / " – "   a spaced dash: the author's own separation of title and subtitle
///   2. ": "            a colon: "40C3:" / "Opening Ceremony"
///   3. "? " / ". "     a sentence boundary
///   4. the last space before ~60%  only when nothing above applies
///
/// A break is refused when either side would be shorter than kMinSide, because a two-letter
/// head ("AI:" alone) is not a headline. Lines are never cut mid-word.

#pragma once

#include <cstddef>

namespace fahrplan {

/// Shortest acceptable side of a break, in characters.
constexpr std::size_t kMinSide = 6;

/// A colon head may be shorter than kMinSide: "40C3:" is a label, not a fragment.
constexpr std::size_t kMinColonHead = 4;

struct TitleParts {
    char head[64];   ///< the headline (h1)
    char tail[96];   ///< the subtitle (h2); empty when the title has no good break
};

/// Split @p title into headline and subtitle. Never fails: with no boundary the whole title
/// becomes the head and the tail is empty (the caller then falls back to its width fitting).
TitleParts splitTitle(const char* title);

}  // namespace fahrplan
