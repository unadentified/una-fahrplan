// "What's on now, and what's next?" - the two questions the watch exists to answer.
//
// All integer arithmetic on epoch seconds: the bridge already resolved wall-clock
// times to absolute instants, so nothing here needs a calendar or a timezone.
//
// The parallel-tracks problem. A congress runs several rooms at once, so "what is
// on" is not a single answer. The app therefore carries a room filter: the user
// picks the room they care about (persisted in settings, defaulting to the first),
// and now/next are computed within it. With no filter the same functions report how
// many talks are running, which is what a "3 talks on now" line needs.

#pragma once

#include <cstdint>

#include "Schedule.hpp"
#include "UiSettings.hpp"

namespace fahrplan {

// How long each currently running talk stays on Home before the next one replaces it, in
// the all-talks view. The service ticks every 5 s; 10 s leaves a headline readable while
// still letting the screen walk a parallel session by itself. Saved only does NOT rotate:
// that set is the wearer's own selection, and its hero stays on the chosen talk.
inline constexpr int64_t kCurrentWalkSeconds = 10;

struct NowNext {
    // Indexes into the Schedule, or -1 for "nothing".
    int current = -1;
    int next = -1;

    // Progress through the current talk, 0-100. A zero-length talk reads as 100.
    int progressPct = 0;
    // Whole minutes remaining in the current talk, rounded up.
    int remainingMin = 0;
    // Whole minutes until `next` starts, rounded up. Negative once it has started.
    int startsInMin = 0;
    // How many talks the filter admits that are running right now.
    int runningNow = 0;

    bool empty = false;             // no talks at all
    bool beforeConference = false;  // now is before the conference window
    bool conferenceOver = false;    // now is at or after the window's end
    bool nothingNow = false;        // a gap between talks

    bool hasCurrent() const { return current >= 0; }
    bool hasNext() const { return next >= 0; }
};

// `roomFilter` is a room index, or -1 for "any room". `trackFilter` is a track index, or
// -1 for "any track". The two are independent and both default to "no filter", so a
// caller that only cares about rooms is unchanged.
// `dayFilter` is a 1-based day, or -1 for "any day". It belongs here rather than in the
// caller: the day is the same axis as the room and the track, and leaving it out of this
// function is how Home came to ignore the day entirely.
// `savedMode` chooses the SET Home walks: off is the whole programme; on restricts now/next
// to the talks `savedSet` holds, keyed by guid. It composes with all three filters above -
// the mode answers WHICH talks, the filters answer WHICH PART of the programme.
//
// `walkOffset` shifts the walk's phase so Home's DOWN can move the hero at once: the slot
// is (nowEpoch / kCurrentWalkSeconds + walkOffset) modulo the running talks, in file
// order, so one increment steps to the next running talk and the ten-second walk carries
// on from the shifted phase. Saved only does not walk with the clock; there the offset
// steps from its freshest saved talk (its unwalked hero) through the same file-order ring.
// 0 leaves both rules exactly as they were.
NowNext computeNowNext(const Schedule& schedule, int64_t nowEpoch,
                       int roomFilter = -1, int trackFilter = -1, int dayFilter = -1,
                       const UiSettings* savedSet = nullptr, bool savedMode = false,
                       int walkOffset = 0);

// Index of the first talk (in file order, which the bridge writes in start order)
// that has not finished by `nowEpoch`, admitted by the filter. -1 when there is
// none. The GUI's list uses this to decide where to start.
int firstUnfinished(const Schedule& schedule, int64_t nowEpoch,
                    int roomFilter = -1, int trackFilter = -1, int dayFilter = -1);

// Formats a minute count as "in 5 min" / "in 1 h 5 min" / "now". Writes at most
// `cap` bytes including the NUL. Kept here, next to the maths it describes, so the
// rounding rule lives in one place.
void formatUntil(int minutes, char* out, int cap);

}  // namespace fahrplan
