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

    /// Bytes read at most. The file is a handful of lines; anything longer is not
    /// ours and is read as far as this, which the parser tolerates.
    ///
    /// 256 holds the worst case with room to spare: `mascots=on` (11) plus the saved
    /// bitmask at its fixed 100 hex characters plus `saved=` and the newlines (~112) is
    /// about 124 bytes, whatever the wearer has saved.
    static constexpr std::size_t kMaxBytes = 256;

private:
    char mBuffer[kMaxBytes] {};
};

}  // namespace fahrplan
