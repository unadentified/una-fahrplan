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
//
// WHY TWO KINDS OF SAVED KEY. A talk's position in the schedule is not its identity:
// the feed is revised, and a talk that is dropped or moved shifts every later position,
// so an index-keyed mark would silently come to point at a DIFFERENT talk. Where the
// source gives an identity, the save is keyed on it (the Fahrplan feed's guid, a UUID v5
// that is unique per logical talk). Where it does not - Halfnarp has none, and its id and
// the feed's `code` are not unique - the save is keyed on the NORMALISED TITLE instead
// (SavedTitle), because a title at least survives a revision even if it is fuzzy. The
// two sets are kept separate on purpose: a guid is 16 exact bytes and a title is a fuzzy
// string, and conflating them would let a title match stand in for an identity.
//
// See app/SAVED-TALKS.md.

#pragma once

#include <cstddef>
#include <cstdint>

#include "Guid.hpp"
#include "Limits.hpp"
#include "SavedTitle.hpp"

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

    /// --- The talks the wearer marked to walk the day with ("my day"), by GUID ---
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

    /// Is @p guid in the wearer's saved set? A null guid is never saved.
    bool isSaved(const Guid& guid) const;

    /// Add @p guid to the set (@p on) or remove it (@p off). Idempotent in both
    /// directions: adding one already present, or removing one absent, changes nothing.
    /// A null guid is ignored.
    void setSaved(const Guid& guid, bool on);

    /// How many talks are marked. Walked, not counted on the fly from a bitmask: there
    /// is no bitmask now, and a running count is what the "my day" header reads.
    int savedCount() const { return mSavedCount; }

    /// --- The talks saved from a source with no identity (Halfnarp), by TITLE ---
    ///
    /// Keyed on the talk's normalised title (SavedTitle): Halfnarp gives no guid, and its
    /// `event_id` and the feed's `code` are not unique, so neither can be the key. Each
    /// entry keeps the normalised key (to match) AND the raw title (to display, and to
    /// re-derive the key if the fold ever changes). kMaxTalks is the cap.
    static constexpr int kMaxSavedTitles = kMaxTalks;
    static constexpr const char* kKeyTitle = "title";

    /// One title-keyed save.
    struct TitleSave {
        char key[kTitleKeyMax + 1] {};     // normalised, the matching key
        char title[kTitleMax + 1] {};      // raw, for display
    };

    /// Is a talk with this title (matched by its normalised key) in the set?
    bool isSavedByTitle(const char* title) const;

    /// Add (@p on) or remove (@p off) a title save. A title that normalises to nothing
    /// is ignored: it would match every other title-less talk.
    void setSavedByTitle(const char* title, bool on);

    int savedTitleCount() const { return mSavedTitleCount; }
    const TitleSave& titleSave(int i) const { return mSavedTitles[i]; }

    /// Drops every title-keyed save. Called once a migration has carried them to guids.
    void clearTitleSaves() { mSavedTitleCount = 0; }

    /// Forget every saved talk, guid-keyed and title-keyed alike. The wearer asks for this
    /// on the filter screen and confirms it there; nothing here is undoable, which is why
    /// the screen asks twice.
    void clearSaved() { mSavedCount = 0; mSavedTitleCount = 0; }

    /// The saved test a TALK gets: by guid when the talk has one, by normalised title
    /// otherwise. This is the single place the two keyings are decided, so the list, the
    /// detail and a save cannot disagree about whether a row is marked.
    bool isSavedTalk(const Guid& guid, const char* title) const;

    /// Reads `key=value` lines, bare 32-hex guid lines, and `title=<raw>` lines. Unknown
    /// keys and unknown values are IGNORED, not rejected: a file written by a newer
    /// version of the app must not stop an older one from starting, and neither must a
    /// half-written line. What is not understood simply leaves the default in place.
    ///
    /// A parse REPLACES the saved set: the store parses over a live object, and a merge
    /// would bring back a talk the wearer had unsaved and restarted over.
    void parse(const char* text, std::size_t len);

    /// Writes every setting as `key=value\n`, then every saved guid as one 32-hex line,
    /// then every title save as `title=<raw>\n`. Returns the number of bytes written, so
    /// a caller can tell a complete write from a truncated one; never writes past @p cap.
    std::size_t write(char* out, std::size_t cap) const;

    /// The file's keys. Named here so a typo is a compile error rather than a setting
    /// that silently never applies.
    static constexpr const char* kKeyMascots = "mascots";

    /// One guid line is 32 hex characters plus the newline.
    static constexpr std::size_t kGuidLineBytes = kGuidText + 1;

    /// One title line is "title=" plus the raw title plus the newline.
    static constexpr std::size_t kTitleLineBytes =
        sizeof("title=") - 1 + static_cast<std::size_t>(kTitleMax) + 1;

    /// The largest the file can be: the mascots line, every guid line at the cap, every
    /// title line at the cap, and a little slack. Constant, so the store's read and write
    /// buffers are constants too and nothing depends on how many talks a wearer saved.
    ///
    /// NOTE this grew when the title set was added (from ~13 KB to ~42 KB at the caps):
    /// the store's buffer is a member, so a build that skips the change still links but a
    /// short buffer would silently truncate the file.
    static constexpr std::size_t kMaxFileBytes =
        static_cast<std::size_t>(kMaxTalks) * kGuidLineBytes
        + static_cast<std::size_t>(kMaxSavedTitles) * kTitleLineBytes + 32;

private:
    /// Appends @p guid if it is not already present and there is room. Deduplicates, so a
    /// file that names the same talk twice (or a double write) cannot inflate the count.
    void addGuid(const Guid& guid);

    /// Normalises @p title and appends it if not already present and there is room. A
    /// title that normalises to nothing is ignored.
    void addTitleSave(const char* title);

    /// The bare-guid path of the parser. Trims the line, rejects anything that is not a
    /// whole guid, and never accepts the null guid as a stored value.
    void parseGuidLine(const char* line, std::size_t len);

    bool mMascots = true;
    Guid mSaved[kMaxSaved];
    int  mSavedCount = 0;
    TitleSave mSavedTitles[kMaxSavedTitles];
    int mSavedTitleCount = 0;
};

}  // namespace fahrplan
