#include "Schedule.hpp"

#include <cstdlib>
#include <cstring>

namespace fahrplan {
namespace {

// --- text handling ---------------------------------------------------------

// Codes the watch's font cannot draw. The generated faces cover ASCII 0x20-0x7E
// plus the ellipsis, so a UTF-8 umlaut from the feed renders as a missing-glyph
// box (the UNA skill records a `·` doing exactly that). Titles are therefore folded
// to ASCII as they are parsed, which is the only place this can be fixed cheaply.
//
// The mapping is deliberately small and lossy in one direction: German first
// (the congress is in Hamburg and the feed is full of umlauts), then the common
// Latin-1 accents, then a plain '?' for anything else. Silent loss beats a box.
const char* foldCodepoint(uint32_t cp, char* out) {
    switch (cp) {
        case 0x00C4: return "Ae";  case 0x00D6: return "Oe";  case 0x00DC: return "Ue";
        case 0x00E4: return "ae";  case 0x00F6: return "oe";  case 0x00FC: return "ue";
        case 0x00DF: return "ss";  // ß
        case 0x00C9: return "E";   case 0x00E9: return "e";
        case 0x00C8: return "E";   case 0x00E8: return "e";
        case 0x00CA: return "E";   case 0x00EA: return "e";
        case 0x00C1: return "A";   case 0x00E1: return "a";
        case 0x00C0: return "A";   case 0x00E0: return "a";
        case 0x00D3: return "O";   case 0x00F3: return "o";
        case 0x00CD: return "I";   case 0x00ED: return "i";
        case 0x00DA: return "U";   case 0x00FA: return "u";
        case 0x00D1: return "N";   case 0x00F1: return "n";
        case 0x00C7: return "C";   case 0x00E7: return "c";
        case 0x2018: case 0x2019: return "'";
        case 0x201C: case 0x201D: return "\"";
        case 0x201E: return "\"";  // German low quote
        case 0x2013: case 0x2014: return "-";
        case 0x2026: return "...";  // ellipsis: ASCII is safer than the glyph
        case 0x00A0: return " ";    // non-breaking space
        case 0x00AB: case 0x00BB: return "\"";
        case 0x20AC: return "EUR";
        default:
            if (cp < 0x80) { out[0] = static_cast<char>(cp); out[1] = '\0'; return out; }
            return "?";
    }
}

// Decodes UTF-8 from `src` and writes ASCII into `dst` (capacity `cap`, excluding
// the NUL). Never writes more than `cap` bytes; stops at the first codepoint that
// would not fit rather than emitting a partial multi-byte sequence, so the result is
// always valid text.
void foldToAscii(char* dst, std::size_t cap, const char* src) {
    std::size_t w = 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(src);
    while (*p != 0) {
        uint32_t cp = *p;
        int extra = 0;
        if (cp >= 0xF0) { cp &= 0x07; extra = 3; }
        else if (cp >= 0xE0) { cp &= 0x0F; extra = 2; }
        else if (cp >= 0xC0) { cp &= 0x1F; extra = 1; }
        else if (cp >= 0x80) { ++p; continue; }  // stray continuation byte: drop it

        bool ok = true;
        for (int i = 1; i <= extra; ++i) {
            if ((p[i] & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (p[i] & 0x3F);
        }
        p += (ok ? extra : 0) + 1;
        if (!ok) continue;  // malformed sequence: skip one byte and resync

        char buf[8];
        const char* mapped = foldCodepoint(cp, buf);
        for (std::size_t i = 0; mapped[i] != '\0'; ++i) {
            if (w >= cap) { dst[w] = '\0'; return; }
            dst[w++] = mapped[i];
        }
    }
    dst[w] = '\0';
}

// Windows a folded label: collapse runs of spaces and trim both ends. Feed titles
// arrive with stray whitespace and newlines.
void collapseSpaces(char* s) {
    std::size_t r = 0, w = 0;
    while (s[r] == ' ' || s[r] == '\t') ++r;  // leading
    bool pendingSpace = false;
    for (; s[r] != '\0'; ++r) {
        if (s[r] == ' ' || s[r] == '\t') { pendingSpace = true; continue; }
        if (pendingSpace && w > 0) s[w++] = ' ';
        pendingSpace = false;
        s[w++] = s[r];
    }
    s[w] = '\0';
}

// --- tokens ----------------------------------------------------------------

char* nextToken(char** cursor) {
    char* s = *cursor;
    while (*s == ' ' || *s == '\t') ++s;
    if (*s == '\0') { *cursor = s; return nullptr; }
    char* start = s;
    while (*s != '\0' && *s != ' ' && *s != '\t') ++s;
    if (*s != '\0') { *s = '\0'; ++s; }
    *cursor = s;
    return start;
}

// The remainder of the line with leading space trimmed - for free-text fields.
char* restOfLine(char* s) {
    while (*s == ' ' || *s == '\t') ++s;
    std::size_t n = std::strlen(s);
    while (n > 0 && (s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == ' ')) s[--n] = '\0';
    return s;
}

bool parseInt64(const char* s, int64_t* out) {
    if (s == nullptr || *s == '\0') return false;
    char* end = nullptr;
    long long v = std::strtoll(s, &end, 10);
    if (end == s || *end != '\0') return false;
    *out = static_cast<int64_t>(v);
    return true;
}

bool parseInt(const char* s, int* out) {
    int64_t v = 0;
    if (!parseInt64(s, &v)) return false;
    *out = static_cast<int>(v);
    return true;
}

// "HH:MM" and nothing else: two digits, a colon, two digits, with a real clock range.
// The bridge promises that shape, and junk where a time is expected would be shown to
// the user AS a time, so anything else is rejected and counted rather than stored.
bool isClockTime(const char* s) {
    if (s == nullptr || std::strlen(s) != kWhenMax) return false;
    if (s[2] != ':') return false;
    const char* digits = "0123456789";
    if (std::strchr(digits, s[0]) == nullptr || std::strchr(digits, s[1]) == nullptr ||
        std::strchr(digits, s[3]) == nullptr || std::strchr(digits, s[4]) == nullptr) {
        return false;
    }
    const int hh = (s[0] - '0') * 10 + (s[1] - '0');
    const int mm = (s[3] - '0') * 10 + (s[4] - '0');
    return hh < 24 && mm < 60;
}

}  // namespace

// --- Schedule --------------------------------------------------------------

void Schedule::clear() {
    conf_ = Conference{};
    talkCount_ = 0;
    roomCount_ = 0;
    trackCount_ = 0;
    errors_ = 0;
    truncated_ = false;
}

bool Schedule::parseRoom(char* rest) {
    char* cursor = rest;
    char* idxTok = nextToken(&cursor);
    const char* name = restOfLine(cursor);
    int idx = 0;
    if (idxTok == nullptr || !parseInt(idxTok, &idx) || idx < 0 || idx >= kMaxRooms) {
        ++errors_;
        return false;
    }
    foldToAscii(rooms_[idx], kRoomNameMax, name);
    collapseSpaces(rooms_[idx]);
    if (idx + 1 > roomCount_) roomCount_ = idx + 1;
    return true;
}

bool Schedule::parseTrack(char* rest) {
    char* cursor = rest;
    char* idxTok = nextToken(&cursor);
    const char* name = restOfLine(cursor);
    int idx = 0;
    if (idxTok == nullptr || !parseInt(idxTok, &idx) || idx < 0 || idx >= kMaxTracks) {
        ++errors_;
        return false;
    }
    foldToAscii(tracks_[idx], kTrackNameMax, name);
    collapseSpaces(tracks_[idx]);
    if (idx + 1 > trackCount_) trackCount_ = idx + 1;
    return true;
}

bool Schedule::parseConf(char* rest) {
    char* cursor = rest;
    const char* acronym = nextToken(&cursor);
    const char* startTok = nextToken(&cursor);
    const char* endTok = nextToken(&cursor);
    const char* tz = restOfLine(cursor);

    int64_t begin = 0, end = 0;
    if (acronym == nullptr || !parseInt64(startTok, &begin) || !parseInt64(endTok, &end)) {
        ++errors_;
        return false;
    }
    foldToAscii(conf_.acronym, kAcronymMax, acronym);
    collapseSpaces(conf_.acronym);
    foldToAscii(conf_.tzName, kTzNameMax, tz);
    conf_.startEpoch = begin;
    conf_.endEpoch = end;
    conf_.present = true;
    return true;
}

bool Schedule::parseGuidLine(char* rest) {
    char* cursor = rest;
    const char* idxTok = nextToken(&cursor);
    const char* guidTok = nextToken(&cursor);

    // Keyed by the talk's position, like WHEN and DAY. The INDEX is not the identity - it
    // is how this record finds the talk it is about, and a programme that reorders its
    // talks simply relocates the record with them.
    int idx = 0;
    if (idxTok == nullptr || !parseInt(idxTok, &idx) || idx < 0 || idx >= talkCount_) {
        ++errors_;
        return false;
    }

    // A guid we cannot read leaves hasGuid false rather than storing part of one. Half an
    // identity is worse than none: it would match the wrong talk, whereas a talk with no
    // identity can simply not be saved and the app can say so.
    Guid g;
    if (guidTok == nullptr || !parseGuid(guidTok, g)) {
        ++errors_;
        return false;
    }

    talks_[idx].guid = g;
    talks_[idx].hasGuid = true;
    return true;
}

bool Schedule::parseTalk(char* rest) {
    char* cursor = rest;
    const char* startTok = nextToken(&cursor);
    const char* durTok = nextToken(&cursor);
    const char* roomTok = nextToken(&cursor);
    const char* trackTok = nextToken(&cursor);
    const char* codeTok = nextToken(&cursor);
    const char* title = restOfLine(cursor);

    int64_t start = 0;
    int dur = 0, room = -1, track = -1;

    // The start is essential: without it the talk cannot be placed in time at all.
    if (!parseInt64(startTok, &start)) {
        ++errors_;
        return false;
    }
    // The duration is advisory. A junk value means "length unknown", not "drop the
    // talk" - a session with a missing duration is still a session someone may be
    // walking to, so it is listed with a zero-length (instant) span.
    if (!parseInt(durTok, &dur)) dur = 0;
    // Duration is advisory: a bad one gives a zero-length talk, which still lists.
    if (dur < 0 || dur > 24 * 60) dur = 0;
    if (!parseInt(roomTok, &room) || room < 0 || room >= kMaxRooms) room = -1;
    if (!parseInt(trackTok, &track) || track < 0 || track >= kMaxTracks) track = -1;

    if (talkCount_ >= kMaxTalks) {
        // Dropped, not fatal - but it means the caller should not trust the list to
        // be complete, so say so rather than silently showing a partial programme.
        truncated_ = true;
        return false;
    }

    Talk& t = talks_[talkCount_];
    // The talk array is reused across parses (clear() only resets the count), so the
    // display time has to be cleared here: it is the one field written by a LATER line
    // (WHEN), and a reloaded file that sends no WHEN would otherwise leave the previous
    // file's clock time standing against a different talk.
    t.when[0] = '\0';
    t.startEpoch = start;
    t.durationMin = static_cast<uint16_t>(dur);
    t.roomIdx = static_cast<int16_t>(room);
    t.trackIdx = static_cast<int16_t>(track);
    foldToAscii(t.code, kCodeMax, codeTok == nullptr ? "" : codeTok);
    collapseSpaces(t.code);
    foldToAscii(t.title, kTitleMax, title);
    collapseSpaces(t.title);
    ++talkCount_;
    return true;
}

// `WHEN <talkIndex> <HH:MM>` - the display time, sent by the bridge because the watch
// cannot format a local time itself. The index refers to a talk already parsed, since
// the bridge emits every WHEN after every TALK, so an index matching no talk is junk
// rather than a forward reference. Either kind of bad line is counted as an error and
// dropped: the talk stays listed, it just falls back to a relative time.
bool Schedule::parseWhen(char* rest) {
    char* cursor = rest;
    const char* idxTok = nextToken(&cursor);
    const char* timeTok = nextToken(&cursor);

    int idx = -1;
    if (!parseInt(idxTok, &idx) || idx < 0 || idx >= talkCount_) {
        ++errors_;
        return false;
    }
    if (!isClockTime(timeTok)) {
        ++errors_;
        return false;
    }

    std::strncpy(talks_[idx].when, timeTok, kWhenMax);
    talks_[idx].when[kWhenMax] = '\0';
    return true;
}

bool Schedule::parseDay(char* rest) {
    char* cursor = rest;
    const char* idxTok  = nextToken(&cursor);
    const char* dayTok  = nextToken(&cursor);

    int idx = -1;
    if (!parseInt(idxTok, &idx) || idx < 0 || idx >= talkCount_) {
        ++errors_;
        return false;
    }

    // 1-based and small: a conference with more than 99 days is not a conference, and a 0
    // or a negative would mean "unknown", which the Talk struct already uses for empty.
    int day = 0;
    if (!parseInt(dayTok, &day) || day < 1 || day > 99) {
        ++errors_;
        return false;
    }

    talks_[idx].day = static_cast<uint8_t>(day);
    return true;
}

bool Schedule::parse(const char* data, std::size_t len) {
    clear();
    if (data == nullptr || len == 0) return false;

    // One line buffer, static, reused for every line: 64 KB does not belong on the
    // stack of a device with kilobytes of RAM, and the parse is not reentrant anyway.
    static char line[kScheduleFileMax + 1];
    std::size_t w = 0;
    bool sawHeader = false;

    for (std::size_t i = 0; i <= len; ++i) {
        const char c = (i < len) ? data[i] : '\n';  // the sentinel flushes the last line
        if (c != '\n') {
            if (c != '\r' && w < kScheduleFileMax) line[w++] = c;
            continue;
        }

        line[w] = '\0';
        w = 0;
        if (line[0] == '\0') continue;

        // Tokenise once and dispatch on the record type, rather than peeking and then
        // re-parsing: the earlier version copied the line twice just to find out what
        // it was, which is both wasteful and easy to get wrong.
        char* cursor = line;
        char* kind = nextToken(&cursor);
        if (kind == nullptr || kind[0] == '#') continue;

        if (!sawHeader) {
            // First real record must be the version banner. An unknown version is
            // refused outright: reading a future format with today's rules could
            // produce a plausible-but-wrong programme, which is worse than none.
            if (std::strcmp(kind, "FAHRPLAN") != 0) { ++errors_; return false; }
            int version = 0;
            if (!parseInt(nextToken(&cursor), &version) || version != kFormatVersion) {
                ++errors_;
                return false;
            }
            sawHeader = true;
            continue;
        }

        if (std::strcmp(kind, "CONF") == 0) parseConf(cursor);
        else if (std::strcmp(kind, "ROOM") == 0) parseRoom(cursor);
        else if (std::strcmp(kind, "TRACK") == 0) parseTrack(cursor);
        else if (std::strcmp(kind, "TALK") == 0) parseTalk(cursor);
        else if (std::strcmp(kind, "WHEN") == 0) parseWhen(cursor);
        else if (std::strcmp(kind, "DAY") == 0) parseDay(cursor);
        else if (std::strcmp(kind, "GUID") == 0) parseGuidLine(cursor);
        // Anything else is ignored, so a newer bridge can add records freely.
    }

    // "Do I understand this?" is the question a parser answers, and a version banner we
    // know is the whole of it. Whether the programme contains any TALKS is a different
    // question, and one the caller can ask at any time via talkCount() - so it does not
    // belong in this result.
    //
    // This used to be `sawHeader && loaded()`, which made a well-formed programme that
    // happens to carry no talks a PARSE FAILURE. That is precisely the state the app ships
    // in before the congress publishes its feed (see scripts/bake-schedule.py), so the one
    // programme most expected was the one the parser rejected: "the programme is not out
    // yet" could not be expressed as a valid programme, only as a fault.
    //
    // The version check above is untouched. Reading a future format with today's rules
    // could produce a plausible-but-wrong programme, and that is still refused outright.
    return sawHeader;
}

int Schedule::talkIndexAfter(int64_t epoch) const {
    int best = -1;
    for (int i = 0; i < talkCount_; ++i) {
        if (talks_[i].startEpoch < epoch) continue;
        if (best < 0 || talks_[i].startEpoch < talks_[best].startEpoch) best = i;
    }
    return best;
}

}  // namespace fahrplan
