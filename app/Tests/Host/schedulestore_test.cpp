// Tests for the programme store: where the bytes come from, and what happens when they
// are wrong.
//
// These used to drive a FakeFileSystem, because the programme arrived as a pushed file.
// It is compiled into the app now (scripts/embed-schedule.py generates
// Sources/Generated/ScheduleData.c), so the cases that mattered before - missing file,
// interrupted push - no longer exist as runtime states. What replaces them is `loadFrom`,
// a seam that takes bytes the caller owns: a parser that can only ever be fed the one
// programme baked into the binary cannot be tested against a corrupt one, and the
// malformed cases are the ones worth having.
//
// The first test is the only one that exercises the compiled array, and it is here to
// catch a build that skipped the generator: everything else would pass on a binary with
// no programme in it at all.

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "Messages.hpp"   // kSpeakerNamesChars: the app's field size, not a second copy of it
#include "ScheduleStore.hpp"

using namespace fahrplan;

namespace {

constexpr std::size_t len(const char* s) { return std::strlen(s); }

const char* kGood =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "TALK 2000 60 0 0 ABC Opening\n"
    "TALK 6000 30 0 0 DEF Later\n";

const char* kWithSpeakers =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "TRACK 0 Security\n"
    "TALK 2000 60 0 0 ABC Opening\n"
    "TALK 6000 30 0 0 DEF Later\n"
    "WHEN 0 11:30\n"
    "WHEN 1 12:00\n"
    "PERSON 0 Constanze Kurz\n"
    "PERSON 1 erdgeist, Matthias Marx\n";

}  // namespace

// --- the compiled programme ---------------------------------------------------------

TEST(store, the_compiled_programme_parses) {
    // The one test that depends on what is compiled in, and it accepts an EMPTY programme:
    // the app ships with no programme until the congress publishes its feed
    // (scripts/bake-schedule.py). Ok means a programme was parsed; EmptyBaked means the
    // build carries none at all. Both are legitimate - a parse ERROR is the only fault here.
    //
    // What is deliberately NOT asserted is a talk count. Asserting one would tie this suite
    // to whichever congress happens to be baked in, and it would go red the day the feed is
    // unpublished - which is exactly when a red suite is least likely to be believed.
    ScheduleStore store;
    const LoadResult r = store.load();
    EXPECT_TRUE(r == LoadResult::Ok || r == LoadResult::EmptyBaked);
    EXPECT_STR_EQ(store.lastError(), "");
}

TEST(store, a_talk_from_the_compiled_programme_has_its_speakers) {
    ScheduleStore store;
    store.load();
    // Nothing compiled in means nothing to check. An empty programme is the expected state
    // of a build made before the feed exists, whereas a talk that cannot produce its
    // speakers is a fault. Only the second is a failure, so this returns rather than failing
    // - the distinction between the two is the whole point.
    if (store.schedule().talkCount() == 0) return;
    char out[64];
    EXPECT_TRUE(store.speakersFor(0, out, sizeof out));
    EXPECT_TRUE(std::strlen(out) > 0);
}

// --- loading bytes the caller owns --------------------------------------------------

TEST(store, nothing_to_load_is_reported_distinctly) {
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.loadFrom("", 0)), static_cast<int>(LoadResult::EmptyBaked));
    EXPECT_EQ(static_cast<int>(store.loadFrom(nullptr, 10)), static_cast<int>(LoadResult::EmptyBaked));
    EXPECT_EQ(store.schedule().talkCount(), 0);
}

TEST(store, loads_a_valid_schedule) {
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.loadFrom(kGood, len(kGood))), static_cast<int>(LoadResult::Ok));
    EXPECT_EQ(store.schedule().talkCount(), 2);
    EXPECT_STR_EQ(store.schedule().roomName(0), "Saal 1");
    EXPECT_TRUE(!store.inputTruncated());
    EXPECT_STR_EQ(store.lastError(), "");
}

TEST(store, garbage_is_rejected) {
    const char* notASchedule = "this is not a schedule at all\n";
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.loadFrom(notASchedule, len(notASchedule))),
              static_cast<int>(LoadResult::ParseFailed));
}

TEST(store, a_bad_programme_does_not_destroy_a_good_one_already_loaded) {
    // A corrupt programme must not cost the user the one already on screen.
    ScheduleStore store;
    store.loadFrom(kGood, len(kGood));
    EXPECT_EQ(store.schedule().talkCount(), 2);

    const char* corrupt = "corrupted mid-push";
    EXPECT_EQ(static_cast<int>(store.loadFrom(corrupt, len(corrupt))),
              static_cast<int>(LoadResult::ParseFailed));
    EXPECT_EQ(store.schedule().talkCount(), 2);  // still the good one
    EXPECT_STR_EQ(store.schedule().talk(0).title, "Opening");
}

TEST(store, over_the_cap_is_parsed_partially_and_flagged) {
    std::string big = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    while (big.size() < static_cast<size_t>(kScheduleFileMax) + 5000) {
        big += "TALK 2000 60 0 0 ABC A talk with a fairly long title to pad this out\n";
    }
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.loadFrom(big.data(), big.size())),
              static_cast<int>(LoadResult::Ok));
    EXPECT_TRUE(store.inputTruncated());
    EXPECT_TRUE(store.schedule().talkCount() > 0);
    EXPECT_TRUE(store.schedule().talkCount() <= kMaxTalks);
}

TEST(store, exactly_at_the_cap_is_not_flagged) {
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    const std::string filler = "# padding\n";
    while (doc.size() + filler.size() < static_cast<size_t>(kScheduleFileMax)) doc += filler;
    doc.resize(static_cast<size_t>(kScheduleFileMax), '#');
    EXPECT_EQ(static_cast<int>(doc.size()), kScheduleFileMax);

    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.loadFrom(doc.data(), doc.size())),
              static_cast<int>(LoadResult::Ok));
    EXPECT_TRUE(!store.inputTruncated());
}

TEST(store, reload_replaces_the_previous_programme) {
    ScheduleStore store;
    store.loadFrom(kGood, len(kGood));
    EXPECT_EQ(store.schedule().talkCount(), 2);

    const char* one = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\nTALK 2000 60 0 0 XYZ Only one\n";
    EXPECT_EQ(static_cast<int>(store.loadFrom(one, len(one))), static_cast<int>(LoadResult::Ok));
    EXPECT_EQ(store.schedule().talkCount(), 1);
    EXPECT_STR_EQ(store.schedule().talk(0).title, "Only one");
}

// --- speakers: scanned, not stored per talk -----------------------------------------

TEST(store, a_talks_speakers_come_back_as_one_string) {
    ScheduleStore store;
    store.loadFrom(kWithSpeakers, len(kWithSpeakers));

    char out[64];
    EXPECT_TRUE(store.speakersFrom(kWithSpeakers, len(kWithSpeakers), 0, out, sizeof out));
    EXPECT_STR_EQ(out, "Constanze Kurz");
    EXPECT_TRUE(store.speakersFrom(kWithSpeakers, len(kWithSpeakers), 1, out, sizeof out));
    EXPECT_STR_EQ(out, "erdgeist, Matthias Marx");
}

TEST(store, a_talk_beyond_the_person_records_reports_none) {
    ScheduleStore store;
    char out[64];
    EXPECT_TRUE(!store.speakersFrom(kWithSpeakers, len(kWithSpeakers), 7, out, sizeof out));
    EXPECT_STR_EQ(out, "");        // and it must not leave junk behind either
}

TEST(store, a_negative_index_reports_none) {
    ScheduleStore store;
    char out[64];
    EXPECT_TRUE(!store.speakersFrom(kWithSpeakers, len(kWithSpeakers), -1, out, sizeof out));
}

TEST(store, nothing_to_scan_reports_none_rather_than_failing) {
    ScheduleStore store;
    char out[64] = "untouched";
    EXPECT_TRUE(!store.speakersFrom("", 0, 0, out, sizeof out));
    EXPECT_TRUE(!store.speakersFrom(nullptr, 5, 0, out, sizeof out));
}

TEST(store, the_answer_is_bounded_by_the_cap_it_is_given) {
    // Truncation is the caller's budget to spend, but it must never be a buffer overrun.
    char small[8];
    ScheduleStore store;
    EXPECT_TRUE(store.speakersFrom(kWithSpeakers, len(kWithSpeakers), 1, small, sizeof small));
    EXPECT_EQ(std::strlen(small), static_cast<size_t>(7));
    EXPECT_STR_EQ(small, "erdg...");
}

TEST(store, a_name_list_too_long_for_the_field_marks_the_cut) {
    // The wire allows 64 characters of names (kSpeakersMax in wire.py), and the app's field
    // is 4 (the Detail's credit paid for the title - see kSpeakerNamesChars), so the cap this
    // exercises is a 40-byte buffer of the caller's: the RULE is the store's, and it must
    // hold at whatever cap it is given. A cut has to be VISIBLE: a credit that quietly loses
    // its third speaker is the one failure this line must not have, and it would look exactly
    // like a talk that has two.
    const char* three =
        "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
        "TALK 2000 60 0 0 ABC One\n"
        "PERSON 0 Constanze Kurz, Linus Neumann, Raquel Renno Nunes\n";
    char out[40];
    ScheduleStore store;
    EXPECT_TRUE(store.speakersFrom(three, len(three), 0, out, sizeof out));
    // Cut at the last NAME BOUNDARY that fits, not at the byte cap: a credit ending
    // "Raquel Renno Nu..." chops a speaker and wraps to a line holding only the dots.
    EXPECT_STR_EQ(out, "Constanze Kurz, Linus Neumann, ...");
    EXPECT_TRUE(std::strlen(out) < sizeof out);

    // One enormous name with no separator in reach: nothing to cut at, so the byte cap
    // does it and the dots still say something is missing.
    const char* vast =
        "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
        "TALK 2000 60 0 0 ABC One\n"
        "PERSON 0 Praxisnaheueberwachungskoerperschaftsverwaltungsangelegenheiten\n";
    char tight[40];
    EXPECT_TRUE(store.speakersFrom(vast, len(vast), 0, tight, sizeof tight));
    EXPECT_EQ(std::strlen(tight), static_cast<size_t>(39));
    EXPECT_STR_EQ(tight + 36, "...");

    // And a list that FITS is not marked - the dots mean "there is more", never decoration.
    char roomy[64];
    const char* fits =
        "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
        "TALK 2000 60 0 0 ABC One\n"
        "PERSON 0 Constanze Kurz, Linus Neumann, Raquel Renno Nunes\n";
    EXPECT_TRUE(store.speakersFrom(fits, len(fits), 0, roomy, sizeof roomy));
    EXPECT_STR_EQ(roomy, "Constanze Kurz, Linus Neumann, Raquel Renno Nunes");
}

TEST(store, an_index_that_only_prefixes_another_is_not_confused) {
    // "PERSON 1" must not answer for talk 12, and "PERSON 12" must not answer for talk 1.
    const char* doc =
        "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
        "TALK 2000 60 0 0 ABC One\n"
        "PERSON 12 Twelfth\n"
        "PERSON 1 First\n";
    ScheduleStore store;
    char out[64];
    EXPECT_TRUE(store.speakersFrom(doc, len(doc), 1, out, sizeof out));
    EXPECT_STR_EQ(out, "First");
    EXPECT_TRUE(store.speakersFrom(doc, len(doc), 12, out, sizeof out));
    EXPECT_STR_EQ(out, "Twelfth");
}

TEST(store, a_last_line_without_a_newline_is_still_a_record) {
    // The generator terminates every line, but a hand-made or truncated programme must not
    // lose the record it did carry.
    const char* doc =
        "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
        "TALK 2000 60 0 0 ABC One\nPERSON 0 Linus Neumann";
    char out[64];
    ScheduleStore store;
    EXPECT_TRUE(store.speakersFrom(doc, len(doc), 0, out, sizeof out));
    EXPECT_STR_EQ(out, "Linus Neumann");
}

TEST(store, a_person_record_far_into_a_large_programme_is_found) {
    // The record being past many lines is the normal case, not an edge one - but it is the
    // kind of thing that silently works until the programme grows.
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    for (int i = 0; i < 200; ++i) {
        doc += "TALK 2000 60 0 0 ABC A talk with a reasonably long title to fill space\n";
    }
    doc += "PERSON 199 Far Down The File\n";

    char out[64];
    ScheduleStore store;
    EXPECT_TRUE(store.speakersFrom(doc.data(), doc.size(), 199, out, sizeof out));
    EXPECT_STR_EQ(out, "Far Down The File");
}
