#include "UiSettingsStore.hpp"

#include <cstdio>

namespace fahrplan {

using SDK::Interface::IFileSystem;

bool UiSettingsStore::load(IFileSystem& fs, UiSettings& out) {
    if (!fs.exist(kUiSettingsPath)) {
        return true;  // nothing has been toggled yet: the defaults stand
    }

    auto file = fs.file(kUiSettingsPath);
    if (!file || !file->open(false)) {
        return false;
    }

    // Read as much as the buffer holds and no more. The parser accepts a last line
    // without a newline, so a file cut short still applies the settings it did
    // contain - which is the useful half of a failed write.
    std::size_t total = 0;
    while (total < kMaxBytes) {
        std::size_t got = 0;
        if (!file->read(mBuffer + total, kMaxBytes - total, got) || got == 0) {
            break;
        }
        total += got;
    }
    file->close();

    out.parse(mBuffer, total);
    return true;
}

bool UiSettingsStore::save(IFileSystem& fs, const UiSettings& in) {
    // Into the shared buffer: the mascots line, then one line per saved guid. `write`
    // reports a short write rather than overflowing, so this is a ceiling and not an
    // assumption - but it has to be the real ceiling, or every save would be reported
    // as truncated.
    const std::size_t len = in.write(mBuffer, kMaxBytes);
    if (len == 0) {
        return false;
    }

    // The schedule's directory usually exists already - the bridge created it when
    // it pushed - but a user who toggles the setting before the first sync must
    // not be the one who finds out that it does not.
    fs.mkdir(kUiSettingsDir);

    // Write to a temporary sibling, flush it to the medium, then rename it over the
    // live file. Rename is the commit point: a power cut before it leaves the previous
    // file whole (and at worst a stray .tmp, which the next save truncates), where
    // opening the live file with override and writing once could leave it empty or
    // half a line. The parser still tolerates a short last line as a second line of
    // defence for files written by older versions.
    constexpr const char* kTmpSuffix = ".tmp";
    char tmpPath[SDK::Interface::IFileSystem::skMaxPathLen];
    const int tmpLen = std::snprintf(tmpPath, sizeof tmpPath, "%s%s",
                                     kUiSettingsPath, kTmpSuffix);
    if (tmpLen <= 0 || static_cast<std::size_t>(tmpLen) >= sizeof tmpPath) {
        return false;
    }

    auto file = fs.file(tmpPath);
    if (!file || !file->open(true, true)) {
        return false;
    }

    std::size_t wrote = 0;
    bool ok = true;
    while (ok && wrote < len) {
        std::size_t n = 0;
        if (!file->write(mBuffer + wrote, len - wrote, n) || n == 0) {
            ok = false;
            break;
        }
        wrote += n;
    }
    // Flush BEFORE close: close only releases the handle, and on a real file system the
    // bytes may still be in a cache when the rename lands.
    if (ok && (wrote != len || !file->flush())) {
        ok = false;
    }
    if (!file->close()) {
        ok = false;
    }
    if (!ok) {
        fs.remove(tmpPath);
        return false;
    }

    if (!fs.rename(tmpPath, kUiSettingsPath)) {
        fs.remove(tmpPath);  // leave no half-written candidate behind
        return false;
    }
    return true;
}

}  // namespace fahrplan
