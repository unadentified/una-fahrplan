// The app's own preferences: the handful of choices that belong to the wearer
// rather than to the schedule.
//
// WHY NOT THE SDK'S SETTINGS. SDK::Interface::ISettings is the SYSTEM's settings -
// units, heart-rate zones, daily goals - and an app may only read it. A preference
// the app itself owns has to live somewhere the app can WRITE, so it lives in a
// small line-oriented text file of its own: readable with a shell, survives a
// power cut mid-write (the worst case is the previous value), and no parser to
// get wrong.
//
// Deliberately pure: no SDK, no file system, no message types. Parsing and
// formatting are the parts that can be tested exhaustively on a host, and they are
// the parts that silently corrupt a setting. Reading and writing the file is
// UiSettingsStore's business, and the wiring is Service's.

#pragma once

#include <cstddef>
#include <cstdint>

#include "Limits.hpp"

namespace fahrplan {

/// Where the file lives. One place, so the reader and the writer cannot drift.
inline constexpr const char* kUiSettingsPath = "fahrplan/ui.txt";

/// The directory above it, created before the first write.
inline constexpr const char* kUiSettingsDir = "fahrplan";

class UiSettings {
public:
    /// The 40C3 Citizens on the boot screen. ON by default: the owner asked for
    /// the mascots at app start, and a preference that starts OFF would mean the
    /// feature was built and never seen.
    bool mascots() const { return mMascots; }
    void setMascots(bool on) { mMascots = on; }

    /// --- The talks the wearer marked to walk the day with ("my day") ---
    ///
    /// A BITMASK over the schedule's talk indices, one bit per talk, in the same
    /// order the schedule file lists them. That order is the talk's identity: the
    /// service and the GUI both number talks by their position in the file, so a bit
    /// needs no talk code, no epoch and no extra record in the file.
    ///
    /// kMaxTalks/8 = 50 bytes = 100 hex characters on one line. Fixed width on
    /// purpose: the file's size is then a constant, so the store's read buffer is a
    /// constant too, and nothing here depends on how many talks a wearer saved.
    ///
    /// An index out of range is not an error and never writes: the bridge may one day
    /// send more talks than this build knows about, and a saved index past the end is
    /// simply not a talk.
    static constexpr std::size_t kSavedBytes = (static_cast<std::size_t>(kMaxTalks) + 7) / 8;

    bool isSaved(int talkIndex) const;
    void setSaved(int talkIndex, bool on);
    /// How many talks are marked. Walked, not counted on the fly: the header of the
    /// "my day" view states it, and a running count would be one more thing to keep
    /// true across a parse, a write and a toggle.
    int savedCount() const;

    /// Reads `key=value` lines. Unknown keys and unknown values are IGNORED, not
    /// rejected: a file written by a newer version of the app must not stop an
    /// older one from starting, and neither must a half-written line. What is not
    /// understood simply leaves the default in place.
    void parse(const char* text, std::size_t len);

    /// Reads the `saved=` bitmask. Split out of the line loop because the value is a
    /// fixed-width hex string rather than a word, and the two have nothing to share but
    /// the trimming.
    void parseSaved(const char* value, std::size_t len);

    /// Writes every setting as `key=value\n`, without a terminator. Returns the
    /// number of bytes written, so a caller can tell a complete write from a
    /// truncated one; it never writes past @p cap.
    std::size_t write(char* out, std::size_t cap) const;

    /// The file's keys. Named here so a typo is a compile error rather than a
    /// setting that silently never applies.
    static constexpr const char* kKeyMascots = "mascots";
    static constexpr const char* kKeySaved   = "saved";

private:
    bool mMascots = true;
    uint8_t mSaved[kSavedBytes] {};
};

}  // namespace fahrplan
