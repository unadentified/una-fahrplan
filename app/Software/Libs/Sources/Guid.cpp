#include "Guid.hpp"

namespace fahrplan {

namespace {

/// -1 for anything that is not a hex digit. Returned rather than folded to 0, because a
/// bad character must reject the whole identity, not silently become part of it.
int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}  // namespace

bool parseGuid(const char* text, Guid& out)
{
    if (text == nullptr) {
        return false;
    }

    // NORMALISE THE RENDERINGS, so one identity written any standard way lands on the
    // same 16 bytes. A UUID has several accepted spellings and a feed is not ours to
    // constrain; the alternative is an identity that depends on how somebody formatted
    // it, which is the failure this whole type exists to avoid.
    //
    //   urn:uuid:xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx    RFC 4122
    //   {xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}           Microsoft
    //   xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx             canonical
    //   xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx                 packed
    //
    // Case and dashes are already handled below, because both are ignored rather than
    // translated: they carry no identity, so there is nothing to canonicalise.
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') {
        ++text;  // leading whitespace, which a hand-edited file may carry
    }
    const char* const kUrn = "urn:uuid:";
    if (std::strncmp(text, kUrn, 9) == 0) {
        text += 9;
    }

    Guid g;
    std::size_t nibbles = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        // PUNCTUATION CARRIES NO IDENTITY, so it is ignored wherever it appears - dashes
        // and braces alike. Treating the pair as a wrapper instead would mean `{x}` parsed
        // and `{x` did not, which is a rule about spelling rather than about identity; and
        // its failure mode is worse, because a value a feed wrote slightly oddly would
        // lose the talk its identity and make it unsavable. Ignoring punctuation cannot
        // invent an identity, so it is the safe direction.
        if (*p == '-' || *p == '{' || *p == '}') {
            continue;
        }
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            // Whitespace ENDS the identity once it is complete, and is refused before
            // that. Unlike punctuation this is the line boundary in a settings file, so
            // what follows is a different value rather than more of this one.
            if (nibbles == kGuidText) {
                break;
            }
            return false;
        }
        const int v = hexValue(*p);
        if (v < 0) {
            return false;  // not a guid at all
        }
        if (nibbles >= kGuidText) {
            return false;  // too long: two identities would have been merged by now
        }
        const std::size_t byte = nibbles / 2;
        if (nibbles % 2 == 0) {
            g.bytes[byte] = static_cast<uint8_t>(v << 4);
        } else {
            g.bytes[byte] = static_cast<uint8_t>(g.bytes[byte] | v);
        }
        ++nibbles;
    }

    // Exactly 32 hex digits, or it is not an identity. A SHORT string is refused rather
    // than zero-padded: padding would invent bits, and two different short strings would
    // then name the same talk.
    if (nibbles != kGuidText) {
        return false;
    }

    out = g;
    return true;
}

void formatGuid(const Guid& guid, char* out)
{
    if (out == nullptr) {
        return;
    }
    static const char* const kDigits = "0123456789abcdef";
    for (std::size_t i = 0; i < kGuidBytes; ++i) {
        out[i * 2]     = kDigits[guid.bytes[i] >> 4];
        out[i * 2 + 1] = kDigits[guid.bytes[i] & 0x0Fu];
    }
    out[kGuidText] = '\0';
}

}  // namespace fahrplan
