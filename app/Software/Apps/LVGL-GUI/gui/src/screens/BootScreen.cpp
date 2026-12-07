/**
 ******************************************************************************
 * @file    BootScreen.cpp
 * @brief   The 40C3 Citizens on app start - and the way to never see them.
 ******************************************************************************/

#include "gui/screens/BootScreen.hpp"

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw = SDK::LVGL::Draw;
namespace Btn  = SDK::GUI::Button;

namespace {

// How long the mascots are shown once the preference is known to be ON. Long enough
// to read the name, short enough that nobody waits for their schedule: the now screen
// is the reason the app is on their wrist.
constexpr uint32_t kSplashMs = 1800;

// How long to wait for the service's first snapshot before giving up on it. The
// answer normally lands in a frame or two; this is the deadline for a service that
// is wedged, and the trade is a black screen for 700 ms against a watch that never
// shows anything at all.
constexpr uint32_t kServiceDeadlineMs = 700;

// The poll's period. Cheap - it compares two booleans - and it keeps the two
// deadlines above independent of the frame rate.
constexpr uint32_t kTickMs = 50;

// Laid out inside the 216 px circle: at the mascot's top row (y=35) the circle still
// allows 133 px of width, so 104 px of mascot clears it by 14 px a side. Every row
// below that has more room than the one above it, so nothing else can clip.
//
// The stack sits at 35 and not at 30, and that is the vision review's finding rather
// than a guess: at 30 the gap above the mascot measured 18 px against 30 px below the
// badge, which reads as a stack that has slid upwards. Five pixels is the whole fix.
constexpr int32_t kMascotX = 68, kMascotY = 35;
constexpr int32_t kWordX = 20, kWordY = 147, kWordW = 200;
constexpr int32_t kBadgeX = 70, kBadgeY = 191, kBadgeW = 100;

}  // namespace

BootScreen::BootScreen(Model& model)
    : Screen(model)
{
}

BootScreen::~BootScreen()
{
    stopTimer();
    delete mButtons;
    mButtons = nullptr;
}

void BootScreen::build()
{
    Draw::applyScreen(mRoot);

    // The mascot is the guide's colour 0, the app's own primary green: the artwork is
    // an alpha mask (assets/mascots/README.md), so this line is what makes it green.
    mMascot = Draw::imageTinted(mRoot, &img_mascot_bip, kMascotX, kMascotY, Palette::kHighlight);

    mWordmark = Draw::label(mRoot, &jersey10_40, "FAHRPLAN", kWordX, kWordY, kWordW,
                            LV_TEXT_ALIGN_CENTER, Palette::kText);

    // The congress, not the app: this screen is the one place with room to say which
    // Fahrplan it is. Green, like the mascot, so the screen is the guide's Tricolore -
    // neutral type, dark ground, one colour.
    mBadge = Draw::label(mRoot, &hack_bold_16, "40C3", kBadgeX, kBadgeY, kBadgeW,
                         LV_TEXT_ALIGN_CENTER, Palette::kHighlight);

    // Hidden from the start, not merely "not drawn yet": with the preference OFF the
    // wearer must not see a single frame of artwork, and the window between this
    // screen appearing and the service answering is exactly when they would.
    Draw::setHidden(mMascot, true);
    Draw::setHidden(mWordmark, true);
    Draw::setHidden(mBadge, true);

    // Any button leaves, but only R1 is lit, and that is a decision the vision review
    // argued against - it wanted all four lit, since all four skip. It is deliberately
    // not: the arcs are the app's vocabulary for WHICH ACTION a button has (amber to
    // act, white to go back, per the SDK's Buttons), and this screen has exactly one
    // action, which is to go on. Four lit arcs would say there are four things to
    // decide between here. R1 amber says "this press starts the app", which is true.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::NONE);
}

void BootScreen::onShow()
{
    mStartedAt = lv_tick_get();
    mTimer = lv_timer_create(&BootScreen::tickCb, kTickMs, this);
    tick();
}

void BootScreen::onHide()
{
    stopTimer();
}

void BootScreen::stopTimer()
{
    if (mTimer != nullptr) {
        lv_timer_delete(mTimer);
        mTimer = nullptr;
    }
}

void BootScreen::tickCb(lv_timer_t* timer)
{
    static_cast<BootScreen*>(lv_timer_get_user_data(timer))->tick();
}

void BootScreen::tick()
{
    if (mRevealed) {
        if (lv_tick_get() - mShownAt >= kSplashMs) {
            goHome();
        }
        return;
    }

    if (!mModel.haveSnapshot()) {
        // No answer yet. Nothing is drawn while we wait - see build() - so this is a
        // black screen, and it is on a deadline.
        if (lv_tick_get() - mStartedAt >= kServiceDeadlineMs) {
            goHome();
        }
        return;
    }

    if (mModel.mascotsOff()) {
        goHome();
        return;
    }

    revealSplash();
}

void BootScreen::revealSplash()
{
    mRevealed = true;
    mShownAt  = lv_tick_get();

    Draw::setHidden(mMascot, false);
    Draw::setHidden(mWordmark, false);
    Draw::setHidden(mBadge, false);
}

void BootScreen::goHome()
{
    // Stop first: the switch is deferred to the LVGL thread, and a timer still
    // running in between would call this again.
    stopTimer();
    ScreenManager::instance().goTo(ScreenId::Home);
}

void BootScreen::onKey(uint8_t code)
{
    // Clicks only: a press and its release also arrive here, and acting on those
    // would skip the splash twice. Any of the four leaves - a wearer pressing
    // anything at the splash is asking to get on with it.
    switch (code) {
        case Btn::L1:
        case Btn::L2:
        case Btn::R1:
        case Btn::R2:
            goHome();
            break;
        default:
            break;
    }
}

void BootScreen::onSnapshot(const fahrplan::Message::Snapshot&)
{
    // The preference is in the snapshot the Model just stored, so there is nothing to
    // do here but look: tick() reads it from the model on its next pass.
    tick();
}
