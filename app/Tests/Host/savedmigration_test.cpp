// The offered migration from title-keyed saves to guid-keyed ones.
//
// The properties that matter, and that this file pins: a title that IS in the new
// programme matches; a title that is NOT is REPORTED (not silently dropped); the rewrite
// happens only on ACCEPTANCE; and declining leaves the title-keyed saves untouched.

#include "SavedMigration.hpp"
#include "Schedule.hpp"
#include "UiSettings.hpp"
#include "TestHarness.hpp"

#include <cstring>

using namespace fahrplan;

namespace {

const char* kGuid0 = "9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e";
const char* kGuid1 = "00000000000000000000000000000001";

// A programme that carries identities, as the official feed does: two talks, each with a
// guid, titles that a title-keyed save can match.
const char* kGuidProgramme =
    "FAHRPLAN 1\n"
    "TALK 2000 60 -1 -1 AAA Opening Ceremony\n"
    "GUID 0 9f1b3c2d4e5a6b7c8d9e0f1a2b3c4d5e\n"
    "TALK 6000 30 -1 -1 BBB A Talk About Things\n"
    "GUID 1 00000000000000000000000000000001\n";

// A programme with NO identity at all, as Halfnarp gives: the same titles, no GUID records.
const char* kTitleProgramme =
    "FAHRPLAN 1\n"
    "TALK 2000 60 -1 -1 AAA Opening Ceremony\n"
    "TALK 6000 30 -1 -1 BBB A Talk About Things\n";

void parseInto(Schedule& s, const char* text) {
    EXPECT_TRUE(s.parse(text, std::strlen(text)));
}

void saveThree(UiSettings& ui) {
    ui.setSavedByTitle("Opening Ceremony", true);
    ui.setSavedByTitle("a talk about things!!", true);   // different spelling, same key
    ui.setSavedByTitle("A Talk That Is Not Here", true);
}

}  // namespace

TEST(migration, the_offer_matches_by_normalised_title_and_reports_the_rest) {
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    saveThree(ui);

    const MigrationOffer offer = computeMigrationOffer(s, ui);
    EXPECT_EQ(offer.matched, 2);
    EXPECT_EQ(offer.unmatched, 1);
    EXPECT_TRUE(offer.any());
    EXPECT_EQ(offer.total(), 3);
}

TEST(migration, computing_the_offer_changes_nothing) {
    // The unmatched save must be REPORTED, never quietly dropped by the act of looking.
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    saveThree(ui);

    computeMigrationOffer(s, ui);
    EXPECT_EQ(ui.savedTitleCount(), 3);
    EXPECT_EQ(ui.savedCount(), 0);
}

TEST(migration, applying_writes_guids_and_drops_only_the_matched_titles) {
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    saveThree(ui);

    const int migrated = applyMigration(s, ui);
    EXPECT_EQ(migrated, 2);
    EXPECT_EQ(ui.savedCount(), 2);
    EXPECT_TRUE(ui.isSaved(s.talk(0).guid));   // the guid-keyed set now holds them
    EXPECT_EQ(ui.savedTitleCount(), 1);        // only the unmatched one remains
    EXPECT_TRUE(ui.isSavedByTitle("A Talk That Is Not Here"));
    EXPECT_TRUE(!ui.isSavedByTitle("Opening Ceremony"));   // carried over, gone as a title
}

TEST(migration, declining_leaves_the_title_keyed_saves_intact) {
    // "Declining" is simply not calling applyMigration. The saves stay exactly as they
    // were, so a wearer who says no loses nothing.
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    saveThree(ui);

    computeMigrationOffer(s, ui);   // offered...
    // ...and declined.
    EXPECT_EQ(ui.savedCount(), 0);
    EXPECT_EQ(ui.savedTitleCount(), 3);
    EXPECT_TRUE(ui.isSavedByTitle("Opening Ceremony"));
}

TEST(migration, a_programme_with_no_identity_offers_nothing_to_migrate) {
    // Nothing to migrate TO on a Halfnarp-style programme: every save is unmatched.
    Schedule s;
    parseInto(s, kTitleProgramme);
    UiSettings ui;
    saveThree(ui);

    const MigrationOffer offer = computeMigrationOffer(s, ui);
    EXPECT_EQ(offer.matched, 0);
    EXPECT_EQ(offer.unmatched, 3);
    EXPECT_EQ(applyMigration(s, ui), 0);
    EXPECT_EQ(ui.savedTitleCount(), 3);   // untouched
}

TEST(migration, an_already_guid_keyed_save_is_not_touched_by_a_title_migration) {
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    Guid g;
    EXPECT_TRUE(parseGuid(kGuid0, g));
    ui.setSaved(g, true);
    ui.setSavedByTitle("Opening Ceremony", true);

    const MigrationOffer offer = computeMigrationOffer(s, ui);
    EXPECT_EQ(offer.matched, 1);
    EXPECT_EQ(applyMigration(s, ui), 1);
    EXPECT_EQ(ui.savedCount(), 1);        // the same talk, now one guid entry, not two
    EXPECT_EQ(ui.savedTitleCount(), 0);
}

TEST(savedtalk, a_guid_bearing_talk_is_saved_by_guid_only) {
    Schedule s;
    parseInto(s, kGuidProgramme);
    UiSettings ui;
    Guid g;
    EXPECT_TRUE(parseGuid(kGuid0, g));
    ui.setSaved(g, true);

    const Talk& t = s.talk(0);
    EXPECT_TRUE(ui.isSavedTalk(t.guid, t.title));
    // A talk with a DIFFERENT guid but the SAME title is NOT saved: the identity is the
    // key, and the title must not stand in for it.
    Guid other;
    EXPECT_TRUE(parseGuid(kGuid1, other));
    EXPECT_TRUE(!ui.isSavedTalk(other, t.title));
}

TEST(savedtalk, an_identity_less_talk_is_saved_by_its_title) {
    Schedule s;
    parseInto(s, kTitleProgramme);
    UiSettings ui;
    ui.setSavedByTitle("Opening Ceremony", true);

    const Talk& t = s.talk(0);
    EXPECT_TRUE(!t.hasIdentity());
    EXPECT_TRUE(ui.isSavedTalk(t.guid, t.title));
    EXPECT_TRUE(ui.isSavedTalk(s.talk(0).guid, "  opening   ceremony "));
    EXPECT_TRUE(!ui.isSavedTalk(s.talk(1).guid, s.talk(1).title));
}
