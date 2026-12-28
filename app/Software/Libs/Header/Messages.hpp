// The app's own message contract between the GUI process and the service process.
//
// The GUI never reads the schedule file and never does date maths: the service owns
// both and pushes a finished answer. That split is what keeps the GUI process simple
// enough to redraw at 60fps on a 240x240 panel, and it means the interesting logic
// lives in one place that host tests can reach.
//
// All messages ride the kernel's pool, hence the size ceiling. The static_asserts
// below are not decoration - they are what turns "the message silently failed to
// allocate on the device" into a compile error.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "SDK/Messages/MessageBase.hpp"
#include "SDK/Messages/MessageTypes.hpp"
#include "Guid.hpp"
#include "Limits.hpp"

#pragma pack(push, 4)

namespace fahrplan {
namespace Message {

// --- GUI -> Service ---
constexpr SDK::MessageType::Type REQUEST_STATE = 0x00000001;  // ask for a fresh snapshot
constexpr SDK::MessageType::Type SET_ROOM      = 0x00000002;  // filter to one room
constexpr SDK::MessageType::Type REQUEST_LIST  = 0x00000003;  // ask for one page of upcoming talks
constexpr SDK::MessageType::Type RELOAD        = 0x00000004;  // re-read the file from disk
constexpr SDK::MessageType::Type REQUEST_DETAIL = 0x00000005;  // ask for one talk in full
constexpr SDK::MessageType::Type SET_MASCOTS    = 0x00000006;  // the boot-screen mascots on/off
constexpr SDK::MessageType::Type SET_TRACK      = 0x00000007;  // filter to one track
constexpr SDK::MessageType::Type REQUEST_TRACKS = 0x00000008;  // ask for the track list
constexpr SDK::MessageType::Type SET_SAVED       = 0x00000009;  // mark a talk saved (or unsave it)
constexpr SDK::MessageType::Type SET_LIST_MODE   = 0x0000000A;  // which set the list walks
constexpr SDK::MessageType::Type USER_ACTIVE    = 0x0000000C;  // a button was pressed
constexpr SDK::MessageType::Type SET_DAY        = 0x0000000D;  // filter to one congress day
constexpr SDK::MessageType::Type CLEAR_SAVED    = 0x0000000E;  // forget every saved talk
constexpr SDK::MessageType::Type SET_SAVED_AT   = 0x0000000F;  // save/unsave the talk at a list row
constexpr SDK::MessageType::Type SET_HIDE_PAST  = 0x00000016;  // hide ended talks from the list
constexpr SDK::MessageType::Type NEXT_EVENT     = 0x00000017;  // Home's DOWN: day step before the congress, next event after

// --- Service -> GUI ---
constexpr SDK::MessageType::Type SNAPSHOT  = 0x00000010;
constexpr SDK::MessageType::Type LIST_PAGE = 0x00000011;
constexpr SDK::MessageType::Type STATUS    = 0x00000012;  // load result, for the error line
constexpr SDK::MessageType::Type DETAIL    = 0x00000013;  // one talk, full title
constexpr SDK::MessageType::Type TRACKS    = 0x00000014;  // a page of track names
constexpr SDK::MessageType::Type DETAIL_IDENTITY = 0x00000015;  // the guid of the last Detail's talk

// --- Enums ---
// 255 means "no filter". Kept as a byte rather than a signed short so the sentinel is
// unambiguous: a room index is never negative, and -1 as a uint8_t is 255 anyway.
constexpr uint8_t kAllRooms = 255;
// The track sentinel. Its own constant rather than reusing kAllRooms: the two filters
// are independent, and one name for both invites a caller to set the wrong one.
constexpr uint8_t kAllTracks = 255;
// The day filter is 1-based (Day 1..N) so the value can be shown as-is, with its own
// sentinel rather than 0 - a zero would read as "no day" and silently empty the list.
constexpr uint8_t kAllDays = 255;
// "the next day, you work it out": the GUI asked the service to step the day because the
// count of days lives in the schedule, and the GUI's copy of it is only as fresh as the
// last status - which the service suppresses when nothing changed. One value, computed
// where the data is, instead of a second copy of the calendar in the view.
constexpr uint8_t kNextDay = 254;

// --- The list's view mode: which SET of talks the list walks ---
//
// Not a filter. The room and track filters narrow the programme; the mode chooses
// between the programme and the user's own selection from it. Keeping them apart
// matters, because they compose - the programme can be filtered by track AND the
// user's day can be a separate view - and a single enum trying to be both would have
// to decide what "all rooms" means for a saved talk.
//
// The mode is the SERVICE's, like the filters: it is what pages the list, and one copy
// of it is one place to be wrong.
constexpr uint8_t kListModeAll   = 0;  // the programme, in time order
constexpr uint8_t kListModeSaved = 1;  // "my day": only the talks the user marked

// The Detail's `index` when the talk exists but is not in the sequence the list is
// currently walking - unsaving a talk while the list is showing only saved talks, which
// is a thing the user can do on purpose. 65535 rather than 0: index 0 is a real talk,
// and a screen that treated "not there" as "the first one" would show the wrong talk.
constexpr uint16_t kNotInSequence = 0xFFFF;

// A talk's own flags, wherever one is described (the list row, the detail screen).
// The saved mark travels with the talk rather than as a separate set of indices: the
// GUI then needs no copy of the user's set and cannot disagree with the service
// about it, and a saved bit costs nothing - both messages already had a spare byte for
// per-talk flags.
enum TalkFlags : uint8_t {
    ITEM_SAVED = 1 << 0,  // the user marked this talk to walk the day with
};

enum SnapshotFlags : uint8_t {
    FLAG_NOTHING_NOW      = 1 << 0,
    FLAG_BEFORE_CONF      = 1 << 1,
    FLAG_CONF_OVER        = 1 << 2,
    FLAG_EMPTY            = 1 << 3,
    FLAG_INPUT_TRUNCATED  = 1 << 4,
    FLAG_STALE            = 1 << 5,  // showing a previous load after a failed one
    FLAG_MASCOTS_OFF      = 1 << 6,  // the user turned the boot-screen mascots off
    // The "next" talk shown on Home is one the wearer saved, so the pill reads SAVED.
    //
    // IN ALL-TALKS MODE IT IS A LABEL, NOT A SELECTION RULE. Home's hero is then always the
    // next UPCOMING talk - the earliest start after now among the filtered talks, saved or
    // not. It used to be replaced by the earliest SAVED talk ahead, which made saving a later
    // talk displace an earlier unsaved one (the opening ceremony vanished from Home the
    // moment a later talk was saved). Saving must not reorder the schedule under the wearer;
    // it only changes what the mark says about the talk already there.
    //
    // WITH SAVED ONLY ON the saved set IS the selection: the snapshot's current/next are
    // chosen from the saved talks under the active filters (see Snapshot::listMode and
    // buildSnapshot), so the talk this flag names is the one the wearer asked to see.
    //
    // BIT 7 IS THE ONLY ONE LEFT, and it is the right one only because 0..6 are taken. This
    // flag used to live OUTSIDE this enum, as `constexpr uint8_t kFlagNextSaved = 0x02` -
    // which is FLAG_BEFORE_CONF, so before the congress opened every wearer read "SAVED"
    // over a talk they had never marked, and after it started the same bit meant something
    // else. A flag byte whose bits are declared in two places is a byte whose bits collide;
    // they are declared here now, and every bit of every flag byte in this header is listed
    // here or in TalkFlags.
    FLAG_NEXT_SAVED       = 1 << 7,
};

// The bits of one byte must be one set. These are cheap and they are the sentence above.
static_assert(FLAG_NEXT_SAVED != FLAG_BEFORE_CONF, "FLAG_NEXT_SAVED reuses a bit");
static_assert((FLAG_NEXT_SAVED & (FLAG_NOTHING_NOW | FLAG_BEFORE_CONF | FLAG_CONF_OVER |
                                  FLAG_EMPTY | FLAG_INPUT_TRUNCATED | FLAG_STALE |
                                  FLAG_MASCOTS_OFF)) == 0,
              "FLAG_NEXT_SAVED collides with a SnapshotFlags bit");


// How many titles a list page carries. Fixed by the pool ceiling, not by preference.
//
// 3, not 5, and that is a deliberate trade of ROWS for CHARACTERS. The arithmetic: an
// item costs (8 + title + 2) rounded to 4, the page header is ~44, so at 5 items a title
// could only be 22 characters - and a congress talk title runs to about 38. At 3 items
// the cap can be the FULL kTitleChars (40), which fits a whole title on two wrapped lines
// of the 66px row.
//
// So: 3 rows that each show a readable title, instead of 5 that each cut it in half.
// Garmin's own guidance for round watches is to keep text short "or have it flow across
// multiple pages" - this is that, and the list scrolls to the rest.
//
// PROVENANCE OF THE 216-BYTE CEILING - because 216 is the APP's number, not the kernel's.
//
// The kernel's message pools go up to 256 bytes, per the SDK itself:
//   Examples/Apps/ClockfacePeak/Software/Libs/Header/Commands.hpp:210
//     "The kernel's message pools top out at 256 bytes", with static_asserts at 256.
//   Examples/Apps/ClockfaceConsole/Software/Libs/Header/Commands.hpp:129 says the same.
//   Docs/Examples/Alarm-Architecture.md:452 places a 134-byte message in "Pool 3 (256)".
// Measured on the host, sizeof(ListPage) as it stands is 208 bytes (64-bit; ~200 in the
// watch's 32-bit layout, which is the "200 of 216" this comment used to cite unverified).
//
// So the cap is CONSERVATIVE by about 40 bytes against the documented ceiling, and 4 items
// at the full 40 characters would come to ~252 - inside 256. Whether to take that is
// UNVERIFIED in both directions, and the simulator cannot settle it: its allocator is a
// plain new[] with no pool at all (SDK Docs/Simulator.md:585 - "The simulator's message
// pool has no size limit, so a message too large for the watch's pools still arrives in
// the simulator"). Raising the cap on simulator evidence alone would be shipping an
// unverified claim on a device nobody here can test, so it stays at 216 until someone can
// check it on hardware. The 312 below is the 64-bit figure for 5 items.
// 2 rows, not 3 - and the rows are the reason. The user looked at a row that said "The big
// lobby hack? EU Digital Omnib..." with nothing else on it and asked why the title is not
// shown whole when the space is free. The arithmetic that decides: an item costs
// (8 + title + 2) rounded to 4 and the page header is ~44, so at 216 bytes
//   3 items -> title <= 47 characters (a 40C3 title runs to 74, so it was cut)
//   2 items -> title <= 81 characters (covers the programme, longest is 74)
// Two readable rows beat three that each halve a title; the list scrolls, the titles do not
// come back.
constexpr uint8_t kListPageItems = 2;   // two full titles per page - see below
constexpr uint8_t kTitleChars    = 40;
constexpr uint8_t kRoomChars     = 12;   // "distribute" fits; the 40C3 stages are one word
// A page item carries only enough of a title to RECOGNISE a talk. Bounded by the pool
// ceiling described above, not by taste: five items at kTitleChars (40) overflow it
// (312 > 216). The full title reaches the screen that can show it through a separate
// single-talk message - see Message::Detail - because one 40-char title fits where five
// do not.
// The FULL title, matching kTitleChars. With kListPageItems at 3 a 40-char title fits the
// page; at 5 it did not, which is why this was once 22. If you raise kListPageItems, this
// must come down again - the two are one decision, and the static_assert below is what
// will tell you.
// 70: the row is the whole page - two of them, not three - and the user asked why a row
// that had the screen to itself still said "The big lobby hack? EU Digital Omnib...". The
// arithmetic: item = (8 + title + 2) rounded to 4, header ~44, so 2 x (10 + 76) + 44 = 216
// exactly. 70 holds every title in the programme but the one 74-character outlier.
constexpr uint8_t kItemTitleChars = 70;

/// Copy `src` into `dst` (a buffer of `cap` bytes INCLUDING the terminator), MARKING the cut
/// when there was one: the last three visible characters become "...".
///
/// A silent cut is the display lying about what it holds - "Algorithm" reads as a whole word
/// when the title continues "Algorithmus". This lives beside the field sizes it serves
/// because more than one place cuts text and they must all cut it the same way: the snapshot
/// builder (Home, the list page, the Detail) and the list row's wrap in the GUI. `cap` is the
/// buffer size, matching copyTrunc.
inline void copyTruncMarked(char* dst, std::size_t cap, const char* src)
{
    if (dst == nullptr || cap == 0) {
        return;
    }
    std::snprintf(dst, cap, "%s", (src == nullptr) ? "" : src);
    if (src != nullptr && cap > 4 && std::strlen(src) > cap - 1) {
        dst[cap - 4] = '.';
        dst[cap - 3] = '.';
        dst[cap - 2] = '.';
    }
}

/// Wrap a list ROW's title: `perLine` characters on each of at most `maxLines` lines, broken
/// at a space, and MARKED with "..." on the last line when the title did not fit.
///
/// It lives here, beside kItemTitleChars and copyTruncMarked, because it is a CUT - and a cut
/// that cannot be tested is a cut that silently stops marking. The GUI's ListScreen draws
/// what this returns; app/Tests/Host/listrowcut_test.cpp proves the marker, on the same
/// budget the row uses.
///
/// The budget is the GLASS, not the label: the wheel draws through Draw::label, which sets
/// LV_LABEL_LONG_CLIP, and the label is 240 px wide inside a 216 px circle - so the overflow
/// lands off-panel entirely. An explicit '\n' is honoured even under CLIP, which is why the
/// break is computed here rather than left to the widget.
///
/// `suffix` (optional, e.g. " saved") is appended to the LAST line and the last line gives
/// up `strlen(suffix)` characters of its budget to make room for it, so the whole line still
/// fits the same glass width. The row uses this to carry a mark when the tip line beneath
/// the title is dropped (a three-line title has no room for the tip).
inline std::size_t wrapRowTitle(char* dst, std::size_t cap, const char* src,
                                std::size_t perLine, int maxLines,
                                const char* suffix = nullptr)
{
    if (dst == nullptr || cap == 0) {
        return 0;
    }
    dst[0] = '\0';
    if (src == nullptr) {
        return 0;
    }

    const std::size_t suffixLen = (suffix != nullptr) ? std::strlen(suffix) : 0;

    std::size_t out = 0;
    std::size_t pos = 0;
    int lines = 0;
    const std::size_t len = std::strlen(src);

    for (int line = 0; line < maxLines && pos < len; ++line) {
        std::size_t budget = perLine;
        // The last line carries the suffix, so it also pays for it. Keep at least one
        // character of title (plus the "..." that may mark a cut) so a long suffix can
        // never collapse the line.
        if (suffixLen > 0 && line == maxLines - 1 && budget > suffixLen + 4) {
            budget -= suffixLen;
        }

        const std::size_t remaining = len - pos;
        std::size_t take = (remaining <= budget) ? remaining : budget;
        ++lines;

        // Back up to a space if this line is not taking the whole remainder. A word longer
        // than a line is taken whole rather than emitting an empty line.
        if (take < remaining) {
            std::size_t sp = take;
            while (sp > 0 && src[pos + sp] != ' ') {
                --sp;
            }
            if (sp > 0) {
                take = sp;
            }
        }

        for (std::size_t k = 0; k < take && out + 2 < cap; ++k) {
            dst[out++] = src[pos + k];
        }
        pos += take;
        while (pos < len && src[pos] == ' ') {
            ++pos;                              // swallow the break space
        }
        if (pos < len && line + 1 < maxLines && out + 1 < cap) {
            dst[out++] = '\n';
        }
    }
    if (out < cap) {
        dst[out] = '\0';
    }

    // TRUNCATED: the last line says so, through the marker the message fields use. Without
    // this a row ended mid-sentence ("KI-Bullshit im Beruf - und was man als Betriebsrat")
    // and read as a complete title.
    if (pos < len && out > 0) {
        std::size_t lineStart = out;
        while (lineStart > 0 && dst[lineStart - 1] != '\n') {
            --lineStart;                        // the last line's first character
        }
        const std::size_t lineLen = out - lineStart;
        if (lineLen >= 5) {
            // The line PLUS the text that did not fit, so copyTruncMarked has something
            // longer than the budget to cut: it then writes exactly `lineLen` characters,
            // the last three of them "...". (Handing it only the line would make the line
            // shorter than the budget it had, for no reason.)
            char line[160];
            std::snprintf(line, sizeof line, "%s %s", dst + lineStart, src + pos);
            copyTruncMarked(dst + lineStart, lineLen + 1, line);
            out = lineStart + std::strlen(dst + lineStart);
            dst[out] = '\0';
        }
    }

    if (suffixLen > 0 && lines > 0 && out > 0) {
        const std::size_t now = std::strlen(dst);
        if (now + suffixLen < cap) {
            std::memcpy(dst + now, suffix, suffixLen + 1);
        }
    }
    return static_cast<std::size_t>(lines);
}

/// Wrap the CURSOR row's title the way ListScreen draws it, including the saved mark.
///
/// A title that fits in one or two lines shows its time (and " - saved") in the tip line
/// beneath it. A title that needs the THIRD line has no room for the tip line at all -
/// the wheel puts the tip where the third line already sits - so the saved mark used to
/// vanish with it (a three-line saved talk looked unsaved on the list). Here the mark moves
/// into the title instead: " saved" is appended to the last line, and that line's budget is
/// reduced by the same amount so the row still fits the glass.
///
/// `savedMark` is the row's ITEM_SAVED flag in programme mode (false in "my day", where
/// every row is saved and the header already says so).
inline std::size_t wrapCursorRowTitle(char* dst, std::size_t cap, const char* src,
                                      std::size_t perLine, bool savedMark)
{
    if (dst == nullptr || cap == 0) {
        return 0;
    }
    dst[0] = '\0';
    std::size_t lines = wrapRowTitle(dst, cap, src, perLine, 3);
    if (savedMark && lines > 2) {
        dst[0] = '\0';
        lines = wrapRowTitle(dst, cap, src, perLine, 3, " saved");
    }
    return lines;
}

/// The Detail's title field. Bigger than kTitleChars because there is room: the Detail
/// message is one talk, not a page of them, and it measured 148 of its 216-byte ceiling
/// with the track and the day already added. At kTitleMax (64) - the wire's own ceiling,
/// so nothing longer can arrive - it comes to 172 bytes.
///
/// The point of the size is that this screen can show a whole title. The Snapshot keeps
/// its 40 because it carries TWO titles (current and next) and has no room to grow, and
/// its label marks a cut with dots.
// 144, and the number is an ARITHMETIC result rather than a wish. Measured on the host
// (64-bit, where this header is compiled for the tests): MessageBase is 40 bytes, the eight
// scalar fields above it end at offset 55, and the four text fields follow back to back.
// The ceiling is 216, so title + room + track + speakers <= 161 characters, and every byte
// spent here is a byte taken from those three:
//
//   55 + 144 (title) + 12 (room) + 1 (track) + 4 (speakers) = 216 exactly
//
// 144 is the longest title in the committed programme (132) plus 12 characters of margin.
// The three fields paid for it, and what each of them now is - and is not - is stated on
// its own constant below. On the watch (32-bit) MessageBase is 32 bytes, so sizeof(Detail)
// there is 208 of the 216 the pool allows: the 8-byte difference is the two 64-bit pointers
// the host pays and the watch does not.
constexpr uint8_t kDetailTitleChars = 144;

/// The Detail's speaker field: a talk's speakers as the bridge joins them
/// ("Constanze Kurz, Linus Neumann"), or empty when it sent none.
///
/// 4, and this is the field that paid most of the title's 52 bytes. The arithmetic above is
/// the whole reason: a 144-character title plus the room leaves 5 characters for the credit
/// and the track together. A credit is still worth carrying rather than dropping - the
/// screen behind L1 says "these people are not on this talk" if the field is empty, which
/// would be a lie for 202 of the 204 talks - so the field holds the marker copyTruncMarked
/// writes and nothing else: "..." on the Speakers screen, which is the truth (there IS a
/// credit; there is no room for it here) and is exactly the visible cut this card is about.
/// A companion message for the credit is the fix, and it is not this card's to add.
constexpr uint8_t kSpeakerNamesChars = 4;

/// The Detail's track field: the talk's track, WHOLE.
///
/// kTrackNameMax (32) is the wire's ceiling for a track name, set by the parser, and this
/// field holds all of it. It was briefly 21 characters - the room the talk's 16-byte guid
/// was given when the Detail carried it - but the identity does NOT belong on the message
/// that RENDERS the detail. That message needs one thing about the saved set: whether the
/// talk IS saved, a bool (the flags byte below already carries it). The guid belongs on the
/// message that NAMES the talk, which is SetSaved. So the guid left this message, the track
/// field is whole again, and the room the track needs is what the pool actually had.
// 1, i.e. the field is EMPTY, and that is the last byte the title could take. It held 16
// (one word of the strand, which the screen rendered as "Ethics"), and the screen now draws
// no track word at all: the same fact is already stated on every screen that leads here -
// the list header names the active track filter, and the picker names all of them - so this
// is the cheapest field to give up, and it was given up rather than cut into a stub that
// would read "Ethi..." forever. TrackNameMax is untouched: the PICKER reads the full name
// from the schedule, not from this message.
constexpr uint8_t kDetailTrackChars = 1;

// The display time, as minutes since local midnight (0..1439), or kWhenNone when the
// bridge sent none. A uint16 and not the "11:30" text the wire carries: the item has
// exactly 2 spare bytes before the message stops fitting the pool, and the parser has
// already enforced the HH:MM shape, so minutes are an exact, lossless form of it.
constexpr uint16_t kWhenNone = 0xFFFF;

struct RequestState : public SDK::MessageBase {
    RequestState() : SDK::MessageBase(REQUEST_STATE) {}
};

/// "Someone is using the app." Sent on every key press, because scrolling never asks the
/// service for anything - so a backlight armed only on show died in the middle of reading,
/// which is exactly what the user reported ("turns off pretty quickly still").
struct UserActive : public SDK::MessageBase {
    UserActive() : SDK::MessageBase(USER_ACTIVE) {}
};
static_assert(sizeof(RequestState) <= 216, "RequestState exceeds the message pool");

struct SetRoom : public SDK::MessageBase {
    uint8_t room;  // kAllRooms for no filter
    SetRoom() : SDK::MessageBase(SET_ROOM), room(kAllRooms) {}
    explicit SetRoom(uint8_t r) : SDK::MessageBase(SET_ROOM), room(r) {}
};
static_assert(sizeof(SetRoom) <= 216, "SetRoom exceeds the message pool");

struct SetDay : public SDK::MessageBase {
    uint8_t day;  // kAllDays for no filter, else 1..N
    SetDay() : SDK::MessageBase(SET_DAY), day(kAllDays) {}
    explicit SetDay(uint8_t d) : SDK::MessageBase(SET_DAY), day(d) {}
};
static_assert(sizeof(SetDay) <= 216, "SetDay exceeds the message pool");

/// GUI -> Service: Home's DOWN button.
///
/// ONE button with a state-dependent meaning. Before the congress opens it is still the
/// day step (Home's hint says "DOWN day"), the same cycle the Filter screen's day control
/// drives; once the congress has started it is the next event ("DOWN next") and the day
/// filter must NOT move. The SERVICE decides which meaning applies - it owns the clock and
/// the schedule, so a snapshot one tick behind the opening banner cannot make Home send the
/// command for the wrong state; the hint is drawn from the same FLAG_BEFORE_CONF the
/// decision uses. The Filter screen keeps sending SetDay; this message is Home's alone.
struct NextEvent : public SDK::MessageBase {
    NextEvent() : SDK::MessageBase(NEXT_EVENT) {}
};
static_assert(sizeof(NextEvent) <= 216, "NextEvent exceeds the message pool");

struct SetTrack : public SDK::MessageBase {
    uint8_t track;  // kAllTracks for no filter
    SetTrack() : SDK::MessageBase(SET_TRACK), track(kAllTracks) {}
    explicit SetTrack(uint8_t t) : SDK::MessageBase(SET_TRACK), track(t) {}
};
static_assert(sizeof(SetTrack) <= 216, "SetTrack exceeds the message pool");

// GUI -> Service: mark one talk saved, or unmark it.
//
// Identified by its GUID, not by its index in the schedule. A schedule position is not
// an identity: the feed is revised, and a talk that is dropped or moved shifts every
// later position, so an index-keyed save would silently come to name a different talk.
// The guid is derived from the talk itself (a UUID v5), so it survives a revision - which
// is the whole reason the saved set is keyed by identity and not by place.
//
// The desired STATE travels, not a "toggle": a message delivered twice then sets the
// same value twice, where a toggle would undo itself.
struct SetSaved : public SDK::MessageBase {
    Guid    guid;
    uint8_t on;

    SetSaved() : SDK::MessageBase(SET_SAVED), guid(), on(0) {}
    SetSaved(const Guid& g, uint8_t state)
        : SDK::MessageBase(SET_SAVED), guid(g), on(state) {}
};
static_assert(sizeof(SetSaved) <= 216, "SetSaved exceeds the message pool");

// GUI -> Service: the same save/unsave, addressed by a row in the CURRENT filtered list
// instead of by guid. The list screen does not carry an item's guid - ListPage is full
// at the pool ceiling and two guids are 32 bytes it does not have - so the service
// translates the row through the same talkIndexAt() rule that built the page. It is
// used only by the hold-SELECT gesture on the list; the detail screen still names its
// talk by guid through SetSaved.
//
// The desired state travels here too, not a toggle: the row's saved flag the wearer saw
// at press time is inverted by the GUI and sent as the state to write.
struct SetSavedAt : public SDK::MessageBase {
    uint16_t index;   // filtered row index the GUI was showing
    uint8_t  on;

    SetSavedAt() : SDK::MessageBase(SET_SAVED_AT), index(0), on(0) {}
    SetSavedAt(uint16_t row, uint8_t state)
        : SDK::MessageBase(SET_SAVED_AT), index(row), on(state) {}
};
static_assert(sizeof(SetSavedAt) <= 216, "SetSavedAt exceeds the message pool");

// GUI -> Service: which set the list should walk. See the mode constants above.
struct SetListMode : public SDK::MessageBase {
    uint8_t mode;

    explicit SetListMode(uint8_t m) : SDK::MessageBase(SET_LIST_MODE), mode(m) {}
};

/// Forget every saved talk, all of them keyed on their guid. Carries nothing: the act is
/// the whole message, and a payload would invite a "clear only these" that nobody asked
/// for. The screen that sends it has already asked twice.
struct ClearSaved : public SDK::MessageBase {
    ClearSaved() : SDK::MessageBase(CLEAR_SAVED) {}
};
static_assert(sizeof(SetListMode) <= 216, "SetListMode exceeds the message pool");

struct RequestList : public SDK::MessageBase {
    uint16_t first;  // index of the first talk to include
    RequestList() : SDK::MessageBase(REQUEST_LIST), first(0) {}
    explicit RequestList(uint16_t f) : SDK::MessageBase(REQUEST_LIST), first(f) {}
};
static_assert(sizeof(RequestList) <= 216, "RequestList exceeds the message pool");

struct Reload : public SDK::MessageBase {
    Reload() : SDK::MessageBase(RELOAD) {}
};
static_assert(sizeof(Reload) <= 216, "Reload exceeds the message pool");

// The whole "what is happening" answer, pre-computed. Everything the main screen
// draws is in here, so drawing never has to consult a clock or the schedule.
//: Snapshot.flags bit: the next upcoming talk shown on Home is one the wearer saved.
/// In all-talks mode the hero is the next upcoming talk, saved or not, and this bit only
/// names it so Home can show SAVED instead of NEXT; with Saved only on, the saved set is
/// the selection and the hero is the next SAVED talk (see SnapshotFlags::FLAG_NEXT_SAVED).
///
/// An ALIAS of SnapshotFlags::FLAG_NEXT_SAVED, not a value of its own: this constant used to
/// be `0x02`, which is FLAG_BEFORE_CONF, so every wearer read "SAVED" over a talk they had
/// not marked all the way up to the opening. The name stays because it is how the GUI asks
/// the question; the bit is declared with the other bits.
constexpr uint8_t kFlagNextSaved = FLAG_NEXT_SAVED;


struct Snapshot : public SDK::MessageBase {
    uint32_t rev;             // bumps on every new snapshot; the GUI redraws on change
    uint32_t generatedEpoch;  // when the service computed this, so the GUI can age it

    int16_t current;   // talk index, or -1
    int16_t next;      // talk index, or -1
    uint16_t talkCount;
    // Minutes from `generatedEpoch` until `next` starts, rounded up. 32-bit on purpose:
    // 16 bits held at most 65535 minutes (45 days 11 h 15 min), so a programme opened
    // more than 45 days early wrapped and printed a plausible, wrong countdown instead
    // of "in 60 days" (60 days = 86400 min). 32 bits hold 4294967295 min = ~2.98 million
    // days - far past any difference the epoch arithmetic can produce. The pool has room:
    // Snapshot is 176 bytes against the 216-byte ceiling (was 172 with the 16-bit field).
    uint32_t startsInMin;
    int16_t remainingMin;
    uint8_t roomFilter;
    uint8_t trackFilter;
    // Which day this snapshot was built for: kAllDays, or 1..N. The day filter was already
    // applied to current/next when this message was made, but it did not travel with them:
    // Home took the active day from the separate Status stream, which can arrive a message
    // later. A snapshot that states its own day lets the hero decide between a talk and
    // the "nothing more on D3" state without racing the Status that names the day.
    uint8_t dayFilter;
    // How many talks pass the room, track and day filters AND belong to the active list
    // mode (so under Saved only: saved talks only), IGNORING the clock (clamped to 255).
    // With no current and no next talk on a filtered day, this tells an empty day ("No
    // talks on D3") from one whose talks have all finished ("Nothing more on D3"); under
    // Saved only the same distinction answers "N saved, none here" / "N saved, gone" from
    // "Nothing more saved".
    uint8_t dayTalkCount;
    uint8_t flags;
    uint8_t progressPct;
    uint8_t runningNow;
    // The DAY of the talk in currentTitle, 1-based, 0 when there is none. Home prints it in
    // front of the countdown; until this existed the screen printed the FILTER's day instead,
    // so a user on Day 3 was told "D3 - in 14 days" about a talk on Day 1.
    uint8_t currentDay;
    // The day of nextTitle. Home shows the next talk while nothing is running, so it needs
    // that talk's day too - the same field for both was the bug that made it say Day 1.
    uint8_t nextDay;
    // Which list mode this snapshot was built for: kListModeAll (the whole programme) or
    // kListModeSaved (only the wearer's saved talks). Home's hero was computed under it -
    // current and next are saved talks when this says saved - so the screen draws the
    // matching empty-state wording from the same field instead of guessing from the mode it
    // last asked for.
    uint8_t listMode;
    // Whether ended talks are hidden from the list. Home already excludes past talks from
    // current/next; this preference makes the list and its empty states agree with it,
    // and it is reported here so the GUI never has to keep a second copy of the setting.
    uint8_t hidePast;
    // How many talks are saved, by guid. The filter screen prints it on the "Clear saved"
    // row, and it is the only place the user can see the size of their own curation
    // without opening the list.
    uint16_t savedCount;

    // Talks in the active list set (mode + filters) that are already over and are hidden
    // because Hide past is on. The list's empty state needs it to tell "all talks past"
    // from "nothing scheduled" or "marks gone"; it sits here, not in ListPage, because the
    // page had reached the message pool's ceiling exactly.
    uint16_t pastListCount;

    char currentTitle[kTitleChars];
    char currentRoom[kRoomChars];
    char nextTitle[kTitleChars];
    char nextRoom[kRoomChars];

    Snapshot()
        : SDK::MessageBase(SNAPSHOT)
        , rev(0), generatedEpoch(0), current(-1), next(-1), talkCount(0), startsInMin(0)
        , remainingMin(0), roomFilter(kAllRooms), trackFilter(kAllTracks), dayFilter(kAllDays)
        , dayTalkCount(0), flags(0)
        , progressPct(0), runningNow(0), currentDay(0), nextDay(0), listMode(kListModeAll)
        , hidePast(1), savedCount(0), pastListCount(0)
    {
        currentTitle[0] = '\0';
        currentRoom[0]  = '\0';
        nextTitle[0]    = '\0';
        nextRoom[0]     = '\0';
    }
};
static_assert(sizeof(Snapshot) <= 216, "Snapshot exceeds the message pool");

// The list screen's data, one page at a time: the pool is far too small to carry the
// whole programme, and paging also means the GUI only ever allocates for what is on
// screen.
// How many track names one TRACKS message carries.
//
// Paged for the same reason the talk list is: the track table holds up to kMaxTracks
// (24) names of kTrackNameMax (32) characters, which is 792 bytes - far past the pool.
// Four per message keeps it comfortably inside the ceiling and matches how the list
// already paces itself, so a picker scrolls the same way the talk list does.
constexpr uint8_t kTracksPerPage = 4;

struct RequestTracks : public SDK::MessageBase {
    uint8_t first;  // index of the first track name to include
    RequestTracks() : SDK::MessageBase(REQUEST_TRACKS), first(0) {}
    explicit RequestTracks(uint8_t f) : SDK::MessageBase(REQUEST_TRACKS), first(f) {}
};
static_assert(sizeof(RequestTracks) <= 216, "RequestTracks exceeds the message pool");

struct Tracks : public SDK::MessageBase {
    uint8_t first;  // index of names[0] within the schedule's track table
    uint8_t total;  // how many tracks the schedule has in all
    uint8_t count;  // names actually filled
    char names[kTracksPerPage][kTrackNameMax + 1];

    Tracks() : SDK::MessageBase(TRACKS), first(0), total(0), count(0) {
        for (uint8_t i = 0; i < kTracksPerPage; ++i) names[i][0] = '\0';
    }
};
static_assert(sizeof(Tracks) <= 216, "Tracks exceeds the message pool");

struct ListPage : public SDK::MessageBase {
    struct Item {
        uint32_t startEpoch;
        uint16_t durMin;
        uint8_t  roomIdx;
        uint8_t  flags;
        char     title[kItemTitleChars];
        uint16_t whenMin;
    };

    uint32_t rev;
    uint16_t first;   // index of items[0] within the filtered schedule
    uint16_t total;   // how many talks the filter matches in total
    // How many talks are saved in the WHOLE schedule, filters ignored. The empty state needs
    // it: "none saved here" on its own reads as "you have saved nothing", and the user
    // answered exactly that - "but i have saved talks".
    uint16_t savedTotal;
    uint8_t  roomFilter;
    uint8_t  trackFilter;
    uint8_t  mode;    // kListModeAll or kListModeSaved - which sequence this pages over
    uint8_t  count;   // items actually filled
    Item items[kListPageItems];

    ListPage() : SDK::MessageBase(LIST_PAGE), rev(0), first(0), total(0), savedTotal(0),
                 roomFilter(kAllRooms), trackFilter(kAllTracks), mode(kListModeAll),
                 count(0) {}
};
static_assert(sizeof(ListPage) <= 216, "ListPage exceeds the message pool");

// One talk in full, for the detail screen.
//
// This exists because the page above CANNOT carry a full title: five 40-char titles
// overflow the 216-byte pool (312 > 216), which is why kItemTitleChars is 22. So the
// screen that shows exactly ONE talk asks for it and receives what the page had to
// drop - the whole title, and the room's NAME rather than the page's room index.
struct Detail : public SDK::MessageBase {
    uint32_t rev;
    uint16_t index;    // filtered index this describes, so a stale reply is recognisable
    // The talk's index in the SCHEDULE - its place in THIS programme, where `index`
    // above is only its current place in the list. Kept for the list/detail agreement
    // and for the reply-matching a screen does. It is NOT an identity and a save is not
    // named by it: a later revision moves it. See the flags byte below for the one thing
    // the screen needs to know about the saved set.
    uint16_t talkIdx;
    uint16_t durMin;
    uint16_t whenMin;
    uint8_t  roomIdx;
    // Per-talk flags; ITEM_SAVED is set when the talk is in the user's day. This is the
    // single bit about the saved set that RENDERING needs - the screen draws the pill from
    // it. The talk's IDENTITY (its guid) is deliberately NOT here: a save names the talk by
    // identity, and identity belongs on the message that names it (SetSaved), not on the
    // message that draws it. See DetailId, which carries the guid alongside this message so
    // the screen can still name a save.
    uint8_t  flags;
    // The conference day, 1-based, or 0 when the bridge sent none. The Detail is the screen
    // that claims to show one talk in full, and on a four-day conference "11:30" alone
    // cannot say which day it belongs to.
    uint8_t  day;
    char     title[kDetailTitleChars];   // the WHOLE title, up to the wire's own ceiling
    char     room[kRoomChars];     // the room's name, not its index
    // The track the talk belongs to. It was in the schedule all along and never reached
    // this screen, which is the only one with room to name it: the list row shows a time
    // and a wrapped title, and the track is the same for every row when a filter is on.
    // Sized by kDetailTrackChars, which is now the wire's own kTrackNameMax: this field was
    // cut only to hold the talk's guid, and the guid no longer rides here.
    char     track[kDetailTrackChars];
    /// Who is speaking, for the screen that credits them. Read from the schedule FILE by
    /// the service (ScheduleStore::speakersFor) rather than parsed into the talk table: a
    /// 40-character name string on each of 400 talks is 16 KB of RAM on a device whose
    /// whole parsed programme is 42 KB, for text one screen at a time ever shows.
    char     speakers[kSpeakerNamesChars];

    Detail()
        : SDK::MessageBase(DETAIL), rev(0), index(0), talkIdx(0), durMin(0),
          whenMin(kWhenNone), roomIdx(0), flags(0), day(0)
    {
        title[0]    = '\0';
        room[0]     = '\0';
        track[0]    = '\0';
        speakers[0] = '\0';
    }
};
static_assert(sizeof(Detail) <= 216, "Detail exceeds the message pool");

// Service -> GUI: the identity of the talk the last Detail described.
//
// The Detail message RENDERS one talk, and must stay inside the pool, so it no longer
// carries the 16-byte guid: a saved mark is drawn from its flags byte, which is a bool,
// and nothing on that screen needs the identity. A save, though, is NAMED by the guid (a
// schedule place is not an identity - a revision moves it), and the screen is where a save
// happens. So the guid travels here, on a message whose whole job is to name the talk,
// arriving with the Detail it belongs to. The screen reads it when the user saves, so a
// stale reply is matched by talkIdx rather than mistaking one talk's guid for another's.
struct DetailId : public SDK::MessageBase {
    Guid     guid;
    uint16_t talkIdx;  // which talk this identity is for; matches the Detail it follows

    DetailId() : SDK::MessageBase(DETAIL_IDENTITY), guid(), talkIdx(0) {}
    DetailId(const Guid& g, uint16_t idx)
        : SDK::MessageBase(DETAIL_IDENTITY), guid(g), talkIdx(idx) {}
};
static_assert(sizeof(DetailId) <= 216, "DetailId exceeds the message pool");

// GUI -> Service: describe one talk of the filtered schedule, by its filtered index.
// The boot-screen mascots, as the settings screen toggles them. The service owns the
// preference - it is the process with the file system - and reports it back in the
// snapshot's flags rather than in a message of its own: one source of truth for the
// GUI, and no second state to keep in step.
struct SetMascots : public SDK::MessageBase {
    uint8_t on;

    explicit SetMascots(uint8_t v) : SDK::MessageBase(SET_MASCOTS), on(v) {}
};
static_assert(sizeof(SetMascots) <= 216, "SetMascots exceeds the message pool");

// The Hide past preference, as the filter screen toggles it. The service owns the
// preference and reports it back in Snapshot::hidePast; the state travels as the desired
// value, not a toggle, so a duplicate delivery cannot undo itself.
struct SetHidePast : public SDK::MessageBase {
    uint8_t on;

    explicit SetHidePast(uint8_t v) : SDK::MessageBase(SET_HIDE_PAST), on(v) {}
};
static_assert(sizeof(SetHidePast) <= 216, "SetHidePast exceeds the message pool");

struct RequestDetail : public SDK::MessageBase {
    uint16_t index;

    explicit RequestDetail(uint16_t i) : SDK::MessageBase(REQUEST_DETAIL), index(i) {}
};
static_assert(sizeof(RequestDetail) <= 216, "RequestDetail exceeds the message pool");

// A one-line status for the error strip: what happened to the last load.
struct Status : public SDK::MessageBase {
    uint32_t rev;
    uint8_t  result;  // fahrplan::LoadResult
    uint8_t  flags;
    /// The day axis: how many days the programme has, and which one is in force
    /// (kAllDays for none). The picker cannot invent either, and a hardcoded 4 would be a
    /// silent lie for a two-day or five-day congress.
    uint8_t  dayCount;
    uint8_t  dayFilter;
    char     text[64];

    Status() : SDK::MessageBase(STATUS), rev(0), result(0), flags(0),
               dayCount(0), dayFilter(kAllDays) { text[0] = '\0'; }
};
static_assert(sizeof(Status) <= 216, "Status exceeds the message pool");

}  // namespace Message

// The two cut rules, hoisted into fahrplan: a caller that is cutting TEXT does not need to
// know which namespace the message fields live in, and one definition under two names is
// still one definition - the row wrap and the field copy cannot drift apart.
using Message::copyTruncMarked;
using Message::wrapRowTitle;
using Message::wrapCursorRowTitle;

}  // namespace fahrplan

#pragma pack(pop)
