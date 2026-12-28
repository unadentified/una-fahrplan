/**
 ******************************************************************************
 * @file    HomeScreen.cpp
 * @brief   "What is on now, and what is next" - the screen the watch is for.
 ******************************************************************************
 */

#include "gui/screens/HomeScreen.hpp"

#include <cstdio>

#include "SDK/GUI/Button.hpp"
#include "SDK/GUI/Color.hpp"
#include "SDK/GUI/LVGL/Draw.hpp"

#include "gui/Assets.hpp"
#include "gui/Palette.hpp"
#include "gui/screens/ScreenManager.hpp"

#include "RelativeTime.hpp"

namespace Draw   = SDK::LVGL::Draw;
namespace Color  = SDK::GUI::Color;
namespace Btn    = SDK::GUI::Button;

namespace {

// The app lays out inside a 216-diameter content circle centred at (120,120) - the
// platform's own rim rings, not the glass, which is wider at Ø238 (see DEVICE.md). The
// four corners of the 240x240 panel are cut either way. At row y the half-width still
// available is sqrt(108^2 - (y-120)^2), so every band is sized to the width the circle
// still allows at its deepest row of ink. roundcheck.py verifies that, not an eye.
//
//   y= 44  NOW pill + room badge      two filled blocks, 170 px wide together (x35..204)
//   y= 76  headline, 2 lines of SemiBold 30 = 72 px (ink ends at y=131)
//   y=144  progress bar, 150 x 8
//   y=155  time left
//   y=175  next up - or the error line, which REPLACES it rather than competing for
//          the narrow band at the bottom of the circle
//   y=192  the two hint lines (192 and 206), ink 195..205 and 209..222
//
// WHY THE BLOCK MOVED UP 8-11 px: the next-up line used to sit at y=186, where its ink
// (189..199) ran straight through "UP filter" (ink 195..205) whenever a talk was
// running AND another was ahead - the NOW state, on both the whole programme and the
// saved set (measured). Now: title ink ends 131, bar 144..151, countdown ink 158..169
// (descenders to 172), next ink 178..188 (descenders to 191), hints 195..205 and
// 209..222 - the closest pair is the then-line's descender and the hint's top, three
// blank rows apart, the same gap the two hint lines have between them.
// The pair is centred as one row: pill + 4 px gap + room badge = 170 px (x35..204), the
// widest row that still clears the O216 circle at y=44..70 (half-width 76.7 at y=44,
// 87.7 at y=57; the rounded corners stay inside the chord).
//
// The badge is 110 wide, not 84: the widest badge the real programme can produce is
// "distribute +4" at 109.5 px (Hack-Italic 14), and the old 84 px badge ellipsised the
// "+N" count away completely ("Breakout +2" -> "Breakou..."). The pill pays the space
// and still has room: 56 px holds SAVED/NEXT/NOW/DONE/NONE/EMPTY with clear padding.
// "NO DATA" never fitted the old 58 px pill either (it rendered as "NO..."); the empty
// state now says "EMPTY".
constexpr int32_t kPillW = 56, kPillH = 26;
constexpr int32_t kRoomW = 110, kRoomH = 26;
constexpr int32_t kHeaderGap = 4;
constexpr int32_t kPillX = 120 - (kPillW + kHeaderGap + kRoomW) / 2;
constexpr int32_t kRoomX = kPillX + kPillW + kHeaderGap;
constexpr int32_t kPillY = 44, kRoomY = 44;

constexpr int32_t kTitleX = 20, kTitleY = 76, kTitleW = 200, kTitleH = 72;

constexpr int32_t kBarX = 45, kBarY = 144, kBarW = 150, kBarH = 8;

// 190 wide, not 160. The 16 px face advances 10 px a character, so 160 px held 16
// characters and ellipsised anything longer: "All - 25 min left" arrived as
// "All - 25 min ..." and "All - not in schedule" as "All - not in ..." (both measured on
// the glass). The day prefix is gone when no day filter is set, and 190 px holds 19
// characters. The longest fixed line is 18 ("205 talks this year", ink x 36..203 at
// y=158..169 where the circle allows x 24..216); a track name is longer and the label
// ellipsises it in the box ("Ethics, Society ...", ink x 36..200, still inside).
constexpr int32_t kTimeX = 25, kTimeY = 155, kTimeW = 190;
// 150 wide, not 130: at 130 the "then <title>" line held 15 characters and cut nearly
// every title to "then Securing...". The band at y=178..188 still allows x 36..204.
constexpr int32_t kNextX = 45, kNextY = 175, kNextW = 150;
constexpr int32_t kStatusX = 40, kStatusY = 175, kStatusW = 160;

// ONE legend line, and it has to fit the circle rather than the screen: at y=206 the glass is
// 133 px wide, at y=220 only 133 - so two lines of "everything" were 133 px outside the
// glass on the first attempt (measured). This names the two buttons the user cannot guess
// - the two that open a VIEW - and leaves R1/R2 to the press they reward immediately.
// ASCII only: the 14 px italic face has no U+00B7, so a middle dot rendered as a hollow
// box - measured on the render, not assumed.
//
// 192, not 200: at 200 the line's bottom corners sit 120 px from the centre and the glass
// is 119 - the watch showed the descenders cut by the bezel. At 192 the ink ends at 206,
// where the glass still spans x 38..202.
// TWO SHORT LINES. "UP filter - DOWN day" is 19 characters and does not fit this strip: the
// watch rendered "IP filter - DOWN da!" - clipped at BOTH ends, because a centred label that
// overflows its box is cut, not shortened. Nine and eight characters fit with room to spare,
// and stacking them keeps the reading order of the buttons.
constexpr int32_t kHintX = 70, kHintY = 192, kHintW = 100;
constexpr int32_t kHint2Y = 206;
// "UP" and "DOWN", not "L1" and "L2": that is what is printed beside the buttons on the
// watch itself, and the user reads the glass and the case in the same words. A version
// named the buttons L1/L2 for three hours; it was the only screen in the app that did.
//
// DOWN has TWO acts, and the second line names the one in force: before the congress opens
// it is the day step ("DOWN day"), as it has always been; once the congress has started it
// is the next event ("DOWN next") and the day filter stops moving. The SERVICE decides
// which act runs (NEXT_EVENT) and the hint follows the snapshot's FLAG_BEFORE_CONF, the
// same fact the decision is made from - the screen never works out a date itself. Both
// strings fit the 100 px strip, where a single "UP filter - DOWN next" line would not.
// When the service would treat DOWN as a no-op - no programme, a gap, fewer than two
// running talks, or a congress already over - neither string is shown and the L2 arc is
// dark. A lit arc over a dead button is worse than no legend: the wearer presses it and
// the glass does not move.
constexpr const char* const kHintText   = "UP filter";
constexpr const char* const kHintDay    = "DOWN day";
constexpr const char* const kHintNext   = "DOWN next";
// Named as the BEZEL names them - UP and DOWN - not as the code does. The user asked for
// this directly: "l1, l2 are hard, i dont think anyone really knows what l1, l2 means". A hint
// beside each button is impossible: the buttons sit outside the glass, so a label there would
// be under the bezel (DEVICE.md: glass r=119, content circle r=108).

// The fill is drawn from the left, so a talk at 0% still shows a rounded nub rather
// than vanishing - an invisible bar reads as "no data", not "just started".
constexpr int32_t kBarMinFill = 8;

}  // namespace

HomeScreen::HomeScreen(Model& model)
    : Screen(model)
{
}

HomeScreen::~HomeScreen()
{
    // The boxes and arcs are plain LVGL objects owned by the root; deleting the root
    // takes them.
    delete mButtons;
    mButtons = nullptr;
}

void HomeScreen::build()
{
    Draw::applyScreen(mRoot);

    // Filled blocks are created before their labels: LVGL draws in creation order, so
    // a label made first would sit UNDER the pill it belongs to and never be seen.
    mPillBox = Draw::box(mRoot, kPillX, kPillY, kPillW, kPillH, Palette::kNow, LV_RADIUS_CIRCLE);
    mPillLabel = Draw::label(mRoot, &hack_regular_16, "", kPillX, kPillY + 4, kPillW,
                             LV_TEXT_ALIGN_CENTER, Palette::kDark);

    mRoomBox = Draw::box(mRoot, kRoomX, kRoomY, kRoomW, kRoomH, Palette::kSurface, LV_RADIUS_CIRCLE);
    // Italic 14, not regular 16: at 16 px the 84 px badge holds eight characters, so
    // "distribute" arrived as "distr...". At 14 px it holds ten, the longest room name in
    // the programme.
    mRoomLabel = Draw::label(mRoot, &hack_italic_14, "", kRoomX, kRoomY + 5, kRoomW,
                             LV_TEXT_ALIGN_CENTER, Palette::kText);

    mTitleLabel = Draw::label(mRoot, &jersey10_40, "", kTitleX, kTitleY, kTitleW,
                              LV_TEXT_ALIGN_CENTER, Palette::kText);
    lv_obj_set_height(mTitleLabel, kTitleH);

    mBarTrack = Draw::box(mRoot, kBarX, kBarY, kBarW, kBarH, Palette::kSurface, 4);
    // The fill is the 40C3 PRIMARY GREEN, not the teal it used to be. Two reasons, and
    // the vision reviewer gave both: an app on the 40C3 guide should contain the guide's
    // colour zero at all (it did not - no #55AA55 pixel appeared anywhere), and teal was
    // doing two jobs on this screen, saying "live" in the pill and "elapsed" here. After
    // the change teal means only "now", and this screen becomes the guide's Tricolore:
    // green bar, neutral white type, teal pill.
    mBarFill  = Draw::box(mRoot, kBarX, kBarY, kBarMinFill, kBarH, Palette::kHighlight, 4);

    mTimeLabel = Draw::label(mRoot, &hack_regular_16, "", kTimeX, kTimeY, kTimeW,
                             LV_TEXT_ALIGN_CENTER, Palette::kText);

    mNextLabel = Draw::label(mRoot, &hack_italic_14, "", kNextX, kNextY, kNextW,
                             LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    mStatusLabel = Draw::label(mRoot, &hack_regular_16, "", kStatusX, kStatusY, kStatusW,
                               LV_TEXT_ALIGN_CENTER, Palette::kAlert);

    mHintActs = Draw::label(mRoot, &hack_italic_14, kHintText, kHintX, kHintY,
                            kHintW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);
    mHintDay  = Draw::label(mRoot, &hack_italic_14, kHintDay, kHintX, kHint2Y,
                            kHintW, LV_TEXT_ALIGN_CENTER, Palette::kTextDim);

    // DOTS stops a label overflowing SIDEWAYS; it does not stop it growing taller, and
    // a wrapped second line either spills out of the pill it belongs to (the room badge
    // showed "+1" floating over the headline) or falls outside the circle at the bottom
    // ("The Break" reached y=226). Every label that must stay on one line gets an
    // explicit height, so DOTS has a box to dot within.
    lv_obj_set_height(mPillLabel, kPillH);
    lv_obj_set_height(mRoomLabel, kRoomH);
    lv_obj_set_height(mTimeLabel, 22);
    lv_obj_set_height(mNextLabel, 22);
    lv_obj_set_height(mStatusLabel, 22);

    // EVERY label ellipsizes itself, and nothing is pre-truncated by hand. That is a
    // correction, not a preference, and it cost two wrong attempts:
    //
    //   - truncating by character count overflows, because glyph widths differ - a box
    //     sized for 26 characters cut an 'm' in half and it read as an 'n', so a
    //     correct title looked like a typo;
    //   - truncating by MEASURED width to a "two lines" budget still loses words: the
    //     wrap breaks at word boundaries, so the dots landed on a third line which the
    //     label height then clipped, and a title showed as "Parallel: Scaling" with
    //     the rest silently gone.
    //
    // LVGL knows the metrics, the box, the line height and where it wrapped. DOTS asks
    // it to place the ellipsis, which is right in every case rather than in the cases
    // the author happened to think of.
    lv_label_set_long_mode(mPillLabel,   LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(mRoomLabel,   LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(mTitleLabel,  LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(mTimeLabel,   LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(mNextLabel,   LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(mStatusLabel, LV_LABEL_LONG_MODE_DOTS);

    // All four arcs are lit now, and each one is named by its own arc colour rather than
    // by a legend: R1 amber = act (the whole programme), L1 amber = act (the app's own
    // preferences), L2 amber = act (the user's own day, a SECOND VIEW of the same
    // list), R2 white = back, which from here is exit.
    //
    // L2 was the last dark arc on this screen, and it is the right home for the second
    // view: the user's day is not a setting (it is a thing to look at), and it is not
    // something to reach through the list, because the point of it is to be the view you
    // start from. A lit arc promises a button that does something - now all four do.
    mButtons = new SDK::LVGL::Buttons(mRoot);
    mButtons->set(SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::AMBER,
                  SDK::LVGL::Buttons::AMBER, SDK::LVGL::Buttons::WHITE);

    redraw();
}

void HomeScreen::onShow()
{
    // Ask for a fresh answer rather than drawing whatever is left over: the snapshot
    // is cheap and arriving one revision behind after a screen switch looks broken.
    mModel.requestState();
    // The day count, so DOWN day can step it. Home never used to need the table - it draws
    // one talk - and without it the cycle saw zero days and fell through to "all", which
    // is why the button moved nothing at all.
    mModel.requestTracks();

    redraw();
}

void HomeScreen::onHide()
{
}

void HomeScreen::onKey(uint8_t code)
{
    switch (code) {
        case Btn::R1:
            // R1 is "act" on every screen. Here, act means the whole programme - and it
            // says so to the service rather than relying on whatever the list was left
            // in, so the button names its destination however the user arrived here.
            mModel.setListMode(fahrplan::Message::kListModeAll);
            mModel.requestList(0);
            ScreenManager::instance().goTo(ScreenId::List);
            break;
        case Btn::L2: {
            // One button, two acts, and the service picks which from its own clock: before
            // the congress opens this steps the day filter All -> D1 -> D2 ... -> All
            // ("DOWN day"); once it has started it skips to the next event and leaves the
            // day filter alone ("DOWN next"). Sending one message for both is what keeps
            // the hint and the action from ever naming different states, and leaves the
            // date arithmetic in the service, where the schedule lives.
            mModel.nextEvent();
            break;
        }
        case Btn::L1:
            // L1 opens the PROGRAMME FILTER - what the legend under the countdown promises
            // and what the user asked for ("switch through categories and days"). It used
            // to open Settings, which is why the hint was a lie: nothing on this screen led
            // to a filter. Settings moved to the filter screen's last row, where it is still
            // one press away and no longer invisible.
            ScreenManager::instance().goTo(ScreenId::Filter);
            break;
        case Btn::R2:
            mModel.exitApp();
            break;
        default:
            // Press and release codes arrive alongside the click; this screen acts on
            // clicks only, or one press would fire the action twice.
            break;
    }
}

void HomeScreen::onLongPress(uint8_t code)
{
    // A held DOWN is the same act as a press: day step before the congress, next event
    // after it - not a second, hidden behaviour.
    if (code == Btn::L2) {
        mModel.nextEvent();
    }
}

void HomeScreen::onSnapshot(const fahrplan::Message::Snapshot& snap)
{
    using namespace fahrplan::Message;

    mPillBuf[0]  = '\0';
    mRoomBuf[0]  = '\0';
    mTitleBuf[0] = '\0';
    mTimeBuf[0]  = '\0';
    mNextBuf[0]  = '\0';

    const bool nothingNow = (snap.flags & FLAG_NOTHING_NOW) != 0;
    const bool empty      = (snap.flags & FLAG_EMPTY) != 0;
    // The second hint line and the L2 arc follow the SERVICE's own rule for NEXT_EVENT:
    // before the congress opens DOWN steps the day filter; during it, DOWN skips to the
    // next event only when there are two or more running talks to skip between. Every
    // other state (no programme, a gap, one running talk, after the congress) is a
    // no-op in the service, so it gets no hint and a dark arc.
    const bool beforeConf = !empty && (snap.flags & FLAG_BEFORE_CONF) != 0;
    const bool confOver   = !empty && (snap.flags & FLAG_CONF_OVER) != 0;
    mDownIsDay  = beforeConf;
    mDownActive = beforeConf || (!empty && !confOver && snap.runningNow > 1);

    // The pill carries the state in its COLOUR as well as its word: teal when a talk
    // is on, dark when the screen is answering a different question. A pill that is
    // always teal stops meaning anything.
    uint32_t pillColor = Palette::kNow;
    int32_t  fillPct   = 0;

    if (empty) {
        // The programme is compiled into the app, so this is NOT "waiting for a download" -
        // there is nothing to wait for and nothing to sync. It means the build carried no
        // programme, which is the case until the congress publishes its feed and the bake
        // picks it up. The previous wording ("Waiting for the first sync") described the
        // push-from-phone model this app no longer has, and would send a user looking for
        // a sync that does not exist.
        std::snprintf(mPillBuf, sizeof mPillBuf, "EMPTY");
        pillColor = Palette::kSurface;
        std::snprintf(mTitleBuf, sizeof mTitleBuf, "No Fahrplan available yet");
        std::snprintf(mTimeBuf, sizeof mTimeBuf, "not published yet");
    } else if (nothingNow) {
        pillColor = Palette::kSurface;
        const bool allDays = (snap.dayFilter == fahrplan::Message::kAllDays);
        if ((snap.flags & FLAG_CONF_OVER) && allDays) {
            std::snprintf(mPillBuf, sizeof mPillBuf, "DONE");
            std::snprintf(mTitleBuf, sizeof mTitleBuf, "See you next year");
            std::snprintf(mTimeBuf, sizeof mTimeBuf, "%u talks this year",
                          static_cast<unsigned>(snap.talkCount));
        } else if (snap.listMode == fahrplan::Message::kListModeSaved
                   && (snap.next < 0 || snap.nextTitle[0] == '\0')) {
            // Saved only is the SET Home walks, and the day/track filters narrow it. With
            // no saved talk on now or ahead, say the COUNT and the FILTER rather than a bare
            // "none": a wearer with three saved talks who sees "No talks on D3" reads it as
            // "you saved nothing", and a stored mark whose talk has left the programme is a
            // known state, not an empty set. dayTalkCount is saved talks in the programme
            // that pass the active filters (clock ignored); savedCount is every stored mark.
            const unsigned saved = static_cast<unsigned>(snap.savedCount);
            const bool trackFiltered = snap.trackFilter != fahrplan::Message::kAllTracks
                                       && mModel.haveTracks();
            if (snap.dayTalkCount == 0) {
                std::snprintf(mPillBuf, sizeof mPillBuf, "NONE");
                if (saved == 0) {
                    // Nothing is marked anywhere, so no filter is hiding anything: the
                    // title carries the count in words and the line names the track when
                    // one is set. "0 saved - <track>" was 22 characters once a day prefix
                    // sat in front and ellipsised the track away (measured).
                    std::snprintf(mTitleBuf, sizeof mTitleBuf, "Nothing saved yet");
                    if (trackFiltered) {
                        std::snprintf(mTimeBuf, sizeof mTimeBuf, "%s",
                                      mModel.trackName(snap.trackFilter));
                    } else {
                        std::snprintf(mTimeBuf, sizeof mTimeBuf, "0 saved");
                    }
                } else if (allDays && !trackFiltered
                           && snap.roomFilter == fahrplan::Message::kAllRooms) {
                    // No filter is hiding them, so the marks are for talks the loaded
                    // programme no longer contains. Stored count > shown, and never "0".
                    std::snprintf(mTitleBuf, sizeof mTitleBuf, "%u saved, gone", saved);
                    std::snprintf(mTimeBuf, sizeof mTimeBuf, "not in schedule");
                } else {
                    // Some saved talks exist, but none passes the active day/track filter.
                    // The day prefix is added by redraw(); the suffix names the track.
                    std::snprintf(mTitleBuf, sizeof mTitleBuf, "%u saved, none here", saved);
                    if (trackFiltered) {
                        std::snprintf(mTimeBuf, sizeof mTimeBuf, "%s",
                                      mModel.trackName(snap.trackFilter));
                    } else {
                        std::snprintf(mTimeBuf, sizeof mTimeBuf, "All tracks");
                    }
                }
            } else {
                // Saved talks do match the filters, but every one of them has finished.
                std::snprintf(mPillBuf, sizeof mPillBuf, "DONE");
                std::snprintf(mTitleBuf, sizeof mTitleBuf, "Nothing more saved");
                std::snprintf(mTimeBuf, sizeof mTimeBuf, "none left");
            }
        } else if (snap.next < 0 || snap.nextTitle[0] == '\0') {
            // A filtered day with no talk on now and none ahead. Before this branch the
            // hero stayed EMPTY and the countdown read "starting now" - which is the state
            // that made stepping the day look like the screen had stopped working. Name
            // the state and the day: a day whose talks are all over says "Nothing more on
            // D3", a day the current filters admit no talks for says "No talks on D3".
            // (A day that has not started yet still has a talk ahead, so it is handled by
            // the NEXT branch below and never reaches here.)
            const unsigned day = static_cast<unsigned>(snap.dayFilter);
            if (!allDays) {
                if (snap.dayTalkCount == 0) {
                    std::snprintf(mPillBuf, sizeof mPillBuf, "NONE");
                    std::snprintf(mTitleBuf, sizeof mTitleBuf, "No talks on D%u", day);
                    std::snprintf(mTimeBuf, sizeof mTimeBuf, "none today");
                } else {
                    std::snprintf(mPillBuf, sizeof mPillBuf, "DONE");
                    std::snprintf(mTitleBuf, sizeof mTitleBuf, "Nothing more on D%u", day);
                    std::snprintf(mTimeBuf, sizeof mTimeBuf, "no talks left");
                }
            } else {
                // All days, nothing on and nothing ahead, but the conference window has
                // not closed yet (the gap after the last talk): say so rather than show a
                // blank headline over "starting now".
                std::snprintf(mPillBuf, sizeof mPillBuf, "DONE");
                std::snprintf(mTitleBuf, sizeof mTitleBuf, "No more talks");
                std::snprintf(mTimeBuf, sizeof mTimeBuf, "none left");
            }
        } else {
            // In a gap, or before the conference: lead with what is coming, because an
            // empty headline reads as "nothing is happening".
            // SAVED when the next upcoming talk is one the wearer saved: the pill has to
            // name what the headline is, and a saved hero should say so rather than read
            // NEXT like any other. Saving a later talk does not change the headline.
            std::snprintf(mPillBuf, sizeof mPillBuf, "%s",
                          (snap.flags & fahrplan::Message::kFlagNextSaved) ? "SAVED" : "NEXT");
            std::snprintf(mTitleBuf, sizeof mTitleBuf, "%s", snap.nextTitle);
            std::snprintf(mRoomBuf, sizeof mRoomBuf, "%s", snap.nextRoom);
            if (snap.startsInMin > 0) {
                // The ladder, not raw minutes. A programme opened before the conference
                // starts is DAYS away, and printing that as a plain count gave
                // "in 28273 min" - see RelativeTime.hpp.
                fahrplan::formatAhead(mTimeBuf, sizeof mTimeBuf,
                                      static_cast<uint32_t>(snap.startsInMin));
            } else {
                std::snprintf(mTimeBuf, sizeof mTimeBuf, "starting now");
            }
        }
    } else {
        // Something is on. The headline is the current talk; if several run in
        // parallel, say so rather than pretending there is only one - the user is
        // the only one who knows which room they are standing in.
        std::snprintf(mPillBuf, sizeof mPillBuf, "NOW");
        if (snap.runningNow > 1) {
            std::snprintf(mRoomBuf, sizeof mRoomBuf, "%s +%u", snap.currentRoom,
                          static_cast<unsigned>(snap.runningNow - 1));
        } else {
            std::snprintf(mRoomBuf, sizeof mRoomBuf, "%s", snap.currentRoom);
        }
        std::snprintf(mTitleBuf, sizeof mTitleBuf, "%s", snap.currentTitle);

        fillPct = snap.progressPct;
        if (snap.remainingMin >= 100) {
            std::snprintf(mTimeBuf, sizeof mTimeBuf, "%u:%02u left",
                          static_cast<unsigned>(snap.remainingMin / 60),
                          static_cast<unsigned>(snap.remainingMin % 60));
        } else {
            std::snprintf(mTimeBuf, sizeof mTimeBuf, "%u min left",
                          static_cast<unsigned>(snap.remainingMin));
        }

        if (snap.next >= 0 && snap.nextTitle[0] != '\0') {
            std::snprintf(mNextBuf, sizeof mNextBuf, "then %s", snap.nextTitle);
        }
    }

    // A truncated push, or a failed load leaving an older programme on screen, must say
    // so: silently showing a stale schedule is how someone misses a talk.
    if (snap.flags & FLAG_STALE) {
        std::snprintf(mStatusBuf, sizeof mStatusBuf, "OLD SCHEDULE");
        mNextBuf[0] = '\0';
    } else if (snap.flags & FLAG_INPUT_TRUNCATED) {
        std::snprintf(mStatusBuf, sizeof mStatusBuf, "PARTIAL SCHEDULE");
        mNextBuf[0] = '\0';
    } else {
        mStatusBuf[0] = '\0';
    }

    // The pill's colour and the bar's width are the two things that change without any
    // text changing, so they are set here rather than in redraw().
    //
    // NO TALK, NO ROOM: every state that names no talk (NONE, DONE, OLD SCHEDULE) left the
    // room badge as an empty grey pill beside the state pill - "NONE [ ]" - which reads as
    // a value that failed to load rather than as "there is no room to name". Hide the box
    // with its label, and centre the pill when it stands alone (x 52..110 is the left half
    // of a pair; alone it is centred at 120).
    const bool hasRoom = (mRoomBuf[0] != '\0');
    if (hasRoom) {
        lv_obj_clear_flag(mRoomBox,   LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(mRoomBox,   LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(mRoomLabel, LV_OBJ_FLAG_HIDDEN);
    }
    const int32_t pillX = hasRoom ? kPillX : (120 - kPillW / 2);
    lv_obj_set_x(mPillBox,   pillX);
    lv_obj_set_x(mPillLabel, pillX);
    lv_obj_set_style_bg_color(mPillBox, Draw::rgb(pillColor), LV_PART_MAIN);

    // ...AND THE WORD FLIPS WITH THE FILL, which is DetailScreen's rule and the guide's own
    // device: a state pill inverts rather than greys, black type on the light fill and white
    // on the dark one. The type was hard-coded black, so every pill that was NOT the teal
    // "now" one - DONE, EMPTY, NEXT, SAVED - was black on the grey surface, measured at
    // 2.82:1 against the panel's own levels: under the 4.5:1 floor, and on a state pill the
    // WORD is the state. Black on teal is 7.3:1, white on the dark fill 10.4:1 (6.0:1 as
    // the panel draws it), so both ways round clear the floor with room.
    const bool darkType = (pillColor == Palette::kNow);
    lv_obj_set_style_text_color(mPillLabel,
                                Draw::rgb(darkType ? Palette::kDark : Palette::kText),
                                LV_PART_MAIN);

    // No minimum fill: at 0% the bar is EMPTY. A sliver of green at zero reads as "this is
    // live" rather than "this has not started", and the track underneath already shows the
    // bar's full extent - so the nub bought nothing and cost a false signal. A non-zero
    // percentage still gets a visible sliver, since 1% of 150 px rounds to nothing.
    int32_t fill = (kBarW * fillPct) / 100;
    if (fillPct > 0 && fill < kBarMinFill) {
        fill = kBarMinFill;
    }
    lv_obj_set_width(mBarFill, fill);

    redraw();
}

void HomeScreen::onStatus(const fahrplan::Message::Status& st)
{
    bool dirty = false;
    if (mShownDay != st.dayFilter || mShownDayCount != st.dayCount) {
        mShownDay      = st.dayFilter;
        mShownDayCount = st.dayCount;
        dirty = true;
    }
    if (st.text[0] != '\0') {
        std::snprintf(mStatusBuf, sizeof mStatusBuf, "%s", st.text);
        mNextBuf[0] = '\0';
        dirty = true;
    }
    if (dirty) {
        redraw();
    }
}

void HomeScreen::redraw()
{
    lv_label_set_text(mPillLabel, mPillBuf);
    lv_label_set_text(mRoomLabel, mRoomBuf);
    lv_label_set_text(mTitleLabel, mTitleBuf);
    // The separator is a plain hyphen because the Hack faces carry no U+00B7 and drew a box.
    // Printing the next talk's day made the first DOWN step from all to D1 pixel-identical -
    // the user pressed, the state moved, and the glass showed no change - so the day filter
    // in force is named in front of the line, "D1 - ...".
    //
    // BUT "All - " GOES WHEN NO DAY IS SET. Six of the line's characters were spent saying
    // "no filter", and the line only holds 19: "All - 25 min left" (18 with a two-digit
    // count) still ellipsised at the old 160 px width, and the README's own example
    // ("40 min left" while a talk runs) could never be drawn in full. The day step is
    // still visible: the prefix APPEARS the moment a day is picked ("D2 - 25 min left")
    // and disappears when the cycle returns to all, which is the change the user asked
    // to see.
    const uint8_t filterDay = mModel.activeDay();
    if (mTimeBuf[0] == '\0' || filterDay == fahrplan::Message::kAllDays) {
        lv_label_set_text(mTimeLabel, mTimeBuf);
    } else {
        char buf[sizeof mTimeBuf + 8];
        std::snprintf(buf, sizeof buf, "D%u - %s", static_cast<unsigned>(filterDay), mTimeBuf);
        lv_label_set_text(mTimeLabel, buf);
    }
    lv_label_set_text(mNextLabel, mNextBuf);
    lv_label_set_text(mStatusLabel, mStatusBuf);
    lv_label_set_text(mHintDay, mDownIsDay ? kHintDay : kHintNext);
    if (mDownActive) {
        lv_obj_clear_flag(mHintDay, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(mHintDay, LV_OBJ_FLAG_HIDDEN);
    }
    if (mButtons != nullptr) {
        mButtons->setL2(mDownActive ? SDK::LVGL::Buttons::AMBER : SDK::LVGL::Buttons::NONE);
    }
}
