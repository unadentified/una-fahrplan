// The day axis: kAllDays shows the whole programme, a day number narrows it, and the
// narrowing is the same one the list pages over.

#include <cstdio>
#include <cstring>

#include "Messages.hpp"
#include "Schedule.hpp"
#include "SnapshotBuilder.hpp"
#include "UiSettings.hpp"

using namespace fahrplan;

namespace {

int gFail = 0;
int gChecks = 0;

void check(bool ok, const char* what)
{
    ++gChecks;
    if (!ok) {
        ++gFail;
        std::printf("  FAIL %s\n", what);
    }
}

const char* kDoc =
    "FAHRPLAN 1\n"
    "CONF 40c3 1000 99999 Europe/Berlin\n"
    "ROOM 0 access\n"
    "TALK 2000 60 0 0 AAA First day\n"
    "TALK 3000 60 0 0 BBB Second day\n"
    "DAY 0 1\n"
    "DAY 1 2\n";

uint16_t pageCount(uint8_t day)
{
    Schedule s;
    s.parse(kDoc, std::strlen(kDoc));
    setDayFilter(day);
    UiSettings ui;
    Message::ListPage page;
    buildListPage(s, ui, Message::kAllRooms, Message::kAllTracks, Message::kListModeAll,
                  0, 1, page);
    return page.count;
}

}  // namespace

int main()
{
    check(pageCount(Message::kAllDays) == 2, "all days keeps both talks");
    check(pageCount(2) == 1, "day 2 keeps only its own talk");
    check(pageCount(3) == 0, "a day with no talks is empty, not everything");

    // --- the hero resolves for the selected day --------------------------------
    // Home draws the snapshot's `next`. Stepping the day line changes the filter, so the
    // snapshot's next must change with it - the day line moving while the talk stayed on
    // Day 1 was the bug. `dayFilter` is passed explicitly here, the way the service's
    // buildSnapshot takes it (the global above is only for the list builders).
    const char* kDaysDoc =
        "FAHRPLAN 1\n"
        "CONF 40c3 1000 99999 Europe/Berlin\n"
        "ROOM 0 access\n"
        "TALK 2000 60 0 0 AAA First day\n"
        "TALK 2500 60 0 0 AAB Also first day\n"
        "TALK 50000 60 0 0 BBB Second day early\n"
        "TALK 51000 60 0 0 BBC Second day late\n"
        "TALK 80000 60 0 0 CCC Third day\n"
        "DAY 0 1\n"
        "DAY 1 1\n"
        "DAY 2 2\n"
        "DAY 3 2\n"
        "DAY 4 3\n";
    Schedule s;
    s.parse(kDaysDoc, std::strlen(kDaysDoc));

    Message::Snapshot all;
    buildSnapshot(s, 1000, Message::kAllRooms, false, false, 1, all,
                  Message::kAllTracks, Message::kAllDays);
    check(all.next == 0, "all days picks the earliest upcoming talk");
    check(std::strcmp(all.nextTitle, "First day") == 0, "all days names that talk");
    check(all.dayFilter == Message::kAllDays, "all days is reported as the filter");
    check(all.dayTalkCount == 5, "all days counts every admitted talk");

    Message::Snapshot d1;
    buildSnapshot(s, 1000, Message::kAllRooms, false, false, 1, d1,
                  Message::kAllTracks, 1);
    check(d1.next == 0 && std::strcmp(d1.nextTitle, "First day") == 0,
          "D1 picks the first talk of Day 1");
    check(d1.dayFilter == 1 && d1.dayTalkCount == 2, "D1 states its day and count");

    Message::Snapshot d2;
    buildSnapshot(s, 1000, Message::kAllRooms, false, false, 1, d2,
                  Message::kAllTracks, 2);
    check(d2.next == 2 && std::strcmp(d2.nextTitle, "Second day early") == 0,
          "D2 picks the first talk of Day 2, not Day 1's");
    check(d2.nextDay == 2 && d2.dayTalkCount == 2, "D2 names its own day");

    Message::Snapshot d3;
    buildSnapshot(s, 1000, Message::kAllRooms, false, false, 1, d3,
                  Message::kAllTracks, 3);
    check(d3.next == 4 && std::strcmp(d3.nextTitle, "Third day") == 0,
          "D3 picks the first talk of Day 3");

    Message::Snapshot d4;
    buildSnapshot(s, 1000, Message::kAllRooms, false, false, 1, d4,
                  Message::kAllTracks, 4);
    check(d4.next == -1 && d4.nextTitle[0] == '\0',
          "a day with no talks has no next talk to show");
    check(d4.dayFilter == 4 && d4.dayTalkCount == 0,
          "a day with no talks reports count 0, which is the 'No talks' state");
    check((d4.flags & Message::FLAG_NOTHING_NOW) != 0,
          "a day with no talks is nothing-now, not a stale talk");

    // During the conference, after Day 2's talks have both ended, Day 2 has talks behind
    // it and none ahead: count > 0 with no next is the "Nothing more on D2" state, and
    // crucially the title is empty rather than yesterday's talk.
    Message::Snapshot d2Late;
    buildSnapshot(s, 60000, Message::kAllRooms, false, false, 1, d2Late,
                  Message::kAllTracks, 2);
    check(d2Late.current == -1 && d2Late.next == -1,
          "a finished day has neither a current nor a next talk");
    check(d2Late.nextTitle[0] == '\0', "a finished day carries no stale title");
    check(d2Late.dayTalkCount == 2, "a finished day still counts its talks");

    // All days at the same instant still points at Day 3's upcoming talk.
    Message::Snapshot allLater;
    buildSnapshot(s, 60000, Message::kAllRooms, false, false, 1, allLater,
                  Message::kAllTracks, Message::kAllDays);
    check(allLater.next == 4 && std::strcmp(allLater.nextTitle, "Third day") == 0,
          "all days is unaffected by a day filter that has finished");

    // The room filter composes with the day: a day whose only talks are in another room
    // has a talk count of 0 under the filter, not a leak of the other room's talk.
    const char* kRoomDayDoc =
        "FAHRPLAN 1\n"
        "CONF 40c3 1000 99999 Europe/Berlin\n"
        "ROOM 0 access\n"
        "ROOM 1 distribute\n"
        "TALK 2000 60 0 0 AAA Day one access\n"
        "TALK 50000 60 1 0 BBB Day two distribute\n"
        "DAY 0 1\n"
        "DAY 1 2\n";
    Schedule rs;
    rs.parse(kRoomDayDoc, std::strlen(kRoomDayDoc));
    Message::Snapshot d2Room;
    buildSnapshot(rs, 1000, 0 /* access only */, false, false, 1, d2Room,
                  Message::kAllTracks, 2);
    check(d2Room.next == -1 && d2Room.nextTitle[0] == '\0',
          "D2 under a room filter that has no talk there has no next talk");
    check(d2Room.dayTalkCount == 0, "and no hidden talk from another room");

    setDayFilter(Message::kAllDays);
    std::printf("Results: %d passed, %d failed, %d total\n",
                gChecks - gFail, gFail, gChecks);
    return gFail == 0 ? 0 : 1;
}
