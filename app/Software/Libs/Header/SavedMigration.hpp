// The OFFERED migration from title-keyed saves to guid-keyed ones.
//
// WHY OFFERED AND NOT AUTOMATIC
// -----------------------------
// A Halfnarp save is keyed on the talk's normalised title (SavedTitle). When a programme
// that DOES carry identities arrives - the official Fahrplan feed, whose guids are unique
// per logical talk - those title-keyed saves can be carried over: match each saved
// normalised title against the new programme, and where one matches a talk that has a
// guid, rewrite the save to be keyed on that guid. After that the guid is the identity
// and the title never matters again.
//
// A title match is FUZZY, though: two talks can share a title, and a talk can be reworded
// between revisions. So the migration is not applied silently. It is COMPUTED here and
// OFFERED to the wearer, and only an explicit acceptance rewrites anything. The property
// that matters is that a FAILED match is VISIBLE: the offer reports how many saves could
// not be matched, so the wearer sees "3 of your saved talks could not be matched" rather
// than silently losing them. Declining leaves the title-keyed saves exactly as they were.
//
// Deliberately pure and SDK-free, so the matching rule is exhaustively host-testable.

#pragma once

#include "Schedule.hpp"
#include "UiSettings.hpp"

namespace fahrplan {

/// What a migration would do, computed without changing anything.
struct MigrationOffer {
    int matched   = 0;   // title-keyed saves that match a talk which now has a guid
    int unmatched = 0;   // title-keyed saves that do not (reported, never dropped)

    bool any() const { return matched + unmatched > 0; }
    int  total() const { return matched + unmatched; }
};

/// Counts, for every title-keyed save in @p ui, whether a talk in @p s matches it AND
/// carries a guid. Does not modify @p s or @p ui.
///
/// A match against a talk that has NO guid does not count: there would be nothing to
/// migrate TO. Only a talk's own identity is stored, never one derived here.
MigrationOffer computeMigrationOffer(const Schedule& s, const UiSettings& ui);

/// Rewrites every matched title-keyed save as a guid-keyed one, and drops those title
/// keys. Unmatched saves are left untouched. Returns the number migrated.
///
/// Called only on an explicit ACCEPTANCE - this is the one place a save changes key,
/// and the wearer must have said so.
int applyMigration(const Schedule& s, UiSettings& ui);

}  // namespace fahrplan
