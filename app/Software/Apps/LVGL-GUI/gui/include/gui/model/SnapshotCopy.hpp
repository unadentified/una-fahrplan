/**
 ******************************************************************************
 * @file    SnapshotCopy.hpp
 * @brief   Copies a fahrplan::Message::Snapshot out of the framework's message.
 ******************************************************************************
 */

#pragma once

#include <cstring>

#include "Messages.hpp"

namespace gui {

// The framework frees an incoming message as soon as customMessageHandler returns, so
// the payload must be copied out during the call. Field by field, not memcpy: these
// structs derive from MessageBase, which carries atomics, so they are not trivially
// copyable and copying the base would corrupt the pool's reference counting.
//
// THIS MUST COPY EVERY FIELD of Snapshot. A field missing here compiles and the GUI
// then reads its default for ever. It lives in a header so the host test
// app/Tests/Host/snapshotcopy_test.cpp can check it byte for byte: when you add a field
// to Snapshot, name it here AND set it in that test.
inline void copySnapshot(fahrplan::Message::Snapshot& dst, const fahrplan::Message::Snapshot& src)
{
    dst.rev            = src.rev;
    dst.generatedEpoch = src.generatedEpoch;
    dst.current        = src.current;
    dst.next           = src.next;
    dst.talkCount      = src.talkCount;
    dst.startsInMin    = src.startsInMin;
    dst.remainingMin   = src.remainingMin;
    dst.roomFilter     = src.roomFilter;
    // trackFilter has to be NAMED here as well. This copy is field by field, so a field
    // added to the message is silently dropped until it is listed - and it was: the GUI
    // read kAllTracks for ever, which made the picker's active marker, the stale-page
    // guard and the list's hint all agree that nothing was filtered while the service was
    // filtering. See the note on the items loop in Model.cpp's copyListPage: wholesale
    // assignment is the cure.
    dst.trackFilter    = src.trackFilter;
    // The day the snapshot belongs to, and how many talks that filtered day holds. Home
    // decides the "nothing more on D3" state from these; a missing line here would leave
    // the GUI reading the defaults and calling every day empty.
    dst.dayFilter      = src.dayFilter;
    dst.dayTalkCount   = src.dayTalkCount;
    dst.flags          = src.flags;
    dst.progressPct    = src.progressPct;
    dst.runningNow     = src.runningNow;
    // The day of the talk on screen. It rotted here first: the field was added to the message
    // and not to this copy, so Home kept reading 0 and printed no day at all - the same failure
    // that `trackFilter` and `mode` had, twice, in this same function.
    dst.currentDay     = src.currentDay;
    dst.nextDay        = src.nextDay;
    // The list mode the snapshot was built for. A missing line here is the same rot the
    // fields above describe: Home would read kListModeAll for ever and word every empty
    // state as if Saved only were off.
    dst.listMode       = src.listMode;
    dst.hidePast       = src.hidePast;
    dst.pastListCount  = src.pastListCount;
    dst.savedCount     = src.savedCount;
    std::memcpy(dst.currentTitle, src.currentTitle, sizeof dst.currentTitle);
    std::memcpy(dst.currentRoom, src.currentRoom, sizeof dst.currentRoom);
    std::memcpy(dst.nextTitle, src.nextTitle, sizeof dst.nextTitle);
    std::memcpy(dst.nextRoom, src.nextRoom, sizeof dst.nextRoom);
}

}  // namespace gui
