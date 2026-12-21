#include "ProseWrap.hpp"

#include <cstring>

namespace fahrplan {

namespace {

// One output line is at most a slot wide (~21 glyphs on the watch); 128 leaves room for
// host tests and a generous future font while keeping the scratch off the GUI stack's
// critical path. Kept as ONE buffer beside `line` (not one per helper): 256 bytes total.
constexpr std::size_t kLineScratch = 128;

}  // namespace

unsigned prosePageCount(unsigned lines, unsigned perPage)
{
    if (lines == 0) {
        return 1;
    }
    if (perPage == 0) {
        return 1;
    }
    return (lines + perPage - 1u) / perPage;
}

unsigned prosePageStartLine(unsigned page, unsigned lines, unsigned perPage)
{
    if (perPage == 0 || lines == 0) {
        return 0;
    }
    const unsigned pages = prosePageCount(lines, perPage);
    if (page >= pages) {
        return lines;
    }
    const bool balanced = (perPage >= 2u && lines > perPage && (lines % perPage) == 1u);
    if (!balanced) {
        return page * perPage;
    }
    const unsigned last = pages - 1u;
    if (page == last) {
        return lines - 2u;
    }
    return page * perPage;
}

unsigned prosePageLineCount(unsigned page, unsigned lines, unsigned perPage)
{
    if (perPage == 0 || lines == 0) {
        return 0;
    }
    const unsigned pages = prosePageCount(lines, perPage);
    if (page >= pages) {
        return 0;
    }
    const bool balanced = (perPage >= 2u && lines > perPage && (lines % perPage) == 1u);
    if (!balanced) {
        const unsigned start = page * perPage;
        const unsigned left = lines - start;
        return (left < perPage) ? left : perPage;
    }
    const unsigned last = pages - 1u;
    if (page == last - 1u) {
        return perPage - 1u;
    }
    if (page == last) {
        return 2u;
    }
    return perPage;
}

bool wrapProse(const char* src, const int32_t* lineWidthsPx, unsigned linesPerPage,
               ProseMeasure measure, void* ctx,
               char* out, std::size_t outCap, ProseWrapStats* stats)
{
    if (out == nullptr || outCap == 0 || lineWidthsPx == nullptr || linesPerPage == 0
        || measure == nullptr) {
        if (stats != nullptr) {
            stats->lines = 0;
            stats->pages = 1;
        }
        return false;
    }
    out[0] = '\0';

    char line[kLineScratch];
    char probe[kLineScratch];
    std::size_t lineLen = 0;
    std::size_t outLen = 0;
    unsigned lineCount = 0;
    unsigned hardBreaks = 0;
    bool ok = true;

    auto widthAt = [&](unsigned lineIndex) -> int32_t {
        return lineWidthsPx[lineIndex % linesPerPage];
    };

    auto emitLine = [&]() -> bool {
        const std::size_t separator = (lineCount > 0u) ? 1u : 0u;
        if (outLen + separator + lineLen + 1u > outCap) {
            ok = false;
            return false;
        }
        if (separator != 0u) {
            out[outLen++] = '\n';
        }
        if (lineLen != 0u) {
            std::memcpy(out + outLen, line, lineLen);
            outLen += lineLen;
        }
        out[outLen] = '\0';
        ++lineCount;
        lineLen = 0;
        return true;
    };

    // Fits `line + optional space + text[0..n)` in the current slot?
    auto fits = [&](const char* text, std::size_t n, bool spaceBefore, int32_t slotWidth) -> bool {
        const std::size_t total = lineLen + (spaceBefore ? 1u : 0u) + n;
        if (total >= kLineScratch) {
            return false;
        }
        if (lineLen != 0u) {
            std::memcpy(probe, line, lineLen);
        }
        std::size_t at = lineLen;
        if (spaceBefore) {
            probe[at++] = ' ';
        }
        if (n != 0u) {
            std::memcpy(probe + at, text, n);
        }
        probe[total] = '\0';
        return measure(ctx, probe) <= slotWidth;
    };

    auto append = [&](const char* text, std::size_t n, bool spaceBefore) {
        if (spaceBefore && lineLen != 0u && lineLen + 1u < kLineScratch) {
            line[lineLen++] = ' ';
        }
        const std::size_t room = (kLineScratch - 1u) - lineLen;
        const std::size_t take = (n < room) ? n : room;
        if (take != 0u) {
            std::memcpy(line + lineLen, text, take);
            lineLen += take;
        }
    };

    // Place one token (a word, or a hyphen-closed piece of one). Tokens after the first
    // piece of a word arrive with spaceBefore=false so "Software-" + "Entwickelnden"
    // stays one word if it fits on the same line.
    auto placeAtom = [&](const char* atom, std::size_t len, bool spaceBefore) {
        if (!ok || len == 0u) {
            return;
        }
        if (fits(atom, len, spaceBefore && lineLen != 0u, widthAt(lineCount))) {
            append(atom, len, spaceBefore && lineLen != 0u);
            return;
        }
        if (lineLen != 0u) {
            if (!emitLine()) {
                return;
            }
            if (fits(atom, len, false, widthAt(lineCount))) {
                append(atom, len, false);
                return;
            }
        }

        // The atom is wider than a whole empty slot: hard-break it, widest prefix first.
        std::size_t off = 0;
        while (off < len && ok) {
            const int32_t sw = widthAt(lineCount);
            std::size_t take = 0;
            while (off + take < len) {
                const std::size_t next = take + 1u;
                if (next >= kLineScratch) {
                    break;
                }
                std::memcpy(probe, atom + off, next);
                probe[next] = '\0';
                if (measure(ctx, probe) > sw) {
                    break;
                }
                take = next;
            }
            if (take == 0u) {
                take = 1u;   // a slot narrower than one glyph still makes progress
            }
            append(atom + off, take, false);
            off += take;
            if (off < len) {
                ++hardBreaks;
                if (!emitLine()) {
                    return;
                }
            }
        }
    };

    const char* p = (src != nullptr) ? src : "";
    while (*p != '\0' && ok) {
        if (*p == '\n') {
            emitLine();
            ++p;
            continue;
        }
        if (*p == ' ') {
            ++p;
            continue;
        }

        // One word, up to the next space or paragraph break.
        const char* wordStart = p;
        while (*p != '\0' && *p != ' ' && *p != '\n') {
            ++p;
        }
        const char* wordEnd = p;

        // Break opportunities after a hyphen, keeping the hyphen on the earlier line.
        const char* piece = wordStart;
        while (piece < wordEnd && ok) {
            const char* pieceEnd = piece;
            while (pieceEnd < wordEnd) {
                ++pieceEnd;
                if (pieceEnd[-1] == '-') {
                    break;
                }
            }
            const bool firstPieceOfWord = (piece == wordStart);
            placeAtom(piece, static_cast<std::size_t>(pieceEnd - piece),
                      firstPieceOfWord && lineLen != 0u);
            piece = pieceEnd;
        }
    }

    if (ok && (lineLen != 0u || lineCount == 0u)) {
        emitLine();
    }

    if (!ok) {
        out[0] = '\0';
        if (stats != nullptr) {
            stats->lines = 0;
            stats->pages = 1;
            stats->hardBreaks = 0;
        }
        return false;
    }

    if (stats != nullptr) {
        stats->lines = lineCount;
        stats->pages = prosePageCount(lineCount, linesPerPage);
        stats->hardBreaks = hardBreaks;
    }
    return true;
}

}  // namespace fahrplan
