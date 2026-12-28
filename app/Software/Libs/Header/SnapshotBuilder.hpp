// Turns a loaded Schedule into the messages the GUI renders.
//
// Deliberately pure: `nowEpoch` is a parameter, not a clock read, and nothing here
// touches the filesystem or the kernel. That means "an hour into the keynote", "in the
// gap between talks", "three days after the conference" are all host tests, not states
// you have to wait for or fake.

#pragma once

#include <cstdint>

#include "Messages.hpp"
#include "Schedule.hpp"
#include "UiSettings.hpp"

namespace fahrplan {

// Fills `out` with everything the main screen draws.
//
// `inputTruncated` and `stale` are passed through rather than recomputed here: they
// describe how the schedule was obtained, which is the store's business, not the
// snapshot's.
//
// `ui` and `mode` choose the SET the hero (current/next) is drawn from. In all-talks mode
// the hero is the next upcoming talk, saved or not; with `mode == kListModeSaved` only the
// talks `ui` holds are eligible, under the same room/track/day filters. `dayTalkCount`
// counts that set (ignoring the clock) and `listMode` reports the mode back, so Home can
// word its empty states from the snapshot itself. `ui` may be null only in all-talks mode;
// a saved-mode call without a set has no hero rather than the whole programme.
//
// `walkOffset` is Home's manual skip: the phase the parallel-talk walk starts from (see
// computeNowNext). It changes which running talk is `current` and nothing else; 0 is the
// untouched automatic walk.
/// The day axis of the programme view: kAllDays, or 1..N. Set by the service when the
/// user picks a day; every builder in SnapshotBuilder honours it.
void setDayFilter(uint8_t day);
uint8_t dayFilter();

void buildSnapshot(const Schedule& s,
                   int64_t nowEpoch,
                   uint8_t roomFilter,
                   bool inputTruncated,
                   bool stale,
                   uint32_t rev,
                   fahrplan::Message::Snapshot& out,
                   uint8_t trackFilter = fahrplan::Message::kAllTracks,
                   uint8_t dayFilter = fahrplan::Message::kAllDays,
                   const UiSettings* ui = nullptr,
                   uint8_t mode = fahrplan::Message::kListModeAll,
                   int walkOffset = 0);

// Fills one page of the list screen. `first` indexes the FILTERED sequence (so page 2
// starts after skipping the talks the filter excludes), which is what the GUI's scroll
// position actually refers to.
//
// `mode` (kListModeAll / kListModeSaved) decides WHAT the filtered sequence is: the
// whole programme, or only the talks `ui` has saved. Both the page's numbering and its
// total come from that one sequence, so a page can never mix the two sets - the user
// would be scrolling through a list whose length changed under them.
// Hide past is a preference, and the builders take the same `nowEpoch` the snapshot took
// so the page, its numbering and the detail screen all agree about which talks are ended.
// The clock parameter sits last with a zero default for the host tests that predate the
// preference (at epoch 0 no real talk has ended, so those callers keep the old sequence).
void buildListPage(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t first,
                   uint32_t rev,
                   fahrplan::Message::ListPage& out,
                   int64_t nowEpoch = 0);

// Fills `out` with ONE talk in full, by its index in the FILTERED sequence - the same
// numbering buildListPage pages over, so the GUI can ask about the row it is showing.
//
// Returns false when the index is past the last match, in which case `out` holds an
// empty description rather than a stale one: a detail screen showing the WRONG talk
// would be worse than one showing none.
bool buildDetail(const Schedule& s,
                 const UiSettings& ui,
                 uint8_t roomFilter,
                 uint8_t trackFilter,
                 uint8_t mode,
                 uint16_t index,
                 uint32_t rev,
                 fahrplan::Message::Detail& out,
                 int64_t nowEpoch = 0);

/// The talk's own index in the schedule file, for the filtered index the GUI works in.
///
/// Two numberings exist and confusing them is silent. buildDetail indexes the FILTERED
/// sequence (that is what a list row is), while the file - and so ScheduleStore's scan for
/// the speaker records - is keyed by the talk's position in the FILE. This is the
/// translation, and it shares passesFilter with the builders rather than restating the rule:
/// a second copy of "does this talk pass the filter" is exactly how the list and the detail
/// would come to disagree about which talk index 3 is.
///
/// Returns false past the end of the filtered sequence, in which case `*outGlobal` is -1.
bool resolveTalkIndex(const Schedule& s,
                      uint8_t roomFilter,
                      uint8_t trackFilter,
                      uint16_t index,
                      int* outGlobal);

// The same, but addressed by the talk's index in the SCHEDULE rather than by its place
// in the list. This is how the service answers a SetSaved: the user saved or unsaved
// the talk they were looking at, the saved set has changed, and the list numbering may
// have moved underneath them - so the answer is addressed in the numbering that does not
// move, and says where the talk now sits (`out.index`, or kNotInSequence when unsaving
// took it out of the current view).
//
// NOTE: this and resolveTalkIndex above arrived from two branches and overlap in what they
// know - both translate between the file's numbering and a filtered one. They are kept
// because each is called by the feature that added it and both delegate to passesFilter, so
// there is one copy of the filter rule. Collapsing them into one function is worth doing,
// and is the kind of change that wants its own commit and the tests re-run rather than a
// silent rewrite inside a merge.
//
// Fills an empty description and returns false when there is no such talk.
bool buildDetailAt(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t talkIdx,
                   uint32_t rev,
                   fahrplan::Message::Detail& out,
                   int64_t nowEpoch = 0);

// The talk at a position in the filtered sequence, or -1 past its end. The one place the
// sequence is walked, so the list, the detail and a save cannot disagree about which talk
// a position names.
int talkIndexAt(const Schedule& s,
                const UiSettings& ui,
                uint8_t roomFilter,
                uint8_t trackFilter,
                uint8_t mode,
                uint16_t filteredIndex,
                int64_t nowEpoch = 0);

// The inverse: where a talk sits in the filtered sequence, or -1 when the current view
// does not contain it at all. Without this, "the talk the user just unsaved" has no
// position, and a screen would be told a position that belongs to a different talk.
int filteredIndexOf(const Schedule& s,
                    const UiSettings& ui,
                    uint8_t roomFilter,
                    uint8_t trackFilter,
                    uint8_t mode,
                    int talkIdx,
                    int64_t nowEpoch = 0);

}  // namespace fahrplan
