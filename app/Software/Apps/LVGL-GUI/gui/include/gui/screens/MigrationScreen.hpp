/**
 ******************************************************************************
 * @file    MigrationScreen.hpp
 * @brief   The one-press confirm for the offered saved-talk migration.
 *
 * A Halfnarp programme carries no identity, so its saves are keyed on the talk's
 * normalised title. When a programme that DOES carry guids arrives, those saves can be
 * carried over - but a title match is fuzzy, so the service OFFERS rather than applies,
 * and this is the offer.
 *
 * Four buttons and no keyboard, so it is a yes/no: R1 accepts, R2 declines. The counts
 * are the point of the screen: a save that could NOT be matched is shown, so a failed
 * match is visible rather than a silent loss. See SavedMigration.
 ******************************************************************************/

#ifndef MIGRATION_SCREEN_HPP
#define MIGRATION_SCREEN_HPP

#include <cstdint>

#include "gui/screens/Screen.hpp"
#include "gui/model/ModelListener.hpp"

#include "SDK/GUI/LVGL/Buttons.hpp"

class MigrationScreen : public Screen
{
public:
    explicit MigrationScreen(Model& model);
    ~MigrationScreen() override;

    MigrationScreen(const MigrationScreen&)            = delete;
    MigrationScreen& operator=(const MigrationScreen&) = delete;

    void onShow() override;
    void onKey(uint8_t code) override;

protected:
    void build() override;

private:
    void redraw();

    lv_obj_t* mTitle    = nullptr;
    lv_obj_t* mDivider  = nullptr;
    lv_obj_t* mHeadline = nullptr;   // "N saved talks can move"
    lv_obj_t* mDetail   = nullptr;   // "M could not be matched"
    lv_obj_t* mHintR1   = nullptr;
    lv_obj_t* mHintR2   = nullptr;

    SDK::LVGL::Buttons* mButtons = nullptr;

    char mHeadlineBuf[40];
    char mDetailBuf[48];
};

#endif // MIGRATION_SCREEN_HPP
