// Tests for Service::pushDetail - the one place the list's numbering and the programme
// file's numbering meet.
//
// WHY THIS EXISTS. The GUI asks for a talk by its position in the VISIBLE list, and
// ScheduleStore::speakersFor is keyed by the talk's position in the FILE. Those two numbers
// are the same only when the visible list happens to be the whole programme: on "my day"
// the list walks the saved talks, so visible index 0 can be file talk 3. buildDetail does
// the translation (talkIndexAt, which honours the list mode) and writes the file index into
// msg->talkIdx; a second, mode-blind translation for the speaker lookup reads the wrong
// PERSON record - and the screen then credits a different talk's speakers, silently, while
// showing the right title. There is no visible symptom to notice, which is why this needs a
// test rather than a reviewer.
//
// The service is SDK-facing, so this suite supplies its own kernel doubles (the same shape
// the SDK's host support uses) and its own compiled programme: ScheduleStore scans a
// compiled array, so a test with distinct speakers per talk has to provide one. Nothing
// here touches the real bake.

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <initializer_list>
#include <memory>
#include <new>
#include <string>

// Everything Service.hpp pulls in, BEFORE the access macro below. Those headers are
// include-guarded, so the macro then reaches Service's own class and nothing else.
#include "SDK/Interfaces/IAppComm.hpp"
#include "SDK/Interfaces/IAppMemory.hpp"
#include "SDK/Interfaces/IFileSystem.hpp"
#include "SDK/Interfaces/ILogger.hpp"
#include "SDK/Interfaces/ISystem.hpp"
#include "SDK/Kernel/Kernel.hpp"
#include "SDK/Kernel/KernelProviderService.hpp"
#include "SDK/Messages/MessageBase.hpp"
#include "SDK/Metrics/MonotonicTime.hpp"
#include "SDK/Timer/Timer.hpp"
#include "Messages.hpp"
#include "ScheduleStore.hpp"
#include "SnapshotBuilder.hpp"
#include "UiSettings.hpp"
#include "UiSettingsStore.hpp"

// The service's wiring is private on purpose. A host test of one private method would
// otherwise have to drive run() and a message loop; making the class's own access
// specifiers public changes no layout, no vtable and no behaviour, and it is scoped to
// this file. Every other header is already included above, so only Service is affected.
#define private public
#include "Service.hpp"
#undef private

#include "TestHarness.hpp"

using namespace fahrplan;

// --- the programme this suite scans -------------------------------------------------
//
// Five talks, one speaker each, saved NON-CONTIGUOUSLY (talks 1 and 3) so that the saved
// list's index and the file's index differ. A contiguous prefix would make every index
// agree and the bug would be invisible - which is exactly how it survived.
//
// The array is the store's program for this test: ScheduleStore::speakersFor scans the
// compiled bytes, so these are the records a speaker lookup reads.

extern "C" {
extern const char fahrplan_schedule_baked[];
extern const unsigned int fahrplan_schedule_baked_len;
extern const char fahrplan_schedule_baked[] =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "TRACK 0 Main\n"
    "TALK 2000 60 0 0 AAA Alpha\n"
    "TALK 4000 60 0 0 BBB Bravo\n"
    "TALK 6000 60 0 0 CCC Charlie\n"
    "TALK 8000 60 0 0 DDD Delta\n"
    "TALK 10000 60 0 0 EEE Echo\n"
    "GUID 0 00000000000000000000000000000001\n"
    "GUID 1 00000000000000000000000000000002\n"
    "GUID 2 00000000000000000000000000000003\n"
    "GUID 3 00000000000000000000000000000004\n"
    "GUID 4 00000000000000000000000000000005\n"
    "PERSON 0 Speaker Alpha\n"
    "PERSON 1 Speaker Bravo\n"
    "PERSON 2 Speaker Charlie\n"
    "PERSON 3 Speaker Delta\n"
    "PERSON 4 Speaker Echo\n";
extern const unsigned int fahrplan_schedule_baked_len =
    sizeof(fahrplan_schedule_baked) - 1;
}

namespace {

// --- the kernel doubles ---------------------------------------------------------------
//
// Deliberately local rather than the SDK's own support classes: this suite needs a comm
// that KEEPS what the service sent, and the SDK's StubAppComm drops it on the floor.

class StubSystem : public SDK::Interface::ISystem {
public:
    void exit(int) override {}
    uint32_t getTimeMs() override { return 0; }
    void delay(uint32_t) override {}
    void yield() override {}
};

class StubLogger : public SDK::Interface::ILogger {
public:
    void printf(const char*, ...) override {}
    void vprintf(const char*, va_list) override {}
    void mvprintf(const char*, const char*, const char*, int, const char*, va_list) override {}
};

class StubMemory : public SDK::Interface::IAppMemory {
public:
    void* malloc(size_t size) override { return std::malloc(size); }
    void free(void* ptr) override { std::free(ptr); }
    void* realloc(void* ptr, size_t size) override { return std::realloc(ptr, size); }
};

class StubFileSystem : public SDK::Interface::IFileSystem {
public:
    bool mkdir(const char*) override { return false; }
    std::unique_ptr<SDK::Interface::IFile> file(const char*) override { return nullptr; }
    std::unique_ptr<SDK::Interface::IDirectory> dir(const char*) override { return nullptr; }
    bool exist(const char*) const override { return false; }
    bool remove(const char*) override { return false; }
    bool rename(const char*, const char*) override { return false; }
    bool copy(const char*, const char*) override { return false; }
    bool objectInfo(const char*, ObjectInfo&) const override { return false; }
};

/// The comm that remembers the last Detail it was asked to send. The service releases a
/// message straight after sending it, so the fields are copied here - reading the message
/// afterwards would be a use-after-free, which is the very mistake pushSnapshot warns about.
class RecordingComm : public SDK::Interface::IAppComm {
public:
    uint32_t getProcessId() const override { return 1; }
    bool getMessage(SDK::MessageBase*&, uint32_t = 0xFFFFFFFF) override { return false; }
    void sendResponse(SDK::MessageBase*) override {}

    bool sendMessage(SDK::MessageBase* msg, uint32_t = 0) override {
        if (msg != nullptr && msg->getType() == fahrplan::Message::DETAIL) {
            const auto* d = static_cast<const fahrplan::Message::Detail*>(msg);
            ++detailCount;
            lastTalkIdx = d->talkIdx;
            lastIndex   = d->index;
            std::snprintf(lastTitle, sizeof lastTitle, "%s", d->title);
            std::snprintf(lastSpeakers, sizeof lastSpeakers, "%s", d->speakers);
        }
        if (msg != nullptr && msg->getType() == fahrplan::Message::SNAPSHOT) {
            // Copied out, like the Detail above: the service releases the message straight
            // after sending, so a saved pointer would be a use-after-free.
            const auto* s = static_cast<const fahrplan::Message::Snapshot*>(msg);
            ++snapshotCount;
            lastSnapMode         = s->listMode;
            lastSnapCurrent      = s->current;
            lastSnapNext         = s->next;
            lastSnapSavedCount   = s->savedCount;
            lastSnapPastList     = s->pastListCount;
            lastSnapHidePast     = s->hidePast;
            lastSnapDayTalkCount = s->dayTalkCount;
            lastSnapFlags        = s->flags;
            lastSnapDayFilter    = s->dayFilter;
            lastSnapTrackFilter  = s->trackFilter;
            lastSnapRoomFilter   = s->roomFilter;
            lastSnapNextTitle[0] = '\0';
            std::snprintf(lastSnapNextTitle, sizeof lastSnapNextTitle, "%s", s->nextTitle);
            lastSnapCurrentTitle[0] = '\0';
            std::snprintf(lastSnapCurrentTitle, sizeof lastSnapCurrentTitle, "%s",
                          s->currentTitle);
        }
        if (msg != nullptr && msg->getType() == fahrplan::Message::LIST_PAGE) {
            ++listPageCount;
        }
        return true;
    }

    void releaseMessage(SDK::MessageBase* msg) override {
        if (msg != nullptr) {
            ::operator delete(msg);
        }
    }

protected:
    void* allocateMessage(size_t size) override {
        return ::operator new(size, std::nothrow);
    }

public:
    void reset() {
        detailCount = 0;
        lastTalkIdx = 0;
        lastIndex   = 0;
        lastTitle[0]    = '\0';
        lastSpeakers[0] = '\0';
        snapshotCount = 0;
        listPageCount = 0;
        lastSnapMode = 0xFF;
        lastSnapCurrent = 0;
        lastSnapNext = 0;
        lastSnapSavedCount = 0;
        lastSnapPastList = 0;
        lastSnapHidePast = 0;
        lastSnapDayTalkCount = 0;
        lastSnapFlags = 0;
        lastSnapDayFilter = fahrplan::Message::kAllDays;
        lastSnapTrackFilter = fahrplan::Message::kAllTracks;
        lastSnapRoomFilter = fahrplan::Message::kAllRooms;
        lastSnapNextTitle[0] = '\0';
        lastSnapCurrentTitle[0] = '\0';
    }

    int      detailCount = 0;
    uint16_t lastTalkIdx = 0;
    uint16_t lastIndex   = 0;
    char     lastTitle[fahrplan::Message::kDetailTitleChars] {};
    char     lastSpeakers[fahrplan::Message::kSpeakerNamesChars] {};
    int      snapshotCount = 0;
    int      listPageCount = 0;
    uint8_t  lastSnapMode = 0xFF;
    int16_t  lastSnapCurrent = 0;
    int16_t  lastSnapNext = 0;
    uint16_t lastSnapSavedCount = 0;
    uint16_t lastSnapPastList = 0;
    uint8_t  lastSnapHidePast = 0;
    uint8_t  lastSnapDayTalkCount = 0;
    uint8_t  lastSnapFlags = 0;
    uint8_t  lastSnapDayFilter = fahrplan::Message::kAllDays;
    uint8_t  lastSnapTrackFilter = fahrplan::Message::kAllTracks;
    uint8_t  lastSnapRoomFilter = fahrplan::Message::kAllRooms;
    char     lastSnapNextTitle[fahrplan::Message::kTitleChars] {};
    char     lastSnapCurrentTitle[fahrplan::Message::kTitleChars] {};
};

struct KernelFixture {
    StubSystem     sys;
    StubLogger     log;
    StubMemory     mem;
    RecordingComm  comm;
    StubFileSystem fs;
    SDK::Kernel    kernel;

    KernelFixture() : kernel(sys, log, mem, comm, fs) {}
};

/// One kernel for the whole binary. The SDK's Timer reads its clock through a process-wide
/// provider (KernelProviderService), which can only be pointed at a live kernel - so the
/// first caller binds this one, exactly as the service's main() does on the watch.
KernelFixture& fixture()
{
    static KernelFixture f;
    static bool bound = false;
    if (!bound) {
        SDK::KernelProviderService::CreateInstance(&f.kernel);
        bound = true;
    }
    return f;
}

/// A service holding the five-talk programme, with the filters open.
Service& loadedService()
{
    static Service svc(fixture().kernel);
    svc.mStore.loadFrom(fahrplan_schedule_baked, fahrplan_schedule_baked_len);
    svc.mRoomFilter  = fahrplan::Message::kAllRooms;
    svc.mTrackFilter = fahrplan::Message::kAllTracks;
    // These fixtures predate the Hide past preference and use a fixed old timeline; keep
    // their talks visible so their lookup assertions still test the sequence they name.
    svc.mUi.setHidePast(false);
    return svc;
}

void saveTalks(Service& svc, std::initializer_list<int> talkIdxs)
{
    svc.mUi.clearSaved();
    for (int i : talkIdxs) {
        svc.mUi.setSaved(svc.mStore.schedule().talk(i).guid, true);
    }
}

}  // namespace

// --- the saved list: the two numberings differ -----------------------------------------

TEST(service, a_detail_opened_from_the_saved_list_credits_that_talks_speakers) {
    // The user's day is talks 1 and 3, so the list shows two rows: row 0 is talk 1 and
    // row 1 is talk 3. The file still calls talk 1 "index 1" and talk 3 "index 3".
    Service& svc = loadedService();
    saveTalks(svc, {1, 3});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    svc.pushDetail(0);

    EXPECT_EQ(fixture().comm.detailCount, 1);
    EXPECT_EQ(fixture().comm.lastTalkIdx, 1);   // the file's index, not the row's
    EXPECT_EQ(fixture().comm.lastIndex, 0);
    EXPECT_STR_EQ(fixture().comm.lastTitle, "Bravo");
    // The bug: a second, mode-blind lookup resolved row 0 through the UNSAVED sequence and
    // read talk 0's PERSON record, so the screen said "Speaker Alpha" under Bravo's title.
    // Since the Detail's speaker field became the 4-byte truncation marker, the credit
    // itself is "..." on the wire; lastTalkIdx is the observable that proves the lookup
    // was aimed at Bravo's record rather than Alpha's.
    EXPECT_STR_EQ(fixture().comm.lastSpeakers, "...");
}

TEST(service, the_second_saved_row_credits_its_own_speakers_too) {
    // The non-contiguous subset makes the second row a different kind of miss: row 1 is
    // file talk 3, so a mode-blind lookup reads talk 1 - the PREVIOUS row's speakers.
    // Checking only row 0 would pass a fix that happened to be off by one.
    Service& svc = loadedService();
    saveTalks(svc, {1, 3});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    svc.pushDetail(1);

    EXPECT_EQ(fixture().comm.detailCount, 1);
    EXPECT_EQ(fixture().comm.lastTalkIdx, 3);
    EXPECT_EQ(fixture().comm.lastIndex, 1);
    EXPECT_STR_EQ(fixture().comm.lastTitle, "Delta");
    EXPECT_STR_EQ(fixture().comm.lastSpeakers, "...");
}

// --- the whole programme: the numberings agree, and must keep doing so -----------------
//
// Not decoration. In the all-talks list, row 2 IS file talk 2, so this case passed on the
// broken code - and it is the one the fix must not regress. It also proves the assertions
// above are not passing because the speaker field is empty or every talk shares a name.

TEST(service, a_detail_from_the_whole_programme_still_credits_the_talk_it_names) {
    Service& svc = loadedService();
    saveTalks(svc, {1, 3});   // saves exist, but the list walks the programme
    svc.mListMode = fahrplan::Message::kListModeAll;

    fixture().comm.reset();
    svc.pushDetail(2);

    EXPECT_EQ(fixture().comm.detailCount, 1);
    EXPECT_EQ(fixture().comm.lastTalkIdx, 2);
    EXPECT_EQ(fixture().comm.lastIndex, 2);
    EXPECT_STR_EQ(fixture().comm.lastTitle, "Charlie");
    EXPECT_STR_EQ(fixture().comm.lastSpeakers, "...");
}

// The saved talk that is ALSO the first row of the whole programme: row 0 and file talk 0
// agree. If the fix had been "always use the raw request index when the modes agree", this
// is the case that would still be wrong on a saved list; here it checks the aligned path.
TEST(service, the_aligned_first_row_credits_the_right_speakers) {
    Service& svc = loadedService();
    saveTalks(svc, {0, 2});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    svc.pushDetail(0);

    EXPECT_EQ(fixture().comm.lastTalkIdx, 0);
    EXPECT_STR_EQ(fixture().comm.lastTitle, "Alpha");
    EXPECT_STR_EQ(fixture().comm.lastSpeakers, "...");
}

// --- Home's hero: the next upcoming talk, never a saved one pulled forward -------------
//
// THE HOME HERO RULE: buildSnapshot picks the earliest talk that has not started yet (under
// the active room/track/day filters), whether or not it is saved. markNextSaved only labels
// that talk: FLAG_NEXT_SAVED is set when it is in the saved set, and a saved talk further
// down the programme never moves the hero. Saving must not rearrange the schedule under
// the wearer - a mark says nothing about when a talk starts.

namespace {

// Build the snapshot the service would send at `now`, then apply the saved label the way
// pushSnapshot does.
void buildMarkedSnapshot(Service& svc, int64_t now, fahrplan::Message::Snapshot& out) {
    fahrplan::setDayFilter(fahrplan::Message::kAllDays);
    fahrplan::buildSnapshot(svc.mStore.schedule(), now, fahrplan::Message::kAllRooms,
                            false, false, 1, out, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kAllDays);
    svc.markNextSaved(out);
}

}  // namespace

TEST(service, a_saved_later_talk_does_not_move_home_hero_off_the_earlier_talk) {
    // The programme is 2000/4000/6000/8000/10000; at 1500 the next upcoming talk is 0
    // (Alpha). Saving talk 3 must not make Home show Delta instead.
    Service& svc = loadedService();
    saveTalks(svc, {3});

    fahrplan::Message::Snapshot snap;
    buildMarkedSnapshot(svc, 1500, snap);

    EXPECT_EQ(snap.next, 0);
    EXPECT_STR_EQ(snap.nextTitle, "Alpha");
    EXPECT_TRUE((snap.flags & fahrplan::Message::kFlagNextSaved) == 0);
}

TEST(service, the_saved_flag_names_the_next_talk_only_when_it_is_saved) {
    Service& svc = loadedService();
    saveTalks(svc, {0});

    fahrplan::Message::Snapshot snap;
    buildMarkedSnapshot(svc, 1500, snap);

    EXPECT_EQ(snap.next, 0);
    EXPECT_STR_EQ(snap.nextTitle, "Alpha");
    EXPECT_TRUE((snap.flags & fahrplan::Message::kFlagNextSaved) != 0);
}

TEST(service, the_saved_flag_is_cleared_again_when_the_next_talk_is_unsaved) {
    Service& svc = loadedService();
    saveTalks(svc, {0});

    fahrplan::Message::Snapshot saved;
    buildMarkedSnapshot(svc, 1500, saved);
    EXPECT_TRUE((saved.flags & fahrplan::Message::kFlagNextSaved) != 0);

    svc.mUi.setSaved(svc.mStore.schedule().talk(0).guid, false);
    fahrplan::Message::Snapshot unsaved;
    buildMarkedSnapshot(svc, 1500, unsaved);
    EXPECT_TRUE((unsaved.flags & fahrplan::Message::kFlagNextSaved) == 0);

    // And re-saving it puts the label back without moving the hero.
    svc.mUi.setSaved(svc.mStore.schedule().talk(0).guid, true);
    fahrplan::Message::Snapshot resaved;
    buildMarkedSnapshot(svc, 1500, resaved);
    EXPECT_TRUE((resaved.flags & fahrplan::Message::kFlagNextSaved) != 0);
    EXPECT_EQ(resaved.next, 0);
}

TEST(service, with_no_upcoming_talk_left_the_saved_flag_is_cleared) {
    // After the last talk has started (all five are 60 minutes, the last starts at 10000),
    // there is no `next`; a saved flag left on a reused message must not survive.
    Service& svc = loadedService();
    saveTalks(svc, {4});

    fahrplan::Message::Snapshot snap;
    snap.flags = static_cast<uint8_t>(snap.flags | fahrplan::Message::kFlagNextSaved);
    fahrplan::setDayFilter(fahrplan::Message::kAllDays);
    fahrplan::buildSnapshot(svc.mStore.schedule(), 20000, fahrplan::Message::kAllRooms,
                            false, false, 1, snap, fahrplan::Message::kAllTracks,
                            fahrplan::Message::kAllDays);
    svc.markNextSaved(snap);

    EXPECT_EQ(snap.next, -1);
    EXPECT_TRUE((snap.flags & fahrplan::Message::kFlagNextSaved) == 0);
}

// --- Saved only: mode wiring, and Home's hero following it ----------------------------
//
// The saved set now chooses WHICH talks Home's hero may use, and a toggle or a save must
// reach the GUI without waiting for the 5 s tick (and without pushing a ListPage that would
// race the page the list screen is already asking for).
//
// A FUTURE programme is needed here: pushSnapshot reads the real clock (MonotonicTime starts
// at std::time(nullptr)), so the five-talk fixture from 1970 is always in the past and every
// mode would have next = -1. These talks start in 2065, so the earliest matching talk is
// always ahead and the hero's choice is observable.

namespace {

const char* kFutureDoc =
    "FAHRPLAN 1\n"
    "CONF 40c3 2900000000 3100000000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal 2\n"
    "TRACK 0 Ethics\n"
    "TRACK 1 Security\n"
    "TALK 3000000000 60 0 0 AAA Future Alpha\n"
    "TALK 3000003600 60 1 1 BBB Future Bravo\n"
    "TALK 3000007200 60 0 1 CCC Future Charlie\n"
    "GUID 0 11111111111111111111111111111111\n"
    "GUID 1 22222222222222222222222222222222\n"
    "GUID 2 33333333333333333333333333333333\n";

/// A service holding the future programme (talks at 3000000000, 3000003600, 3000007200).
Service& futureService()
{
    static Service svc(fixture().kernel);
    svc.mStore.loadFrom(kFutureDoc, std::strlen(kFutureDoc));
    svc.mRoomFilter  = fahrplan::Message::kAllRooms;
    svc.mTrackFilter = fahrplan::Message::kAllTracks;
    svc.mListMode    = fahrplan::Message::kListModeAll;
    return svc;
}

}  // namespace

TEST(service, toggling_saved_only_pushes_a_snapshot_for_home_and_no_list_page) {
    // The switch is pressed on the filter screen, which sends only SetListMode. Home needs
    // the new mode and the saved hero at once; sending a page here would race the list
    // screen's own RequestList (the warning on the handler).
    Service& svc = futureService();
    saveTalks(svc, {1});   // only Bravo is saved; Alpha starts earlier and is NOT saved

    fixture().comm.reset();
    fahrplan::Message::SetListMode msg(fahrplan::Message::kListModeSaved);
    EXPECT_TRUE(svc.handleMessage(&msg));

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.listPageCount, 0);
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeSaved);
    EXPECT_EQ(fixture().comm.lastSnapNext, 1);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Future Bravo");
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 1);
}

TEST(service, switching_saved_only_off_brings_the_whole_programme_hero_back) {
    Service& svc = futureService();
    saveTalks(svc, {1});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    fahrplan::Message::SetListMode msg(fahrplan::Message::kListModeAll);
    EXPECT_TRUE(svc.handleMessage(&msg));

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.listPageCount, 0);
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeAll);
    EXPECT_EQ(fixture().comm.lastSnapNext, 0);   // Alpha, the earliest talk, saved or not
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Future Alpha");
}

TEST(service, saving_a_talk_pushes_a_fresh_snapshot_without_waiting_for_the_tick) {
    // Saving from the talk screen must tell Home immediately: otherwise the hero and the
    // saved count stay stale until the next 5 s tick or a screen switch.
    Service& svc = futureService();
    saveTalks(svc, {});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    fahrplan::Message::SetSaved msg(svc.mStore.schedule().talk(1).guid, 1);
    EXPECT_TRUE(svc.handleMessage(&msg));

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeSaved);
    EXPECT_EQ(fixture().comm.lastSnapNext, 1);
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 1);
    EXPECT_TRUE((fixture().comm.lastSnapFlags & fahrplan::Message::kFlagNextSaved) != 0);
}

TEST(service, unsaving_the_hero_talk_in_saved_only_advances_to_the_next_saved_one) {
    Service& svc = futureService();
    saveTalks(svc, {0, 1});
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    fahrplan::Message::SetSaved msg(svc.mStore.schedule().talk(0).guid, 0);
    EXPECT_TRUE(svc.handleMessage(&msg));

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapNext, 1);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Future Bravo");
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 1);
    // Bravo is now the hero and it is saved, so the SAVED pill is right.
    EXPECT_TRUE((fixture().comm.lastSnapFlags & fahrplan::Message::kFlagNextSaved) != 0);
}

TEST(service, in_all_talks_mode_a_saved_later_talk_leaves_the_hero_alone) {
    Service& svc = futureService();
    saveTalks(svc, {1});

    fixture().comm.reset();
    fahrplan::Message::SetListMode msg(fahrplan::Message::kListModeAll);
    EXPECT_TRUE(svc.handleMessage(&msg));

    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeAll);
    EXPECT_EQ(fixture().comm.lastSnapNext, 0);
    EXPECT_TRUE((fixture().comm.lastSnapFlags & fahrplan::Message::kFlagNextSaved) == 0);
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 1);
}

TEST(service, the_5s_dedupe_sees_a_mode_change_even_when_every_talk_is_saved) {
    // With every talk saved the hero, the count and the flags are identical in both modes;
    // only the MODE differs, and Home's wording depends on it. The tick's comparison has to
    // include it or the mode flip never reaches the screen.
    Service& svc = futureService();
    saveTalks(svc, {0, 1, 2});
    svc.mListMode = fahrplan::Message::kListModeAll;
    svc.pushSnapshot(true);

    svc.mListMode = fahrplan::Message::kListModeSaved;
    fixture().comm.reset();
    svc.pushSnapshot(false);   // the tick's dedupe path

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeSaved);
}

TEST(service, the_5s_dedupe_sees_a_saved_count_change_that_does_not_move_the_hero) {
    // Saving a talk that is not the hero leaves next, flags and the programme count alone.
    // Without savedCount in the comparison Home's "N saved, none here" line would stay one
    // save behind until something else changed.
    Service& svc = futureService();
    saveTalks(svc, {0});
    svc.mListMode = fahrplan::Message::kListModeAll;
    svc.pushSnapshot(true);

    svc.mUi.setSaved(svc.mStore.schedule().talk(2).guid, true);
    fixture().comm.reset();
    svc.pushSnapshot(false);

    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 2);
    EXPECT_EQ(fixture().comm.lastSnapNext, 0);   // the hero did not move
}

TEST(service, hide_past_message_stores_and_reports_the_desired_value) {
    // The message carries the desired value, not a toggle: a duplicate delivery cannot
    // flip the setting back. The snapshot then tells Home and List what is in force.
    Service& svc = futureService();
    svc.mListMode = fahrplan::Message::kListModeAll;
    svc.mUi.setHidePast(true);
    svc.pushSnapshot(true);
    fixture().comm.reset();

    fahrplan::Message::SetHidePast off(0);
    EXPECT_TRUE(svc.handleMessage(&off));
    EXPECT_TRUE(!svc.mUi.hidePast());
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapHidePast, 0);

    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&off));
    EXPECT_TRUE(!svc.mUi.hidePast());   // repeated off is still off
    fixture().comm.reset();

    fahrplan::Message::SetHidePast on(1);
    EXPECT_TRUE(svc.handleMessage(&on));
    EXPECT_TRUE(svc.mUi.hidePast());
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapHidePast, 1);

    // The tick's dedupe must see a Hide past change even when nothing else moved.
    svc.mUi.setHidePast(false);
    svc.pushSnapshot(true);
    fixture().comm.reset();
    svc.mUi.setHidePast(true);
    svc.pushSnapshot(false);
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapHidePast, 1);
}

// --- Home's DOWN: day step before the congress, next event once it has started -----------
//
// The service decides which act Home's DOWN is, from its own clock and schedule, so these
// tests drive the NEXT_EVENT message against programmes built around the test's wall clock.
// The stub clock never advances, so a service's now is frozen at the second it was
// constructed; every fixture below leaves hours of margin, which makes the state (before /
// inside / gap / over) stable however slow the rest of the suite is.

namespace {

/// A service of its own for the event tests. Separate from loadedService() so these
/// fixtures never disturb the handlers the rest of this file pins.
Service& eventService()
{
    static Service svc(fixture().kernel);
    return svc;
}

int64_t eventNow()
{
    return static_cast<int64_t>(std::time(nullptr));
}

/// Three talks running NOW in file order, on two tracks and two rooms, with the third on
/// day 2 so the day filter can narrow the running set:
///   0 "Now Alpha"   room 0  track 0  day 1
///   1 "Now Bravo"   room 1  track 0  day 1   (started later than Alpha)
///   2 "Now Charlie" room 0  track 1  day 2
std::string duringDoc(int64_t now)
{
    char buf[2048];
    std::snprintf(buf, sizeof buf,
                  "FAHRPLAN 1\n"
                  "CONF 40c3 %lld %lld Europe/Berlin\n"
                  "ROOM 0 Saal 1\n"
                  "ROOM 1 Saal 2\n"
                  "TRACK 0 Ethics\n"
                  "TRACK 1 Security\n"
                  "TALK %lld 180 0 0 AAA Now Alpha\n"
                  "TALK %lld 180 1 0 BBB Now Bravo\n"
                  "TALK %lld 180 0 1 CCC Now Charlie\n"
                  "DAY 0 1\n"
                  "DAY 1 1\n"
                  "DAY 2 2\n"
                  "GUID 0 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
                  "GUID 1 bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\n"
                  "GUID 2 cccccccccccccccccccccccccccccccc\n",
                  static_cast<long long>(now - 86400),
                  static_cast<long long>(now + 86400),
                  static_cast<long long>(now - 3600),
                  static_cast<long long>(now - 1800),
                  static_cast<long long>(now - 600));
    return std::string(buf);
}

/// The congress opens in a day; two talks sit on two different days ahead of it.
std::string beforeDoc(int64_t now)
{
    char buf[2048];
    std::snprintf(buf, sizeof buf,
                  "FAHRPLAN 1\n"
                  "CONF 40c3 %lld %lld Europe/Berlin\n"
                  "ROOM 0 Saal 1\n"
                  "TRACK 0 Ethics\n"
                  "TALK %lld 60 0 0 AAA Before Alpha\n"
                  "TALK %lld 60 0 0 BBB Before Bravo\n"
                  "DAY 0 1\n"
                  "DAY 1 2\n"
                  "GUID 0 11111111111111111111111111111111\n"
                  "GUID 1 22222222222222222222222222222222\n",
                  static_cast<long long>(now + 86400),
                  static_cast<long long>(now + 172800),
                  static_cast<long long>(now + 100000),
                  static_cast<long long>(now + 120000));
    return std::string(buf);
}

/// Inside the congress, in a gap: one talk ended, the next is still an hour away.
std::string gapDoc(int64_t now)
{
    char buf[2048];
    std::snprintf(buf, sizeof buf,
                  "FAHRPLAN 1\n"
                  "CONF 40c3 %lld %lld Europe/Berlin\n"
                  "ROOM 0 Saal 1\n"
                  "TRACK 0 Ethics\n"
                  "TALK %lld 60 0 0 AAA Gap Past\n"
                  "TALK %lld 60 0 0 BBB Gap Next\n"
                  "DAY 0 1\n"
                  "DAY 1 1\n"
                  "GUID 0 11111111111111111111111111111111\n"
                  "GUID 1 22222222222222222222222222222222\n",
                  static_cast<long long>(now - 86400),
                  static_cast<long long>(now + 86400),
                  static_cast<long long>(now - 7200),   // ends 3600 s ago
                  static_cast<long long>(now + 3600));
    return std::string(buf);
}

/// The congress window closed a day ago and its only talk is long finished.
std::string overDoc(int64_t now)
{
    char buf[2048];
    std::snprintf(buf, sizeof buf,
                  "FAHRPLAN 1\n"
                  "CONF 40c3 %lld %lld Europe/Berlin\n"
                  "ROOM 0 Saal 1\n"
                  "TRACK 0 Ethics\n"
                  "TALK %lld 60 0 0 AAA Over Past\n"
                  "DAY 0 1\n"
                  "GUID 0 11111111111111111111111111111111\n",
                  static_cast<long long>(now - 172800),
                  static_cast<long long>(now - 86400),
                  static_cast<long long>(now - 150000));
    return std::string(buf);
}

/// Load one of the fixtures above and put every piece of service state the tests touch back
/// to its default, so one test cannot leave a filter or a walk phase for the next.
void loadEventDoc(Service& svc, const std::string& doc)
{
    svc.mStore.loadFrom(doc.c_str(), doc.size());
    svc.mRoomFilter  = fahrplan::Message::kAllRooms;
    svc.mTrackFilter = fahrplan::Message::kAllTracks;
    fahrplan::setDayFilter(fahrplan::Message::kAllDays);
    svc.mListMode = fahrplan::Message::kListModeAll;
    svc.mWalkOffset = 0;
    svc.mUi.clearSaved();
    svc.mUi.setHidePast(false);
}

}  // namespace

TEST(service, before_the_congress_home_down_still_steps_the_day_filter) {
    Service& svc = eventService();
    loadEventDoc(svc, beforeDoc(eventNow()));

    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_TRUE((fixture().comm.lastSnapFlags & fahrplan::Message::FLAG_BEFORE_CONF) != 0);
    EXPECT_EQ(fixture().comm.lastSnapNext, 0);
    EXPECT_EQ(fixture().comm.lastSnapDayFilter, fahrplan::Message::kAllDays);

    // All -> D1: the day filter steps and the hero follows it, exactly as before this change.
    fahrplan::Message::NextEvent down;
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fahrplan::dayFilter(), 1);
    EXPECT_EQ(fixture().comm.lastSnapDayFilter, 1);
    EXPECT_EQ(fixture().comm.lastSnapNext, 0);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Before Alpha");
    EXPECT_EQ(svc.mWalkOffset, 0);   // the event walk is not touched before the start

    // D1 -> D2.
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fahrplan::dayFilter(), 2);
    EXPECT_EQ(fixture().comm.lastSnapDayFilter, 2);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Before Bravo");

    // D2 -> All: the cycle closes.
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
    EXPECT_EQ(fixture().comm.lastSnapDayFilter, fahrplan::Message::kAllDays);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Before Alpha");
    EXPECT_EQ(svc.mWalkOffset, 0);
}

TEST(service, after_the_congress_starts_home_down_skips_to_the_next_running_talk) {
    Service& svc = eventService();
    loadEventDoc(svc, duringDoc(eventNow()));

    fixture().comm.reset();
    svc.pushSnapshot(true);
    const int first = fixture().comm.lastSnapCurrent;
    EXPECT_TRUE(first >= 0 && first < 3);
    static const char* const kNames[3] = {"Now Alpha", "Now Bravo", "Now Charlie"};
    EXPECT_STR_EQ(fixture().comm.lastSnapCurrentTitle, kNames[first]);

    fahrplan::Message::NextEvent down;
    for (int step = 1; step <= 3; ++step) {
        fixture().comm.reset();
        EXPECT_TRUE(svc.handleMessage(&down));
        EXPECT_EQ(fixture().comm.snapshotCount, 1);
        const int expected = (first + step) % 3;   // file order, wrapping at the end
        EXPECT_EQ(fixture().comm.lastSnapCurrent, expected);
        EXPECT_STR_EQ(fixture().comm.lastSnapCurrentTitle, kNames[expected]);
        EXPECT_EQ(svc.mWalkOffset, step);
        // Once started, DOWN never changes the day filter.
        EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
        EXPECT_EQ(fixture().comm.lastSnapDayFilter, fahrplan::Message::kAllDays);
    }
}

TEST(service, with_saved_only_home_down_steps_between_the_saved_talks_running_now) {
    Service& svc = eventService();
    loadEventDoc(svc, duringDoc(eventNow()));
    svc.mUi.setSaved(svc.mStore.schedule().talk(0).guid, true);
    svc.mUi.setSaved(svc.mStore.schedule().talk(1).guid, true);
    svc.mListMode = fahrplan::Message::kListModeSaved;

    fixture().comm.reset();
    svc.pushSnapshot(true);
    // Saved only keeps the freshest saved talk: Bravo started later than Alpha, and Charlie
    // (running now too) is not saved.
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeSaved);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 1);
    EXPECT_STR_EQ(fixture().comm.lastSnapCurrentTitle, "Now Bravo");
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 2);

    fahrplan::Message::NextEvent down;
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 0);   // the other saved talk running now
    EXPECT_STR_EQ(fixture().comm.lastSnapCurrentTitle, "Now Alpha");
    EXPECT_EQ(fixture().comm.lastSnapSavedCount, 2);

    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 1);   // wrapped back to Bravo
    EXPECT_EQ(fixture().comm.lastSnapMode, fahrplan::Message::kListModeSaved);
    EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
}

TEST(service, in_a_gap_home_down_has_nothing_to_skip_to) {
    Service& svc = eventService();
    loadEventDoc(svc, gapDoc(eventNow()));

    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, -1);
    EXPECT_EQ(fixture().comm.lastSnapNext, 1);
    EXPECT_STR_EQ(fixture().comm.lastSnapNextTitle, "Gap Next");

    fixture().comm.reset();
    fahrplan::Message::NextEvent down;
    EXPECT_TRUE(svc.handleMessage(&down));
    // The next event is already on screen, so the press changes nothing and pushes nothing.
    EXPECT_EQ(fixture().comm.snapshotCount, 0);
    EXPECT_EQ(svc.mWalkOffset, 0);   // nor does it shift the walk for later
    EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
}

TEST(service, after_the_congress_is_over_home_down_is_a_documented_no_op) {
    Service& svc = eventService();
    loadEventDoc(svc, overDoc(eventNow()));

    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_TRUE((fixture().comm.lastSnapFlags & fahrplan::Message::FLAG_CONF_OVER) != 0);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, -1);
    EXPECT_EQ(fixture().comm.lastSnapNext, -1);

    fixture().comm.reset();
    fahrplan::Message::NextEvent down;
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 0);
    EXPECT_EQ(svc.mWalkOffset, 0);
    EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
}

TEST(service, a_lone_running_talk_wraps_onto_itself_without_shifting_the_walk) {
    Service& svc = eventService();
    loadEventDoc(svc, duringDoc(eventNow()));
    svc.mTrackFilter = 1;   // only Charlie (track 1) runs now

    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 2);
    EXPECT_STR_EQ(fixture().comm.lastSnapCurrentTitle, "Now Charlie");

    fixture().comm.reset();
    fahrplan::Message::NextEvent down;
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 0);   // the ring has one entry: no visible change
    EXPECT_EQ(svc.mWalkOffset, 0);                // and no phase shift for a later walk
}

TEST(service, home_down_stays_within_the_active_room_track_and_day_filters) {
    Service& svc = eventService();
    const int64_t now = eventNow();
    fahrplan::Message::NextEvent down;

    // Track 0 admits Alpha and Bravo: two candidates, so DOWN alternates them.
    loadEventDoc(svc, duringDoc(now));
    svc.mTrackFilter = 0;
    fixture().comm.reset();
    svc.pushSnapshot(true);
    const int trackFirst = fixture().comm.lastSnapCurrent;
    EXPECT_TRUE(trackFirst == 0 || trackFirst == 1);
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 1 - trackFirst);
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, trackFirst);

    // Room 1 admits only Bravo: nothing to skip to.
    loadEventDoc(svc, duringDoc(now));
    svc.mRoomFilter = 1;
    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 1);
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 0);
    EXPECT_EQ(svc.mWalkOffset, 0);

    // Day 2 admits only Charlie: nothing to skip to, and the chosen day stays put.
    loadEventDoc(svc, duringDoc(now));
    fahrplan::setDayFilter(2);
    fixture().comm.reset();
    svc.pushSnapshot(true);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 2);
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 0);
    EXPECT_EQ(svc.mWalkOffset, 0);
    EXPECT_EQ(fahrplan::dayFilter(), 2);

    // Day 1 admits Alpha and Bravo: two candidates inside the chosen day, so DOWN alternates.
    loadEventDoc(svc, duringDoc(now));
    fahrplan::setDayFilter(1);
    fixture().comm.reset();
    svc.pushSnapshot(true);
    const int dayFirst = fixture().comm.lastSnapCurrent;
    EXPECT_TRUE(dayFirst == 0 || dayFirst == 1);
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(fixture().comm.lastSnapCurrent, 1 - dayFirst);
    EXPECT_EQ(fahrplan::dayFilter(), 1);
    EXPECT_EQ(fixture().comm.lastSnapDayFilter, 1);
}

TEST(service, the_tick_dedupe_sees_the_skipped_talk_and_does_not_push_it_twice) {
    Service& svc = eventService();
    loadEventDoc(svc, duringDoc(eventNow()));

    fixture().comm.reset();
    svc.pushSnapshot(true);
    const int first = fixture().comm.lastSnapCurrent;

    fahrplan::Message::NextEvent down;
    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&down));
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    const int skipped = fixture().comm.lastSnapCurrent;
    EXPECT_TRUE(skipped != first);

    // The next tick rebuilds the same state - WITH the same walk offset - and must treat it
    // as already sent. A tick whose comparison copy was built at offset 0 would see the
    // pre-skip talk instead, look changed, and push it back every five seconds.
    fixture().comm.reset();
    svc.pushSnapshot(false);
    EXPECT_EQ(fixture().comm.snapshotCount, 0);
}

TEST(service, the_filter_screens_own_day_control_still_steps_during_the_congress) {
    // The Filter screen's day row keeps its own meaning: only HOME's DOWN changed once the
    // congress opened, and SET_DAY's cycle (and its held-DOWN shortcut) is untouched.
    Service& svc = eventService();
    loadEventDoc(svc, duringDoc(eventNow()));
    fahrplan::Message::SetDay next(fahrplan::Message::kNextDay);

    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&next));
    EXPECT_EQ(fahrplan::dayFilter(), 1);
    EXPECT_EQ(fixture().comm.snapshotCount, 1);
    EXPECT_EQ(svc.mWalkOffset, 0);   // the day row is not the event walk

    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&next));
    EXPECT_EQ(fahrplan::dayFilter(), 2);   // duringDoc's highest day is 2

    fixture().comm.reset();
    EXPECT_TRUE(svc.handleMessage(&next));
    EXPECT_EQ(fahrplan::dayFilter(), fahrplan::Message::kAllDays);
}
