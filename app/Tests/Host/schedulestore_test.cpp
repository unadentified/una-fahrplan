// Tests for the file-loading layer: the one place in the app that touches storage.
//
// These use the SDK's own FakeFileSystem, so the real IFileSystem contract is being
// exercised rather than a hand-rolled mock that could drift from it. The cases that
// matter are the unhappy ones - a missing file, a half-written file, a file bigger
// than the buffer - because those are what the watch will actually meet.

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "FakeFileSystem.hpp"  // from $UNA_SDK/Tests/Host/support
#include "Messages.hpp"   // kSpeakerNamesChars: the app's field size, not a second copy of it
#include "ScheduleStore.hpp"

using namespace fahrplan;
using SDK::Test::FakeFileSystem;

namespace {

const char* kGood =
    "FAHRPLAN 1\n"
    "CONF 38c3 1000 10000 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "TALK 2000 60 0 0 ABC Opening\n"
    "TALK 6000 30 0 0 DEF Later\n";

}  // namespace

TEST(store, missing_file_is_a_normal_state_not_a_failure) {
    // Before the first sync there is no file, and that must not look like corruption.
    FakeFileSystem fs;
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::MissingFile));
    EXPECT_EQ(store.schedule().talkCount(), 0);
}

TEST(store, empty_file_is_reported_distinctly) {
    // An interrupted push leaves a zero-byte file. That is different from "no file
    // yet" and worth distinguishing, because it is the state that self-heals on the
    // next sync rather than needing the bridge to run.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), "");
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::EmptyFile));
}

TEST(store, loads_a_valid_schedule) {
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kGood);
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::Ok));
    EXPECT_EQ(store.schedule().talkCount(), 2);
    EXPECT_STR_EQ(store.schedule().roomName(0), "Saal 1");
    EXPECT_TRUE(!store.inputTruncated());
    EXPECT_STR_EQ(store.lastError(), "");
}

TEST(store, garbage_is_rejected) {
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), "this is not a schedule at all\n");
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::ParseFailed));
}

TEST(store, a_bad_file_does_not_destroy_a_good_schedule_already_loaded) {
    // The watch may already be showing a perfectly good programme when a partial or
    // corrupt push lands. Losing it at that moment is worse than being a version
    // behind, so a failed load must leave the previous state alone.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kGood);
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::Ok));
    EXPECT_EQ(store.schedule().talkCount(), 2);

    fs.seedFile(ScheduleStore::path(), "corrupted mid-push");
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::ParseFailed));
    EXPECT_EQ(store.schedule().talkCount(), 2);  // still the good one
    EXPECT_STR_EQ(store.schedule().talk(0).title, "Opening");
}

TEST(store, a_file_bigger_than_the_cap_is_read_partially_and_flagged) {
    // Over the cap we must read exactly the cap and stop - an off-by-one here writes
    // past the buffer.
    std::string big = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    while (big.size() < static_cast<size_t>(kScheduleFileMax) + 5000) {
        big += "TALK 2000 60 0 0 ABC A talk with a fairly long title to pad this out\n";
    }
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), big);
    ScheduleStore store;
    LoadResult r = store.load(fs);
    EXPECT_EQ(static_cast<int>(r), static_cast<int>(LoadResult::Ok));
    EXPECT_TRUE(store.inputTruncated());
    // And crucially it parsed something rather than running off the end.
    EXPECT_TRUE(store.schedule().talkCount() > 0);
    EXPECT_TRUE(store.schedule().talkCount() <= kMaxTalks);
}

TEST(store, file_exactly_at_the_cap_is_not_flagged) {
    // The boundary itself must not report truncation, or every sync of a full
    // programme would show a spurious warning.
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    // Pad with comment lines to land exactly on the cap.
    const std::string filler = "# padding\n";
    while (doc.size() + filler.size() < static_cast<size_t>(kScheduleFileMax)) doc += filler;
    doc.resize(static_cast<size_t>(kScheduleFileMax), '#');
    EXPECT_EQ(static_cast<int>(doc.size()), kScheduleFileMax);

    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), doc);
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::Ok));
    EXPECT_TRUE(!store.inputTruncated());
}

TEST(store, reload_replaces_the_previous_programme) {
    // A cancelled or moved session must disappear, not accumulate.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kGood);
    ScheduleStore store;
    store.load(fs);
    EXPECT_EQ(store.schedule().talkCount(), 2);

    fs.seedFile(ScheduleStore::path(),
                "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\nTALK 2000 60 0 0 XYZ Only one\n");
    EXPECT_EQ(static_cast<int>(store.load(fs)), static_cast<int>(LoadResult::Ok));
    EXPECT_EQ(store.schedule().talkCount(), 1);
    EXPECT_STR_EQ(store.schedule().talk(0).title, "Only one");
}

TEST(store, null_path_is_refused_without_crashing) {
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kGood);
    ScheduleStore store;
    EXPECT_EQ(static_cast<int>(store.load(fs, nullptr)), static_cast<int>(LoadResult::ReadFailed));
}

// --- speakers: scanned from the file, not stored per talk -------------------------

namespace {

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

TEST(store, a_talk_with_no_person_line_reports_none) {
    // The record is only written for talks that name someone, so absence is normal.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kWithSpeakers);
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(store.speakersFor(fs, 0, out, sizeof out));
    EXPECT_STR_EQ(out, "Constanze Kurz");
}

TEST(store, several_speakers_come_back_joined_as_one_string) {
    // 137 of the 141 talks in the real 38C3 fixture have two or more speakers.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kWithSpeakers);
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(store.speakersFor(fs, 1, out, sizeof out));
    EXPECT_STR_EQ(out, "erdgeist, Matthias Marx");
}

TEST(store, a_talk_beyond_the_person_records_reports_none) {
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kWithSpeakers);
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(!store.speakersFor(fs, 7, out, sizeof out));
    EXPECT_STR_EQ(out, "");        // and it must not leave junk behind either
}

TEST(store, a_missing_file_reports_none_rather_than_failing) {
    // Same stance as load(): before the first sync there is simply nothing there.
    FakeFileSystem fs;
    ScheduleStore store;

    char out[64] = "untouched";
    EXPECT_TRUE(!store.speakersFor(fs, 0, out, sizeof out));
}

TEST(store, a_negative_index_reports_none) {
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kWithSpeakers);
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(!store.speakersFor(fs, -1, out, sizeof out));
}

TEST(store, the_answer_is_bounded_by_the_cap_it_is_given) {
    // The caller decides how much fits. Truncation is the caller's budget to spend, but
    // it must never be a buffer overrun.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), kWithSpeakers);
    ScheduleStore store;
    store.load(fs);

    char small[8];
    EXPECT_TRUE(store.speakersFor(fs, 1, small, sizeof small));
    EXPECT_EQ(std::strlen(small), static_cast<size_t>(7));
    EXPECT_STR_EQ(small, "erdg...");
}

TEST(store, a_name_list_too_long_for_the_field_marks_the_cut) {
    // The wire allows 64 characters of names (kSpeakersMax in wire.py) and the app's field
    // holds 40, so a talk with three speakers arrives longer than it fits. The cut has to
    // be VISIBLE: a credit that quietly loses its third speaker is the one failure this
    // line must not have, and it would look exactly like a talk that has two.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(),
                "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
                "TALK 2000 60 0 0 ABC One\n"
                "PERSON 0 Constanze Kurz, Linus Neumann, Raquel Renno Nunes\n");
    ScheduleStore store;
    store.load(fs);

    char out[fahrplan::Message::kSpeakerNamesChars];
    EXPECT_TRUE(store.speakersFor(fs, 0, out, sizeof out));
    // Cut at the last NAME BOUNDARY that fits, not at the byte cap: a credit that ends
    // "Raquel Renno Nu..." chops a speaker and wraps to a line holding only the dots.
    EXPECT_STR_EQ(out, "Constanze Kurz, Linus Neumann, ...");
    EXPECT_TRUE(std::strlen(out) < static_cast<size_t>(fahrplan::Message::kSpeakerNamesChars));

    // One enormous name with no separator in reach: nothing to cut at, so the byte cap
    // does it and the dots still say something is missing.
    FakeFileSystem fs2;
    fs2.seedFile(ScheduleStore::path(),
                 "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
                 "TALK 2000 60 0 0 ABC One\n"
                 "PERSON 0 Praxisnaheueberwachungskoerperschaftsverwaltungsangelegenheiten\n");
    ScheduleStore store2;
    store2.load(fs2);
    char tight[fahrplan::Message::kSpeakerNamesChars];
    EXPECT_TRUE(store2.speakersFor(fs2, 0, tight, sizeof tight));
    EXPECT_EQ(std::strlen(tight), static_cast<size_t>(39));
    EXPECT_STR_EQ(tight + 36, "...");

    // And a list that FITS is not marked - the dots mean "there is more", never decoration.
    char roomy[64];
    EXPECT_TRUE(store.speakersFor(fs, 0, roomy, sizeof roomy));
    EXPECT_STR_EQ(roomy, "Constanze Kurz, Linus Neumann, Raquel Renno Nunes");
}

TEST(store, an_index_that_only_prefixes_another_is_not_confused) {
    // "PERSON 1" must not answer for talk 12, and "PERSON 12" must not answer for talk
    // 1. Matching on the prefix alone would do both.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(),
                "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
                "TALK 2000 60 0 0 ABC One\n"
                "PERSON 12 Twelfth\n"
                "PERSON 1 First\n");
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(store.speakersFor(fs, 1, out, sizeof out));
    EXPECT_STR_EQ(out, "First");
    EXPECT_TRUE(store.speakersFor(fs, 12, out, sizeof out));
    EXPECT_STR_EQ(out, "Twelfth");
}

TEST(store, a_last_line_without_a_newline_is_still_a_record) {
    // The bridge terminates every line, but a push cut short must not lose what it did
    // manage to write.
    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(),
                "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n"
                "TALK 2000 60 0 0 ABC One\nPERSON 0 Linus Neumann");
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(store.speakersFor(fs, 0, out, sizeof out));
    EXPECT_STR_EQ(out, "Linus Neumann");
}

TEST(store, a_person_record_far_into_a_large_file_is_found) {
    // The scan reads in small chunks, so the record being past several chunk boundaries
    // is the normal case, not an edge one - but it is the kind of thing that silently
    // works until the file grows.
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1000 10000 Europe/Berlin\n";
    for (int i = 0; i < 200; ++i) {
        doc += "TALK 2000 60 0 0 ABC A talk with a reasonably long title to fill space\n";
    }
    doc += "PERSON 199 Far Down The File\n";

    FakeFileSystem fs;
    fs.seedFile(ScheduleStore::path(), doc);
    ScheduleStore store;
    store.load(fs);

    char out[64];
    EXPECT_TRUE(store.speakersFor(fs, 199, out, sizeof out));
    EXPECT_STR_EQ(out, "Far Down The File");
}
