#include "SnapshotBuilder.hpp"

#include <cstdio>
#include <cstring>

#include "NowNext.hpp"

namespace fahrplan {

namespace {

/// Truncate to a field, MARKED when it had to cut: the tail becomes "...".
///
/// A silent cut is the display lying about what it holds. The detail screen printed
/// "Wie wir die Demokratie vor dem Algorithm" for a title that continues "...Algorithmus
/// retten", and "Algorithm" reads as a complete word - so nothing told the user that
/// text was missing, and the same talk appeared with a different cut on Home, in the list
/// and here. Home already marked it (its label uses the dot mode); the messages carried a
/// bare cut to everything else.
///
/// The rule now lives in Messages.hpp (fahrplan::copyTruncMarked) because the GUI's list
/// row cuts a title too, and both must cut it the same way.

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
// The day filter is a property of the VIEW rather than of a call: every builder in this file
// filters the same programme under the same three axes, and threading a fourth parameter
// through eight signatures would touch every test for no gain. One variable, one setter, and
// the service changes it when the user picks a day.
namespace {
uint8_t gDayFilter = fahrplan::Message::kAllDays;
}

bool passesFilter(const fahrplan::Talk& t, int room, int track) {
    if (room  >= 0 && t.roomIdx  != room)  return false;
    if (track >= 0 && t.trackIdx != track) return false;
    // Talk::day is 1-based as the feed sent it (see Schedule.hpp), so it compares DIRECTLY
    // with the filter. An earlier version added one, which made "Day 3" show Day 2's talks.
    if (gDayFilter != fahrplan::Message::kAllDays && t.day != gDayFilter) {
        return false;
    }
    return true;
}

// The one place "is this talk in the sequence the list is walking" is decided: the room
// and track filters, AND the mode. Separate from passesFilter because the detail needs
// both questions answered: "is this talk in the programme under these filters" (a
// property of the talk) and "is it in the list right now" (a property of the view).
//
// The saved mode DOES compose with the filters: saved answers WHICH TALKS, the day and the
// track answer WHICH PART OF THE PROGRAMME, and a wheel that shows the tracks has to mean
// them - the user said so: "when saved only is selected, i dont see any categories
// anymore". For one release it did not compose, because composing silently emptied the
// list (a day left on D3 met a saved talk on D2); that is answered by the empty state
// naming the filter that emptied it, not by ignoring the filter.
bool inSequence(const fahrplan::Talk& t, const fahrplan::UiSettings& ui, int room, int track,
                bool savedMode, int64_t nowEpoch)
{
    if (savedMode && !ui.isSaved(t.guid)) {
        return false;
    }
    if (!passesFilter(t, room, track)) {
        return false;
    }
    // A talk whose end is at or before the snapshot instant is past. A talk still running
    // (end > now) stays in the list; the setting hides only what has genuinely finished.
    if (ui.hidePast() && t.endEpoch() <= nowEpoch) {
        return false;
    }
    return true;
}

bool savedModeOf(uint8_t mode) { return mode == fahrplan::Message::kListModeSaved; }

}  // namespace

// Outside the anonymous namespace on purpose: this is the day axis' public surface. Inside it
// the two functions would have internal linkage and the service's call would not link - which
// is how this was caught.
void setDayFilter(uint8_t day)
{
    gDayFilter = day;
}

uint8_t dayFilter()
{
    return gDayFilter;
}

void buildSnapshot(const Schedule& s,
                   int64_t nowEpoch,
                   uint8_t roomFilter,
                   bool inputTruncated,
                   bool stale,
                   uint32_t rev,
                   fahrplan::Message::Snapshot& out,
                   uint8_t trackFilter,
                   uint8_t dayFilter,
                   const UiSettings* ui,
                   uint8_t mode,
                   int walkOffset) {
    using namespace fahrplan::Message;

    // Reset everything the caller may have set, so a reused message object cannot leak
    // stale text into a new snapshot.
    out.rev            = rev;
    out.generatedEpoch = static_cast<uint32_t>(nowEpoch);
    out.roomFilter     = roomFilter;
    out.dayFilter      = dayFilter;
    out.dayTalkCount   = 0;
    out.listMode       = mode;
    out.hidePast       = (ui == nullptr || ui->hidePast()) ? 1 : 0;
    out.savedCount     = (ui != nullptr)
                             ? static_cast<uint16_t>(ui->savedCount() > 0xFFFF
                                                         ? 0xFFFF : ui->savedCount())
                             : 0;
    out.pastListCount  = 0;
    out.current        = -1;
    out.next           = -1;
    out.talkCount      = static_cast<uint16_t>(s.talkCount() > 0xFFFF ? 0xFFFF : s.talkCount());
    out.startsInMin    = 0;
    out.remainingMin   = 0;
    out.flags          = 0;
    out.progressPct    = 0;
    out.runningNow     = 0;
    out.currentDay     = 0;
    out.nextDay        = 0;
    out.currentTitle[0] = '\0';
    out.currentRoom[0]  = '\0';
    out.nextTitle[0]    = '\0';
    out.nextRoom[0]     = '\0';

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);
    out.trackFilter  = trackFilter;
    // kAllDays is 255, which is not a day: it has to become -1 here or every Home would ask
    // for "day 255" and find nothing.
    const int day = (dayFilter == kAllDays) ? -1 : static_cast<int>(dayFilter);
    // The hero walks the SAME set the list walks: with Saved only on, only the saved talks
    // (by guid) under the active filters. An unsaved talk must not be pulled in just
    // because it starts soonest - that is the defect the switch existed to fix.
    const bool saved = savedModeOf(mode);
    const NowNext n = computeNowNext(s, nowEpoch, filter, track, day, ui, saved, walkOffset);

    // How many talks the active set holds under the filters, ignoring the clock. The hero
    // needs it when current and next are both empty: a filtered day with talks says
    // "Nothing more on D3", one with none says "No talks on D3"; under Saved only the same
    // count separates saved talks that are all over ("Nothing more saved") from marks the
    // filter hides ("none here") or marks the programme no longer contains ("gone"). A
    // separate loop because computeNowNext only reports what is running or upcoming.
    int matched = 0;
    int pastList = 0;
    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (saved && (ui == nullptr || !ui->isSaved(t.guid))) continue;
        if (filter >= 0 && t.roomIdx != filter) continue;
        if (track  >= 0 && t.trackIdx != track)  continue;
        if (day    >= 0 && static_cast<int>(t.day) != day) continue;
        ++matched;
        if (ui != nullptr && ui->hidePast() && t.endEpoch() <= nowEpoch) {
            ++pastList;
        }
    }
    out.dayTalkCount = static_cast<uint8_t>(matched > 255 ? 255 : matched);
    out.pastListCount = static_cast<uint16_t>(pastList > 0xFFFF ? 0xFFFF : pastList);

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
    // computeNowNext leaves this at 0 when there is no next talk; a negative value (the
    // talk already started between the computation and now) becomes 0, which Home prints
    // as "starting now". The field is 32-bit so 86400 min (60 days) is carried exactly
    // rather than wrapping at 65535 min (45.5 days) - see Snapshot::startsInMin.
    out.startsInMin  = (n.startsInMin > 0) ? static_cast<uint32_t>(n.startsInMin) : 0u;
    out.runningNow   = n.runningNow;

    if (n.current >= 0 && n.current < s.talkCount()) {
        const Talk& t = s.talk(n.current);
        out.currentDay = t.day;
        copyTruncMarked(out.currentTitle, kTitleChars, t.title);
        copyTrunc(out.currentRoom, kRoomChars, s.roomName(t.roomIdx));
    }
    if (n.next >= 0 && n.next < s.talkCount()) {
        const Talk& t = s.talk(n.next);
        out.nextDay = t.day;
        copyTruncMarked(out.nextTitle, kTitleChars, t.title);
        copyTrunc(out.nextRoom, kRoomChars, s.roomName(t.roomIdx));
    }
}

void buildListPage(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t first,
                   uint32_t rev,
                   fahrplan::Message::ListPage& out,
                   int64_t nowEpoch) {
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
    // The mode the page was built with, reported back for the same reason the filters
    // are: a page that filters by a field has to state it as well as use it, or the
    // screen cannot tell which view it is drawing.
    out.mode       = mode;
    out.first      = first;
    out.count      = 0;
    out.total      = 0;

    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);
    const bool saved = savedModeOf(mode);

    uint16_t matched = 0;  // position within the FILTERED sequence
    uint8_t  filled  = 0;  // items written into this page
    uint16_t savedCount = 0;  // saved talks in the whole schedule, filters ignored

    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        // Counted BEFORE the filter. The empty state has to be able to say "3 saved, none
        // here" instead of "nothing saved", which is what made the user answer "but i
        // have saved talks".
        if (ui.isSaved(t.guid)) ++savedCount;
        if (!inSequence(t, ui, filter, track, saved, nowEpoch)) continue;

        if (matched >= first && filled < kListPageItems) {
            ListPage::Item& it = out.items[filled];
            it.startEpoch = static_cast<uint32_t>(t.startEpoch);
            it.durMin     = t.durationMin;
            // -1 becomes 0 rather than 255: a talk with no room should render as "no
            // room", and 255 already means "all rooms" in this field's vocabulary.
            it.roomIdx    = static_cast<uint8_t>(t.roomIdx < 0 ? 0 : t.roomIdx);
            // The saved mark travels with every row, in both modes: it costs nothing (the
            // byte was already there for per-talk flags) and it lets the whole-programme
            // list show WHICH of the talks in front of the user are already in their
            // day, without a second round trip per row. A talk is marked by its guid.
            it.flags      = ui.isSaved(t.guid)
                                ? static_cast<uint8_t>(ITEM_SAVED) : 0;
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
    out.savedTotal = savedCount;
    out.count = filled;
}

bool buildDetail(const Schedule& s,
                 const UiSettings& ui,
                 uint8_t roomFilter,
                 uint8_t trackFilter,
                 uint8_t mode,
                 uint16_t index,
                 uint32_t rev,
                 fahrplan::Message::Detail& out,
                 int64_t nowEpoch) {
    const int talkIdx = talkIndexAt(s, ui, roomFilter, trackFilter, mode, index, nowEpoch);
    if (talkIdx < 0) {
        // Past the end of the sequence: `out` stays EMPTY rather than describing the wrong
        // talk. The caller still sends it - the screen asked about a row it was showing,
        // and an empty answer tells it so where silence would leave it waiting.
        using namespace fahrplan::Message;
        out.rev      = rev;
        out.index    = index;
        out.talkIdx  = kNotInSequence;
        out.durMin   = 0;
        out.whenMin  = kWhenNone;
        out.roomIdx  = 0;
        out.flags    = 0;
        out.day      = 0;
        out.title[0] = '\0';
        out.room[0]  = '\0';
        out.track[0] = '\0';
        return false;
    }
    return buildDetailAt(s, ui, roomFilter, trackFilter, mode,
                         static_cast<uint16_t>(talkIdx), rev, out, nowEpoch);
}

int talkIndexAt(const Schedule& s,
                const UiSettings& ui,
                uint8_t roomFilter,
                uint8_t trackFilter,
                uint8_t mode,
                uint16_t filteredIndex,
                int64_t nowEpoch) {
    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);
    const bool saved = savedModeOf(mode);

    uint16_t matched = 0;
    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (!inSequence(t, ui, filter, track, saved, nowEpoch)) continue;
        if (matched == filteredIndex) {
            return i;
        }
        ++matched;
    }
    return -1;
}

int filteredIndexOf(const Schedule& s,
                    const UiSettings& ui,
                    uint8_t roomFilter,
                    uint8_t trackFilter,
                    uint8_t mode,
                    int talkIdx,
                    int64_t nowEpoch) {
    if (talkIdx < 0 || talkIdx >= s.talkCount()) {
        return -1;
    }
    const int filter = toFilterIndex(roomFilter);
    const int track  = toTrackIndex(trackFilter);
    const bool saved = savedModeOf(mode);

    uint16_t matched = 0;
    for (int i = 0; i <= talkIdx; ++i) {
        const Talk& t = s.talk(i);
        if (!inSequence(t, ui, filter, track, saved, nowEpoch)) continue;
        if (i == talkIdx) {
            return static_cast<int>(matched);
        }
        ++matched;
    }
    return -1;
}

bool buildDetailAt(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t talkIdx,
                   uint32_t rev,
                   fahrplan::Message::Detail& out,
                   int64_t nowEpoch) {
    using namespace fahrplan::Message;

    // The talk's place in the list, which may be nowhere: unsaving a talk while the list
    // walks only saved talks takes it out of the sequence the user is looking at, and
    // saying so (kNotInSequence) is better than naming a position that now holds a
    // different talk.
    const int place = filteredIndexOf(s, ui, roomFilter, trackFilter, mode,
                                      static_cast<int>(talkIdx), nowEpoch);

    out.rev      = rev;
    out.index    = (place < 0) ? kNotInSequence : static_cast<uint16_t>(place);
    out.talkIdx  = talkIdx;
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

    if (talkIdx >= static_cast<uint16_t>(s.talkCount())) {
        return false;  // no such talk
    }

    const Talk& t = s.talk(talkIdx);
    copyTruncMarked(out.title, kDetailTitleChars, t.title);
    if (t.roomIdx >= 0) {
        // Marked, not silently cut: a room name the field cannot hold now says so. The feed's
        // names are short ("0 access" .. "4 modify"), so this fires only for a programme with
        // longer stage names - which is exactly when the user needs to know.
        copyTruncMarked(out.room, kRoomChars, s.roomName(t.roomIdx));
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
    out.day    = t.day;
    out.durMin = t.durationMin;
    // Same reason the page carries it: formatting a local time needs the tz
    // database the watch does not have, so the bridge's minutes travel.
    const int whenMin = t.whenMinutes();
    out.whenMin = (whenMin < 0) ? kWhenNone : static_cast<uint16_t>(whenMin);
    // The saved mark, so the screen that can change it can also draw it. Read from the
    // same set the list pages over, so the row and the screen it opens cannot disagree.
    if (ui.isSaved(t.guid)) {
        out.flags |= ITEM_SAVED;
    }
    return true;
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
