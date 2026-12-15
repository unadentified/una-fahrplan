/**
 ******************************************************************************
 * @file    AboutScreen.cpp
 * @brief   The credits line the app had nowhere else to put.
 ******************************************************************************/

#include "gui/screens/AboutScreen.hpp"

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

namespace Draw = SDK::LVGL::Draw;
namespace Btn  = SDK::GUI::Button;

// The build's version, as the app build derives it from git (cmake/una-app.cmake,
// una_app_setup_version: apps-<tag>, else 1.0.0, "-dirty" when the tree is not clean).
// The simulator passes its own. The fallback is here so a build that does not define it
// still compiles and still says something true, rather than an empty line.
#ifndef BUILD_VERSION
#define BUILD_VERSION "1.0.0"
#endif

namespace {

// Inside the 216 px circle, top to bottom: a heading, a rule, the name and its version,
// the two lines that say what this is, and the two credits lines. The widest row is the
// name at y=72, where the glass still allows 193 px; every line below it is narrower than
// the one above, so nothing can clip - and the credits sit at y=182, where 177 px remain
// against the ~156 px the longer of the two needs.
constexpr int32_t kTitleX = 20, kTitleY = 34, kTitleW = 200;
constexpr int32_t kDividerX = 70, kDividerY = 62, kDividerW = 100;

constexpr int32_t kNameX = 20, kNameY = 72, kNameW = 200;
constexpr int32_t kVersionX = 20, kVersionY = 100, kVersionW = 200;

constexpr int32_t kDescX = 20, kDescY = 122, kDescW = 200, kDescNextY = 140;

constexpr int32_t kCreditX = 20, kCreditY = 166, kCreditW = 200, kArtY = 182;

// The hint sits lower than any other screen's: every band above it is spoken for here.
// y=204 rather than 200, which is the vision review's finding: at 200 it sat 6 px under
// the credits - closer than the 11-14 px that separates the other blocks - so it read as
// a third credit line. It still clears the glass by 8 px, which the script confirms.
//
// It is the ONE label both pages share: page 2's wording is longer ("L1 support" against
// "R2 back"), so the box is sized for the longer of the two rather than the box having to
// change with the page. The box is only a clip window - the text is centred in it - so
// widening it moves nothing.
constexpr int32_t kHintX = 70, kHintY = 204, kHintW = 100, kHintH = 18;

// The hint names the other page, in page order: [0] is shown on the credits page,
// [1] on the support page.
constexpr const char* const kHintText[2] = {"UP support", "UP about"};

// --- Page 2: the support QR -------------------------------------------------
//
// The symbol is 123 px: a version-4 QR at error correction M (33x33 modules) plus the
// four-module quiet zone, at 3 px per module. Nothing here scales it - LVGL draws the
// mask 1:1 - so the module grid is exact, which is the one thing a scanner needs and a
// resampled mask would destroy (assets/support/README.md).
//
// It spans y 58..181. At its widest row the glass is 177 px against the symbol's 123,
// so it clears by 27 px a side; the caption below it is the narrowest line on the page
// and the one the script measures.
//
// The heading is at the SAME y as page 1's (34), so turning the page does not shift the
// stack: the vision review measured 28 against 34 as a visible jump, and a page turn
// should change the content, not the layout. The caption sits 3 px under the symbol rather
// than midway to the hint, so it reads as the QR's label and not as a second hint line -
// the review's second finding, and the same 6 px of movement fixes it.
constexpr int32_t kSupportTitleX = 20, kSupportTitleY = 34, kSupportTitleW = 200;
constexpr int32_t kQrX = 58, kQrY = 58;
constexpr int32_t kCaptionX = 20, kCaptionY = 184, kCaptionW = 200;
//
// Page 1 carries a green rule under its heading and page 2 does not, which the review
// flagged as two heading styles. Left as it is, deliberately: the rule separates page 1's
// heading from the credit block, while page 2's block is one object that already reads as
// one - and a rule here would either sit on the symbol (it starts 6 px under the heading) or
// push the symbol down until it had to shrink, trading error-correction margin for a line.

// The organisation is the GFF - Gesellschaft fuer Freiheitsrechte e.V. - not
// "Freiheitsrechte" on its own, which named the cause rather than the body that collects.
//
// The legal name is 44 characters and this caption has 200 px at 14 px italic (~30 chars),
// so the caption carries the SHORT form the owner suggested and the full name lives here:
// a truncated "GFF e.V. - Gesellschaft fuer Freiheitsrech..." would read as a rendering
// fault rather than as a name.
// The caption under the symbol says WHAT THE CODE DOES, not only who it is for. The page
// used to read "GFF e.V." alone, and both the README and the manual pointed a reader who
// wanted data provenance at About - where the visible second page is this donation QR.
// "Scan for GFF" is 101 px at 14 px italic and the glass leaves 149 px at y=190, so it
// clears by 24 px a side.
constexpr const char* const kCaptionText = "Scan for GFF";

// Said once, here, so the version line cannot drift from the build it describes.
const char* const kNameText = "FAHRPLAN";

}  // namespace

AboutScreen::AboutScreen(Model& model)
    : Screen(model)
{
}

AboutScreen::~AboutScreen()
{
    delete mButtons;
    mButtons = nullptr;
}

void AboutScreen::build()
{
    Draw::applyScreen(mRoot);

    mTitle = Draw::label(mRoot, &jersey10_24, "ABOUT", kTitleX, kTitleY, kTitleW,
                         LV_TEXT_ALIGN_CENTER, Palette::kText);

    mDivider = Draw::hline(mRoot, kDividerX, kDividerY, kDividerW, Palette::kHighlight);

    // Green, like the boot screen's wordmark: this is the app's own name, and the guide's
    // rule is that the one colour in a screen belongs on the thing it is about.
    mName = Draw::label(mRoot, &jersey10_24, kNameText, kNameX, kNameY, kNameW,
                        LV_TEXT_ALIGN_CENTER, Palette::kHighlight);

    mVersion = Draw::label(mRoot, &hack_italic_14, "version " BUILD_VERSION, kVersionX,
                           kVersionY, kVersionW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // "schedule on your wrist" was too wide for its row: at y=140 the glass is narrower
    // than a line of Hack 16 twenty-two characters long, and the review measured the
    // clearance at 4 px a side. The same sentence in two shorter lines clears it by 34.
    mDesc = Draw::label(mRoot, &hack_regular_16, "The 40C3 schedule", kDescX, kDescY,
                        kDescW, LV_TEXT_ALIGN_CENTER, Palette::kText);
    mDescNext = Draw::label(mRoot, &hack_regular_16, "on your wrist", kDescX,
                            kDescNextY, kDescW, LV_TEXT_ALIGN_CENTER, Palette::kText);

    // Dim, and deliberately so: a credit is not news, and the guide's "less is more"
    // leaves the bright type for what the user came for.
    // The credits are the two longest lines on the screen and they sit where the glass is
    // narrowest, so they are the two the measurement decides. As first written they
    // cleared it by 6 px and 4 px, which the review called thin; both lost two characters
    // ("Data: c3voc/pretalx", "Art: 40C3 (CC0)") and now clear it by 15 and 10. The
    // licence's version number went with the two characters: this screen is a credit, not
    // a licence notice, and the app does not ship the guide's assets under any other.
    mCredit = Draw::label(mRoot, &hack_italic_14, "Data: c3voc/pretalx", kCreditX,
                          kCreditY, kCreditW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    mArt = Draw::label(mRoot, &hack_italic_14, "Art: 40C3 (CC0)", kCreditX, kArtY,
                       kCreditW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // Text set by showPage(): both pages share this one label.
    mHint = Draw::label(mRoot, &hack_italic_14, kHintText[0], kHintX, kHintY, kHintW,
                        LV_TEXT_ALIGN_CENTER, Palette::kText);

    // --- Page 2: the support QR ---
    //
    // The heading is green like the app's own name on page 1, for the same reason: it
    // is what this page is about. The QR is tinted white, which is what turns the mask
    // into a scannable symbol - white where the mask is opaque, the screen's black
    // where it is not (assets/support/README.md).
    mSupportTitle = Draw::label(mRoot, &jersey10_24, "SUPPORT", kSupportTitleX,
                                kSupportTitleY, kSupportTitleW, LV_TEXT_ALIGN_CENTER,
                                Palette::kHighlight);

    mQr = Draw::imageTinted(mRoot, &img_support_qr, kQrX, kQrY, Palette::kText);

    mSupportCaption = Draw::label(mRoot, &hack_italic_14, kCaptionText, kCaptionX,
                                  kCaptionY, kCaptionW, LV_TEXT_ALIGN_CENTER,
                                  Palette::kTextDim);

    lv_obj_set_height(mTitle, 24);
    lv_obj_set_height(mName, 24);
    lv_obj_set_height(mVersion, 16);
    lv_obj_set_height(mDesc, 18);
    lv_obj_set_height(mDescNext, 18);
    lv_obj_set_height(mCredit, 16);
    lv_obj_set_height(mArt, 16);
    lv_obj_set_height(mHint, kHintH);
    lv_obj_set_height(mSupportTitle, 24);
    lv_obj_set_height(mSupportCaption, 16);

    mButtons = new SDK::LVGL::Buttons(mRoot);

    showPage(0);
}

void AboutScreen::showPage(int page)
{
    mPage = page;
    const bool support = (page == 1);

    // Page 1 - the credits. Hidden rather than rebuilt: a second page that recreated its
    // widgets would leak the first page's on every turn.
    Draw::setHidden(mTitle, support);
    Draw::setHidden(mDivider, support);
    Draw::setHidden(mName, support);
    Draw::setHidden(mVersion, support);
    Draw::setHidden(mDesc, support);
    Draw::setHidden(mDescNext, support);
    Draw::setHidden(mCredit, support);
    Draw::setHidden(mArt, support);

    // Page 2 - the support QR.
    Draw::setHidden(mSupportTitle, !support);
    Draw::setHidden(mQr, !support);
    Draw::setHidden(mSupportCaption, !support);

    lv_label_set_text(mHint, kHintText[support ? 1 : 0]);

    // Two actions now, so two lit arcs: L1 turns the page (amber, this app's colour for
    // "does something here"), R2 goes back to the filter (white). The other two stay dark,
    // as everywhere: a lit arc promises a button that does something.
    mButtons->set(SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::NONE,
                  SDK::LVGL::Buttons::NONE, SDK::LVGL::Buttons::WHITE);
}

void AboutScreen::onShow()
{
    // Back to the credits page every time: the user came here from the filter's last row to
    // read about the app, and a page turned on a previous visit would be a surprise.
    showPage(0);
}

void AboutScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::L1:
            // The page turn: the only free button here. DOWN opened this screen from the
            // filter, so it belongs to the wheel; UP has nothing of its own to do.
            showPage(mPage == 0 ? 1 : 0);
            break;

        case Btn::R2:
            ScreenManager::instance().goTo(ScreenId::Filter);
            break;

        default:
            // Clicks only: press and release codes arrive too, and leaving on one of
            // those would fire the switch twice.
            break;
    }
}
