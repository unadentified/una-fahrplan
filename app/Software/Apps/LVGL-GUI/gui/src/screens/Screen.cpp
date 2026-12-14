#include "gui/screens/Screen.hpp"

#define LOG_MODULE_PRX      "Screen"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

Screen::Screen(Model& model)
    : mModel(model)
{
}

Screen::~Screen()
{
    destroy();
}

void Screen::create()
{
    if (mRoot) {
        return;
    }
    mRoot = lv_obj_create(nullptr);
    // The root is the screen: no scrollbars, no padding of its own, and a plain
    // background so each screen's widgets decide what is drawn.
    lv_obj_remove_flag(mRoot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(mRoot, 0, LV_PART_MAIN);
    lv_obj_add_event_cb(mRoot, &Screen::keyEventCb, LV_EVENT_KEY, this);
    build();
}

void Screen::destroy()
{
    if (!mRoot) {
        return;
    }
    lv_obj_delete(mRoot);
    mRoot = nullptr;
}

// 600 ms, not 500: a tap is anything the platform still calls a click, and the simulator
// draws that line at 500 ms. Ten milliseconds of daylight between the two means a hold can
// never be read as a tap, which is the failure that matters - a missed long press is
// invisible, a tap that also changes the day is not.
static constexpr uint32_t kLongPressMs = 600;

namespace
{
// Press/release codes are one keyboard column per button (Button.hpp), so the index of the
// button is the offset from the press row.
int buttonIndex(uint8_t code)
{
    using namespace SDK::GUI;
    switch (code) {
        case Button::L1_PRESS: case Button::L1_RELEASE: return 0;
        case Button::L2_PRESS: case Button::L2_RELEASE: return 1;
        case Button::R1_PRESS: case Button::R1_RELEASE: return 2;
        case Button::R2_PRESS: case Button::R2_RELEASE: return 3;
        default: return -1;
    }
}

uint8_t clickOf(int index)
{
    using namespace SDK::GUI;
    switch (index) {
        case 0: return Button::L1;
        case 1: return Button::L2;
        case 2: return Button::R1;
        default: return Button::R2;
    }
}

bool isPress(uint8_t code)
{
    using namespace SDK::GUI;
    return code == Button::L1_PRESS || code == Button::L2_PRESS ||
           code == Button::R1_PRESS || code == Button::R2_PRESS;
}
}  // namespace

bool Screen::trackHold(uint8_t code)
{
    const int idx = buttonIndex(code);
    if (idx < 0) {
        return false;
    }

    if (isPress(code)) {
        // A second button going down while the first is still down is a chord, and the port
        // suppresses a chord's click and long-press codes but NOT its presses. Left alone,
        // both buttons would mature into holds and one gesture would fire twice.
        bool otherHeld = false;
        for (int i = 0; i < 4; ++i) {
            if (i != idx && mHoldLive[i]) {
                otherHeld = true;
            }
        }
        if (otherHeld) {
            for (int i = 0; i < 4; ++i) {
                mHoldLive[i] = false;
            }
            mChord = true;
            return false;
        }
        mHoldFrom[idx] = lv_tick_get();
        mHoldLive[idx] = true;
        return false;
    }

    if (mChord) {
        mChord = false;   // the chord's own release, not the start of a hold
        return false;
    }

    if (!mHoldLive[idx]) {
        return false;   // a release we never saw the press of
    }
    mHoldLive[idx] = false;

    const uint32_t heldFor = lv_tick_elaps(mHoldFrom[idx]);
    if (heldFor < kLongPressMs) {
        return false;
    }
    LOG_INFO("long press idx %d held %u ms\n", idx, static_cast<unsigned>(heldFor));
    onLongPress(clickOf(idx));
    return true;
}

void Screen::keyEventCb(lv_event_t* e)
{
    auto* self = static_cast<Screen*>(lv_event_get_user_data(e));
    const uint8_t code = static_cast<uint8_t>(lv_event_get_key(e));
    self->mModel.handleKeyEvent(code);
    if (self->trackHold(code)) {
        return;
    }
    self->onKey(code);
}
