#include "SnapshotBuilder.hpp"

#include <cstdio>
#include <cstring>

#include "NowNext.hpp"

namespace fahrplan {

namespace {

// Copies at most `cap - 1` bytes and always terminates. Titles arrive from a feed we do
// not control, so every copy into a fixed field has to be bounded - a long title is
// expected, not exceptional.
/// Truncate to a field, MARKED when it had to cut: the tail becomes "...".
///
/// A silent cut is the display lying about what it holds. The detail screen printed
/// "Wie wir die Demokratie vor dem Algorithm" for a title that continues "...Algorithmus
/// retten", and "Algorithm" reads as a complete word - so nothing told the wearer that
/// text was missing, and the same talk appeared with a different cut on Home, in the list
/// and here. Home already marked it (its label uses the dot mode); the messages carried a
/// bare cut to everything else.
///
/// `cap` is the buffer size including the terminator, matching copyTrunc.
void copyTruncMarked(char* dst, std::size_t cap, const char* src)
{
    if (cap == 0) {
        return;
    }
    std::snprintf(dst, cap, "%s", src);   // bounded, and always terminated
    if (src != nullptr && cap > 4 && std::strlen(src) > cap - 1) {
        dst[cap - 4] = '.';
        dst[cap - 3] = '.';
        dst[cap - 2] = '.';
    }
}

void copyTrunc(char* dst, std::size_t cap, const char* src) {
    if (cap == 0) return;
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

int toFilterIndex(uint8_t roomFilter) {
    return (roomFilter == fahrplan::Message::kAllRooms) ? -1 : static_cast<int>(roomFilter);
}

int toTrackIndex(uint8_t trackFilter) {
    return (trackFilter == fahrplan::Message::kAllTracks) ? -1 : static_cast<int>(trackFilter);
}

// The one place "does this talk pass the filter" is decided. -1 on either axis means
// "any". The three builders share it so a talk admitted by the list is admitted by the
// detail: buildDetail indexes the FILTERED sequence, and if the two disagreed a row
// would open the wrong talk.
bool passesFilter(const fahrplan::Talk& t, int room, int track) {
    if (room  >= 0 && t.roomIdx  != room)  return false;
    if (track >= 0 && t.trackIdx != track) return false;
    return true;
}

}  // namespace

void buildSnapshot(const Schedule& s,
                   int64_t nowEpoch,
                   uint8_t roomFilter,
                   bool inputTruncated,
                   bool stale,
                   uint32_t rev,
                   fahrplan::Message::Snapshot& out,
                   uint8_t trackFilter) {
    using namespace fahrplan::Message;

    // Reset everything the caller may have set, so a reused message object cannot leak
    // stale text into a new snapshot.
    out.rev            = rev;
    out.generatedEpoch = static_cast<uint32_t>(nowEpoch);
    out.roomFilter     = roomFilter;
    out.current        = -1;
    out.next           = -1;
    out.talkCount      = static_cast<uint16_t>(s.talkCount() > 0xFFFF ? 0xFFFF : s.talkCount());
    out.startsInMin    = 0;
    out.remainingMin   = 0;
    out.flags          = 0;
    out.progressPct    = 0;
    out.runningNow     = 0;
    out.currentTitle[0] = '\0';
    out.currentRoom[0]  = '\0';
    out.nextTitle[0]    = '\0';
    out.nextRoom[0]     = '\0';

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);
    out.trackFilter  = trackFilter;
    const NowNext n = computeNowNext(s, nowEpoch, filter, track);

    if (n.empty)          out.flags |= FLAG_EMPTY;
    if (n.nothingNow)     out.flags |= FLAG_NOTHING_NOW;
    if (n.beforeConference) out.flags |= FLAG_BEFORE_CONF;
    if (n.conferenceOver) out.flags |= FLAG_CONF_OVER;
    if (inputTruncated)   out.flags |= FLAG_INPUT_TRUNCATED;
    if (stale)            out.flags |= FLAG_STALE;

    out.current      = static_cast<int16_t>(n.current);
    out.next         = static_cast<int16_t>(n.next);
    out.progressPct  = n.progressPct;
    out.remainingMin = static_cast<int16_t>(n.remainingMin);
    out.startsInMin  = static_cast<uint16_t>(n.startsInMin);
    out.runningNow   = n.runningNow;

    if (n.current >= 0 && n.current < s.talkCount()) {
        const Talk& t = s.talk(n.current);
        copyTruncMarked(out.currentTitle, kTitleChars, t.title);
        copyTrunc(out.currentRoom, kRoomChars, s.roomName(t.roomIdx));
    }
    if (n.next >= 0 && n.next < s.talkCount()) {
        const Talk& t = s.talk(n.next);
        copyTruncMarked(out.nextTitle, kTitleChars, t.title);
        copyTrunc(out.nextRoom, kRoomChars, s.roomName(t.roomIdx));
    }
}

void buildListPage(const Schedule& s,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint16_t first,
                   uint32_t rev,
                   fahrplan::Message::ListPage& out) {
    using namespace fahrplan::Message;

    out.rev        = rev;
    out.roomFilter = roomFilter;
    // The filter this page was built with, reported back so the page can describe itself.
    // Leaving it unset left the field at the message's default (kAllTracks) while the
    // CONTENT was correctly filtered - so the list could not tell which track it was
    // showing, and anything reading this field (the stale-page guard, the hint that names
    // the active filter) got "all tracks" every time. A builder that filters by a field
    // has to state it as well as use it.
    out.trackFilter = trackFilter;
    out.first      = first;
    out.count      = 0;
    out.total      = 0;

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);

    uint16_t matched = 0;  // position within the FILTERED sequence
    uint8_t  filled  = 0;  // items written into this page

    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (!passesFilter(t, filter, track)) continue;

        if (matched >= first && filled < kListPageItems) {
            ListPage::Item& it = out.items[filled];
            it.startEpoch = static_cast<uint32_t>(t.startEpoch);
            it.durMin     = t.durationMin;
            // -1 becomes 0 rather than 255: a talk with no room should render as "no
            // room", and 255 already means "all rooms" in this field's vocabulary.
            it.roomIdx    = static_cast<uint8_t>(t.roomIdx < 0 ? 0 : t.roomIdx);
            it.flags      = 0;
            copyTruncMarked(it.title, kItemTitleChars, t.title);
            // The bridge's display time, in the compact form the message has room for.
            // The GUI cannot derive it from the epoch - formatting a local time needs
            // the tz database the watch does not have - so it has to travel.
            const int whenMin = t.whenMinutes();
            it.whenMin = (whenMin < 0) ? kWhenNone : static_cast<uint16_t>(whenMin);
            ++filled;
        }
        ++matched;
    }

    out.total = matched;  // total matches, not page size - the GUI needs it to size the scrollbar
    out.count = filled;
}

bool buildDetail(const Schedule& s,
                 uint8_t roomFilter,
                 uint8_t trackFilter,
                 uint16_t index,
                 uint32_t rev,
                 fahrplan::Message::Detail& out) {
    using namespace fahrplan::Message;

    out.rev      = rev;
    out.index    = index;
    out.durMin   = 0;
    out.whenMin  = kWhenNone;
    out.roomIdx  = 0;
    out.flags    = 0;
    out.day      = 0;
    out.title[0] = '\0';
    out.room[0]  = '\0';
    out.track[0] = '\0';
    // Cleared here and filled in by the SERVICE, not by this builder: the names live on
    // the flash and are read by index, and this function is deliberately pure (no
    // filesystem). Clearing it is still this function's job - a reused message object
    // must not answer with the previous talk's speakers.
    out.speakers[0] = '\0';

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);

    uint16_t matched = 0;  // position within the FILTERED sequence, as buildListPage counts
    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (!passesFilter(t, filter, track)) continue;

        if (matched == index) {
            copyTruncMarked(out.title, kDetailTitleChars, t.title);
            if (t.roomIdx >= 0) {
                copyTrunc(out.room, kRoomChars, s.roomName(t.roomIdx));
                out.roomIdx = static_cast<uint8_t>(t.roomIdx);
            }
            // The track, which the feed carried and this screen never showed. A talk with
            // no track (an older bridge, or a programme that has none) leaves it empty and
            // the screen omits the field rather than printing a stray separator.
            if (t.trackIdx >= 0) {
                copyTrunc(out.track, sizeof out.track, s.trackName(t.trackIdx));
            }
            // The day, when the bridge counted one. 0 means "the programme has one day, or
            // the bridge is older than this field", and the screen then shows the time
            // alone rather than a "Day 0".
            out.day = t.day;
            out.durMin = t.durationMin;
            // Same reason the page carries it: formatting a local time needs the tz
            // database the watch does not have, so the bridge's minutes travel.
            const int whenMin = t.whenMinutes();
            out.whenMin = (whenMin < 0) ? kWhenNone : static_cast<uint16_t>(whenMin);
            return true;
        }
        ++matched;
    }

    return false;  // past the end: `out` stays empty rather than describing the wrong talk
}

bool resolveTalkIndex(const Schedule& s,
                      uint8_t roomFilter,
                      uint8_t trackFilter,
                      uint16_t index,
                      int* outGlobal) {
    if (outGlobal == nullptr) {
        return false;
    }
    *outGlobal = -1;

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);

    uint16_t matched = 0;
    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (!passesFilter(t, filter, track)) continue;
        if (matched == index) {
            *outGlobal = i;
            return true;
        }
        ++matched;
    }
    return false;
}

}  // namespace fahrplan
