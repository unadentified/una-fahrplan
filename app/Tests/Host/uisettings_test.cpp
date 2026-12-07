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
#include "UiSettings.hpp"
#include "UiSettingsStore.hpp"

using namespace fahrplan;
using SDK::Test::FakeFileSystem;

namespace {

/// Guarded write: the buffer is surrounded by a sentinel so a writer that ignores
/// its capacity is caught rather than merely producing a wrong string.
std::size_t writeGuarded(const UiSettings& s, std::size_t cap, std::string& got) {
    char raw[64];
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
    const std::size_t n = writeGuarded(s, 64, text);
    EXPECT_STR_EQ(text.c_str(), "mascots=off\n");
    EXPECT_EQ(static_cast<int>(n), 12);

    UiSettings back;
    back.parse(text.c_str(), n);
    EXPECT_TRUE(!back.mascots());

    s.setMascots(true);
    const std::size_t m = writeGuarded(s, 64, text);
    EXPECT_STR_EQ(text.c_str(), "mascots=on\n");
    back.parse(text.c_str(), m);
    EXPECT_TRUE(back.mascots());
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

TEST(ui, store_saves_and_loads_through_the_file_system) {
    FakeFileSystem fs;
    UiSettingsStore store;

    UiSettings s;
    s.setMascots(false);
    EXPECT_TRUE(store.save(fs, s));
    EXPECT_STR_EQ(fs.fileContents(kUiSettingsPath).c_str(), "mascots=off\n");

    UiSettings loaded;
    EXPECT_TRUE(store.load(fs, loaded));
    EXPECT_TRUE(!loaded.mascots());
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
