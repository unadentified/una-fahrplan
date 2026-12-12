#include "gui/screens/ScreenManager.hpp"

#include "lvgl.h"

#include "gui/model/Model.hpp"
#include "gui/screens/AboutScreen.hpp"
#include "gui/screens/BootScreen.hpp"
#include "gui/screens/DetailScreen.hpp"
#include "gui/screens/FilterScreen.hpp"
#include "gui/screens/HomeScreen.hpp"
#include "gui/screens/ListScreen.hpp"
#include "gui/screens/MigrationScreen.hpp"
#include "gui/screens/SettingsScreen.hpp"
#include "gui/screens/SpeakersScreen.hpp"

#define LOG_MODULE_PRX      "ScreenManager"
#define LOG_MODULE_LEVEL    LOG_LEVEL_INFO
#include "SDK/UnaLogger/Logger.h"

ScreenManager& ScreenManager::instance()
{
    static ScreenManager sInstance;
    return sInstance;
}

void ScreenManager::start(Model& model, ScreenId first)
{
    mModel = &model;
    switchNow(first);
}

bool ScreenManager::goTo(ScreenId id)
{
    // No-op when the target is already shown. Snapshots arrive continuously, so a
    // caller re-requesting the current screen must not rebuild it - that would reset
    // the user's position in a list every few seconds.
    if (id == mCurrentId && !mPendingSet) {
        return true;
    }

    mPending = id;
    if (!mPendingSet) {
        if (lv_async_call(&ScreenManager::asyncCb, this) != LV_RESULT_OK) {
            LOG_WARNING("Switch to screen %u could not be scheduled\n",
                        static_cast<unsigned>(id));
            return false;
        }
        mPendingSet = true;
    }
    return true;
}

void ScreenManager::asyncCb(void* user)
{
    auto* self = static_cast<ScreenManager*>(user);
    self->mPendingSet = false;
    self->switchNow(self->mPending);
}

void ScreenManager::switchNow(ScreenId id)
{
    Screen* next = create(id);
    if (next == nullptr) {
        LOG_WARNING("No screen for id %u\n", static_cast<unsigned>(id));
        return;
    }

    Screen* old = mCurrent;
    if (old != nullptr) {
        old->onHide();
        // Unbind before the old screen dies: a message arriving mid-switch would
        // otherwise be dispatched to freed widgets.
        mModel->bind(nullptr);
    }

    next->create();
    lv_screen_load(next->root());
    mCurrent   = next;
    mPreviousId = mCurrentId;
    mCurrentId = id;

    if (old != nullptr) {
        delete old;
    }

    mModel->bind(next);
    next->onShow();

    // The pool is the app's scarcest resource; a leak shows up here first.
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    LOG_INFO("LVGL pool: %u/%u B used, peak %u%%, frag %u%%\n",
             static_cast<unsigned>(mon.total_size - mon.free_size),
             static_cast<unsigned>(mon.total_size),
             static_cast<unsigned>(mon.max_used) * 100u / static_cast<unsigned>(mon.total_size),
             static_cast<unsigned>(mon.frag_pct));
}

Screen* ScreenManager::create(ScreenId id)
{
    Model& m = *mModel;

    switch (id) {
        case ScreenId::Boot:     return new BootScreen(m);
        case ScreenId::Home:     return new HomeScreen(m);
        case ScreenId::List:     return new ListScreen(m);
        case ScreenId::Detail:   return new DetailScreen(m);
        case ScreenId::Speakers: return new SpeakersScreen(m);
        case ScreenId::Settings: return new SettingsScreen(m);
        case ScreenId::Filter:   return new FilterScreen(m);
        case ScreenId::Migration: return new MigrationScreen(m);
        case ScreenId::About:    return new AboutScreen(m);
    }
    return nullptr;
}
