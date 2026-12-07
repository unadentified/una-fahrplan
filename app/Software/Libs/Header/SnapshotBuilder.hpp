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
void buildSnapshot(const Schedule& s,
                   int64_t nowEpoch,
                   uint8_t roomFilter,
                   bool inputTruncated,
                   bool stale,
                   uint32_t rev,
                   fahrplan::Message::Snapshot& out,
                   uint8_t trackFilter = fahrplan::Message::kAllTracks);

// Fills one page of the list screen. `first` indexes the FILTERED sequence (so page 2
// starts after skipping the talks the filter excludes), which is what the GUI's scroll
// position actually refers to.
//
// `mode` (kListModeAll / kListModeSaved) decides WHAT the filtered sequence is: the
// whole programme, or only the talks `ui` has saved. Both the page's numbering and its
// total come from that one sequence, so a page can never mix the two sets - the wearer
// would be scrolling through a list whose length changed under them.
void buildListPage(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t first,
                   uint32_t rev,
                   fahrplan::Message::ListPage& out);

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
                 fahrplan::Message::Detail& out);

// The same, but addressed by the talk's index in the SCHEDULE rather than by its place
// in the list. This is how the service answers a SetSaved: the wearer saved or unsaved
// the talk they were looking at, the saved set has changed, and the list numbering may
// have moved underneath them - so the answer is addressed in the numbering that does not
// move, and says where the talk now sits (`out.index`, or kNotInSequence when unsaving
// took it out of the current view).
//
// Fills an empty description and returns false when there is no such talk.
bool buildDetailAt(const Schedule& s,
                   const UiSettings& ui,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
                   uint8_t mode,
                   uint16_t talkIdx,
                   uint32_t rev,
                   fahrplan::Message::Detail& out);

// The talk at a position in the filtered sequence, or -1 past its end. The one place the
// sequence is walked, so the list, the detail and a save cannot disagree about which talk
// a position names.
int talkIndexAt(const Schedule& s,
                const UiSettings& ui,
                uint8_t roomFilter,
                uint8_t trackFilter,
                uint8_t mode,
                uint16_t filteredIndex);

// The inverse: where a talk sits in the filtered sequence, or -1 when the current view
// does not contain it at all. Without this, "the talk the wearer just unsaved" has no
// position, and a screen would be told a position that belongs to a different talk.
int filteredIndexOf(const Schedule& s,
                    const UiSettings& ui,
                    uint8_t roomFilter,
                    uint8_t trackFilter,
                    uint8_t mode,
                    int talkIdx);

}  // namespace fahrplan
