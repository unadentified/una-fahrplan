/**
 ******************************************************************************
 * @file    Model.hpp
 * @brief   GUI-side state of Fahrplan and its link to the service process.
 *
 * The GUI process holds no schedule data of its own and never reads the file or
 * the clock: the service computes the answer and pushes it here, and this class
 * keeps the most recent copy for the screens to draw.
 *
 * Two things about the message path are easy to get wrong, both silently:
 *
 *  1. **The message is borrowed, not owned.** The framework releases it as soon
 *     as customMessageHandler returns, so anything kept must be COPIED out
 *     during the call - storing the pointer gives a screen a dangling pointer
 *     that usually still reads plausible numbers. Hence the copy helpers in
 *     Model.cpp rather than a pointer member.
 *  2. **Messages can arrive out of order and be dropped when the queue fills.**
 *     Each payload carries its own `rev` and a copy older than the last one
 *     seen is ignored, so a late delivery cannot roll the display backwards.
 ******************************************************************************
 */

#ifndef MODEL_HPP
#define MODEL_HPP

#include <cstdint>

#include "SDK/GUI/Button.hpp"
#include "SDK/Interfaces/ICustomMessageHandler.hpp"
#include "SDK/Interfaces/IGuiLifeCycleCallback.hpp"
#include "SDK/Kernel/Kernel.hpp"

#include "Messages.hpp"

class ModelListener;

class Model : public SDK::Interface::IGuiLifeCycleCallback,
              public SDK::Interface::ICustomMessageHandler
{
public:
    Model();

    /// The screen that receives model events. Exactly one is bound at a time.
    void bind(ModelListener* listener) { mListener = listener; }

    /**
     * @brief Exit the application.
     *
     * Tells the kernel the app is done; the kernel stops both processes.
     */
    void exitApp();

    // --- The most recent service state, safe to read at any time ---
    const fahrplan::Message::Snapshot& snapshot() const { return mSnapshot; }
    const fahrplan::Message::ListPage& listPage() const { return mListPage; }
    const fahrplan::Message::Status&   status() const { return mStatus; }
    bool haveSnapshot() const { return mHaveSnapshot; }

    /// The last full description the service sent, for the detail screen. `haveDetail()`
    /// is false until one arrives, and again if the request turned out to be past the end
    /// of the schedule - so the screen can tell "not yet" from "no such talk".
    const fahrplan::Message::Detail& detail() const { return mDetail; }
    bool haveDetail() const { return mHaveDetail; }

    /// The identity of the talk the last Detail described - what the detail screen NAMES a
    /// save by. It is not on the Detail message (that message renders one talk and must fit
    /// the pool), so the service sends it alongside as a DetailId and this keeps the latest.
    /// `detailGuidTalkIdx()` is the talk that guid is for, so a screen showing a different
    /// talk can tell an answer to a question it is no longer asking.
    const fahrplan::Guid& detailGuid() const { return mDetailGuid; }
    uint16_t detailGuidTalkIdx() const { return mDetailGuidTalkIdx; }

    /**
     * @brief The schedule's tracks, for the filter picker.
     *
     * Accumulated from the pages the service pushes at start (Service::pushTracks) and
     * held as NAMES, not as a message: a message is released as soon as the handler
     * returns, and the picker outlives it. `haveTracks()` is false until the first page
     * arrives, so a caller can tell "not loaded yet" from "the schedule has none".
     */
    bool haveTracks() const { return mHaveTracks; }
    int  trackCount() const { return mTrackTotal; }
    const char* trackName(int i) const
    {
        return (i >= 0 && i < mTrackTotal) ? mTrackNames[i] : "";
    }

    /// The active track filter, or kAllTracks for none. Read from the last snapshot: the
    /// service owns the filter, so there is exactly one copy of it to be wrong.
    uint8_t trackFilter() const { return mSnapshot.trackFilter; }

    /**
     * @brief Which item of the held list page the detail screen should show.
     *
     * Held here rather than passed to the detail screen's constructor: screens are
     * created by the manager's switch, which knows a ScreenId and nothing else, and
     * widening that would put list state into the screen plumbing. The list sets
     * this as it hands over; the detail reads it.
     */
    uint16_t selected() const { return mSelected; }
    void setSelected(uint16_t idx) { mSelected = idx; }

    /**
     * @brief Whether the user turned the boot-screen mascots off.
     *
     * Read from the last snapshot rather than kept as state of its own: the service
     * owns the preference (it is the process with the file system) and reports it in
     * the snapshot's flags, so there is exactly one copy of it to be wrong.
     */
    bool mascotsOff() const { return (mSnapshot.flags & fahrplan::Message::FLAG_MASCOTS_OFF) != 0; }

    /// Whether the service is hiding ended talks from the list (the default). Read from
    /// the snapshot so the toggle and the list cannot disagree about the current state.
    bool hidePast() const { return mSnapshot.hidePast != 0; }
    /// Talks in the active list set that Hide past is currently keeping out of the list.
    uint16_t pastListCount() const { return mSnapshot.pastListCount; }

    // --- Commands to the service ---
    void requestState();
    void reload();
    void setRoom(uint8_t room);
    void requestList(uint16_t first);
    /// Ask the service to describe one talk in full, by filtered index.
    void requestDetail(uint16_t index);
    /// Turn the boot-screen mascots on or off. The service persists it.
    void setMascots(bool on);
    /// Hide or show ended talks in the list. The service persists it.
    void setHidePast(bool on);
    /// Ask for the track table. The service answers with every page of it.
    void requestTracks();
    /// Filter the schedule to one track, or kAllTracks for no filter.
    void setTrack(uint8_t track);

    /// The day axis, as the service reports it: how many days the programme has, and which
    /// one is in force (kAllDays for none). The picker cannot invent either.
    uint8_t dayCount() const { return mStatus.dayCount; }
    uint8_t activeDay() const { return mStatus.dayFilter; }
    void setDay(uint8_t day);
    /// Home's DOWN: the service decides whether it steps the day filter (before the
    /// congress opens) or advances to the next event (once it has started), so the screen
    /// carries no calendar and no copy of the schedule.
    void nextEvent();

    /// Save a talk to the user's day, or take it out of it. Named by the talk's GUID
    /// (Model::detailGuid(), sent alongside the Detail rather than on it), not by its place
    /// in the schedule: a programme position moves when a talk is added or dropped, so a
    /// place-keyed save would come to mean a different talk after a revision. The guid is
    /// the talk's identity and does not move.
    void setSaved(const fahrplan::Guid& guid, bool on);

    /// Save/unsave the talk at a row of the filtered list the service is currently
    /// paging. Used by the list's hold-SELECT gesture, whose ListPage items carry no
    /// guid; the service resolves the row through talkIndexAt() and writes by guid.
    void setSavedAt(uint16_t index, bool on);

    /// Which set the list walks: the programme, or the user's own saved talks.
    void setListMode(uint8_t mode);

    /// Forget every saved talk. The screen that calls this has already asked twice.
    void clearSaved();

    /// How many talks are saved, from the last snapshot.
    uint16_t savedCount() const { return mSnapshot.savedCount; }

    /// The mode the GUI last ASKED for. A request echo rather than a second copy of the
    /// state: the service owns the mode and every page it sends states the one it was
    /// built with (ListPage::mode), which is what a screen draws from. This exists so a
    /// screen can notice that the page it is holding was built for the other view.
    uint8_t listMode() const { return mListMode; }

    void handleKeyEvent(uint8_t key);

    /// The list row to return to after a detail view. It lives here because screens are
    /// created and DESTROYED on every switch (ScreenManager::switchNow deletes the old one),
    /// so anything remembered by ListScreen itself is gone by the time it comes back.
    int32_t mListReturn = -1;   ///< row to restore after a detail view

    void rememberListIndex(uint16_t absolute) { mListReturn = static_cast<int32_t>(absolute); }
    int32_t takeListIndex() { const int32_t v = mListReturn; mListReturn = -1; return v; }

protected:
    // IGuiLifeCycleCallback: the kernel's lifecycle, forwarded by the port.
    void onStart() override;
    void onFrame() override;
    void onResume() override;
    void onSuspend() override;
    void onStop() override;

    bool customMessageHandler(SDK::MessageBase* msg) override;

private:
    ModelListener*     mListener;
    const SDK::Kernel& mKernel;  ///< The GUI process's kernel interface

    fahrplan::Message::Snapshot mSnapshot {};
    fahrplan::Message::ListPage mListPage {};
    fahrplan::Message::Status   mStatus {};
    fahrplan::Message::Detail   mDetail {};
    bool                        mHaveDetail = false;

    /// The identity of the talk the last Detail described. See detailGuid().
    fahrplan::Guid mDetailGuid {};
    uint16_t       mDetailGuidTalkIdx = fahrplan::Message::kNotInSequence;

    // The track table, accumulated from the pages the service pushes. Fixed size, and
    // copied out of each message, because a message is released the moment the handler
    // returns - the picker draws long after that.
    char mTrackNames[fahrplan::kMaxTracks][fahrplan::kTrackNameMax + 1] = {{0}};
    int  mTrackTotal = 0;
    bool mHaveTracks = false;

    // Per-domain high-water marks. A snapshot older than what we already have is
    // dropped rather than drawn.
    uint32_t mSnapshotRev = 0;
    uint32_t mListRev     = 0;
    uint32_t mStatusRev   = 0;

    bool mHaveSnapshot = false;

    /// Item of the held page the detail screen shows. See selected().
    uint16_t mSelected = 0;

    /// The list mode the GUI last asked for. See listMode().
    uint8_t mListMode = fahrplan::Message::kListModeAll;
};

#endif // MODEL_HPP
