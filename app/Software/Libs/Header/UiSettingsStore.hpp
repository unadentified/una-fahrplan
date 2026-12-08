// Reads and writes UiSettings through the SDK's file system.
//
// The same split as ScheduleStore: this is the only place the preferences touch
// storage, and it owns the file handle, the buffer and the failure modes. The
// parsing itself is UiSettings' and is host-tested without an SDK.
//
// The failures are deliberately quiet. A watch that cannot write a preference must
// still start, still show the schedule, and still let the wearer toggle the
// setting - it just will not remember it, and the log says so. Refusing to run
// because a settings file is missing would be a far worse trade.

#pragma once

#include <cstddef>

#include "SDK/Interfaces/IFileSystem.hpp"
#include "UiSettings.hpp"

namespace fahrplan {

class UiSettingsStore {
public:
    /// Loads the file into @p out. A missing or unreadable file leaves @p out
    /// untouched, which is what makes the defaults the defaults. Returns false
    /// when a file existed but could not be read.
    bool load(SDK::Interface::IFileSystem& fs, UiSettings& out);

    /// Writes @p in. Returns false when the directory or the file could not be
    /// written; the caller keeps its in-memory value either way.
    bool save(SDK::Interface::IFileSystem& fs, const UiSettings& in);

    /// Bytes read or written at most. One line per saved talk, so the file's size now
    /// grows with the wearer's set: the ceiling is the whole file at the cap, which
    /// UiSettings owns, so the two cannot drift. The parser tolerates a file cut short.
    static constexpr std::size_t kMaxBytes = UiSettings::kMaxFileBytes;

private:
    /// One buffer for both directions. Loading and saving never overlap - the same
    /// store is used sequentially - so a second full-size buffer would be 13 KB of RAM
    /// spent on nothing.
    char mBuffer[kMaxBytes] {};
};

}  // namespace fahrplan
