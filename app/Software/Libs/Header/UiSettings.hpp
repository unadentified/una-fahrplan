// The app's own preferences: the handful of choices that belong to the user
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
//
// WHY SAVES ARE KEYED ON THE GUID. A talk's position in the schedule is not its
// identity: the feed is revised, and a talk that is dropped or moved shifts every
// later position, so an index-keyed mark would silently come to point at a DIFFERENT
// talk. The Fahrplan feed's guid is a UUID v5 that is unique per logical talk, so the
// save is keyed on it, and on nothing else. A talk with no identity cannot be saved:
// there is no second, fuzzy keying. A guid whose talk is not in the current programme
// is kept (the dropped-talk case), and the screens show it as gone and clearable.
//
// See app/SAVED-TALKS.md.

#pragma once

#include <cstddef>
#include <cstdint>

#include "Guid.hpp"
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

    /// Hide talks that have already ended from the list. ON by default: the list is for
    /// walking the day ahead, and an ended talk is normally behind the wearer. Turning it
    /// off brings the whole programme back, which is the point of making it a preference.
    bool hidePast() const { return mHidePast; }
    void setHidePast(bool on) { mHidePast = on; }

    /// --- The talks the user marked to walk the day with ("my day"), by GUID ---
    ///
    /// A GUID identifies a talk ACROSS programme revisions, which its position never
    /// did. The set is a fixed array of the raw 16-byte guids, one line per guid in the
    /// file: durable, shift-proof, and human-readable.
    ///
    /// A guid whose talk is NOT in the current programme is KEPT, not rejected. That is
    /// the dropped-talk case: the talk was cancelled in a revision, and keeping its guid
    /// is what makes the mark reappear if the talk does. UiSettings stores identities it
    /// was given and never asks whether the programme still contains them - it has no
    /// schedule to ask.
    ///
    /// kMaxTalks is the cap, so a full programme is never refused. A talk with no
    /// identity cannot be saved: setSaved ignores a null guid rather than writing a
    /// placeholder, so "I have no identity" never becomes a stored, matchable value.
    static constexpr int kMaxSaved = kMaxTalks;

    /// Is @p guid in the user's saved set? A null guid is never saved.
    bool isSaved(const Guid& guid) const;

    /// Add @p guid to the set (@p on) or remove it (@p off). Idempotent in both
    /// directions: adding one already present, or removing one absent, changes nothing.
    /// A null guid is ignored.
    void setSaved(const Guid& guid, bool on);

    /// How many talks are marked. Walked, not counted on the fly from a bitmask: there
    /// is no bitmask now, and a running count is what the "my day" header reads.
    int savedCount() const { return mSavedCount; }

    /// Forget every saved talk. The user asks for this on the filter screen and
    /// confirms it there; nothing here is undoable, which is why the screen asks twice.
    void clearSaved() { mSavedCount = 0; }

    /// Reads `key=value` lines and bare 32-hex guid lines. Unknown keys and unknown
    /// values are IGNORED, not rejected: a file written by a newer version of the app
    /// must not stop an older one from starting, and neither must a half-written line.
    /// What is not understood simply leaves the default in place.
    ///
    /// A parse REPLACES the saved set: the store parses over a live object, and a merge
    /// would bring back a talk the user had unsaved and restarted over.
    void parse(const char* text, std::size_t len);

    /// Writes every setting as `key=value\n`, then every saved guid as one 32-hex line.
    /// Returns the number of bytes written, so a caller can tell a complete write from a
    /// truncated one; never writes past @p cap.
    std::size_t write(char* out, std::size_t cap) const;

    /// The file's keys. Named here so a typo is a compile error rather than a setting
    /// that silently never applies.
    static constexpr const char* kKeyMascots = "mascots";
    static constexpr const char* kKeyHidePast = "hide_past";

    /// One guid line is 32 hex characters plus the newline.
    static constexpr std::size_t kGuidLineBytes = kGuidText + 1;

    /// The largest the file can be: the mascots line, every guid line at the cap, and a
    /// little slack. Constant, so the store's read and write buffers are constants too
    /// and nothing depends on how many talks a user saved.
    static constexpr std::size_t kMaxFileBytes =
        static_cast<std::size_t>(kMaxTalks) * kGuidLineBytes + 32;

private:
    /// Appends @p guid if it is not already present and there is room. Deduplicates, so a
    /// file that names the same talk twice (or a double write) cannot inflate the count.
    void addGuid(const Guid& guid);

    /// The bare-guid path of the parser. Trims the line, rejects anything that is not a
    /// whole guid, and never accepts the null guid as a stored value.
    void parseGuidLine(const char* line, std::size_t len);

    bool mMascots = true;
    bool mHidePast = true;
    Guid mSaved[kMaxSaved];
    int  mSavedCount = 0;
};

}  // namespace fahrplan
