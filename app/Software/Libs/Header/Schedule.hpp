// The compact schedule the bridge writes and the watch reads.
//
// WHY A CUSTOM TEXT FORMAT AND NOT JSON
// -------------------------------------
// The bridge has Python's json and a real timezone database; the watch has neither.
// Two consequences shaped this format:
//
//  1. **Times are epoch seconds, not "HH:MM".** The feed publishes local wall-clock
//     times with no offset (`start: "11:30"`, timezone given once for the whole
//     conference). Resolving that to an absolute instant needs a tz database and DST
//     rules, which the watch does not have and cannot afford. So the bridge does it,
//     and the watch only ever compares integers. This also makes "now" a subtraction
//     instead of a calendar problem.
//
//  2. **Line-oriented text, one record per line.** Parsing is then a tokeniser with
//     no recursion, no allocation and no failure mode where a truncated file yields
//     plausible garbage: a partial final line simply fails to parse and is dropped.
//     JSON would need a streaming parser and a heap budget on a device where both
//     are scarce.
//
// FORMAT v1 (LF-separated; `#` starts a comment; unknown record types are ignored,
// so a newer bridge can add fields without breaking an older watch)
//
//     FAHRPLAN 1
//     CONF <acronym> <startEpoch> <endEpoch> <tzName>
//     ROOM <index> <name>
//     TRACK <index> <name>
//     TALK <startEpoch> <durationMin> <roomIdx> <trackIdx> <code> <title>
//     WHEN <talkIndex> <HH:MM>
//     PERSON <talkIndex> <names>
//
// WHEN and PERSON are separate record types rather than fields on TALK for one reason:
// "unknown record types are ignored" is a promise about RECORDS, not about fields. A
// watch that predates them skips these lines; a watch that met an unrecognised seventh
// TALK field would swallow it into the title, which is the string nobody would notice
// was wrong. Both index the talk's position in the TALK sequence.
//
// The final field on ROOM/TRACK/TALK is the remainder of the line, so names and
// titles may contain spaces. Indexes are explicit rather than positional because the
// talk lines need to reference rooms that were declared earlier in the file.
//
// WHY `WHEN` IS ITS OWN RECORD TYPE AND NOT A FIELD ON `TALK`
// -----------------------------------------------------------
// The promise above is about record TYPES, not about fields on an existing record. A
// seventh token on TALK would be invisible to a watch that predates it: that watch
// reads the line as "code, then the remainder is the title", so a leading time would
// be swallowed into the title - the one string on screen nobody would notice was
// wrong. An unknown RECORD, by contrast, is ignored, which is exactly the right
// treatment for a time an older watch cannot show. `talkIndex` is the position of the
// talk in the TALK sequence, so every WHEN line follows the talks it refers to.
//
// The time is text ("11:30") for the mirror image of the reason the TALK times are
// epochs: the feed publishes local wall-clock times, the bridge resolves them to
// instants with a real tz database, and the watch - which has neither - can only echo
// the wall-clock string back.

#pragma once

#include <cstddef>
#include <cstdint>

#include "Guid.hpp"
#include "Limits.hpp"

namespace fahrplan {

struct Talk {
    int64_t startEpoch = 0;    // seconds since the Unix epoch, UTC
    uint16_t durationMin = 0;  // whole minutes
    int16_t roomIdx = -1;      // index into rooms(), or -1
    int16_t trackIdx = -1;     // index into tracks(), or -1
    char code[kCodeMax + 1] = {0};
    char title[kTitleMax + 1] = {0};

    // The talk's identity, from its own `GUID <index> <guid>` record rather than a field
    // on the TALK line - the same shape `when` and `day` use, and for the same reason: a
    // record that refers to a talk by its position keeps the talk line's format stable, so
    // an older bridge that sends no guid produces talks that simply cannot be saved rather
    // than talks whose fields have shifted by one.
    //
    // hasGuid is a separate flag, not `guid.isNull()`. An all-zero guid is a valid parse of
    // a string a feed could legitimately send, and "I was given no identity" is a different
    // statement from "I was given an identity that happens to be zero".
    Guid guid {};
    bool hasGuid = false;
    bool hasIdentity() const { return hasGuid && !guid.isNull(); }

    // The feed's local wall-clock time ("11:30") as the bridge sent it, or empty when
    // it sent none - an older bridge, or a talk whose time it could not resolve. The
    // screens then fall back to a relative time, which needs no tz database.
    char when[kWhenMax + 1] = {0};

    bool hasWhen() const { return when[0] != '\0'; }

    // The conference day this talk falls on, 1-based, or 0 when the bridge sent none - an
    // older bridge, or a one-day programme, where the number would be noise on every
    // screen. Its own record type for the same reason `when` is: on a four-day conference
    // "11:30" alone cannot say which day it belongs to, and the watch cannot derive it
    // without the tz database it does not have.
    uint8_t day = 0;

    // The display time as minutes since local midnight, or -1 when the bridge sent
    // none. The GUI message carries this form rather than the text because the message
    // pool leaves room for 2 bytes and not 6 (see Messages.hpp); the parser has already
    // enforced HH:MM, so this is exact.
    int whenMinutes() const {
        if (when[0] == '\0') return -1;
        return (when[0] - '0') * 600 + (when[1] - '0') * 60 +
               (when[3] - '0') * 10 + (when[4] - '0');
    }

    int64_t endEpoch() const { return startEpoch + static_cast<int64_t>(durationMin) * 60; }

    // True when `epoch` falls inside this talk's half-open interval [start, end).
    //
    // The end is EXCLUSIVE so that two back-to-back talks are never both "current";
    // that is the whole reason for writing it this way rather than with <=.
    //
    // A zero-length talk (a missing or junk duration in the feed) is treated as an
    // instant at its start, because the alternative - never current, for any value of
    // `epoch` - would make it invisible on the watch after it had been listed.
    bool coversEpoch(int64_t epoch) const {
        if (durationMin == 0) return epoch == startEpoch;
        return epoch >= startEpoch && epoch < endEpoch();
    }
};

struct Conference {
    char acronym[kAcronymMax + 1] = {0};
    char tzName[kTzNameMax + 1] = {0};
    int64_t startEpoch = 0;
    int64_t endEpoch = 0;
    bool present = false;  // a CONF line was seen
};

class Schedule {
public:
    // Parses `data` (length `len`, need not be NUL-terminated). Returns true when a
    // usable schedule was read; `errors()` then reports how many lines were rejected
    // without making the whole parse fail, because losing one talk is better than
    // showing nothing.
    bool parse(const char* data, std::size_t len);

    void clear();

    int talkCount() const { return talkCount_; }
    const Talk& talk(int i) const { return talks_[i]; }
    // Index of the soonest talk starting at or after `fromIndex`'s start, or -1.
    int talkIndexAfter(int64_t epoch) const;

    int roomCount() const { return roomCount_; }
    const char* roomName(int i) const {
        return (i >= 0 && i < roomCount_) ? rooms_[i] : "";
    }
    int trackCount() const { return trackCount_; }
    const char* trackName(int i) const {
        return (i >= 0 && i < trackCount_) ? tracks_[i] : "";
    }

    const Conference& conference() const { return conf_; }

    int errors() const { return errors_; }
    bool truncated() const { return truncated_; }

private:
    bool parseTalk(char* rest);
    bool parseWhen(char* rest);

    /// `DAY <talkIndex> <dayNumber>` - the conference day a talk falls on, 1-based.
    bool parseDay(char* rest);

    /// `GUID <talkIndex> <guid>` - a talk's identity. Its own record rather than a field on
    /// the TALK line, so the talk line's shape cannot shift under an older bridge.
    bool parseGuidLine(char* rest);
    bool parseRoom(char* rest);
    bool parseTrack(char* rest);
    bool parseConf(char* rest);

    Conference conf_;
    Talk talks_[kMaxTalks];
    int talkCount_ = 0;
    char rooms_[kMaxRooms][kRoomNameMax + 1] = {{0}};
    int roomCount_ = 0;
    char tracks_[kMaxTracks][kTrackNameMax + 1] = {{0}};
    int trackCount_ = 0;
    int errors_ = 0;
    bool truncated_ = false;
};

}  // namespace fahrplan
