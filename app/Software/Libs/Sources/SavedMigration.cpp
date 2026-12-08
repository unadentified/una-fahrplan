#include "SavedMigration.hpp"

#include <cstring>

#include "SavedTitle.hpp"

namespace fahrplan {

namespace {

/// The first talk in @p s whose normalised title matches @p key AND that carries a guid,
/// or -1. Only guid-bearing talks are candidates: there is nothing to migrate a title
/// save TO on a talk with no identity.
int findGuidBearingTalk(const Schedule& s, const char* key) {
    char talkKey[kTitleKeyMax + 1];
    for (int i = 0; i < s.talkCount(); ++i) {
        const Talk& t = s.talk(i);
        if (!t.hasIdentity()) {
            continue;
        }
        normaliseTitle(t.title, talkKey, sizeof talkKey);
        if (titleKeysEqual(talkKey, key)) {
            return i;
        }
    }
    return -1;
}

}  // namespace

MigrationOffer computeMigrationOffer(const Schedule& s, const UiSettings& ui) {
    MigrationOffer offer;
    for (int i = 0; i < ui.savedTitleCount(); ++i) {
        const UiSettings::TitleSave& save = ui.titleSave(i);
        if (findGuidBearingTalk(s, save.key) >= 0) {
            ++offer.matched;
        } else {
            ++offer.unmatched;
        }
    }
    return offer;
}

int applyMigration(const Schedule& s, UiSettings& ui) {
    int migrated = 0;
    // Walk DOWNWARD. Removing a title save shifts the entries AFTER it down by one, so
    // walking upward would skip whichever entry slid into the gap - a bug that quietly
    // migrates only half the set. Walking down only ever shifts entries already seen.
    for (int i = ui.savedTitleCount() - 1; i >= 0; --i) {
        const UiSettings::TitleSave save = ui.titleSave(i);   // by value: removal shifts storage
        const int talkIdx = findGuidBearingTalk(s, save.key);
        if (talkIdx < 0) {
            continue;   // unmatched: left exactly as it was, reported by the offer
        }
        ui.setSaved(s.talk(talkIdx).guid, true);
        // Drop the title key now that the identity carries it. Removing by the SAVED raw
        // title (whose key is the one we matched on) removes this entry and no other.
        ui.setSavedByTitle(save.title, false);
        ++migrated;
    }
    return migrated;
}

}  // namespace fahrplan
