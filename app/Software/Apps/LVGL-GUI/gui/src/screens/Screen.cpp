#include "gui/screens/Screen.hpp"

#define LOG_MODULE_PRX      "Screen"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

namespace {

// The hold timer's poll period. 50 ms is fine enough for a 3 s ring at the panel's
// 4 fps and cheap enough that a held button costs one timer callback per frame.
constexpr uint32_t kHoldPollMs = 50;

}  // namespace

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
    stopHoldTimer();
    if (!mRoot) {
        return;
    }
    lv_obj_delete(mRoot);
    mRoot = nullptr;
}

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

int clickIndex(uint8_t code)
{
    using namespace SDK::GUI;
    switch (code) {
        case Button::L1: return 0;
        case Button::L2: return 1;
        case Button::R1: return 2;
        case Button::R2: return 3;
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

void Screen::startHoldTimer()
{
    if (mHoldTimer == nullptr) {
        mHoldTimer = lv_timer_create(&Screen::holdTimerCb, kHoldPollMs, this);
    }
}

void Screen::stopHoldTimer()
{
    if (mHoldTimer != nullptr) {
        lv_timer_delete(mHoldTimer);
        mHoldTimer = nullptr;
    }
}

void Screen::stopHoldTimerIfIdle()
{
    // A hold that has FIRED no longer needs polling: the ring stays complete until the
    // release, and the timer must not keep asking a 3 s hold to fire again.
    for (int i = 0; i < 4; ++i) {
        if (mTimed[i].started() && !mTimed[i].fired()) {
            return;
        }
    }
    stopHoldTimer();
}

void Screen::holdTimerCb(lv_timer_t* timer)
{
    static_cast<Screen*>(lv_timer_get_user_data(timer))->tickTimedHolds();
}

void Screen::tickTimedHolds()
{
    const uint32_t now = lv_tick_get();
    for (int i = 0; i < 4; ++i) {
        if (!mTimed[i].started() || mTimed[i].fired()) {
            continue;
        }
        const uint8_t click = clickOf(i);
        if (mTimed[i].tick(now)) {
            // Fill the ring before the action: the frame that shows the save also shows
            // the completed circle, and the action is taken exactly once.
            onTimedHoldProgress(click, mTimed[i].duration(), mTimed[i].duration());
            onTimedHoldFire(click);
        } else {
            onTimedHoldProgress(click, mTimed[i].elapsed(now), mTimed[i].duration());
        }
    }
    stopHoldTimerIfIdle();
}

Screen::HoldResult Screen::trackHold(uint8_t code, uint8_t& syntheticClick)
{
    const int idx = buttonIndex(code);
    const int clk = clickIndex(code);

    // The platform's own CLICK code arrives before the RELEASE on a short tap. While a
    // timed hold is armed, that click CANCELS the ring and then opens the talk through
    // the normal onKey path; the RELEASE that follows finds no live hold and is ignored.
    if (clk >= 0) {
        if (mHoldLive[clk] && mTimed[clk].started()) {
            if (mTimed[clk].fired()) {
                return HoldResult::Consumed;   // never let a stray click repeat the act
            }
            mHoldLive[clk] = false;
            mTimed[clk].cancel();
            stopHoldTimerIfIdle();
            onTimedHoldCancel(clickOf(clk));
        }
        return HoldResult::Pass;
    }

    if (idx < 0) {
        return HoldResult::Pass;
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
                if (mTimed[i].started()) {
                    onTimedHoldCancel(clickOf(i));
                    mTimed[i].cancel();
                }
                mHoldLive[i] = false;
            }
            stopHoldTimerIfIdle();
            mChord = true;
            return HoldResult::Pass;
        }
        const uint32_t now = lv_tick_get();
        mHoldFrom[idx] = now;
        mHoldLive[idx] = true;
        mTimed[idx].cancel();
        const uint32_t timedMs = timedHoldMs(clickOf(idx));
        if (timedMs > 0) {
            mTimed[idx].start(now, timedMs);
            onTimedHoldStart(clickOf(idx), timedMs);
            startHoldTimer();
        }
        return HoldResult::Pass;
    }

    if (mChord) {
        mChord = false;   // the chord's own release, not the start of a hold
        return HoldResult::Pass;
    }

    if (!mHoldLive[idx]) {
        return HoldResult::Pass;   // a release we never saw the press of
    }
    mHoldLive[idx] = false;

    const uint32_t heldFor = lv_tick_elaps(mHoldFrom[idx]);
    const uint8_t click = clickOf(idx);

    if (mTimed[idx].started()) {
        // If the poll timer was late (a stalled frame) the hold can reach its duration
        // between ticks. Treat that release as matured rather than as an early cancel:
        // the user did hold for the full 3 s, and opening the talk instead would be the
        // wrong action at the worst possible moment.
        if (!mTimed[idx].fired() && heldFor >= mTimed[idx].duration()) {
            mTimed[idx].tick(mHoldFrom[idx] + mTimed[idx].duration());
            onTimedHoldProgress(click, mTimed[idx].duration(), mTimed[idx].duration());
            onTimedHoldFire(click);
        }
        const bool hadFired = mTimed[idx].release();
        stopHoldTimerIfIdle();
        if (hadFired) {
            onTimedHoldRelease(click);
            return HoldResult::Consumed;   // finger coming up is NOT a second SELECT
        }
        onTimedHoldCancel(click);
        syntheticClick = click;
        return HoldResult::Click;          // release before 3 s: a normal SELECT
    }

    if (heldFor < fahrplan::kLongPressMs) {
        return HoldResult::Pass;
    }
    LOG_INFO("long press idx %d held %u ms\n", idx, static_cast<unsigned>(heldFor));
    onLongPress(click);
    return HoldResult::Consumed;
}

void Screen::keyEventCb(lv_event_t* e)
{
    auto* self = static_cast<Screen*>(lv_event_get_user_data(e));
    const uint8_t code = static_cast<uint8_t>(lv_event_get_key(e));
    self->mModel.handleKeyEvent(code);
    uint8_t syntheticClick = 0;
    const HoldResult result = self->trackHold(code, syntheticClick);
    if (result == HoldResult::Consumed) {
        return;
    }
    if (result == HoldResult::Click) {
        self->onKey(syntheticClick);
        return;
    }
    self->onKey(code);
}
