/**
 ******************************************************************************
 * @file    ScreenManager.hpp
 * @brief   Owns the current screen and switches between them.
 *
 * Switching is deferred to the LVGL thread through lv_async_call. It has to be:
 * a message can arrive at any moment, including mid-animation, and deleting and
 * rebuilding screens from inside that would tear objects out from under LVGL.
 * The async hop also collapses a burst of switch requests into one.
 ******************************************************************************
 */

#ifndef SCREEN_MANAGER_HPP
#define SCREEN_MANAGER_HPP

#include <cstdint>

class Model;
class Screen;

enum class ScreenId : uint8_t {
    Boot,     ///< the 40C3 Citizens - or straight past them, if turned off
    Home,     ///< what is on now, and what is next
    List,     ///< the upcoming talks
    Detail,   ///< one talk in full: the title the list row cannot hold
    Speakers, ///< who is speaking: the credit, as a submenu of one talk
    Settings, ///< the app's own preferences
    Filter,   ///< the track picker: filter the programme to one track
    Migration,///< offer to carry title-keyed saves over to the official feed's guids
    About,    ///< what the app is: version, data credit, artwork credit
};

class ScreenManager
{
public:
    static ScreenManager& instance();

    void start(Model& model, ScreenId first);
    bool goTo(ScreenId id);

    ScreenId current() const { return mCurrentId; }

    /// The screen goTo() just left. Readers such as the filter need it: it can be opened
    /// from Home (L1) or from Settings, and BACK has to return to whichever it was - it
    /// always went to the talk list, which is where it used to be opened from, and that put
    /// the wearer somewhere he never was.
    ScreenId previous() const { return mPreviousId; }

private:
    ScreenManager() = default;

    static void asyncCb(void* user);
    void switchNow(ScreenId id);
    Screen* create(ScreenId id);

    Model*   mModel      = nullptr;
    Screen*  mCurrent     = nullptr;
    ScreenId mPreviousId  = ScreenId::Home;
    ScreenId mCurrentId   = ScreenId::Home;
    ScreenId mPending     = ScreenId::Home;
    bool     mPendingSet  = false;
};

#endif // SCREEN_MANAGER_HPP
