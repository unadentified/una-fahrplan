// Tests for the GUI's copy of the Snapshot message out of the framework's buffer.
//
// copySnapshot is field by field (the base class is not copyable), and a field added to
// the message but not to its copy compiles, passes every other test, and leaves the GUI
// showing a default. This test makes a dropped field a failure.
//
// The technique: fill both objects with 0xAA, give every field of src a distinct
// non-default value, copy, and compare the whole object byte for byte. Padding and the
// MessageBase part are not touched by the copy, so they stay 0xAA in both; the compare
// therefore passes only when every field was assigned.
//
// WHEN YOU ADD A FIELD TO Snapshot, SET IT BELOW. A field left at 0xAA in src would
// stay 0xAA in dst too, and pass whether or not copySnapshot names it.

#include "TestHarness.hpp"

#include <cstring>
#include <new>

#include "Messages.hpp"
#include "gui/model/SnapshotCopy.hpp"

using fahrplan::Message::Snapshot;

// The 0xAA technique below only catches fields this test assigns, so a field added to the
// message and forgotten here would stay 0xAA in both objects and pass. Pinning the size makes
// that impossible: adding a field to Snapshot breaks this line, and the fix is to set the
// field below AND name it in copySnapshot.
// 180: dayFilter and dayTalkCount added so a day-filtered snapshot states its own day and
// whether that day holds any talks (Home needs both for its empty-day state). Was 176
// after startsInMin widened from uint16 to uint32 so a start more than 45.5 days out does
// not wrap (60 days = 86400 min).
// 184: hidePast and pastListCount added so Hide past reaches the GUI and the list can tell
// "all talks past" from "nothing scheduled". Was 180 with dayFilter/dayTalkCount.
static_assert(sizeof(Snapshot) == 184,
              "Snapshot changed size: set the new field in this test and in copySnapshot");

namespace {

// The objects are placement-new'd into raw storage and never destroyed: the memset
// below overwrites the vptr, and a destructor has no business running over that.
// MessageBase deletes ordinary operator new but provides the placement form.
alignas(Snapshot) unsigned char gSrcStorage[sizeof(Snapshot)];
alignas(Snapshot) unsigned char gDstStorage[sizeof(Snapshot)];

void fillString(char* dst, size_t size, char c) {
    std::memset(dst, c, size - 1);
    dst[size - 1] = '\0';
}

}  // namespace

TEST(snapshotCopy, copies_every_field) {
    Snapshot& src = *new (gSrcStorage) Snapshot();
    Snapshot& dst = *new (gDstStorage) Snapshot();

    std::memset(static_cast<void*>(&src), 0xAA, sizeof(Snapshot));

    // Distinct, non-default, and with no 0xAA byte in any of them.
    src.rev            = 0x11223344u;
    src.generatedEpoch = 0x55667788u;
    src.current        = 0x0102;
    src.next           = 0x0304;
    src.talkCount      = 0x0506;
    src.startsInMin    = 0x0708090Bu;
    src.remainingMin   = 0x090B;
    src.roomFilter     = 0x0C;
    src.trackFilter    = 0x0D;
    src.dayFilter      = 0x16;
    src.dayTalkCount   = 0x17;
    src.flags          = 0x0E;
    src.progressPct    = 0x0F;
    src.runningNow     = 0x10;
    src.currentDay     = 0x12;
    src.nextDay        = 0x13;
    src.listMode       = 0x18;
    src.hidePast       = 0x19;
    src.savedCount     = 0x1415;
    src.pastListCount  = 0x1A1B;
    fillString(src.currentTitle, sizeof src.currentTitle, 'T');
    fillString(src.currentRoom, sizeof src.currentRoom, 'R');
    fillString(src.nextTitle, sizeof src.nextTitle, 't');
    fillString(src.nextRoom, sizeof src.nextRoom, 'r');

    std::memset(static_cast<void*>(&dst), 0xAA, sizeof(Snapshot));

    gui::copySnapshot(dst, src);

    EXPECT_EQ(std::memcmp(static_cast<const void*>(&src), static_cast<const void*>(&dst),
                          sizeof(Snapshot)),
              0);
}
