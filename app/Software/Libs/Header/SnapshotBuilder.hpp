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
void buildListPage(const Schedule& s,
                   uint8_t roomFilter,
                   uint8_t trackFilter,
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
                 uint8_t roomFilter,
                 uint8_t trackFilter,
                 uint16_t index,
                 uint32_t rev,
                 fahrplan::Message::Detail& out);

}  // namespace fahrplan
