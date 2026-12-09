// The key a Halfnarp save is stored under: the talk's title, NORMALISED.
//
// WHY A TITLE AND NOT AN IDENTITY
// -------------------------------
// A saved talk is keyed on something that must name the same talk again after the
// programme is re-published. The Fahrplan feed offers a `guid` (a UUID v5) that is
// unique per logical talk, and the app keys saves on that when the feed is the source.
// Halfnarp offers no such thing: its `event_XXXXXX` id is not the feed's `code` (there is
// no 40C3 feed to compare), and the feed's `code` is demonstrably NOT unique - measured
// against the published 38C3 feed, 340 talks share 331 codes, with four reused across
// slots. So no code or id here can be an identity, and inventing one would let two talks
// share a key and silently merge their saves.
//
// So a Halfnarp save is keyed on the talk's TITLE, normalised so that spelling noise
// does not break a match: case, diacritics, punctuation and runs of whitespace all
// collapse. It is FUZZY - two different talks can share a title, or one talk's title can
// be reworded between revisions - which is exactly why the guide back to real guids is
// OFFERED to the wearer rather than applied silently (see SavedMigration).
//
// Deliberately pure and SDK-free: this is the arithmetic that decides whether two titles
// are "the same talk", and it is exhaustively host-testable.

#pragma once

#include <cstddef>

namespace fahrplan {

/// The longest normalised key we keep. A title is bounded to kTitleMax on the wire and
/// normalisation never grows one, so this is a safe ceiling.
constexpr int kTitleKeyMax = 64;

/// Normalise `title` into `out` (`cap` includes the room for the NUL). Returns the
/// number of characters written, excluding the NUL.
///
/// The fold, in order:
///   - ASCII letters are lower-cased (casefold for this domain).
///   - A small UTF-8 table strips diacritics to their base letter ("Cafe" == "Café"),
///     with the German letters transliterated the way the bridge already does when it
///     folds a title for the wire (ä -> ae, ö -> oe, ü -> ue, ß -> ss), so a title that
///     reached the app raw keys the same as one the bridge folded.
///   - Any other character - punctuation, symbols, whitespace - becomes a single space.
///   - Runs of spaces collapse to one, and leading/trailing spaces are trimmed.
///
/// An all-separator title (or an empty one) yields the empty key, which matches nothing.
int normaliseTitle(const char* title, char* out, int cap);

/// Compare two normalised keys (both already through normaliseTitle) for equality. An
/// empty key never matches anything, including another empty key: a talk with no usable
/// title must not collide with every other such talk.
bool titleKeysEqual(const char* a, const char* b);

}  // namespace fahrplan
