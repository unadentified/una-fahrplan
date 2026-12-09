#include "UiSettings.hpp"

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

/// Trims the spaces and the CR a hand-edited or copied file grows, and reports what is
/// left. Both the boolean values and the guid lines are read through this, so the two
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

/// A bounded append target. `cap` includes the room the writer keeps for the NUL, so a
/// caller that hands a short buffer gets a truncated string with the last byte left as
/// the terminator rather than a byte written past the end - the same contract the old
/// snprintf-based writer had.
struct Writer {
    char*       out;
    std::size_t cap;
    std::size_t len      = 0;
    bool        truncated = false;

    void ch(char c) {
        if (len + 1 < cap) {
            out[len++] = c;
        } else {
            truncated = true;
        }
    }

    void str(const char* s) {
        while (*s != '\0') {
            ch(*s++);
        }
    }
};

}  // namespace

bool UiSettings::isSaved(const Guid& guid) const
{
    if (guid.isNull()) {
        return false;
    }
    for (int i = 0; i < mSavedCount; ++i) {
        if (mSaved[i] == guid) {
            return true;
        }
    }
    return false;
}

void UiSettings::addGuid(const Guid& guid)
{
    if (guid.isNull()) {
        return;
    }
    for (int i = 0; i < mSavedCount; ++i) {
        if (mSaved[i] == guid) {
            return;  // already present
        }
    }
    if (mSavedCount >= kMaxSaved) {
        return;  // full: nothing more can be recorded
    }
    mSaved[mSavedCount++] = guid;
}

void UiSettings::addTitleSave(const char* title)
{
    if (title == nullptr) {
        return;
    }
    char key[kTitleKeyMax + 1];
    normaliseTitle(title, key, sizeof key);
    if (key[0] == '\0') {
        return;  // no usable title: it would match every other title-less talk
    }
    for (int i = 0; i < mSavedTitleCount; ++i) {
        if (titleKeysEqual(mSavedTitles[i].key, key)) {
            return;  // already present
        }
    }
    if (mSavedTitleCount >= kMaxSavedTitles) {
        return;  // full
    }
    TitleSave& s = mSavedTitles[mSavedTitleCount++];
    std::size_t kl = std::strlen(key);
    if (kl > kTitleKeyMax) kl = kTitleKeyMax;
    std::memcpy(s.key, key, kl);
    s.key[kl] = '\0';

    std::size_t tl = std::strlen(title);
    if (tl > kTitleMax) tl = kTitleMax;
    std::memcpy(s.title, title, tl);
    s.title[tl] = '\0';
}

void UiSettings::setSaved(const Guid& guid, bool on)
{
    // A talk with no identity cannot be saved. Writing a null guid would make "no
    // identity" a value that matches every other identity-less talk - an invented mark.
    if (guid.isNull()) {
        return;
    }

    if (on) {
        addGuid(guid);
        return;
    }

    // Remove in place, shifting the tail down rather than swapping the last one up: the
    // file order then depends only on the insertion order, which keeps a round trip
    // deterministic and the tests readable.
    for (int i = 0; i < mSavedCount; ++i) {
        if (mSaved[i] == guid) {
            for (int j = i; j + 1 < mSavedCount; ++j) {
                mSaved[j] = mSaved[j + 1];
            }
            --mSavedCount;
            return;
        }
    }
}

bool UiSettings::isSavedByTitle(const char* title) const
{
    char key[kTitleKeyMax + 1];
    normaliseTitle(title, key, sizeof key);
    if (key[0] == '\0') {
        return false;
    }
    for (int i = 0; i < mSavedTitleCount; ++i) {
        if (titleKeysEqual(mSavedTitles[i].key, key)) {
            return true;
        }
    }
    return false;
}

void UiSettings::setSavedByTitle(const char* title, bool on)
{
    char key[kTitleKeyMax + 1];
    normaliseTitle(title, key, sizeof key);
    if (key[0] == '\0') {
        return;  // no usable title: it would match every other title-less talk
    }

    if (on) {
        addTitleSave(title);
        return;
    }

    for (int i = 0; i < mSavedTitleCount; ++i) {
        if (titleKeysEqual(mSavedTitles[i].key, key)) {
            for (int j = i; j + 1 < mSavedTitleCount; ++j) {
                mSavedTitles[j] = mSavedTitles[j + 1];
            }
            --mSavedTitleCount;
            return;
        }
    }
}

bool UiSettings::isSavedTalk(const Guid& guid, const char* title) const
{
    // A talk WITH an identity is keyed on it and never falls back to its title: the
    // identity is exact, and a title match standing in for it would weaken the one
    // guarantee the guid-keyed set exists to give. A talk without one is keyed on the
    // title, which is the only thing left.
    if (!guid.isNull()) {
        return isSaved(guid);
    }
    return isSavedByTitle(title);
}

void UiSettings::parseGuidLine(const char* line, std::size_t len)
{
    trim(line, len);
    // A line long enough to hold a guid in any accepted rendering (urn:uuid:, braces,
    // dashes) but short enough to reject obvious prose. parseGuid is the arbiter of
    // whether it is really an identity.
    if (len == 0 || len >= 64) {
        return;
    }
    char buf[64];
    std::memcpy(buf, line, len);
    buf[len] = '\0';

    Guid g;
    if (!parseGuid(buf, g)) {
        return;  // not a guid: an unknown line, ignored rather than guessed at
    }
    addGuid(g);  // a null guid is refused by addGuid, so a stored value is always real
}

void UiSettings::parse(const char* text, std::size_t len) {
    if (text == nullptr) {
        return;
    }

    // A parse REPLACES the saved set. The store reads into a live object, and a merge
    // would resurrect a talk the wearer had unsaved and then restarted over.
    mSavedCount = 0;
    mSavedTitleCount = 0;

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
            } else if (keyIs(text + keyBegin, trimmedEnd - keyBegin, kKeyTitle)) {
                // A title-keyed save. Store the RAW title; the matching key is re-derived
                // on load by addTitleSave, so the file carries no derived state that
                // could disagree with the fold.
                char buf[kTitleMax + 1];
                const std::size_t n = valueLen > static_cast<std::size_t>(kTitleMax)
                                    ? static_cast<std::size_t>(kTitleMax) : valueLen;
                std::memcpy(buf, value, n);
                buf[n] = '\0';
                addTitleSave(buf);
            }
            // Every other key, known or not, is ignored: a file a newer version wrote
            // must not stop this one from starting.
        } else {
            // No '=' on the line: the bare-guid form, one saved talk per line. Anything
            // that is not a whole guid is left as an unknown line rather than guessed at.
            parseGuidLine(text + pos, end - pos);
        }

        pos = end + 1;  // past the newline; harmless when end == len
    }
}

std::size_t UiSettings::write(char* out, std::size_t cap) const {
    if (out == nullptr || cap == 0) {
        return 0;
    }

    Writer w {out, cap};

    w.str(kKeyMascots);
    w.ch('=');
    w.str(mMascots ? "on" : "off");
    w.ch('\n');

    // One line per saved talk, canonical lower-case 32-hex, no key: the guid IS the line.
    // Fixed width per line, so a hand-edited file is obviously the right shape or
    // obviously not, and the reader can tell a guid from anything else on the line.
    char hex[kGuidText + 1];
    for (int i = 0; i < mSavedCount; ++i) {
        formatGuid(mSaved[i], hex);
        w.str(hex);
        w.ch('\n');
    }

    // One `title=<raw>` line per title-keyed save, after the guids. The raw title is what
    // is stored; the key is re-derived on load, so the file never carries a fold that
    // could drift from the code's.
    for (int i = 0; i < mSavedTitleCount; ++i) {
        w.str(kKeyTitle);
        w.ch('=');
        w.str(mSavedTitles[i].title);
        w.ch('\n');
    }

    out[w.len] = '\0';
    return w.len;
}

}  // namespace fahrplan
