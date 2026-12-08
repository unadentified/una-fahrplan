#include "ScheduleStore.hpp"

#include <cstring>

#include "Limits.hpp"

// The bytes scripts/embed-schedule.py generated, compiled in. Declared with C linkage
// because the definition is a C translation unit: a file-scope `const` array is external
// in C and internal in C++, so without extern "C" here (and the .c extension there) this
// declaration would silently refer to a different entity and fail to link.
extern "C" {
extern const char fahrplan_schedule_baked[];
extern const unsigned int fahrplan_schedule_baked_len;
}

namespace fahrplan {

// NOTE: no namespace-scope copies of these two. `const std::size_t kBakedLen =
// fahrplan_schedule_baked_len;` looks harmless and is not: it is a DYNAMIC initialisation
// (the value lives in another translation unit, so it is not a constant expression), and
// C++ orders those across TUs arbitrarily. That is why the two tests that read the
// compiled programme failed while every other test passed - and why the fix is to
// reference the symbols, not to copy them.

LoadResult ScheduleStore::load() {
    return loadFrom(fahrplan_schedule_baked, fahrplan_schedule_baked_len);
}

LoadResult ScheduleStore::loadFrom(const char* text, std::size_t len) {
    mLastError = "";
    mInputTruncated = false;

    if (text == nullptr || len == 0) {
        // A build that never ran scripts/embed-schedule.py, or a caller with nothing to
        // give. The app is usable either way - every screen renders an empty programme
        // rather than failing to start - so this is reported and not fatal.
        mLastError = "no programme was given";
        return LoadResult::EmptyBaked;
    }

    // The app's own cap, applied to the compiled bytes as it was to the pushed file. The
    // generator refuses anything larger, so hitting this means someone bypassed it; the
    // behaviour stays defensive rather than trusting that.
    std::size_t want = len;
    if (want > static_cast<std::size_t>(kScheduleFileMax)) {
        want = static_cast<std::size_t>(kScheduleFileMax);
        mInputTruncated = true;
    }

    // Parse into a temporary and only commit on success, so a bad programme cannot wipe
    // out one that is already loaded.
    //
    // Static, not local: a Schedule holds 400 talks plus room and track name tables (tens
    // of KB), which does not belong on the stack of an embedded target. The load is not
    // reentrant, and does not need to be.
    static Schedule parsed;
    if (!parsed.parse(text, want)) {
        mLastError = "the compiled programme is not readable";
        return LoadResult::ParseFailed;
    }

    mSchedule = parsed;
    return LoadResult::Ok;
}

namespace {

constexpr const char* kPersonPrefix = "PERSON ";
constexpr std::size_t kPersonPrefixLen = 7;   // strlen("PERSON ")

/// Longest line this scan will assemble. A PERSON line for talk 399 carrying the bridge's
/// full 64-character name list is about 85 bytes - so the only lines that overflow are
/// ones this lookup does not want anyway. A longer line is skipped rather than truncated,
/// because half a record is not a record.
constexpr std::size_t kScanLineMax = 128;

bool lineStartsWith(const char* line, const char* prefix, std::size_t prefixLen) {
    for (std::size_t i = 0; i < prefixLen; ++i) {
        if (line[i] != prefix[i]) {
            return false;
        }
    }
    return true;
}

/// True when `line` is `PERSON <idx> ...` for this talk. The index is re-parsed from the
/// line rather than trusted: a scan that matched on position alone would return the wrong
/// person the moment the bridge renumbered its talks.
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
    // holding nothing but the dots. The last ", " that fits is where the credit ends, so
    // it reads "erdgeist, Matthias Marx, ..." - a list that visibly continues, with every
    // name it shows whole. One enormous name with no separator in reach falls back to the
    // byte cap, which is the only thing left to do.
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

bool ScheduleStore::speakersFor(int idx, char* out, std::size_t cap) {
    return speakersFrom(fahrplan_schedule_baked, fahrplan_schedule_baked_len, idx, out, cap);
}

bool ScheduleStore::speakersFrom(const char* text, std::size_t len, int idx, char* out,
                                 std::size_t cap) {
    if (out == nullptr || cap == 0) {
        return false;
    }
    out[0] = '\0';
    if (idx < 0 || text == nullptr || len == 0) {
        return false;
    }

    // Walked line by line over the compiled array. This was a chunked file read before the
    // programme moved into flash; the loop is simpler here because the whole text is
    // already contiguous, and there is no read that can fail halfway.
    char line[kScanLineMax];
    const char* p = text;
    const char* const end = text + len;

    while (p < end) {
        const char* nl = p;
        while (nl < end && *nl != '\n') {
            ++nl;
        }
        std::size_t len = static_cast<std::size_t>(nl - p);
        if (len > 0 && p[len - 1] == '\r') {
            --len;                 // CRLF, if a hand-made file ever used it
        }

        if (len < kScanLineMax) {
            std::memcpy(line, p, len);
            line[len] = '\0';
            if (isPersonLineFor(line, idx)) {
                return copyPersonNames(line, out, cap) > 0;
            }
        }
        p = (nl < end) ? nl + 1 : end;
    }

    return false;
}

}  // namespace fahrplan
