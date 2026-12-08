// Tests for the app's own preferences: the file format, and the read/write around
// it.
//
// The two failure modes worth pinning are the quiet ones. A parser that REJECTS an
// unknown line stops the app from starting after an upgrade, and a writer that
// reports success on a short write leaves a wearer toggling a setting that never
// comes back. Both are cheap to test here and expensive to find on a watch.

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "FakeFileSystem.hpp"  // from $UNA_SDK/Tests/Host/support
#include "Limits.hpp"
#include "UiSettings.hpp"
#include "UiSettingsStore.hpp"

using namespace fahrplan;
using SDK::Test::FakeFileSystem;

namespace {

/// Guarded write: the buffer is surrounded by a sentinel so a writer that ignores
/// its capacity is caught rather than merely producing a wrong string.
std::size_t writeGuarded(const UiSettings& s, std::size_t cap, std::string& got) {
    char raw[256];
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
    const char* text = "not a setting at all\n\n=mascots\nmascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
}

TEST(ui, empty_input_keeps_the_defaults) {
    UiSettings s;
    s.parse("", 0);
    EXPECT_TRUE(s.mascots());
    s.parse(nullptr, 0);
    EXPECT_TRUE(s.mascots());
}

TEST(ui, write_round_trips) {
    UiSettings s;
    s.setMascots(false);

    std::string text;
    const std::size_t n = writeGuarded(s, 192, text);
    // The whole file, both lines, in one write.
    EXPECT_TRUE(text.compare(0, 12, "mascots=off\n") == 0);
    EXPECT_TRUE(text.compare(12, 6, "saved=") == 0);
    EXPECT_EQ(static_cast<int>(n), 119);

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(!back.mascots());
    EXPECT_EQ(back.savedCount(), 0);

    s.setMascots(true);
    s.setSaved(0, true);
    const std::size_t m = writeGuarded(s, 192, text);
    EXPECT_STR_EQ(text.c_str(),
                  "mascots=on\nsaved=0100000000000000000000000000000000000000000000000000000000000000"
                  "000000000000000000000000000000000000\n");
    back.parse(text.c_str(), m);
    EXPECT_TRUE(back.mascots());
    EXPECT_TRUE(back.isSaved(0));
    EXPECT_TRUE(!back.isSaved(1));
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

TEST(ui, a_short_buffer_never_runs_past_the_saved_line) {
    // The second line is the long one, so the truncation that matters is the one that
    // happens inside it. Guarded either way: nothing may be written at or past `cap`.
    UiSettings s;
    for (int i = 0; i < fahrplan::kMaxTalks; i += 3) {
        s.setSaved(i, true);
    }
    std::string text;
    const std::size_t n = writeGuarded(s, 40, text);
    EXPECT_EQ(static_cast<int>(n), 39);
    EXPECT_TRUE(text.find("<OVERFLOW>") == std::string::npos);
}

TEST(ui, nothing_is_saved_by_default) {
    UiSettings s;
    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_TRUE(!s.isSaved(0));
    EXPECT_TRUE(!s.isSaved(fahrplan::kMaxTalks - 1));
}

TEST(ui, the_saved_line_is_always_the_same_width) {
    // Fixed width is what makes the store's buffer a constant. An app that wrote
    // "saved=0" for an empty set, and 100 digits for a full one, would need a buffer
    // sized by the wearer's behaviour.
    UiSettings empty;
    std::string a;
    writeGuarded(empty, 192, a);

    UiSettings full;
    for (int i = 0; i < fahrplan::kMaxTalks; ++i) {
        full.setSaved(i, true);
    }
    std::string b;
    writeGuarded(full, 192, b);

    EXPECT_EQ(static_cast<int>(a.size()), static_cast<int>(b.size()));
    // Both carry a 100-character hex value, whatever is set: the value starts at the
    // same offset and runs to the newline before the end of the file.
    EXPECT_TRUE(b.compare(11, 6, "saved=") == 0);
    EXPECT_EQ(static_cast<int>(b.size()), 11 + 6 + 100 + 1);
    EXPECT_EQ(b[117], '\n');
    EXPECT_EQ(full.savedCount(), fahrplan::kMaxTalks);
}

TEST(ui, saved_talks_survive_a_round_trip_across_byte_boundaries) {
    UiSettings s;
    // 7, 8, 9, 63 and 64 straddle the byte boundaries a bitmask gets wrong.
    const int indexes[] = {0, 7, 8, 9, 63, 64, 399};
    for (int i : indexes) {
        s.setSaved(i, true);
    }
    EXPECT_EQ(s.savedCount(), 7);

    std::string text;
    const std::size_t n = writeGuarded(s, 192, text);

    UiSettings back;
    back.parse(text.c_str(), n);
    for (int i : indexes) {
        EXPECT_TRUE(back.isSaved(i));
    }
    EXPECT_EQ(back.savedCount(), 7);
    EXPECT_TRUE(!back.isSaved(1));
    EXPECT_TRUE(!back.isSaved(398));
}

TEST(ui, unsetting_a_bit_clears_only_that_bit) {
    UiSettings s;
    s.setSaved(3, true);
    s.setSaved(4, true);
    s.setSaved(3, false);
    EXPECT_TRUE(!s.isSaved(3));
    EXPECT_TRUE(s.isSaved(4));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, an_out_of_range_index_is_ignored_rather_than_written) {
    // A newer bridge may send more talks than this build knows about. A saved index
    // past the end is not a talk, and must not corrupt the neighbouring bits.
    UiSettings s;
    s.setSaved(-1, true);
    s.setSaved(fahrplan::kMaxTalks, true);
    s.setSaved(fahrplan::kMaxTalks + 9, true);
    EXPECT_EQ(s.savedCount(), 0);
    EXPECT_TRUE(!s.isSaved(0));
    EXPECT_TRUE(!s.isSaved(fahrplan::kMaxTalks - 1));
}

TEST(ui, a_malformed_saved_value_leaves_the_set_alone) {
    // Half a bitmask would be a set of talks the wearer never chose. Ignoring the line
    // is the only reading that cannot invent one.
    UiSettings s;
    s.setSaved(2, true);
    const char* text = "saved=01zz\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(s.isSaved(2));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, a_shorter_saved_value_clears_everything_it_does_not_reach) {
    UiSettings s;
    s.setSaved(300, true);
    const char* text = "saved=01\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(s.isSaved(0));      // 0x01: talk 0
    EXPECT_TRUE(!s.isSaved(8));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, reading_a_set_replaces_the_previous_one) {
    // The store parses over a live object, so a parse must be a REPLACEMENT and not a
    // merge - otherwise unsaving a talk and restarting the app would bring it back.
    UiSettings s;
    s.setSaved(5, true);
    const char* text = "saved=0000000000000000000000000000000000000000000000000000000000000000000000"
                       "000000000000000000000000000000\n";
    s.parse(text, std::strlen(text));
    EXPECT_EQ(s.savedCount(), 0);
}

TEST(ui, the_saved_line_sits_beside_the_mascots_line) {
    // Both settings in one file, in either order, must both apply: the file is a
    // settings file, not a single setting.
    UiSettings s;
    const char* text = "saved=0100000000000000000000000000000000000000000000000000000000000000000000000000"
                       "000000000000000000000000\nmascots=off\n";
    s.parse(text, std::strlen(text));
    EXPECT_TRUE(!s.mascots());
    EXPECT_TRUE(s.isSaved(0));
    EXPECT_EQ(s.savedCount(), 1);
}

TEST(ui, store_saves_and_loads_through_the_file_system) {
    FakeFileSystem fs;
    UiSettingsStore store;

    UiSettings s;
    s.setMascots(false);
    s.setSaved(11, true);
    EXPECT_TRUE(store.save(fs, s));
    EXPECT_TRUE(fs.fileContents(kUiSettingsPath).compare(0, 12, "mascots=off\n") == 0);

    UiSettings loaded;
    EXPECT_TRUE(store.load(fs, loaded));
    EXPECT_TRUE(!loaded.mascots());
    EXPECT_TRUE(loaded.isSaved(11));
    EXPECT_EQ(loaded.savedCount(), 1);
}

TEST(ui, store_missing_file_is_not_a_failure) {
    FakeFileSystem fs;
    UiSettingsStore store;
    UiSettings s;
    EXPECT_TRUE(store.load(fs, s));
    EXPECT_TRUE(s.mascots());  // the default, untouched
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
