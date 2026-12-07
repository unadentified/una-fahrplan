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

    /// Reads `key=value` lines. Unknown keys and unknown values are IGNORED, not
    /// rejected: a file written by a newer version of the app must not stop an
    /// older one from starting, and neither must a half-written line. What is not
    /// understood simply leaves the default in place.
    void parse(const char* text, std::size_t len);

    /// Writes every setting as `key=value\n`, without a terminator. Returns the
    /// number of bytes written, so a caller can tell a complete write from a
    /// truncated one; it never writes past @p cap.
    std::size_t write(char* out, std::size_t cap) const;

    /// The file's keys. Named here so a typo is a compile error rather than a
    /// setting that silently never applies.
    static constexpr const char* kKeyMascots = "mascots";

private:
    bool mMascots = true;
};

}  // namespace fahrplan
