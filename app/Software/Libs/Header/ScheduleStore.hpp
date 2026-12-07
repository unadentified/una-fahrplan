// Reads the schedule file the bridge pushes onto the watch.
//
// This is the only place in the app that touches the filesystem, and it is separated
// from Schedule (which is pure) so the parsing logic stays host-testable without an
// SDK. The store owns the buffer, does the file I/O, and hands the bytes to the
// parser.

#pragma once

#include <cstddef>

#include "SDK/Interfaces/IFileSystem.hpp"
#include "Schedule.hpp"

namespace fahrplan {

enum class LoadResult {
    Ok,           // parsed, and the whole file was read
    MissingFile,  // the bridge has not pushed anything yet - a normal state
    EmptyFile,    // exists but has no bytes (an interrupted push)
    ReadFailed,   // opened but could not be read
    ParseFailed,  // read fine, but is not a schedule we understand
};

class ScheduleStore {
public:
    // Where the bridge writes. Kept in one place so the bridge and the app cannot
    // drift apart on the path.
    static const char* path() { return "fahrplan/schedule.txt"; }

    // Loads and parses. On any failure the previously loaded schedule is left
    // intact rather than cleared: showing slightly stale programme beats showing
    // nothing because one push was interrupted.
    LoadResult load(SDK::Interface::IFileSystem& fs, const char* path = ScheduleStore::path());

    const Schedule& schedule() const { return mSchedule; }

    // True when the file was larger than the cap and only its head was read. The
    // schedule is still usable; this is reported rather than hidden because a
    // silently half-read programme is how you miss the talk you wanted.
    bool inputTruncated() const { return mInputTruncated; }

    const char* lastError() const { return mLastError; }

private:
    Schedule mSchedule;
    bool mInputTruncated = false;
    const char* mLastError = "";
};

}  // namespace fahrplan
