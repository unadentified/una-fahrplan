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

    Guid g;
    std::size_t nibbles = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == '-') {
            continue;  // the canonical rendering, which carries no identity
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
