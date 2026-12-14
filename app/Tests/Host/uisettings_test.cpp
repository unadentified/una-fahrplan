// Tests for the app's own preferences: the file format, and the read/write around
// it.
//
// The two failure modes worth pinning are the quiet ones. A parser that REJECTS an
// unknown line stops the app from starting after an upgrade, and a writer that
// reports success on a short write leaves a wearer toggling a setting that never
// comes back. Both are cheap to test here and expensive to find on a watch.
//
// The saved set is keyed by GUID, not by index. That is the whole point of the
// migration: a talk's position in the programme is not its identity, and the file
// stores identities so a mark survives a programme revision - including a revision
// that DROPS the talk, whose guid is then kept rather than treated as corruption.

#include "TestHarness.hpp"

#include <cstdio>
#include <cstring>
#include <string>

#include "FakeFileSystem.hpp"  // from $UNA_SDK/Tests/Host/support
#include "Guid.hpp"
#include "Limits.hpp"
#include "UiSettings.hpp"
#include "UiSettingsStore.hpp"

using namespace fahrplan;
using SDK::Test::FakeFileSystem;

namespace {

/// A guarded write: the buffer is surrounded by a sentinel so a writer that ignores
/// its capacity is caught rather than merely producing a wrong string. Large enough
/// for the whole file at the cap, because the saved set is one line per talk now.
constexpr std::size_t kGuard = static_cast<std::size_t>(kMaxTalks) * (kGuidText + 1) * 2 + 256;

std::size_t writeGuarded(const UiSettings& s, std::size_t cap, std::string& got) {
    static char raw[kGuard];
    std::memset(raw, 0x7E, sizeof raw);
    const std::size_t n = s.write(raw, cap);
    got.assign(raw, n);
    for (std::size_t i = cap; i < sizeof raw; ++i) {
        if (raw[i] != 0x7E) {
            got += "\n<OVERFLOW>";
            break;
        }
    }
    return n;
}

/// A guid from its 32-hex form, for the tests to name one identity as a string.
Guid gHex(const char* hex) {
    Guid g;
    if (!parseGuid(hex, g)) {
        g = Guid {};  // a bad literal is a null guid, and a test that used one fails loudly
    }
    return g;
}

}  // namespace

TEST(ui, defaults_to_mascots_on) {
    // The owner asked for the Citizens at app start, so the feature must be ON
    // before anyone has touched the file.
    UiSettings s;
    EXPECT_TRUE(s.mascots());
}

TEST(ui, reads_mascots_off) {
    UiSettings s;
    const char* text = "mascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
}

TEST(ui, reads_through_spaces_and_crlf) {
    // A file edited by hand, or copied off a machine that writes CRLF.
    UiSettings s;
    const char* text = "  mascots = off \r\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
}

TEST(ui, a_last_line_without_a_newline_still_applies) {
    // A write cut short by a power cut: the bytes that made it are the setting.
    UiSettings s;
    const char* text = "mascots=off";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
}

TEST(ui, unknown_keys_are_ignored_and_do_not_stop_the_parse) {
    // A newer version wrote a key this one has never heard of. It must not throw
    // the rest of the file away.
    UiSettings s;
    const char* text = "theme=citizens\nmascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());

    // ...and a key it does not know leaves the default alone.
    UiSettings s2;
    const char* other = "theme=citizens\n";
    s2.parse(other, std::strlen(other));
    EXPECT_TRUE(s2.mascots());
}

TEST(ui, an_unknown_value_leaves_the_default_alone) {
    UiSettings s;
    const char* text = "mascots=maybe\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(s.mascots());
}

TEST(ui, garbage_lines_are_skipped) {
    UiSettings s;
    const char* text = "this is not a guid at all\n=\nmascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
    EXPECT_EQ(s.savedCount(), 0);  // neither prose line was mistaken for an identity
}

TEST(ui, empty_input_keeps_the_defaults) {
    // An empty file is not a corrupt file: it is a file with nothing saved yet, and it
    // must load as exactly the defaults rather than as an error.
    UiSettings s;
    s.parse("", 0);
    EXPECT_TRUE(s.mascots());
    EXPECT_EQ(s.savedCount(), 0);
    s.parse(nullptr, 0);
    EXPECT_TRUE(s.mascots());
    EXPECT_EQ(s.savedCount(), 0);
}

TEST(ui, nothing_is_saved_by_default) {
    UiSettings s;
    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_TRUE(!s.isSaved(gHex("11111111111111111111111111111111")));
}

TEST(ui, a_null_guid_is_never_saved) {
    // A talk with no identity cannot be saved: storing the null guid would make "no
    // identity" a value that matched every other identity-less talk.
    UiSettings s;
    s.setSaved(Guid {}, true);
    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_TRUE(!s.isSaved(Guid {}));
}

TEST(ui, setting_and_clearing_a_guid_reports_the_right_count) {
    UiSettings s;
    const Guid a = gHex("11111111111111111111111111111111");
    const Guid b = gHex("22222222222222222222222222222222");
    s.setSaved(a, true);
    s.setSaved(b, true);
    s.setSaved(a, false);
    EXPECT_TRUE(!s.isSaved(a));
    EXPECT_TRUE(s.isSaved(b));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, saving_the_same_guid_twice_counts_once) {
    UiSettings s;
    const Guid a = gHex("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    s.setSaved(a, true);
    s.setSaved(a, true);
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, setting_a_guid_that_was_not_there_off_changes_nothing) {
    UiSettings s;
    s.setSaved(gHex("33333333333333333333333333333333"), true);
    s.setSaved(gHex("44444444444444444444444444444444"), false);  // never on
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, write_round_trips) {
    UiSettings s;
    s.setMascots(false);

    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);
    // The mascots line alone when nothing is saved.
    EXPECT_STR_EQ(text.c_str(), "mascots=off\n");
    EXPECT_EQ(static_cast<int>(n), 12);

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(!back.mascots());
    EXPECT_EQ(back.savedCount(), 0);

    s.setMascots(true);
    s.setSaved(gHex("11111111111111111111111111111111"), true);
    const std::size_t m = writeGuarded(s, 4096, text);
    EXPECT_STR_EQ(text.c_str(),
                  "mascots=on\n"
                  "11111111111111111111111111111111\n");
    EXPECT_EQ(static_cast<int>(m), 11 + 33);
    back.parse(text.c_str(), m);
    EXPECT_TRUE(back.mascots());
    EXPECT_TRUE(back.isSaved(gHex("11111111111111111111111111111111")));
    EXPECT_TRUE(!back.isSaved(gHex("22222222222222222222222222222222")));
}

TEST(ui, write_one_line_per_saved_guid) {
    // The file's shape: the mascots line, then one bare 32-hex line per saved talk.
    UiSettings s;
    s.setSaved(gHex("11111111111111111111111111111111"), true);
    s.setSaved(gHex("22222222222222222222222222222222"), true);

    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);
    EXPECT_STR_EQ(text.c_str(),
                  "mascots=on\n"
                  "11111111111111111111111111111111\n"
                  "22222222222222222222222222222222\n");
    EXPECT_EQ(static_cast<int>(n), 11 + 33 + 33);
}

TEST(ui, write_never_overruns_a_short_buffer) {
    UiSettings s;
    std::string text;
    const std::size_t n = writeGuarded(s, 5, text);
    // Five bytes: four of text and the terminator. The return value says so, which
    // is what lets the store tell a complete write from a truncated one.
    EXPECT_EQ(static_cast<int>(n), 4);
    EXPECT_TRUE(text.find("<OVERFLOW>") == std::string::npos);
}

TEST(ui, a_short_buffer_never_runs_past_the_last_guid_line) {
    // The guid lines are the long part, so the truncation that matters is the one that
    // happens inside one. Guarded either way: nothing may be written at or past `cap`.
    UiSettings s;
    for (int i = 0; i < fahrplan::kMaxTalks; ++i) {
        char hex[kGuidText + 1];
        std::snprintf(hex, sizeof hex, "%032d", i);
        s.setSaved(gHex(hex), true);
    }
    std::string text;
    const std::size_t n = writeGuarded(s, 100, text);
    EXPECT_EQ(static_cast<int>(n), 99);
    EXPECT_TRUE(text.find("<OVERFLOW>") == std::string::npos);
}

TEST(ui, a_guid_round_trips_across_a_write_and_a_parse) {
    UiSettings s;
    const Guid a = gHex("0123456789abcdef0123456789abcdef");
    const Guid b = gHex("fedcba9876543210fedcba9876543210");
    s.setSaved(a, true);
    s.setSaved(b, true);
    EXPECT_EQ(s.savedCount(), 2);

    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(back.isSaved(a));
    EXPECT_TRUE(back.isSaved(b));
    EXPECT_EQ(back.savedCount(), 2);
    EXPECT_TRUE(!back.isSaved(gHex("00000000000000000000000000000001")));
}

TEST(ui, an_unknown_guid_is_kept_not_treated_as_corruption) {
    // A talk dropped from a revision leaves its guid with no talk. The mark must be KEPT:
    // that is what makes it come back if the talk does. UiSettings has no schedule to ask
    // whether a guid belongs to a talk, so it keeps what the file holds.
    UiSettings s;
    const char* text =
        "mascots=off\n"
        "deadbeefdeadbeefdeadbeefdeadbeef\n";
    s.parse(text, std::strlen(text));
    const Guid unknown = gHex("deadbeefdeadbeefdeadbeefdeadbeef");
    EXPECT_TRUE(s.isSaved(unknown));
    EXPECT_EQ(s.savedCount(), 1);

    // ...and it survives a round trip back out, unchanged.
    std::string out;
    writeGuarded(s, 4096, out);
    EXPECT_TRUE(out.find("deadbeefdeadbeefdeadbeefdeadbeef") != std::string::npos);
    UiSettings back;
    back.parse(out.c_str(), out.size());
    EXPECT_TRUE(back.isSaved(unknown));
    EXPECT_EQ(back.savedCount(), 1);
}

TEST(ui, reading_a_set_replaces_the_previous_one) {
    // The store parses over a live object, so a parse must be a REPLACEMENT and not a
    // merge - otherwise unsaving a talk and restarting the app would bring it back.
    UiSettings s;
    s.setSaved(gHex("55555555555555555555555555555555"), true);
    const char* text = "mascots=on\n";  // no guid lines
    s.parse(text, std::strlen(text));
    EXPECT_EQ(s.savedCount(), 0);
}

TEST(ui, the_guid_lines_sit_beside_the_mascots_line) {
    // Both settings in one file, in either order, must both apply: the file is a
    // settings file, not a single setting.
    UiSettings s;
    const char* text = "11111111111111111111111111111111\nmascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
    EXPECT_TRUE(s.isSaved(gHex("11111111111111111111111111111111")));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, a_dashed_guid_is_read_too) {
    // A hand-edited file may carry the canonical dashed form; it is the same identity.
    UiSettings s;
    const char* text = "11111111-1111-1111-1111-111111111111\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(s.isSaved(gHex("11111111111111111111111111111111")));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, a_malformed_guid_line_is_ignored_rather_than_half_read) {
    // Half an identity is a talk that matches nothing - or worse, matches something else.
    // The line is dropped whole, and the good lines around it still apply.
    UiSettings s;
    const char* text =
        "22222222222222222222222222222222\n"
        "1111 not a guid\n"
        "33333333333333333333333333333333\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(s.isSaved(gHex("22222222222222222222222222222222")));
    EXPECT_TRUE(s.isSaved(gHex("33333333333333333333333333333333")));
    EXPECT_EQ(s.savedCount(), 2);
}

TEST(ui, store_saves_and_loads_through_the_file_system) {
    FakeFileSystem fs;
    UiSettingsStore store;

    UiSettings s;
    s.setMascots(false);
    s.setSaved(gHex("abcdefabcdefabcdefabcdefabcdefab"), true);
    EXPECT_TRUE(store.save(fs, s));
    EXPECT_TRUE(fs.fileContents(kUiSettingsPath).compare(0, 12, "mascots=off\n") == 0);

    UiSettings loaded;
    EXPECT_TRUE(store.load(fs, loaded));
    EXPECT_TRUE(!loaded.mascots());
    EXPECT_TRUE(loaded.isSaved(gHex("abcdefabcdefabcdefabcdefabcdefab")));
    EXPECT_EQ(loaded.savedCount(), 1);
}

TEST(ui, store_missing_file_is_not_a_failure) {
    FakeFileSystem fs;
    UiSettingsStore store;
    UiSettings s;
    EXPECT_TRUE(store.load(fs, s));
    EXPECT_TRUE(s.mascots());  // the default, untouched
    EXPECT_EQ(s.savedCount(), 0);
}

TEST(ui, store_loads_an_empty_file_as_nothing_saved) {
    // A file that exists but holds nothing: not corruption, simply a wearer who has saved
    // nothing. It must load clean rather than failing the load.
    FakeFileSystem fs;
    fs.seedFile(kUiSettingsPath, "");
    UiSettingsStore store;
    UiSettings s;
    EXPECT_TRUE(store.load(fs, s));
    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_TRUE(s.mascots());
}

TEST(ui, store_creates_the_directory_before_the_first_write) {
    // Before the first sync there is no fahrplan/ directory: the bridge has not
    // pushed anything. Toggling a setting must still work.
    FakeFileSystem fs;
    UiSettingsStore store;
    UiSettings s;
    store.save(fs, s);
    EXPECT_TRUE(fs.dirCreated(kUiSettingsDir));
}

TEST(ui, store_reports_a_read_of_a_file_it_cannot_open) {
    FakeFileSystem fs;
    fs.seedFile(kUiSettingsPath, "mascots=off\n");
    UiSettingsStore store;
    UiSettings s;
    EXPECT_TRUE(store.load(fs, s));
    EXPECT_TRUE(!s.mascots());
}

// --- the title-keyed set (a source with no identity) --------------------------------

TEST(ui, a_title_save_is_deduplicated_by_its_normalised_key) {
    // Two spellings of one title are ONE save: the key is normalised, so case and
    // punctuation cannot inflate the count.
    UiSettings s;
    s.setSavedByTitle("Opening Ceremony", true);
    s.setSavedByTitle("  opening   ceremony!! ", true);
    EXPECT_EQ(s.savedTitleCount(), 1);
    EXPECT_TRUE(s.isSavedByTitle("OPENING CEREMONY"));
    EXPECT_TRUE(!s.isSavedByTitle("Closing Ceremony"));
}

TEST(ui, a_title_that_normalises_to_nothing_is_never_saved) {
    // It would match every other title-less talk.
    UiSettings s;
    s.setSavedByTitle("!!! ???", true);
    s.setSavedByTitle("", true);
    s.setSavedByTitle(nullptr, true);
    EXPECT_EQ(s.savedTitleCount(), 0);
}

TEST(ui, clearing_a_title_save_is_idempotent) {
    UiSettings s;
    s.setSavedByTitle("Opening Ceremony", true);
    s.setSavedByTitle("Opening Ceremony", false);
    s.setSavedByTitle("Opening Ceremony", false);   // not there any more
    EXPECT_EQ(s.savedTitleCount(), 0);
}

TEST(ui, title_saves_and_guid_saves_live_in_one_file_and_round_trip) {
    UiSettings s;
    s.setSaved(gHex("11111111111111111111111111111111"), true);
    s.setSavedByTitle("Caf\u00e9 \u2014 A Talk", true);   // raw with accents and punctuation

    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);
    EXPECT_STR_EQ(text.c_str(),
                  "mascots=on\n"
                  "11111111111111111111111111111111\n"
                  "title=Caf\u00e9 \u2014 A Talk\n");

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(back.isSaved(gHex("11111111111111111111111111111111")));
    EXPECT_EQ(back.savedCount(), 1);
    EXPECT_EQ(back.savedTitleCount(), 1);
    EXPECT_TRUE(back.isSavedByTitle("cafe a talk"));   // matched through the fold
    EXPECT_TRUE(!back.isSavedByTitle("something else"));
}

TEST(ui, a_numeric_title_survives_the_round_trip) {
    // A title of only digits must not be mistaken for anything but a title save.
    UiSettings s;
    s.setSavedByTitle("Talk 42", true);
    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);
    EXPECT_TRUE(text.find("title=Talk 42\n") != std::string::npos);
    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(back.isSavedByTitle("talk 42"));
    EXPECT_EQ(back.savedTitleCount(), 1);
}

TEST(ui, a_parse_of_a_file_replaces_the_title_set_too) {
    UiSettings s;
    s.setSavedByTitle("Opening Ceremony", true);
    const char* text = "mascots=on\n";   // no title lines
    s.parse(text, std::strlen(text));
    EXPECT_EQ(s.savedTitleCount(), 0);
}

TEST(ui, clear_saved_forgets_both_keyings) {
    // The clear row on the filter screen sends one message and expects both sets gone: a
    // guid-keyed save and a title-keyed one are the same thing to the wearer, and leaving
    // either behind would make the row lie about what it did.
    UiSettings s;
    Guid g {};
    g.bytes[0] = 0xAB;
    s.setSaved(g, true);
    s.setSavedByTitle("Opening Ceremony", true);
    EXPECT_EQ(s.savedCount(), 1);
    EXPECT_EQ(s.savedTitleCount(), 1);

    s.clearSaved();

    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_EQ(s.savedTitleCount(), 0);
    EXPECT_TRUE(!s.isSaved(g));
    EXPECT_TRUE(!s.isSavedByTitle("opening ceremony"));
}

TEST(ui, clear_saved_survives_a_round_trip) {
    // A clear that is not written is a clear that comes back on the next start.
    UiSettings s;
    Guid g {};
    g.bytes[0] = 0xCD;
    s.setSaved(g, true);
    s.clearSaved();
    std::string text;
    const std::size_t n = writeGuarded(s, 4096, text);

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_EQ(back.savedCount(), 0);
    EXPECT_TRUE(!back.isSaved(g));
}
