#include "ScheduleStore.hpp"

#include "Limits.hpp"

namespace fahrplan {

using SDK::Interface::IFileSystem;

LoadResult ScheduleStore::load(IFileSystem& fs, const char* path) {
    mLastError = "";
    mInputTruncated = false;

    if (path == nullptr || path[0] == '\0') {
        mLastError = "no path given";
        return LoadResult::ReadFailed;
    }
    if (!fs.exist(path)) {
        // Not an error worth alarming anyone about: before the first sync, and
        // between congresses, there is simply nothing to load.
        mLastError = "no schedule file";
        return LoadResult::MissingFile;
    }

    auto file = fs.file(path);
    if (!file) {
        mLastError = "cannot create file object";
        return LoadResult::ReadFailed;
    }
    if (!file->open(false)) {
        mLastError = "open for read failed";
        return LoadResult::ReadFailed;
    }

    // cap + 1, always: the read fills `cap` bytes and the terminator needs the
    // extra one. Sizing this buffer to the cap exactly and then writing buf[n] = 0
    // with n == cap writes one byte past the end - the classic off-by-one this
    // whole comment exists to prevent.
    static char buffer[kScheduleBufferSize];

    const size_t fileSize = file->size();
    size_t want = fileSize;
    if (want > static_cast<size_t>(kScheduleFileMax)) {
        want = static_cast<size_t>(kScheduleFileMax);
        mInputTruncated = true;
    }

    size_t total = 0;
    while (total < want) {
        size_t got = 0;
        if (!file->read(buffer + total, want - total, got) || got == 0) break;  // short read
        total += got;
    }
    buffer[total] = '\0';
    file->close();

    if (total == 0) {
        mLastError = "file is empty";
        return LoadResult::EmptyFile;
    }

    // Parse into a temporary and only commit on success, so a corrupt file cannot
    // wipe out a good schedule that is already loaded.
    //
    // Static, not local: a Schedule holds 400 talks plus room and track name tables
    // (tens of KB), which does not belong on the stack of an embedded target. The
    // load is not reentrant, and does not need to be.
    static Schedule parsed;
    if (!parsed.parse(buffer, total)) {
        mLastError = "not a readable schedule";
        return LoadResult::ParseFailed;
    }

    mSchedule = parsed;
    return LoadResult::Ok;
}

}  // namespace fahrplan
