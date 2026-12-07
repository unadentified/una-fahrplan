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

    // --- Commands to the service ---
    void requestState();
    void reload();
    void setRoom(uint8_t room);
    void requestList(uint16_t first);

    void handleKeyEvent(uint8_t key);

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

    // Per-domain high-water marks. A snapshot older than what we already have is
    // dropped rather than drawn.
    uint32_t mSnapshotRev = 0;
    uint32_t mListRev     = 0;
    uint32_t mStatusRev   = 0;

    bool mHaveSnapshot = false;
};

#endif // MODEL_HPP
