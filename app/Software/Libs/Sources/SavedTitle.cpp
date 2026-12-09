#include "SavedTitle.hpp"

namespace fahrplan {

namespace {

/// The base ASCII a common Latin letter folds to, or nullptr for one we do not know.
///
/// The German letters use the bridge's own transliteration (ä -> "ae", ...) rather than
/// a bare strip, so a title that arrives raw here keys the SAME as one the bridge already
/// folded on the wire - otherwise the two paths would produce two keys for one talk.
/// Everything else strips to its base letter. Case is not distinguished: the caller
/// lower-cases the result.
const char* foldLatin(unsigned cp) {
    switch (cp) {
        // Latin-1 supplement, uppercase.
        case 0x00C0: case 0x00C1: case 0x00C2: case 0x00C3: case 0x00C5: return "a";
        case 0x00C4: return "ae";                                        // Ä
        case 0x00C6: return "ae";
        case 0x00C7: return "c";
        case 0x00C8: case 0x00C9: case 0x00CA: case 0x00CB: return "e";
        case 0x00CC: case 0x00CD: case 0x00CE: case 0x00CF: return "i";
        case 0x00D0: return "d";
        case 0x00D1: return "n";
        case 0x00D2: case 0x00D3: case 0x00D4: case 0x00D5: case 0x00D8: return "o";
        case 0x00D6: return "oe";                                        // Ö
        case 0x00D9: case 0x00DA: case 0x00DB: return "u";
        case 0x00DC: return "ue";                                        // Ü
        case 0x00DD: return "y";
        case 0x00DE: return "th";
        case 0x00DF: return "ss";                                        // ß
        // Latin-1 supplement, lowercase.
        case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E3: case 0x00E5: return "a";
        case 0x00E4: return "ae";                                        // ä
        case 0x00E6: return "ae";
        case 0x00E7: return "c";
        case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB: return "e";
        case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF: return "i";
        case 0x00F0: return "d";
        case 0x00F1: return "n";
        case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F5: case 0x00F8: return "o";
        case 0x00F6: return "oe";                                        // ö
        case 0x00F9: case 0x00FA: case 0x00FB: return "u";
        case 0x00FC: return "ue";                                        // ü
        case 0x00FD: case 0x00FF: return "y";
        case 0x00FE: return "th";
        // A handful of Latin Extended-A, the common European set.
        case 0x0100: case 0x0101: case 0x0104: case 0x0105: return "a";
        case 0x0106: case 0x0107: case 0x010C: case 0x010D: return "c";
        case 0x010E: case 0x010F: case 0x0110: case 0x0111: return "d";
        case 0x0112: case 0x0113: case 0x0118: case 0x0119: case 0x011A: case 0x011B: return "e";
        case 0x011E: case 0x011F: return "g";
        case 0x0130: case 0x0131: return "i";
        case 0x0139: case 0x013A: case 0x013B: case 0x013C: case 0x013D: case 0x013E: return "l";
        case 0x0141: case 0x0142: return "l";
        case 0x0143: case 0x0144: case 0x0145: case 0x0146: case 0x0147: case 0x0148: return "n";
        case 0x014C: case 0x014D: case 0x014E: case 0x014F: case 0x0150: case 0x0151: return "o";
        case 0x0154: case 0x0155: case 0x0156: case 0x0157: case 0x0158: case 0x0159: return "r";
        case 0x015A: case 0x015B: case 0x015C: case 0x015D: case 0x015E: case 0x015F:
        case 0x0160: case 0x0161: return "s";
        case 0x0162: case 0x0163: case 0x0164: case 0x0165: return "t";
        case 0x016A: case 0x016B: case 0x016C: case 0x016D: case 0x016E: case 0x016F:
        case 0x0170: case 0x0171: case 0x0172: case 0x0173: return "u";
        case 0x0179: case 0x017A: case 0x017B: case 0x017C: case 0x017D: case 0x017E: return "z";
        default: return nullptr;
    }
}

/// Decode up to four bytes of UTF-8 at `p` into `cp`. Returns the sequence length (1 for
/// a plain ASCII byte, 0 for malformed input). Overlong and out-of-range sequences are
/// treated as malformed rather than decoded, so a bad byte becomes a separator and never
/// fabricates a letter.
int utf8Decode(const unsigned char* p, unsigned& cp) {
    const unsigned char b0 = p[0];
    if (b0 < 0x80) {
        cp = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        cp = (static_cast<unsigned>(b0 & 0x1F) << 6) | (p[1] & 0x3F);
        if (cp < 0x80) return 0;
        return 2;
    }
    if ((b0 & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        cp = (static_cast<unsigned>(b0 & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        if (cp < 0x800) return 0;
        return 3;
    }
    if ((b0 & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80
        && (p[3] & 0xC0) == 0x80) {
        cp = (static_cast<unsigned>(b0 & 0x07) << 18) | ((p[1] & 0x3F) << 12)
             | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        return 4;
    }
    return 0;
}

}  // namespace

int normaliseTitle(const char* title, char* out, int cap) {
    if (out == nullptr || cap <= 0) {
        return 0;
    }

    int n = 0;
    bool pendingSpace = false;   // a separator seen since the last kept character
    const auto push = [&](char c) {
        if (n + 1 < cap) {
            out[n++] = c;
        }
    };
    // Feed one already-folded character. A letter/digit is kept; anything else is a
    // separator, collapsed with the ones around it and trimmed at the ends.
    const auto feed = [&](char c) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (pendingSpace && n > 0) {
                push(' ');
            }
            pendingSpace = false;
            push(c);
        } else {
            pendingSpace = true;
        }
    };

    if (title != nullptr) {
        const auto* p = reinterpret_cast<const unsigned char*>(title);
        while (*p != 0) {
            unsigned cp = 0;
            const int len = utf8Decode(p, cp);
            if (len <= 0) {
                feed(' ');           // malformed byte: a separator, never a letter
                ++p;
                continue;
            }
            if (len == 1) {
                feed(static_cast<char>(cp));
            } else {
                const char* repl = foldLatin(cp);
                if (repl != nullptr) {
                    for (const char* r = repl; *r != 0; ++r) {
                        feed(*r);
                    }
                } else {
                    feed(' ');       // an unmapped letter: a separator
                }
            }
            p += len;
        }
    }

    while (n > 0 && out[n - 1] == ' ') {   // trim the trailing separator
        --n;
    }
    out[n] = '\0';
    return n;
}

bool titleKeysEqual(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    if (a[0] == '\0' || b[0] == '\0') {
        return false;   // no usable title never matches
    }
    for (; *a != '\0' && *b != '\0'; ++a, ++b) {
        if (*a != *b) {
            return false;
        }
    }
    return *a == *b;
}

}  // namespace fahrplan
