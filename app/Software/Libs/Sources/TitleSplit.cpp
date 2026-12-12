#include "TitleSplit.hpp"

#include <cstring>

namespace fahrplan {
namespace {

void copy(char* dst, std::size_t cap, const char* src, std::size_t len)
{
    if (cap == 0) {
        return;
    }
    if (len >= cap) {
        len = cap - 1;
    }
    std::memcpy(dst, src, len);
    dst[len] = '\0';
}

/// Trim trailing spaces and a trailing separator that ended up on the head.
std::size_t trimHead(const char* s, std::size_t len)
{
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t')) {
        --len;
    }
    return len;
}

}  // namespace

TitleParts splitTitle(const char* title)
{
    TitleParts out{};
    out.head[0] = '\0';
    out.tail[0] = '\0';

    if (title == nullptr) {
        return out;
    }
    const std::size_t total = std::strlen(title);
    if (total == 0) {
        return out;
    }

    // 1. A spaced dash. Two spellings reach us: ASCII " - " and the en dash " – ".
    //    Searched left to right, first acceptable one wins: authors put the distinction first.
    const char* dashes[2] = {" - ", " \xE2\x80\x93 "};
    for (const char* dash : dashes) {
        const std::size_t dlen = std::strlen(dash);
        for (std::size_t i = 0; i + dlen < total; ++i) {
            if (std::strncmp(title + i, dash, dlen) == 0) {
                const std::size_t headLen = trimHead(title, i);
                const std::size_t tailStart = i + dlen;
                const std::size_t tailLen = total - tailStart;
                if (headLen >= kMinSide && tailLen >= kMinSide) {
                    copy(out.head, sizeof out.head, title, headLen);
                    copy(out.tail, sizeof out.tail, title + tailStart, tailLen);
                    return out;
                }
            }
        }
    }

    // 2. A colon keeps its place on the HEAD line: "40C3:" reads as the label it is.
    for (std::size_t i = 1; i + 1 < total; ++i) {
        if (title[i] == ':' && title[i + 1] == ' ') {
            const std::size_t headLen = i + 1;              // include the colon
            std::size_t tailStart = i + 1;                  // and skip the space
            while (tailStart < total && title[tailStart] == ' ') {
                ++tailStart;
            }
            // A colon head may be SHORT: "40C3:" is a label, and five characters of label
            // is exactly what a conference title looks like. Only the tail has to carry
            // enough to read.
            if (headLen >= kMinColonHead && total - tailStart >= kMinSide) {
                copy(out.head, sizeof out.head, title, headLen);
                copy(out.tail, sizeof out.tail, title + tailStart, total - tailStart);
                return out;
            }
        }
    }

    // 3. A sentence end. The punctuation stays with the head.
    for (std::size_t i = 1; i + 1 < total; ++i) {
        if ((title[i] == '?' || title[i] == '.' || title[i] == '!') && title[i + 1] == ' ') {
            const std::size_t headLen = i + 1;
            std::size_t tailStart = i + 1;
            while (tailStart < total && title[tailStart] == ' ') {
                ++tailStart;
            }
            if (headLen >= kMinSide && total - tailStart >= kMinSide) {
                copy(out.head, sizeof out.head, title, headLen);
                copy(out.tail, sizeof out.tail, title + tailStart, total - tailStart);
                return out;
            }
        }
    }

    // 4. NO INVENTED BREAK. An earlier draft broke at the space nearest 60% here, which
    // turned "Notes from AI Hell" into "Notes from" / "AI Hell" - a boundary that exists
    // nowhere but in the arithmetic. A title without punctuation keeps its whole self and
    // the caller's width fitting decides the rest.
    copy(out.head, sizeof out.head, title, total);
    return out;
}

}  // namespace fahrplan
