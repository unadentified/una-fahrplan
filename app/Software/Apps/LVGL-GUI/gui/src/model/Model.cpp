/**
 ******************************************************************************
 * @file    Model.cpp
 * @brief   GUI-side state of Fahrplan and its link to the service process.
 ******************************************************************************
 */

#include <cstring>
#include <cstdio>

#include "gui/model/Model.hpp"
#include "gui/model/ModelListener.hpp"

#include "SDK/Kernel/KernelProviderGUI.hpp"
#include "SDK/Messages/MessageGuard.hpp"
#include "SDK/Port/LVGL/LvglPort.hpp"

#define LOG_MODULE_PRX      "Model"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

namespace {

// The framework frees an incoming message as soon as customMessageHandler returns, so
// the payload must be copied out during the call. Field by field, not memcpy: these
// structs derive from MessageBase, which carries atomics, so they are not trivially
// copyable and copying the base would corrupt the pool's reference counting.

void copySnapshot(fahrplan::Message::Snapshot& dst, const fahrplan::Message::Snapshot& src)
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
    // filtering. See the note on the items loop below: wholesale assignment is the cure.
    dst.trackFilter    = src.trackFilter;
    dst.flags          = src.flags;
    dst.progressPct    = src.progressPct;
    dst.runningNow     = src.runningNow;
    // The day of the talk on screen. It rotted here first: the field was added to the message
    // and not to this copy, so Home kept reading 0 and printed no day at all - the same failure
    // that `trackFilter` and `mode` had, twice, in this same function.
    dst.currentDay     = src.currentDay;
    dst.nextDay        = src.nextDay;
    std::memcpy(dst.currentTitle, src.currentTitle, sizeof dst.currentTitle);
    std::memcpy(dst.currentRoom, src.currentRoom, sizeof dst.currentRoom);
    std::memcpy(dst.nextTitle, src.nextTitle, sizeof dst.nextTitle);
    std::memcpy(dst.nextRoom, src.nextRoom, sizeof dst.nextRoom);
}

void copyDetail(fahrplan::Message::Detail& dst, const fahrplan::Message::Detail& src)
{
    dst.rev     = src.rev;
    dst.index   = src.index;
    dst.talkIdx = src.talkIdx;
    dst.durMin  = src.durMin;
    dst.whenMin = src.whenMin;
    dst.roomIdx = src.roomIdx;
    dst.flags   = src.flags;
    std::memcpy(dst.title, src.title, sizeof dst.title);
    std::memcpy(dst.room, src.room, sizeof dst.room);
    // The same rot as the two copies above: a field added to the message is dropped here
    // until it is named, and the detail screen then showed an empty track line while the
    // service had sent the name. Third time in this file - name every field.
    std::memcpy(dst.track, src.track, sizeof dst.track);
    // Named like every other field here - see the note above: this copy is field by field,
    // so a field missing from it is a field the GUI never sees.
    std::memcpy(dst.speakers, src.speakers, sizeof dst.speakers);
    dst.day = src.day;
}

void copyListPage(fahrplan::Message::ListPage& dst, const fahrplan::Message::ListPage& src)
{
    dst.rev        = src.rev;
    dst.first      = src.first;
    dst.total      = src.total;
    dst.roomFilter = src.roomFilter;
    dst.trackFilter = src.trackFilter;  // see copySnapshot: a field-by-field copy rots
    // ...and it rotted again here, exactly as that comment predicts: `mode` was added to
    // the message and not to this copy, so the GUI's page read kListModeAll however the
    // service had built it. The list then drew the wrong view - the "my day" header (which
    // reads the mode from the model, not from the page) said MY DAY while the rows beneath
    // it were marked up as the programme. It compiled, the suite passed, and the render
    // looked plausible; only a pixel check of the tip line found it.
    dst.mode       = src.mode;
    dst.count      = src.count;
    // Item is a plain aggregate - no base class, no atomics - so it can be assigned
    // wholesale. The field-by-field version this replaces silently dropped the display
    // time when that field was added, and the list then rendered "0:00" from an
    // uninitialised member. Assignment cannot rot the same way.
    for (uint8_t i = 0; i < fahrplan::Message::kListPageItems; ++i) {
        dst.items[i] = src.items[i];
    }
}

void copyStatus(fahrplan::Message::Status& dst, const fahrplan::Message::Status& src)
{
    dst.rev    = src.rev;
    dst.result = src.result;
    dst.flags  = src.flags;
    dst.dayCount  = src.dayCount;
    dst.dayFilter = src.dayFilter;
    std::memcpy(dst.text, src.text, sizeof dst.text);
}

}  // namespace

Model::Model()
    : mListener(nullptr)
    , mKernel(SDK::KernelProviderGUI::GetInstance().getKernel())
{
    // The port owns the kernel's lifecycle slot and forwards each event here, and it is
    // also what delivers the service's messages on the GUI thread.
    SDK::LVGL::Port::GetInstance().setAppLifeCycleCallback(this);
    SDK::LVGL::Port::GetInstance().setCustomMessageHandler(this);
}

void Model::exitApp()
{
    LOG_INFO("Manually exiting the application\n");
    SDK::LVGL::Port::GetInstance().setAppLifeCycleCallback(nullptr);

    // No return on the watch: the kernel stops the GUI process. In the simulator this
    // makes the port's frame loop return.
    mKernel.sys.exit();
}

// --- Commands to the service ---

void Model::requestState()
{
    SDK::send_msg<fahrplan::Message::RequestState>(mKernel);
}

void Model::reload()
{
    SDK::send_msg<fahrplan::Message::Reload>(mKernel);
}

void Model::setDay(uint8_t day)
{
    SDK::send_msg<fahrplan::Message::SetDay>(mKernel, day);
}

void Model::setRoom(uint8_t room)
{
    SDK::send_msg<fahrplan::Message::SetRoom>(mKernel, room);
}

void Model::requestList(uint16_t first)
{
    SDK::send_msg<fahrplan::Message::RequestList>(mKernel, first);
}

void Model::requestDetail(uint16_t index)
{
    SDK::send_msg<fahrplan::Message::RequestDetail>(mKernel, index);
}

void Model::setMascots(bool on)
{
    SDK::send_msg<fahrplan::Message::SetMascots>(mKernel, static_cast<uint8_t>(on ? 1 : 0));
}

void Model::requestTracks()
{
    SDK::send_msg<fahrplan::Message::RequestTracks>(mKernel, static_cast<uint8_t>(0));
}

void Model::setTrack(uint8_t track)
{
    SDK::send_msg<fahrplan::Message::SetTrack>(mKernel, track);
}

void Model::setSaved(const fahrplan::Guid& guid, bool on)
{
    SDK::send_msg<fahrplan::Message::SetSaved>(mKernel, guid, static_cast<uint8_t>(on ? 1 : 0));
}

void Model::setListMode(uint8_t mode)
{
    mListMode = mode;
    SDK::send_msg<fahrplan::Message::SetListMode>(mKernel, mode);
}

void Model::acceptMigration()
{
    // Clear the local copy at once, so returning to Home does not bounce straight back
    // here while the service's present=0 answer is still in flight.
    mOfferPresent = false;
    SDK::send_msg<fahrplan::Message::SetMigration>(mKernel, static_cast<uint8_t>(1));
}

void Model::declineMigration()
{
    mOfferPresent = false;
    SDK::send_msg<fahrplan::Message::SetMigration>(mKernel, static_cast<uint8_t>(0));
}

// Nothing here yet: the stored index is consumed by ListScreen::onShow.

void Model::handleKeyEvent(uint8_t key)
{
    LOG_DEBUG("key = %u\n", static_cast<unsigned>(key));
    // Every press re-arms the panel light. The service owns the backlight and the GUI is
    // where presses arrive, so this is the one message that has to cross for it.
    SDK::send_msg<fahrplan::Message::UserActive>(mKernel);
}

// --- Lifecycle ---

void Model::onStart()
{
    LOG_INFO("started\n");
    // The service loads on GUI start and pushes immediately, but asking is cheap and
    // makes the GUI correct even if it was started before the service was ready.
    requestState();
}

void Model::onFrame()
{
    // Nothing per-frame: redraws are driven by incoming snapshots, not by a poll.
}

void Model::onResume()
{
    LOG_INFO("resumed\n");
    // Whatever happened while we were suspended, the display is stale.
    requestState();
}

void Model::onSuspend()
{
    LOG_INFO("suspended\n");
}

void Model::onStop()
{
    LOG_INFO("stopped\n");
}

// --- Service -> GUI ---

bool Model::customMessageHandler(SDK::MessageBase* message)
{
    // A screen is not always bound (during a screen switch, or before the first one is
    // created). A null-object listener means the routing below needs no null checks.
    static ModelListener sNullListener;
    ModelListener* listener = mListener ? mListener : &sNullListener;

    switch (message->getType()) {
        case fahrplan::Message::SNAPSHOT: {
            auto* msg = static_cast<fahrplan::Message::Snapshot*>(message);
            if (msg->rev < mSnapshotRev) break;  // stale or reordered: never go backwards
            mSnapshotRev = msg->rev;
            copySnapshot(mSnapshot, *msg);
            mHaveSnapshot = true;
            listener->onSnapshot(mSnapshot);
        } break;

        case fahrplan::Message::LIST_PAGE: {
            auto* msg = static_cast<fahrplan::Message::ListPage*>(message);
            if (msg->rev < mListRev) break;
            mListRev = msg->rev;
            copyListPage(mListPage, *msg);
            listener->onListPage(mListPage);
        } break;

        case fahrplan::Message::DETAIL: {
            auto* msg = static_cast<fahrplan::Message::Detail*>(message);
            copyDetail(mDetail, *msg);
            // No rev high-water mark here, unlike the streams above: this is a direct
            // answer to a request, not a recurring push, and the detail screen needs to
            // see the reply even when the service's rev has not moved since it asked.
            mHaveDetail = (mDetail.title[0] != '\0');
            listener->onDetail(mDetail);
        } break;

        case fahrplan::Message::DETAIL_IDENTITY: {
            auto* msg = static_cast<fahrplan::Message::DetailId*>(message);
            // The guid the detail screen names a SAVE by, arriving alongside the Detail it
            // belongs to (the render message does not carry it - see DetailId). Kept with
            // its talkIdx so the screen can refuse an identity for a talk it is no longer
            // showing rather than saving the wrong one. No listener callback: the pill is
            // drawn from the Detail's flags, and the guid is only read when a save happens.
            mDetailGuid        = msg->guid;
            mDetailGuidTalkIdx = msg->talkIdx;
        } break;

        case fahrplan::Message::TRACKS: {
            auto* msg = static_cast<fahrplan::Message::Tracks*>(message);
            // Accumulate rather than replace. The table arrives as several pages, each
            // naming its own offset, so writing at first+i leaves the pages that did not
            // change intact - which is what makes a re-push after a reload safe.
            for (uint8_t i = 0; i < msg->count; ++i) {
                const int idx = static_cast<int>(msg->first) + i;
                if (idx < 0 || idx >= fahrplan::kMaxTracks) continue;
                std::snprintf(mTrackNames[idx], sizeof mTrackNames[idx], "%s", msg->names[i]);
            }
            mTrackTotal = (msg->total > fahrplan::kMaxTracks) ? fahrplan::kMaxTracks : msg->total;
            mHaveTracks = true;
            listener->onTracks();
        } break;

        case fahrplan::Message::STATUS: {
            auto* msg = static_cast<fahrplan::Message::Status*>(message);
            if (msg->rev < mStatusRev) break;
            mStatusRev = msg->rev;
            copyStatus(mStatus, *msg);
            listener->onStatus(mStatus);
        } break;

        case fahrplan::Message::MIGRATION_OFFER: {
            auto* msg = static_cast<fahrplan::Message::MigrationOffer*>(message);
            // Copied out field by field, like every message that outlives its handler: the
            // screen draws the counts long after this returns.
            mOfferPresent   = msg->present != 0;
            mOfferMatched   = msg->matched;
            mOfferUnmatched = msg->unmatched;
            listener->onMigrationOffer();
        } break;

        default:
            break;
    }

    // Always true: these are one-way notifications and the sender does not read the
    // result, so reporting a failure would only add noise to its logs.
    return true;
}
