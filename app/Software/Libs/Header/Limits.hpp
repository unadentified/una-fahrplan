// Capacities for the on-watch schedule. Every one of these is a hard limit that
// the parser enforces rather than trusts, because the input arrives from a phone
// over a transport that can be interrupted mid-line.
//
// Sized for the real programme with headroom: 38C3 was 140 talks over 4 days and 3
// rooms. 400 talks and 16 rooms leaves room for a bigger congress without a
// recompile, and costs a few KB of RAM (flash-resident in practice).

#pragma once

namespace fahrplan {

constexpr int kMaxTalks = 400;
constexpr int kMaxRooms = 16;
constexpr int kMaxTracks = 24;

// Text field sizes, excluding the terminating NUL.
constexpr int kAcronymMax = 12;
constexpr int kTzNameMax = 32;
constexpr int kCodeMax = 12;
constexpr int kRoomNameMax = 24;
constexpr int kTrackNameMax = 32;

// The watch label budget. Titles routinely run past this; the parser truncates on a
// UTF-8 boundary rather than mid-codepoint, and the renderer still budgets by
// measured pixel width (see the UNA skill's round-layout notes).
// 84, matching kDetailTitleChars. A 40C3 title ran to 75 characters and the Detail screen
// showed it cut at 64 with dots; the cut happened in the PARSER (foldToAscii below), not in
// the layout. Cost, stated rather than hidden: 400 talks x 20 bytes = 8 KB of static RAM.
constexpr int kTitleMax = 84;

// The display time the bridge sends for a talk: "HH:MM" in the conference's local
// wall clock. Text rather than an epoch, because turning an epoch back into a local
// time needs the tz database and DST rules the watch has no room for - so the bridge
// does the conversion and the watch echoes the string.
constexpr int kWhenMax = 5;

// The largest file we will read, +1 for the NUL. See the buffer rule in the UNA
// skill: a read buffer is cap + 1 or the terminator writes past the end.
constexpr int kScheduleFileMax = 64 * 1024;
constexpr int kScheduleBufferSize = kScheduleFileMax + 1;

// Format version written into the header line. A file whose version we do not know
// is refused rather than half-parsed.
constexpr int kFormatVersion = 1;

}  // namespace fahrplan
