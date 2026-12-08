#include "UiSettingsStore.hpp"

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
    // Big enough for the whole file: the mascots line, the saved bitmask's 100 hex
    // characters, and the newlines. `write` reports a short write rather than
    // overflowing, so this is a ceiling and not an assumption - but it has to be the
    // real ceiling, or every save would be reported as truncated.
    char text[192];
    const std::size_t len = in.write(text, sizeof text);
    if (len == 0) {
        return false;
    }

    // The schedule's directory usually exists already - the bridge created it when
    // it pushed - but a wearer who toggles the setting before the first sync must
    // not be the one who finds out that it does not.
    fs.mkdir(kUiSettingsDir);

    auto file = fs.file(kUiSettingsPath);
    if (!file || !file->open(true, true)) {
        return false;
    }

    std::size_t wrote = 0;
    const bool ok = file->write(text, len, wrote);
    file->close();

    return ok && wrote == len;
}

}  // namespace fahrplan
