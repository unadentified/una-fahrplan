/**
 ******************************************************************************
 * @file    MigrationScreen.cpp
 * @brief   The one-press confirm for the offered saved-talk migration.
 ******************************************************************************/

#include "gui/screens/MigrationScreen.hpp"

#include <cstdio>

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw  = SDK::LVGL::Draw;
namespace Color = SDK::GUI::Color;
namespace Btn   = SDK::GUI::Button;

namespace {

// The same vertical stack the settings screen uses, inside the 216 px circle: title,
// divider, two lines of what-the-offer-says, and the button hints at the foot. At y=186
// the glass leaves 170 px, and each hint is ~76 px, so the pair fits as it does there.
constexpr int32_t kTitleX = 20, kTitleY = 40, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 72, kDividerW = 100;
constexpr int32_t kLineX = 24, kLineW = 192;
constexpr int32_t kHeadlineY = 92, kDetailY = 120;
constexpr int32_t kHintR1X = 36, kHintR2X = 124, kHintY = 182, kHintW = 80, kHintH = 20;

}  // namespace

MigrationScreen::MigrationScreen(Model& model)
    : Screen(model)
{
}

MigrationScreen::~MigrationScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void MigrationScreen::build()
{
    Draw::applyScreen(mRoot);

    mTitle = Draw::label(mRoot, &jersey10_24, "SAVED TALKS", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_obj_set_height(mTitle, 24);

    mDivider = Draw::hline(mRoot, kDividerX, kDividerY, kDividerW, Palette::kHighlight);

    mHeadline = Draw::label(mRoot, &hack_regular_16, "", kLineX, kHeadlineY, kLineW,
                            LV_TEXT_ALIGN_CENTER, Palette::kText);
    mDetail = Draw::label(mRoot, &hack_regular_16, "", kLineX, kDetailY, kLineW,
                          LV_TEXT_ALIGN_CENTER, Palette::kMuted);

    // Hints name the button and its act in one grammar, and wear that button's arc colour
    // (see the settings screen): R1 accepts and is amber, R2 declines and is the white of
    // "back". L1/L2 are dark - there is nothing for them to do here.
    mHintR1 = Draw::label(mRoot, &hack_italic_14, "R1 keep", kHintR1X, kHintY, kHintW,
                          LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);
    mHintR2 = Draw::label(mRoot, &hack_italic_14, "R2 not now", kHintR2X, kHintY, kHintW,
                          LV_TEXT_ALIGN_CENTER, Color::YELLOW_DARK);
    lv_obj_set_height(mHintR1, kHintH);
    lv_obj_set_height(mHintR2, kHintH);

    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);

    redraw();
}

void MigrationScreen::onShow()
{
    redraw();
}

void MigrationScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R1:
            // Accept: the service rewrites the matched saves as guids and persists them.
            mModel.acceptMigration();
            ScreenManager::instance().goTo(ScreenId::Home);
            break;

        case Btn::R2:
            // Decline: the title-keyed saves are left exactly as they were. Nothing is
            // lost, and the question is not asked again this session.
            mModel.declineMigration();
            ScreenManager::instance().goTo(ScreenId::Home);
            break;

        default:
            break;
    }
}

void MigrationScreen::redraw()
{
    if (mHeadline == nullptr) {
        return;
    }

    const int matched   = mModel.migrationMatched();
    const int unmatched = mModel.migrationUnmatched();

    std::snprintf(mHeadlineBuf, sizeof mHeadlineBuf,
                  "%d saved talk%s can move", matched, matched == 1 ? "" : "s");
    lv_label_set_text(mHeadline, mHeadlineBuf);

    // The unmatched count is the reason the screen exists: a failed match must be SEEN.
    if (unmatched > 0) {
        std::snprintf(mDetailBuf, sizeof mDetailBuf,
                      "%d could not be matched", unmatched);
    } else {
        std::snprintf(mDetailBuf, sizeof mDetailBuf, "all of them matched");
    }
    lv_label_set_text(mDetail, mDetailBuf);
}
