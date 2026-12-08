#include "UiSettings.hpp"

#include <cstdio>
#include <cstring>

namespace fahrplan {

namespace {

/// Case-insensitive comparison, bounded by the key's own length.
bool keyIs(const char* key, std::size_t len, const char* want) {
    const std::size_t wantLen = std::strlen(want);
    if (len != wantLen) {
        return false;
    }
    for (std::size_t i = 0; i < len; ++i) {
        char c = key[i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != want[i]) {
            return false;
        }
    }
    return true;
}

/// "on"/"true"/"1" and "off"/"false"/"0", case-insensitive. Anything else is not
/// a value this version knows, and `known` comes back false.
bool parseBool(const char* v, std::size_t len, bool& known) {
    // Trim the spaces a hand-edited file tends to grow, on both sides. Trimming only
    // the right left "mascots = off" unreadable, which the test below caught: a
    // setting that silently keeps its default is worse than one that errors.
    while (len > 0 && (v[0] == ' ' || v[0] == '\t')) {
        ++v;
        --len;
    }
    while (len > 0 && (v[len - 1] == ' ' || v[len - 1] == '\t' || v[len - 1] == '\r')) {
        --len;
    }
    known = true;
    if (keyIs(v, len, "on") || keyIs(v, len, "true") || keyIs(v, len, "1")) {
        return true;
    }
    if (keyIs(v, len, "off") || keyIs(v, len, "false") || keyIs(v, len, "0")) {
        return false;
    }
    known = false;
    return false;
}

/// Is `c` a hex digit, and what is its value? Lower case wins so the canonical form of
/// a value is what a round trip produces.
bool hexDigit(char c, uint8_t& out) {
    if (c >= '0' && c <= '9') { out = static_cast<uint8_t>(c - '0'); return true; }
    if (c >= 'a' && c <= 'f') { out = static_cast<uint8_t>(c - 'a' + 10); return true; }
    if (c >= 'A' && c <= 'F') { out = static_cast<uint8_t>(c - 'A' + 10); return true; }
    return false;
}

/// Trims the spaces and the CR a hand-edited or copied file grows, and reports what is
/// left. Both the boolean values and the bitmask are read through this, so the two
/// cannot disagree about what "the value" is.
void trim(const char*& v, std::size_t& len) {
    while (len > 0 && (v[0] == ' ' || v[0] == '\t')) {
        ++v;
        --len;
    }
    while (len > 0 && (v[len - 1] == ' ' || v[len - 1] == '\t' || v[len - 1] == '\r')) {
        --len;
    }
}

}  // namespace

bool UiSettings::isSaved(int talkIndex) const
{
    if (talkIndex < 0 || talkIndex >= kMaxTalks) {
        return false;
    }
    const int byte = talkIndex / 8;
    const uint8_t bit = static_cast<uint8_t>(1u << (talkIndex % 8));
    return (mSaved[byte] & bit) != 0;
}

void UiSettings::setSaved(int talkIndex, bool on)
{
    // Out of range is not a failure and not a memory error: it is a talk this build
    // does not have, and there is nowhere to record it.
    if (talkIndex < 0 || talkIndex >= kMaxTalks) {
        return;
    }
    const int byte = talkIndex / 8;
    const uint8_t bit = static_cast<uint8_t>(1u << (talkIndex % 8));
    if (on) {
        mSaved[byte] = static_cast<uint8_t>(mSaved[byte] | bit);
    } else {
        mSaved[byte] = static_cast<uint8_t>(mSaved[byte] & ~bit);
    }
}

int UiSettings::savedCount() const
{
    int n = 0;
    for (std::size_t i = 0; i < kSavedBytes; ++i) {
        uint8_t v = mSaved[i];
        while (v != 0) {
            n += (v & 1u);
            v = static_cast<uint8_t>(v >> 1);
        }
    }
    return n;
}

void UiSettings::parseSaved(const char* value, std::size_t len)
{
    // An empty value is not a saved set that happens to be empty: it is a line this
    // version does not understand, and it leaves the default (nothing saved) alone.
    // The writer never emits one - a full set is written even when it is all zeroes -
    // so an empty value can only come from a hand-edit, and guessing at it would be
    // inventing data.
    if (len == 0) {
        return;
    }

    // A malformed character anywhere rejects the WHOLE value rather than applying the
    // prefix: half a bitmask is a set of talks the wearer never chose, and quietly
    // showing them would be worse than ignoring the line.
    const std::size_t maxDigits = kSavedBytes * 2;
    if (len > maxDigits) {
        return;
    }
    for (std::size_t i = 0; i < len; ++i) {
        uint8_t d = 0;
        if (!hexDigit(value[i], d)) {
            return;
        }
    }

    // Read from the START, two hex digits per byte: the first character is the high nibble
    // of byte 0, so talk 0 is the first digit of the line. A shorter string means the
    // bytes it does not reach are UNSAVED - the alternative reading (a shorter string
    // meaning the tail is saved) could invent a talk the wearer never marked, and a
    // malformed value can only ever lose marks, never add them. An odd digit count is
    // allowed and fills the high nibble of the last byte, so "saved=1" saves talk 4
    // (0x10 = bit 4 of byte 0) and is not silently read as talk 0.
    uint8_t tmp[kSavedBytes] = {0};
    std::size_t byte = 0;
    for (std::size_t i = 0; i + 1 < len; i += 2) {
        uint8_t hi = 0, lo = 0;
        hexDigit(value[i], hi);
        hexDigit(value[i + 1], lo);
        tmp[byte++] = static_cast<uint8_t>((hi << 4) | lo);
    }
    if (byte < kSavedBytes && (len % 2) == 1) {
        uint8_t hi = 0;
        hexDigit(value[len - 1], hi);
        tmp[byte] = static_cast<uint8_t>(hi << 4);
    }

    for (std::size_t i = 0; i < kSavedBytes; ++i) {
        mSaved[i] = tmp[i];
    }
}

void UiSettings::parse(const char* text, std::size_t len) {
    if (text == nullptr) {
        return;
    }

    std::size_t pos = 0;
    while (pos < len) {
        // One line, up to the newline or the end of the buffer. A last line without
        // a newline is still a line: a write cut short must keep what it wrote.
        std::size_t end = pos;
        while (end < len && text[end] != '\n') {
            ++end;
        }

        std::size_t keyBegin = pos;
        std::size_t keyEnd   = keyBegin;
        while (keyEnd < end && text[keyEnd] != '=') {
            ++keyEnd;
        }

        if (keyEnd < end) {
            // Trim the key. The value is taken verbatim to the end of the line;
            // parseBool trims what it needs.
            while (keyBegin < keyEnd && (text[keyBegin] == ' ' || text[keyBegin] == '\t')) {
                ++keyBegin;
            }
            std::size_t trimmedEnd = keyEnd;
            while (trimmedEnd > keyBegin
                   && (text[trimmedEnd - 1] == ' ' || text[trimmedEnd - 1] == '\t')) {
                --trimmedEnd;
            }

            const char* value = text + keyEnd + 1;
            std::size_t valueLen = end - (keyEnd + 1);
            trim(value, valueLen);

            if (keyIs(text + keyBegin, trimmedEnd - keyBegin, kKeyMascots)) {
                bool known = false;
                const bool on = parseBool(value, valueLen, known);
                if (known) {
                    mMascots = on;
                }
            } else if (keyIs(text + keyBegin, trimmedEnd - keyBegin, kKeySaved)) {
                parseSaved(value, valueLen);
            }
        }

        pos = end + 1;  // past the newline; harmless when end == len
    }
}

std::size_t UiSettings::write(char* out, std::size_t cap) const {
    if (out == nullptr || cap == 0) {
        return 0;
    }

    // The saved set, as fixed-width lower-case hex. Fixed width, not "as many digits as
    // the highest index needs": a constant file size is what lets the store's buffer be
    // a constant, and a fixed field is also what makes a hand-edited line obviously the
    // right shape or obviously not.
    static const char* const kDigits = "0123456789abcdef";
    char hex[kSavedBytes * 2 + 1];
    for (std::size_t i = 0; i < kSavedBytes; ++i) {
        hex[i * 2]     = kDigits[mSaved[i] >> 4];
        hex[i * 2 + 1] = kDigits[mSaved[i] & 0x0Fu];
    }
    hex[kSavedBytes * 2] = '\0';

    const char* value = mMascots ? "on" : "off";
    const int need = std::snprintf(out, cap, "%s=%s\n%s=%s\n",
                                   kKeyMascots, value, kKeySaved, hex);
    if (need < 0) {
        return 0;
    }
    const std::size_t written = static_cast<std::size_t>(need);
    // snprintf reports what it WOULD have written; the caller must know it got
    // less, because a truncated file is a setting that will not come back.
    return written < cap ? written : cap - 1;
}

}  // namespace fahrplan
