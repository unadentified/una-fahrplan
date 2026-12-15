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
#include <initializer_list>
#include <memory>
#include <new>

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
    }

    int      detailCount = 0;
    uint16_t lastTalkIdx = 0;
    uint16_t lastIndex   = 0;
    char     lastTitle[fahrplan::Message::kDetailTitleChars] {};
    char     lastSpeakers[fahrplan::Message::kSpeakerNamesChars] {};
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
