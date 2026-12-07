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

}  // namespace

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
            const std::size_t valueLen = end - (keyEnd + 1);

            bool known = false;
            const bool on = parseBool(value, valueLen, known);

            if (known && keyIs(text + keyBegin, trimmedEnd - keyBegin, kKeyMascots)) {
                mMascots = on;
            }
        }

        pos = end + 1;  // past the newline; harmless when end == len
    }
}

std::size_t UiSettings::write(char* out, std::size_t cap) const {
    if (out == nullptr || cap == 0) {
        return 0;
    }

    const char* value = mMascots ? "on" : "off";
    const int need = std::snprintf(out, cap, "%s=%s\n", kKeyMascots, value);
    if (need < 0) {
        return 0;
    }
    const std::size_t written = static_cast<std::size_t>(need);
    // snprintf reports what it WOULD have written; the caller must know it got
    // less, because a truncated file is a setting that will not come back.
    return written < cap ? written : cap - 1;
}

}  // namespace fahrplan
