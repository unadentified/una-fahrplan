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

namespace {

constexpr const char* kPersonPrefix = "PERSON ";
constexpr std::size_t kPersonPrefixLen = 7;   // strlen("PERSON ")

/// Longest line this scan will assemble. A PERSON line for talk 399 carrying the
/// bridge's full 64-character name list is about 85 bytes, and the longest TALK line
/// is under 100 - so the only lines that overflow are ones this lookup does not want
/// anyway. A longer line is skipped rather than truncated, because half a record is
/// not a record.
constexpr std::size_t kScanLineMax = 128;

bool lineStartsWith(const char* line, const char* prefix, std::size_t prefixLen) {
    for (std::size_t i = 0; i < prefixLen; ++i) {
        if (line[i] != prefix[i]) {
            return false;
        }
    }
    return true;
}

/// True when `line` is `PERSON <idx> ...` for this talk. The index is re-parsed from
/// the line rather than trusted: a scan that matched on position alone would return
/// the wrong person the moment the bridge renumbered its talks.
bool isPersonLineFor(const char* line, int idx) {
    if (!lineStartsWith(line, kPersonPrefix, kPersonPrefixLen)) {
        return false;
    }
    const char* p = line + kPersonPrefixLen;
    if (*p < '0' || *p > '9') {
        return false;
    }
    long parsed = 0;
    while (*p >= '0' && *p <= '9') {
        parsed = parsed * 10 + (*p - '0');
        if (parsed > 1000000) {
            return false;         // junk, not an index
        }
        ++p;
    }
    return parsed == idx && *p == ' ';
}

/// Copies the names after "PERSON <idx> ", bounded, with a trailing space squeezed off.
std::size_t copyPersonNames(const char* line, char* out, std::size_t cap) {
    const char* p = line + kPersonPrefixLen;
    while (*p >= '0' && *p <= '9') {
        ++p;
    }
    if (*p == ' ') {
        ++p;                       // the separator before the first name
    }
    std::size_t n = 0;
    while (*p != '\0' && n + 1 < cap) {
        out[n++] = *p++;
    }
    while (n > 0 && out[n - 1] == ' ') {
        --n;                       // the bridge does not send one; a hand-made file might
    }
    out[n] = '\0';
    // A cut marks itself, the way a cut title does (copyTruncMarked). The wire allows 64
    // characters of names and this field holds 40, so a three-speaker talk can arrive
    // longer than it fits - and a credit that silently loses its third speaker is the one
    // failure this line must not have.
    //
    // And it cuts at a NAME boundary, not at the byte cap: the raw cut ends mid-name
    // ("...Raquel Renno N..."), which both chops a speaker AND wraps to a third line
    // holding nothing but the dots. The last ", " that fits is where the credit ends,
    // so it reads "erdgeist, Matthias Marx, ..." - a list that visibly continues, with
    // every name it shows whole. One enormous name with no separator in reach falls back
    // to the byte cap, which is the only thing left to do.
    if (*p != '\0' && n >= 3) {
        std::size_t cut = 0;
        for (std::size_t i = n; i-- > 0;) {
            if (out[i] == ' ' && i > 0 && out[i - 1] == ',') {
                cut = i - 1;
                break;
            }
        }
        if (cut >= 4 && cut + 5 <= cap - 1) {   // room for "X, ..."
            n = cut;
            out[n++] = ',';
            out[n++] = ' ';
            out[n++] = '.';
            out[n++] = '.';
            out[n++] = '.';
        } else {
            out[n - 3] = '.';
            out[n - 2] = '.';
            out[n - 1] = '.';
        }
    }
    out[n] = '\0';
    return n;
}

}  // namespace

bool ScheduleStore::speakersFor(SDK::Interface::IFileSystem& fs, int idx, char* out,
                                std::size_t cap, const char* path) {
    if (out == nullptr || cap == 0) {
        return false;
    }
    out[0] = '\0';
    if (idx < 0) {
        return false;
    }

    std::unique_ptr<SDK::Interface::IFile> file = fs.file(path);
    if (!file || !file->exist()) {
        return false;
    }
    // Read mode. The SDK's IFile requires an explicit open before read; without it the
    // read simply fails, which is how this was caught rather than shipped.
    if (!file->open()) {
        return false;
    }

    // Chunked, line by line - deliberately NOT the load path's 64 KB buffer. That one
    // exists so the whole programme can be parsed in a single pass; a second of the
    // same size, to answer a question about one line, would defeat the point of the
    // scan.
    char line[kScanLineMax];
    std::size_t used = 0;
    bool overflowed = false;

    char chunk[128];
    for (;;) {
        std::size_t got = 0;
        if (!file->read(chunk, sizeof chunk, got) || got == 0) {
            break;                 // end of file, or a read we cannot continue past
        }
        for (std::size_t i = 0; i < got; ++i) {
            const char c = chunk[i];
            if (c == '\r') {
                continue;
            }
            if (c != '\n') {
                if (used + 1 < sizeof line) {
                    line[used++] = c;
                } else {
                    overflowed = true;
                }
                continue;
            }
            line[used] = '\0';
            if (!overflowed && isPersonLineFor(line, idx)) {
                const std::size_t n = copyPersonNames(line, out, cap);
                file->close();
                return n > 0;
            }
            used = 0;
            overflowed = false;
        }
    }

    // A last line without a newline is still a line: the bridge always terminates, but
    // a file cut short mid-push must not lose the record it did write.
    line[used] = '\0';
    if (!overflowed && isPersonLineFor(line, idx)) {
        const std::size_t n = copyPersonNames(line, out, cap);
        file->close();
        return n > 0;
    }

    file->close();
    return false;
}

}  // namespace fahrplan
