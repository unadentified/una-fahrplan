#include "NowNext.hpp"

#include <cstdio>

namespace fahrplan {
namespace {

// Rounded-up whole minutes, so "30 seconds away" reads as "in 1 min" rather than
// "in 0 min". The negative case rounds away from zero for the same reason.
int ceilMinutes(int64_t seconds) {
    if (seconds >= 0) return static_cast<int>((seconds + 59) / 60);
    return -static_cast<int>((-seconds + 59) / 60);
}

}  // namespace

NowNext computeNowNext(const Schedule& schedule, int64_t nowEpoch, int roomFilter,
                       int trackFilter, int dayFilter, const UiSettings* savedSet,
                       bool savedMode, int walkOffset) {
    NowNext out;

    if (schedule.talkCount() == 0) {
        out.empty = true;
        return out;
    }

    const Conference& conf = schedule.conference();
    if (conf.present) {
        out.beforeConference = nowEpoch < conf.startEpoch;
        out.conferenceOver = nowEpoch >= conf.endEpoch;
    }

    // Saved only is a SET, not a fourth filter: with it on, a talk the stored set does not
    // hold is skipped before the filters are consulted. A null set in saved mode holds
    // nothing, so a caller that forgot to pass the set gets an empty hero rather than the
    // whole programme.
    auto inSet = [savedSet, savedMode](const Talk& t) {
        if (!savedMode) return true;
        return savedSet != nullptr && savedSet->isSaved(t.guid);
    };

    // --- what is on right now -------------------------------------------------
    //
    // Parallel talks are expected, not an error. In the all-talks view Home walks them by
    // itself: the slot changes every kCurrentWalkSeconds so a wearer who is not filtering
    // to their saved set still sees every room that is on. Saved only does not rotate; its
    // hero stays the freshest saved talk, as the set is the wearer's own selection. The
    // window rotates in FILE order, which is stable, rather than by start time, so a
    // talk ending mid-window changes the count but not the meaning of the slot.
    int latest = -1;
    int latestPos = -1;
    for (int i = 0; i < schedule.talkCount(); ++i) {
        const Talk& t = schedule.talk(i);
        if (!inSet(t)) continue;
        if (roomFilter >= 0 && t.roomIdx != roomFilter) continue;
        if (trackFilter >= 0 && t.trackIdx != trackFilter) continue;
        if (dayFilter >= 0 && static_cast<int>(t.day) != dayFilter) continue;
        if (!t.coversEpoch(nowEpoch)) continue;
        ++out.runningNow;
        if (latest < 0 || t.startEpoch > schedule.talk(latest).startEpoch) {
            latest = i;
            latestPos = out.runningNow - 1;  // its place in the file-order ring
        }
    }

    if (out.runningNow > 0) {
        if (out.runningNow > 1) {
            // The all-talks base slot advances with the clock; saved only does not walk, so
            // its base is the freshest saved talk and stays there. A manual press shifts
            // either base by walkOffset - the same file-order ring, so a press moves one
            // talk at once and the automatic slot carries on from the shifted phase.
            int base = 0;
            if (savedMode) {
                base = (latestPos < 0) ? 0 : latestPos;
            } else {
                const int64_t slot64 = (nowEpoch / kCurrentWalkSeconds) % out.runningNow;
                base = static_cast<int>(slot64 < 0 ? slot64 + out.runningNow : slot64);
            }
            const int64_t shifted64 =
                (static_cast<int64_t>(base) + walkOffset) % out.runningNow;
            const int slot =
                static_cast<int>(shifted64 < 0 ? shifted64 + out.runningNow : shifted64);
            int seen = 0;
            for (int i = 0; i < schedule.talkCount(); ++i) {
                const Talk& t = schedule.talk(i);
                if (!inSet(t)) continue;
                if (roomFilter >= 0 && t.roomIdx != roomFilter) continue;
                if (trackFilter >= 0 && t.trackIdx != trackFilter) continue;
                if (dayFilter >= 0 && static_cast<int>(t.day) != dayFilter) continue;
                if (!t.coversEpoch(nowEpoch)) continue;
                if (seen == slot) {
                    out.current = i;
                    break;
                }
                ++seen;
            }
        } else {
            out.current = latest;
        }
    }

    if (out.current >= 0) {
        const Talk& t = schedule.talk(out.current);
        const int64_t span = t.endEpoch() - t.startEpoch;
        const int64_t done = nowEpoch - t.startEpoch;
        out.progressPct = (span <= 0) ? 100 : static_cast<int>((done * 100) / span);
        if (out.progressPct < 0) out.progressPct = 0;
        if (out.progressPct > 100) out.progressPct = 100;
        out.remainingMin = ceilMinutes(t.endEpoch() - nowEpoch);
    } else {
        out.nothingNow = true;
    }

    // --- what is next ---------------------------------------------------------
    //
    // Strictly after `now`, so the talk you are sitting in is never also "next".
    // Earliest start wins; ties break on file order, which the bridge wrote in start
    // order, so the result is stable.
    for (int i = 0; i < schedule.talkCount(); ++i) {
        const Talk& t = schedule.talk(i);
        if (!inSet(t)) continue;
        if (roomFilter >= 0 && t.roomIdx != roomFilter) continue;
        if (trackFilter >= 0 && t.trackIdx != trackFilter) continue;
        if (dayFilter >= 0 && static_cast<int>(t.day) != dayFilter) continue;
        if (t.startEpoch <= nowEpoch) continue;
        if (out.next < 0 || t.startEpoch < schedule.talk(out.next).startEpoch) out.next = i;
    }

    if (out.next >= 0) {
        out.startsInMin = ceilMinutes(schedule.talk(out.next).startEpoch - nowEpoch);
    }

    return out;
}

int firstUnfinished(const Schedule& schedule, int64_t nowEpoch, int roomFilter,
                    int trackFilter, int dayFilter) {
    int best = -1;
    for (int i = 0; i < schedule.talkCount(); ++i) {
        const Talk& t = schedule.talk(i);
        if (roomFilter >= 0 && t.roomIdx != roomFilter) continue;
        if (trackFilter >= 0 && t.trackIdx != trackFilter) continue;
        if (dayFilter >= 0 && static_cast<int>(t.day) != dayFilter) continue;
        if (t.endEpoch() <= nowEpoch) continue;  // already finished
        if (best < 0 || t.startEpoch < schedule.talk(best).startEpoch) best = i;
    }
    return best;
}

void formatUntil(int minutes, char* out, int cap) {
    if (out == nullptr || cap <= 0) return;

    if (minutes <= 0) {
        std::snprintf(out, static_cast<size_t>(cap), "now");
        return;
    }
    if (minutes < 60) {
        std::snprintf(out, static_cast<size_t>(cap), "in %d min", minutes);
        return;
    }
    const int hours = minutes / 60;
    const int rest = minutes % 60;
    if (rest == 0) {
        std::snprintf(out, static_cast<size_t>(cap), "in %d h", hours);
    } else {
        std::snprintf(out, static_cast<size_t>(cap), "in %d h %d min", hours, rest);
    }
}

}  // namespace fahrplan
