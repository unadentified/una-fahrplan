// The Fahrplan service process.
//
// Reads the schedule file, owns the clock, and pushes finished answers to the GUI. The
// logic that decides *what* to say lives in ScheduleStore / SnapshotBuilder and is host
// tested; this file is the wiring, the timer, and the message ownership.
//
// MESSAGE OWNERSHIP is the one thing here that is easy to get silently wrong:
// allocateMessage gives a reference count of 1, and sendMessage queues the message and
// takes its own reference. The sender must therefore release its own immediately after
// sending, or the pool drains one entry per push - which on a watch means the app
// quietly stops sending after N updates with nothing in the logs to say why. Pattern
// verified against the SDK's apps and openGym rather than assumed.
//
// There is a second, subtler rule in pushSnapshot: never touch the message after
// releaseMessage. Reading it then is a use-after-free that looks like it works.

#include "Service.hpp"

#include "SDK/Messages/CommandMessages.hpp"   // RequestBacklightSet
#include "SDK/Messages/MessageTypes.hpp"
#include "NowNext.hpp"
#include "SnapshotBuilder.hpp"

#include <cstdio>

// These must come BEFORE the logger header: they configure the logging macros at
// include time, so defining them afterwards is a no-op at best and a redefinition
// warning at worst. (Learned from the compiler, not from the docs.)
#define LOG_MODULE_PRX   "FahrplanSvc"
#define LOG_MODULE_LEVEL LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

namespace {
constexpr uint32_t kTickMs = 5000;  // responsiveness vs. cross-process traffic
constexpr uint32_t kWaitMs = 250;   // getMessage timeout: also the loop's heartbeat
constexpr uint32_t kStatusRev = 1;

/// The schedule index of the talk with @p guid, or -1 when the programme has none. The
/// set the user saves is keyed by identity, and a saved guid can outlive its talk (a
/// revision drops one); the caller keeps the mark either way and pushes nothing here when
/// there is no row to answer about.
int talkIndexForGuid(const fahrplan::Schedule& s, const fahrplan::Guid& guid)
{
    if (guid.isNull()) {
        return -1;
    }
    for (int i = 0; i < s.talkCount(); ++i) {
        const fahrplan::Talk& t = s.talk(i);
        if (t.hasIdentity() && t.guid == guid) {
            return i;
        }
    }
    return -1;
}

/// A stored filter value as computeNowNext wants it: its "no filter" sentinel becomes -1.
int filterIndex(uint8_t value, uint8_t all)
{
    return (value == all) ? -1 : static_cast<int>(value);
}
}  // namespace

Service::Service(SDK::Kernel& kernel)
    : mKernel(kernel)
    , mTime(kernel.sys)
    , mTick(kTickMs)
    , mStore()
    , mScratch()
    , mPushed{}
    , mRev(0)
    , mLastResult(fahrplan::LoadResult::EmptyBaked)
    , mHaveSchedule(false)
    , mStale(false)
    , mGUIStarted(false)
    , mRoomFilter(fahrplan::Message::kAllRooms)
    , mTrackFilter(fahrplan::Message::kAllTracks)
    , mListMode(fahrplan::Message::kListModeAll)
    , mWalkOffset(0)
    , mLastStatusPushed(0xFF)
    , mStatusPushed(false)
{
    // Monotonic UTC: an RTC correction cannot make "now" jump backwards into a talk
    // that has already ended.
    mTime.init();
    mTick.setActive(false);

    LOG_INFO("service constructed\n");
}

int64_t Service::nowEpoch()
{
    return static_cast<int64_t>(mTime.getExpectedUTC());
}

Service::Visible Service::visibleOf(const fahrplan::Message::Snapshot& s)
{
    Visible v{};
    v.current      = s.current;
    v.next         = s.next;
    v.remainingMin = s.remainingMin;
    v.talkCount    = s.talkCount;
    v.startsInMin  = s.startsInMin;
    v.flags        = s.flags;
    v.progressPct  = s.progressPct;
    v.runningNow   = s.runningNow;
    v.roomFilter   = s.roomFilter;
    v.dayFilter    = s.dayFilter;
    v.dayTalkCount = s.dayTalkCount;
    v.savedCount   = s.savedCount;
    v.pastListCount = s.pastListCount;
    v.listMode     = s.listMode;
    v.hidePast     = s.hidePast;
    return v;
}

bool Service::sameVisible(const Visible& a, const Visible& b)
{
    return a.current == b.current
        && a.next == b.next
        && a.remainingMin == b.remainingMin
        && a.talkCount == b.talkCount
        && a.startsInMin == b.startsInMin
        && a.flags == b.flags
        && a.progressPct == b.progressPct
        && a.runningNow == b.runningNow
        && a.roomFilter == b.roomFilter
        && a.dayFilter == b.dayFilter
        && a.dayTalkCount == b.dayTalkCount
        && a.savedCount == b.savedCount
        && a.pastListCount == b.pastListCount
        && a.listMode == b.listMode
        && a.hidePast == b.hidePast;
}

void Service::run()
{
    LOG_INFO("service running\n");

    for (;;) {
        SDK::MessageBase* msg = nullptr;
        if (mKernel.comm.getMessage(msg, kWaitMs)) {
            // Dispatch, then release. A stop request ends the loop after the message has
            // been released, so the pool keeps its count.
            const bool keepRunning = handleMessage(msg);
            mKernel.comm.releaseMessage(msg);
            if (!keepRunning) {
                LOG_INFO("stopping\n");
                return;
            }
        }

        // Checked regardless of whether a message arrived: the wait above is a timeout,
        // not a sleep, so this loops about four times a second and the timer still fires
        // on schedule.
        if (mGUIStarted && mTick.tick()) {
            pushSnapshot(false);
        }
    }
}

bool Service::handleMessage(SDK::MessageBase* msg)
{
    switch (msg->getType()) {
        case SDK::MessageType::COMMAND_APP_STOP:
            // run() releases the message after this returns false; this is the last event
            // we will see.
            return false;

        case SDK::MessageType::COMMAND_APP_NOTIF_GUI_RUN:
            keepBacklightLit();
            onStartGUI();
            break;

        case SDK::MessageType::COMMAND_APP_NOTIF_GUI_STOP:
            onStopGUI();
            break;

        case fahrplan::Message::USER_ACTIVE:
            keepBacklightLit();
            break;

        case fahrplan::Message::REQUEST_STATE:
            // The GUI asks for state on show and whenever it comes back from a
            // sub-screen, which is a good proxy for "someone is using this": it
            // re-arms the backlight without a message per key press.
            keepBacklightLit();
            pushSnapshot(true);
            pushStatus();
            break;

        case fahrplan::Message::RELOAD:
            load("gui requested reload");
            pushSnapshot(true);
            pushStatus();
            pushTracks();
            break;

        case fahrplan::Message::SET_ROOM:
            mRoomFilter = static_cast<fahrplan::Message::SetRoom*>(msg)->room;
            LOG_INFO("room filter now %u\n", static_cast<unsigned>(mRoomFilter));
            pushSnapshot(true);
            break;

        case fahrplan::Message::SET_DAY: {
            uint8_t day = static_cast<fahrplan::Message::SetDay*>(msg)->day;
            if (day == fahrplan::Message::kNextDay) {
                // The Filter screen's own day row (and its held DOWN): the day axis is the
                // picker's business there, and that stays true even during the congress -
                // only HOME's DOWN changed meaning once the congress opened.
                stepDayFilter();
                break;
            }
            fahrplan::setDayFilter(day);
            LOG_INFO("day filter now %u\n", static_cast<unsigned>(day));
            pushSnapshot(true);
            pushStatus();
            pushTracks();
            break;
        }

        case fahrplan::Message::NEXT_EVENT: {
            // Home's DOWN is ONE button with a state-dependent meaning, and the SERVICE
            // decides which one applies: it owns the clock and the schedule.
            //
            // Before the congress opens it is still the day step (Home's hint says
            // "DOWN day"), the same cycle the Filter screen's day row drives. Once the
            // congress has started it is the next event and the day filter must not move:
            // the walk advances to the next talk running NOW in the active set, in file
            // order - the same order the ten-second automatic walk uses - so a press moves
            // the hero at once. Deciding here rather than in the screen also means a
            // snapshot one tick behind the opening banner cannot make the button send the
            // wrong command.
            const auto& s = mStore.schedule();
            const fahrplan::Conference& conf = s.conference();
            const int64_t now = nowEpoch();
            if (conf.present && now < conf.startEpoch) {
                stepDayFilter();
                break;
            }
            // After the congress is over there is nothing left to skip to; the screen
            // already says DONE / "See you next year". Say so in the log rather than
            // leaving a silent press, and leave the day filter where it is.
            if (conf.present && now >= conf.endEpoch) {
                LOG_INFO("next event: congress over, nothing to skip to\n");
                break;
            }
            // Count what is on now in the ACTIVE set - the same filters and list mode the
            // hero is drawn from. Fewer than two candidates means there is nothing to move
            // to: a gap already shows the next upcoming talk, and a lone running talk wraps
            // onto itself. Shift nothing in that case, so a press while a single talk runs
            // (or in a gap) cannot move the phase of a later walk.
            const fahrplan::NowNext n = fahrplan::computeNowNext(
                s, now,
                filterIndex(mRoomFilter, fahrplan::Message::kAllRooms),
                filterIndex(mTrackFilter, fahrplan::Message::kAllTracks),
                filterIndex(fahrplan::dayFilter(), fahrplan::Message::kAllDays),
                &mUi, mListMode == fahrplan::Message::kListModeSaved, mWalkOffset);
            if (n.runningNow <= 1) {
                LOG_INFO("next event: %d running, nothing to skip to\n", n.runningNow);
                break;
            }
            // One step along the walk. Every later snapshot is built with this offset,
            // including the tick's comparison copy, so the tick sees the new current as
            // already sent and does not push it again - and the offset survives the slot's
            // own ten-second advance, which then carries on from the shifted phase.
            ++mWalkOffset;
            LOG_INFO("next event: walk offset %d (of %d running)\n",
                     static_cast<int>(mWalkOffset), n.runningNow);
            pushSnapshot(true);
            break;
        }

        case fahrplan::Message::SET_TRACK:
            mTrackFilter = static_cast<fahrplan::Message::SetTrack*>(msg)->track;
            LOG_INFO("track filter now %u\n", static_cast<unsigned>(mTrackFilter));
            pushSnapshot(true);
            break;

        case fahrplan::Message::REQUEST_TRACKS:
            // The requested page is ignored: the service sends the whole table.
            // See pushTracks() for why.
            pushTracks();
            break;

        case fahrplan::Message::SET_LIST_MODE:
            // The mode chooses which set Home's hero walks as well as which set the list
            // pages, so a toggle must reach the GUI at once - the filter switch and Home's
            // empty states read it from the snapshot. NO LIST PAGE IS PUSHED HERE: the GUI
            // asks for its own page as it opens the list, and pushing one of ours would
            // race that request - the loser would be whichever arrived second.
            mListMode = static_cast<fahrplan::Message::SetListMode*>(msg)->mode;
            LOG_INFO("list mode now %u\n", static_cast<unsigned>(mListMode));
            pushSnapshot(true);
            break;

        case fahrplan::Message::SET_SAVED: {
            const auto* saved = static_cast<fahrplan::Message::SetSaved*>(msg);
            // The saved set is keyed by the talk's IDENTITY: the guid survives a
            // programme revision, where the index it used to be keyed by did not.
            mUi.setSaved(saved->guid, saved->on != 0);
            // Write it first, then report it. The write is what makes the mark
            // survive the app being closed; a failure there is logged rather
            // than shown, because the mark still works for this session and
            // refusing to save would be a worse trade than losing it later.
            if (!mUiStore.save(mKernel.fs, mUi)) {
                LOG_WARNING("could not save the preferences\n");
            }
            // A save names a guid; the schedule is where a guid becomes a row. If the
            // guid is not in the programme the user saved a talk that has since been
            // dropped: there is no screen to answer about, but the mark is kept for if
            // the talk returns.
            const int talkIdx = talkIndexForGuid(mStore.schedule(), saved->guid);
            LOG_INFO("talk %d %s (day now holds %d)\n",
                     talkIdx,
                     saved->on ? "saved" : "unsaved",
                     mUi.savedCount());
            if (talkIdx >= 0) {
                pushDetailAt(static_cast<uint16_t>(talkIdx));
            }
            // Tell every screen the saved set moved: the count, the filter's Clear saved
            // row, and under Saved only Home's hero. This happens even when the guid is
            // not in the loaded programme (a gone mark can still be unsaved), and without
            // waiting for the 5 s tick - a save must not show up one navigation late.
            pushSnapshot(true);
            break;
        }

        case fahrplan::Message::SET_SAVED_AT: {
            const auto* saved = static_cast<fahrplan::Message::SetSavedAt*>(msg);
            setSavedAt(saved->index, saved->on != 0);
            break;
        }

        case fahrplan::Message::CLEAR_SAVED: {
            // The user asked twice on the filter screen; this is the second ask
            // arriving. Nothing is pushed per talk: the whole set goes, and the
            // snapshot's savedCount is what every screen redraws from.
            const int before = mUi.savedCount();
            mUi.clearSaved();
            if (!mUiStore.save(mKernel.fs, mUi)) {
                LOG_WARNING("could not save the preferences after clearing\n");
            }
            LOG_INFO("cleared %d saved talks\n", before);
            pushSnapshot(true);
            break;
        }

        case fahrplan::Message::REQUEST_LIST:
            pushListPage(static_cast<fahrplan::Message::RequestList*>(msg)->first);
            break;

        case fahrplan::Message::REQUEST_DETAIL:
            pushDetail(static_cast<fahrplan::Message::RequestDetail*>(msg)->index);
            break;

        case fahrplan::Message::SET_MASCOTS: {
            const bool on = static_cast<fahrplan::Message::SetMascots*>(msg)->on != 0;
            mUi.setMascots(on);
            // Write it, then report it. The push is what tells the screen the
            // toggle took; the write is what makes it survive the app being
            // closed, and a failure there is logged rather than shown - the
            // setting still works for this session.
            if (!mUiStore.save(mKernel.fs, mUi)) {
                LOG_WARNING("could not save the preferences\n");
            }
            LOG_INFO("mascots %s\n", on ? "on" : "off");
            pushSnapshot(true);
            break;
        }

        case fahrplan::Message::SET_HIDE_PAST: {
            const bool on = static_cast<fahrplan::Message::SetHidePast*>(msg)->on != 0;
            mUi.setHidePast(on);
            if (!mUiStore.save(mKernel.fs, mUi)) {
                LOG_WARNING("could not save the preferences\n");
            }
            LOG_INFO("hide past %s\n", on ? "on" : "off");
            pushSnapshot(true);
            break;
        }

        default:
            break;
    }
    return true;
}

void Service::keepBacklightLit()
{
    auto* msg = mKernel.comm.allocateMessage<SDK::Message::RequestBacklightSet>();
    if (msg == nullptr) {
        LOG_WARNING("message pool exhausted; backlight not requested\n");
        return;                       // the panel simply stays as it was
    }
    msg->brightness       = 100;
    msg->autoOffTimeoutMs = 30000;

    // Same ownership rule as every other send in this file: sendMessage takes its own
    // reference, so the caller's must be released or the pool drains.
    mKernel.comm.sendMessage(msg);
    mKernel.comm.releaseMessage(msg);
}

void Service::onStartGUI()
{
    LOG_INFO("gui started\n");
    mGUIStarted = true;

    // L2-hold belongs to this app. The kernel answers a hold on L2 with music control by
    // default, and with both listening the gesture is a coin toss on hardware - the simulator
    // cannot show this because no kernel is in the way there. The capability is scoped to the
    // app's lifetime, so the music shortcut comes back when Fahrplan closes. The other two
    // keep the kernel's defaults (both enabled) rather than changing them by accident.
    if (auto* caps = mKernel.comm.allocateMessage<SDK::Message::RequestSetCapabilities>()) {
        caps->enPhoneNotification = true;
        caps->enUsbChargingScreen = true;
        caps->enMusicControl      = false;
        mKernel.comm.sendMessage(caps);
        mKernel.comm.releaseMessage(caps);
    } else {
        LOG_WARNING("message pool exhausted; L2-hold may go to music control\n");
    }
    // Before the first snapshot: the GUI's boot screen decides whether to show the
    // mascots from that snapshot alone, and a setting that arrives late would show
    // them to someone who turned them off.
    loadUiSettings();
    load("gui start");
    pushSnapshot(true);
    pushStatus();
    pushTracks();
    mTick.start();
}

void Service::onStopGUI()
{
    LOG_INFO("gui stopped\n");
    mGUIStarted = false;
    mTick.setActive(false);
}

void Service::loadUiSettings()
{
    if (!mUiStore.load(mKernel.fs, mUi)) {
        // A file that exists but cannot be read: keep the defaults rather than
        // refusing to start over a preference.
        LOG_WARNING("preferences unreadable; using defaults\n");
    }
}

void Service::applyUiFlags(fahrplan::Message::Snapshot& s) const
{
    if (!mUi.mascots()) {
        s.flags |= fahrplan::Message::FLAG_MASCOTS_OFF;
    } else {
        s.flags = static_cast<uint8_t>(s.flags & ~fahrplan::Message::FLAG_MASCOTS_OFF);
    }
}

void Service::load(const char* why)
{
    mLastResult = mStore.load();

    if (mLastResult == fahrplan::LoadResult::Ok) {
        mHaveSchedule = true;
        mStale = false;
        // A reloaded programme starts the parallel-talk walk at rest: an offset from the
        // previous data means a talk index's old place, not the new schedule's.
        mWalkOffset = 0;
        LOG_INFO("loaded %d talks (%s)\n", mStore.schedule().talkCount(), why);
        return;
    }

    // Deliberately keep whatever was already loaded. Being one sync behind beats a blank
    // screen, and the GUI shows the stale flag rather than an empty programme.
    mStale = mHaveSchedule;
    LOG_WARNING("load failed: %s (%s)\n", mStore.lastError(), why);
}

void Service::markNextSaved(fahrplan::Message::Snapshot& msg)
{
    // THE HOME HERO RULE, in two modes.
    //
    // In ALL-TALKS mode "next" is the next upcoming talk - the earliest start after now
    // among the talks the filters admit - whether or not it is saved. Saving must not
    // rearrange the schedule under the wearer: the previous rule replaced "next" with the
    // earliest SAVED talk ahead, so saving a later talk made Home's hero jump from the
    // earlier Opening Ceremony to that saved talk. Here the flag only tells the GUI that the
    // talk Home is already showing happens to be saved, so the pill reads SAVED not NEXT.
    //
    // In SAVED-ONLY mode the saved set IS the selection (buildSnapshot restricts current and
    // next to the saved talks), so the hero is the next saved talk and this flag just names
    // it. Filters are already applied by buildSnapshot/computeNowNext in both modes.
    msg.flags = static_cast<uint8_t>(msg.flags & ~fahrplan::Message::kFlagNextSaved);
    if (msg.next < 0) {
        return;
    }
    const auto& s = mStore.schedule();
    if (msg.next >= s.talkCount()) {
        return;
    }
    if (mUi.isSaved(s.talk(msg.next).guid)) {
        msg.flags |= fahrplan::Message::kFlagNextSaved;
    }
}

void Service::pushSnapshot(bool force)
{
    if (!force) {
        // Build into scratch purely to compare. Skipping an identical push matters: at a
        // 5s tick this would otherwise be twelve pointless cross-process messages a
        // minute for the length of the conference.
        buildSnapshot(mStore.schedule(), nowEpoch(), mRoomFilter,
                      mStore.inputTruncated(), mStale, mRev + 1, mScratch, mTrackFilter,
                      fahrplan::dayFilter(), &mUi, mListMode, mWalkOffset);
        applyUiFlags(mScratch);
        // The comparison copy must carry the same saved flag as the sent message, or a
        // saved hero makes every tick look changed and pushes a duplicate snapshot.
        markNextSaved(mScratch);
        if (sameVisible(mPushed, visibleOf(mScratch))) {
            return;
        }
    }

    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::Snapshot>();
    if (msg == nullptr) {
        LOG_WARNING("message pool exhausted; snapshot not sent\n");
        return;
    }

    ++mRev;
    // The saved set and the mode travel with the build: under Saved only the hero is chosen
    // from the saved talks, and savedCount/listMode are reported back for Home's wording.
    // Both are in Visible, so the tick's dedupe sees a count or mode change that leaves the
    // talk indexes where they were.
    buildSnapshot(mStore.schedule(), nowEpoch(), mRoomFilter,
                  mStore.inputTruncated(), mStale, mRev, *msg, mTrackFilter,
                  fahrplan::dayFilter(), &mUi, mListMode, mWalkOffset);
    applyUiFlags(*msg);
    markNextSaved(*msg);

    // Remember what the GUI is now showing BEFORE releasing: `msg` is dead after the
    // release call, and reading its fields then is a use-after-free.
    mPushed = visibleOf(*msg);

    mKernel.comm.sendMessage(msg);
    mKernel.comm.releaseMessage(msg);
}

void Service::stepDayFilter()
{
    // All -> D1 -> D2 ... -> all. The count is the highest day any talk carries, the same
    // rule status uses.
    uint8_t highest = 0;
    const auto& s = mStore.schedule();
    for (int i = 0; i < s.talkCount(); ++i) {
        const uint8_t d = s.talk(i).day;
        if (d > highest) {
            highest = d;
        }
    }
    uint8_t day = fahrplan::Message::kAllDays;
    // kAllDays is 255, so it is "past the last day" as well: the "all" test has to come
    // first, or every press lands on all again.
    const uint8_t nowDay = fahrplan::dayFilter();
    if (highest == 0) {
        day = fahrplan::Message::kAllDays;
    } else if (nowDay == fahrplan::Message::kAllDays) {
        day = 1;
    } else if (nowDay >= highest) {
        day = fahrplan::Message::kAllDays;
    } else {
        day = static_cast<uint8_t>(nowDay + 1);
    }
    fahrplan::setDayFilter(day);
    LOG_INFO("day filter now %u\n", static_cast<unsigned>(day));
    pushSnapshot(true);
    pushStatus();
    pushTracks();
}

void Service::pushListPage(uint16_t first)
{
    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::ListPage>();
    if (msg == nullptr) {
        LOG_WARNING("message pool exhausted; list page not sent\n");
        return;
    }

    buildListPage(mStore.schedule(), mUi, mRoomFilter, mTrackFilter, mListMode, first, mRev, *msg,
                  nowEpoch());
    mKernel.comm.sendMessage(msg);
    mKernel.comm.releaseMessage(msg);
}

void Service::setSavedAt(uint16_t filteredIndex, bool on)
{
    // Resolve the row BEFORE changing the saved set: in SAVED mode an unsave would
    // remove the row from the sequence it is being looked up in, so the lookup must see
    // the page as it was built. talkIndexAt() is the same rule buildListPage used, so
    // the row the wearer held is the talk that changes.
    const int talkIdx = fahrplan::talkIndexAt(mStore.schedule(), mUi, mRoomFilter,
                                              mTrackFilter, mListMode, filteredIndex,
                                              nowEpoch());
    if (talkIdx < 0) {
        LOG_WARNING("save by row %u: no talk at that row\n", static_cast<unsigned>(filteredIndex));
        return;
    }

    mUi.setSaved(mStore.schedule().talk(talkIdx).guid, on);
    if (!mUiStore.save(mKernel.fs, mUi)) {
        LOG_WARNING("could not save the preferences\n");
    }
    LOG_INFO("talk %d %s by row %u (day now holds %d)\n",
             talkIdx, on ? "saved" : "unsaved",
             static_cast<unsigned>(filteredIndex), mUi.savedCount());

    pushSnapshot(true);
    // The page the operated row lives on, page-aligned exactly as requestAround() asks.
    // In SAVED mode an unsave can empty the last page; the GUI then steps back to the
    // page that still holds talks rather than showing an empty placeholder.
    const uint16_t first = static_cast<uint16_t>(
        (filteredIndex / fahrplan::Message::kListPageItems) *
        fahrplan::Message::kListPageItems);
    pushListPage(first);
}

void Service::pushDetailId(uint16_t talkIdx, const fahrplan::Guid& guid)
{
    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::DetailId>();
    if (msg == nullptr) {
        // The screen can still DRAW the talk; it just cannot name a save for it until the
        // pool frees. Not worth failing the Detail over.
        LOG_WARNING("message pool exhausted; detail identity not sent\n");
        return;
    }
    msg->guid    = guid;
    msg->talkIdx = talkIdx;
    mKernel.comm.sendMessage(msg);
    mKernel.comm.releaseMessage(msg);
}

void Service::pushDetail(uint16_t index)
{
    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::Detail>();
    if (msg == nullptr) {
        LOG_WARNING("message pool exhausted; detail not sent\n");
        return;
    }

    // The builder returns false past the end of the filtered schedule, and leaves the
    // message empty. Sending that is deliberate: the screen asked about a row it was
    // showing, and an empty answer tells it so, where silence would leave it waiting.
    const bool found = buildDetail(mStore.schedule(), mUi, mRoomFilter, mTrackFilter,
                                   mListMode, index, mRev, *msg, nowEpoch());
    if (!found) {
        LOG_INFO("detail request past the end (index %u)\n", static_cast<unsigned>(index));
    } else {
        // The speakers, READ FROM THE FILE rather than parsed into the talk table: names
        // are 16 KB of RAM for text one screen at a time shows, and the text is already on
        // the flash (see ScheduleStore::speakersFor - scanned, not stored).
        //
        // `msg->talkIdx` is the talk's index in the FILE, translated by buildDetail through
        // talkIndexAt, which honours the list mode. Resolving `index` again here (as this
        // did) counted a different sequence: resolveTalkIndex ignores the mode, so a row
        // number from "my day" was read as a programme index and speakersFor returned a
        // different talk's PERSON record - the right title credited to someone else, with
        // nothing on screen to say so. The schedule index is the one buildDetail produced,
        // exactly as pushDetailAt uses it.
        mStore.speakersFor(msg->talkIdx, msg->speakers, sizeof msg->speakers);
    }

    mKernel.comm.sendMessage(msg);
    // The identity the screen names a save by, alongside the description it belongs to. The
    // Detail message renders one talk and must stay inside the pool, so the guid travels
    // here instead of on it. See DetailId.
    if (found) {
        pushDetailId(msg->talkIdx, mStore.schedule().talk(msg->talkIdx).guid);
    }
    mKernel.comm.releaseMessage(msg);
}

void Service::pushDetailAt(uint16_t talkIdx)
{
    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::Detail>();
    if (msg == nullptr) {
        LOG_WARNING("message pool exhausted; detail not sent\n");
        return;
    }

    // The reply says where the talk now sits (`index`), which may be nowhere - unsaving
    // the talk the user is looking at, while the list walks only saved talks, is a
    // thing they can do on purpose. See kNotInSequence.
    const bool found = buildDetailAt(mStore.schedule(), mUi, mRoomFilter, mTrackFilter, mListMode,
                                     talkIdx, mRev, *msg, nowEpoch());
    if (!found) {
        LOG_INFO("detail request for a talk that is not in the schedule (%u)\n",
                 static_cast<unsigned>(talkIdx));
    } else {
        // The speakers, exactly as pushDetail fills them. Without this the two paths
        // disagreed: a talk opened from the list carried its title and no names, so the
        // credit screen said "No speakers listed" for a talk that has them, until
        // something re-requested the detail by index. `talkIdx` is the SCHEDULE index
        // here, which is what speakersFor is keyed by - no resolveTalkIndex needed.
        mStore.speakersFor(talkIdx, msg->speakers, sizeof msg->speakers);
    }

    mKernel.comm.sendMessage(msg);
    if (found) {
        pushDetailId(msg->talkIdx, mStore.schedule().talk(talkIdx).guid);
    }
    mKernel.comm.releaseMessage(msg);
}

void Service::pushTracks()
{
    // `auto` rather than naming Schedule: this translation unit never needed the type
    // before, and SnapshotBuilder.hpp only forward-declares it. Deduction avoids adding
    // an include for one local.
    const auto& s = mStore.schedule();
    const int total = s.trackCount();

    // kMaxTracks is 24 and kTracksPerPage is 4, so this is at most six messages. Each is
    // allocated, sent and released in turn: the pool never has to hold them all at once.
    for (int first = 0; first < total; first += fahrplan::Message::kTracksPerPage) {
        auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::Tracks>();
        if (msg == nullptr) {
            LOG_WARNING("message pool exhausted; track page at %d not sent\n", first);
            return;
        }

        msg->first = static_cast<uint8_t>(first);
        msg->total = static_cast<uint8_t>(total > 255 ? 255 : total);
        msg->count = 0;
        for (uint8_t i = 0; i < fahrplan::Message::kTracksPerPage; ++i) {
            const int idx = first + i;
            if (idx >= total) break;
            std::snprintf(msg->names[i], sizeof msg->names[i], "%s", s.trackName(idx));
            ++msg->count;
        }

        mKernel.comm.sendMessage(msg);
        mKernel.comm.releaseMessage(msg);
    }
}

void Service::pushStatus()
{
    const uint8_t code = static_cast<uint8_t>(mLastResult);

    // Only on change: a failing sync would otherwise re-send the same error every tick.
    // The DAY is part of "change" - picking a day sends no new error code, so a status
    // comparing only the result would leave the picker showing the previous day.
    const uint8_t dayNow = fahrplan::dayFilter();
    // The DAY COUNT belongs to "change" too. The first status goes out before the schedule
    // is parsed, carrying zero days; without it in the comparison nothing ever corrected
    // that, so the GUI believed the programme had no days and its day button moved nothing.
    uint8_t days = 0;
    {
        const auto& s = mStore.schedule();
        for (int i = 0; i < s.talkCount(); ++i) {
            const uint8_t d = s.talk(i).day;
            if (d > days) {
                days = d;
            }
        }
    }
    if (mStatusPushed && code == mLastStatusPushed && dayNow == mLastDayPushed
        && days == mLastDayCountPushed) {
        return;
    }

    auto* msg = mKernel.comm.allocateMessage<fahrplan::Message::Status>();
    if (msg == nullptr) {
        return;
    }

    msg->rev    = kStatusRev;
    msg->result = code;
    msg->flags  = mStale ? 1 : 0;
    // Derived rather than stored: a congress with two days then shows two.
    msg->dayCount  = days;
    msg->dayFilter = dayNow;
    std::snprintf(msg->text, sizeof msg->text, "%s", mStore.lastError());

    mKernel.comm.sendMessage(msg);
    mKernel.comm.releaseMessage(msg);

    mLastStatusPushed = code;
    mLastDayPushed    = dayNow;
    mLastDayCountPushed = days;
    mStatusPushed = true;
}
