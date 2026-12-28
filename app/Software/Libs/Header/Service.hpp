// The service process: owns the schedule, owns the clock, pushes answers to the GUI.
//
// Why this is a separate process at all is worth stating, because it looks like
// overhead: the GUI process redraws a 240x240 panel and must never block on a file
// read or a date calculation. The service can block on both. Splitting them means a
// slow or failed load cannot produce a dropped frame, and it means the interesting
// logic lives where host tests can reach it - the store, the parser and the snapshot
// builder are all SDK-free for exactly that reason. This class is the thin wiring
// around them.

#pragma once

#include "SDK/Interfaces/IFileSystem.hpp"
#include "SDK/Interfaces/ISystem.hpp"
#include "SDK/Kernel/Kernel.hpp"
#include "SDK/Messages/MessageBase.hpp"
#include "SDK/Metrics/MonotonicTime.hpp"
#include "SDK/Timer/Timer.hpp"

#include "Messages.hpp"
#include "ScheduleStore.hpp"
#include "UiSettings.hpp"
#include "UiSettingsStore.hpp"

class Service {
public:
    explicit Service(SDK::Kernel& kernel);
    ~Service() = default;

    // Runs until COMMAND_APP_STOP. Does not return otherwise.
    void run();

private:
    /// Dispatch one incoming message. Returns false when the service should stop.
    /// Split out of run() so a host test can drive the message wiring directly instead of
    /// re-implementing the loop; run() owns the release, as before.
    bool handleMessage(SDK::MessageBase* msg);

    void onStartGUI();

    /// Mark the snapshot when the next UPCOMING talk is one the wearer saved
    /// (FLAG_NEXT_SAVED). In all-talks mode the hero is the next upcoming talk and this
    /// never reorders it; in saved-only mode the saved set is the selection (see
    /// buildSnapshot) and this flag names the chosen talk as saved.
    void markNextSaved(fahrplan::Message::Snapshot& msg);

    /// Ask the kernel to light the panel. 30 s, re-armed on GUI start and on every state
    /// request: `timeout = 0` would mean "never dim", which is a battery drain the user
    /// cannot attribute to anything.
    void keepBacklightLit();
    void onStopGUI();

    // Reads the schedule and pushes the result. Safe to call repeatedly.
    void load(const char* why);

    // Recomputes now/next and pushes a snapshot - but only when the visible answer has
    // changed, otherwise a 5s tick would push an identical message twelve times a
    // minute for the length of the conference.
    void pushSnapshot(bool force);

    void pushListPage(uint16_t first);
    /// Cycle the day filter All -> D1 -> ... -> All and tell every screen. Shared by the
    /// Filter screen's own day row (SET_DAY with kNextDay) and by Home's DOWN before the
    /// congress opens (NEXT_EVENT), so the two cannot drift apart: the rule is arithmetic
    /// against the schedule's highest day, and it lives in one place.
    void stepDayFilter();
    /// Save or unsave the talk at a filtered list row, addressed by the row the GUI
    /// displayed. The list's items carry no guid (the page is full at the pool ceiling),
    /// so the service resolves the row with talkIndexAt() - the same rule that built the
    /// page - and writes the saved set by the talk's guid. Answers with a fresh snapshot
    /// and the affected list page so the row's mark updates without a re-open.
    void setSavedAt(uint16_t filteredIndex, bool on);
    /// One talk in full, by its index in the filtered sequence. Answers the detail screen.
    void pushDetail(uint16_t index);

    /// The identity of the talk a Detail describes, sent alongside it. The Detail message
    /// renders one talk and must stay inside the pool, so it no longer carries the guid;
    /// the screen names a SAVE by the guid, so it has to arrive here. A null guid (a talk
    /// the bridge gave none) is sent as-is: the screen then refuses the save, which is the
    /// point - it must not invent an identity.
    void pushDetailId(uint16_t talkIdx, const fahrplan::Guid& guid);

    /// One talk in full, by its index in the SCHEDULE. Answers a save, which has just
    /// changed the saved set - and so may have moved the talk's place in the list, or
    /// taken it out of the list altogether. Sending back a description addressed by the
    /// listing the user was looking at would name whatever slide into that position.
    void pushDetailAt(uint16_t talkIdx);

    // Pushes every page of the track table.
    //
    // All of them, not on demand: the table is bounded (kMaxTracks names, kTracksPerPage
    // per message), so the whole thing is a handful of small messages - and the Settings
    // row has to NAME the active track, which may sit on any page. Paging only on demand
    // would leave that row unable to name a track the picker had not scrolled to yet.
    void pushTracks();
    void pushStatus();

    /// Reads the app's own preferences. Called when the GUI starts, i.e. before the
    /// first snapshot goes out, so the boot screen never has to guess.
    void loadUiSettings();

    /// Marks the snapshot with what the preferences change about it. Applied to BOTH
    /// the message and the comparison copy: the dedupe in pushSnapshot compares
    /// flags, so a toggle that did not reach the copy would be swallowed as
    /// "nothing changed" - the one bug this screen would be hardest to notice.
    void applyUiFlags(fahrplan::Message::Snapshot& s) const;

    int64_t nowEpoch();

    SDK::Kernel& mKernel;

    // Monotonic, so an RTC correction cannot make "now" jump backwards into the middle
    // of a talk that already ended.
    SDK::Metric::MonotonicTime<SDK::Interface::ISystem> mTime;

    SDK::Timer mTick;
    fahrplan::ScheduleStore mStore;

    // The user's own preferences, and the file they live in. The service owns
    // both because it is the process that has the file system.
    fahrplan::UiSettingsStore mUiStore;
    fahrplan::UiSettings mUi;

    // The subset of a snapshot that decides whether the screen must change. Kept as a
    // plain value type deliberately: SDK::MessageBase contains atomics, so it is
    // neither copyable nor trivially copyable, and comparing or memcpy-ing whole
    // messages is not available. Copying one is a compile error, which is the right
    // outcome - it stops anyone quietly doing it wrong.
    struct Visible {
        int16_t  current;
        int16_t  next;
        int16_t  remainingMin;
        uint16_t talkCount;
        uint32_t startsInMin;
        uint8_t  flags;
        uint8_t  progressPct;
        uint8_t  runningNow;
        uint8_t  roomFilter;
        uint8_t  dayFilter;
        uint8_t  dayTalkCount;
        // The saved count and the list mode are part of "what the screen shows": Home's
        // wording and, under Saved only, the hero itself depend on both, so a tick that
        // changed either must push even when the talk indexes stayed put.
        uint16_t savedCount;
        uint16_t pastListCount;
        uint8_t  listMode;
        uint8_t  hidePast;
    };

    static Visible visibleOf(const fahrplan::Message::Snapshot& s);
    static bool sameVisible(const Visible& a, const Visible& b);

    fahrplan::Message::Snapshot mScratch;  // builder target, for comparison only
    Visible mPushed;                       // what the GUI is currently showing
    uint32_t mRev;
    fahrplan::LoadResult mLastResult;
    bool mHaveSchedule;  // a load has succeeded at least once
    bool mStale;         // showing an older load because the latest one failed
    bool mGUIStarted;
    uint8_t mRoomFilter;
    uint8_t mTrackFilter;
    /// Which set the list walks: the programme, or the user's own saved talks. The
    /// service's, like the filters, because it is what pages the list - one copy, one
    /// place to be wrong.
    uint8_t mListMode;

    /// Phase of Home's parallel-talk walk, in talks: every NEXT_EVENT press while the
    /// congress runs adds one, so the hero moves at once and the ten-second automatic walk
    /// carries on from the shifted phase. It touches nothing but which running talk is
    /// `current` (see computeNowNext), and a successful reload starts the walk at rest.
    int32_t mWalkOffset;

    // Last status pushed, so an unchanged error is not re-sent every tick.
    uint8_t mLastStatusPushed;
    uint8_t mLastDayPushed = fahrplan::Message::kAllDays;   ///< day the last Status described
    uint8_t mLastDayCountPushed = 0xFF;                      ///< day count the last Status carried
    bool mStatusPushed;
};
