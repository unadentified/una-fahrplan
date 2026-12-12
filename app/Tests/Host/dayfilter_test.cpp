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

    setDayFilter(Message::kAllDays);
    std::printf("Results: %d passed, %d failed, %d total\n",
                gChecks - gFail, gFail, gChecks);
    return gFail == 0 ? 0 : 1;
}
