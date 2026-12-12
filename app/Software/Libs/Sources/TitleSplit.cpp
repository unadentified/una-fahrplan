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

    // 4. A PHRASE BREAK. An earlier draft broke at the space nearest 60%, which cut
    // mid-phrase wherever the arithmetic landed. The owner's correction: they would rather
    // read "They Can't" / "Stop the Signal" - a boundary a speaker would pause at. So the
    // split now goes after a FUNCTION word near the middle (article, preposition,
    // conjunction, auxiliary, negation): "They Can't" / "Stop the Signal",
    // "Notes from" / "AI Hell". Without such a word, nothing is invented.
    {
        static const char* const kPivots[] = {
            "the", "a", "an", "of", "in", "on", "for", "to", "and", "or", "but", "with",
            "from", "at", "by", "as", "is", "are", "was", "were", "be", "this", "that",
            "these", "those", "it", "its", "my", "your", "our", "their", "can't", "cannot",
            "don't", "not", "no", "so", "if", "when", "while", "after", "before", "than",
        };
        std::size_t bestBreak = 0;
        std::size_t bestDistance = total;      // smaller is closer to the middle
        for (std::size_t i = 1; i + 1 < total; ++i) {
            if (title[i] != ' ') {
                continue;
            }
            // The word that ENDS at this space.
            std::size_t wEnd = i;
            std::size_t wStart = wEnd;
            while (wStart > 0 && title[wStart - 1] != ' ') {
                --wStart;
            }
            const std::size_t wLen = wEnd - wStart;
            bool isPivot = false;
            for (const char* p : kPivots) {
                const std::size_t plen = std::strlen(p);
                if (plen != wLen) {
                    continue;
                }
                bool eq = true;
                for (std::size_t k = 0; k < plen; ++k) {
                    const char a = title[wStart + k];
                    const char b = p[k];
                    const char la = (a >= 'A' && a <= 'Z') ? static_cast<char>(a - 'A' + 'a') : a;
                    if (la != b) {
                        eq = false;
                        break;
                    }
                }
                if (eq) {
                    isPivot = true;
                    break;
                }
            }
            if (!isPivot) {
                continue;
            }
            // Keep the pivot on the HEAD: "They Can't" / "Stop the Signal".
            const std::size_t headLen = trimHead(title, i);
            const std::size_t tailStart = i + 1;
            if (headLen < kMinSide || total - tailStart < kMinSide) {
                continue;
            }
            const std::size_t distance = (wEnd > total / 2) ? (wEnd - total / 2)
                                                            : (total / 2 - wEnd);
            if (distance < bestDistance) {
                bestDistance = distance;
                bestBreak = tailStart;
            }
        }
        if (bestBreak > 0) {
            copy(out.head, sizeof out.head, title, trimHead(title, bestBreak - 1));
            copy(out.tail, sizeof out.tail, title + bestBreak, total - bestBreak);
            return out;
        }
    }

    copy(out.head, sizeof out.head, title, total);
    return out;
}

}  // namespace fahrplan
