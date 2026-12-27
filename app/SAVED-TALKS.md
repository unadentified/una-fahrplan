# Saved talks: the identity, the file, and the lookup

The user marks talks to walk the day with. This is how that set is stored, why it is stored
this way, and which alternatives were rejected getting here — the reasons are the point of
this note.

## The requirement

A bookmark must survive talks being **added, removed or reordered** in a later programme
revision. 40C3 publishes its feed once and revises it; a talk can be cancelled, moved, or
re-coded between revisions, and the watch re-bakes from the feed.

## What was wrong with the first design

A bitmask over the programme's talk **indices**, one bit per talk, 50 bytes. Compact, fixed
width, no identity type needed.

But a programme position is not an identity. Drop one talk and every later talk moves up a
slot, so the user's marks silently come to point at **different talks**. No error, nothing
visible to notice, no way to tell afterwards. The design was compact and *wrong*, and wrong
in the quiet direction.

## The identity

The feed carries three: a deprecated integer `id`, a `code` matching `^[A-Z0-9]+$`, and a
`guid`. The guid wins.

- **`code` is unsuitable** despite being shorter: the pattern sets no length bound, and the
  parser truncates to `kCodeMax` (12). Two long codes sharing a prefix would silently become
  one talk. Verified against the real 38C3 feed: codes are 6 characters (`HQCCYH`) — but
  "usually 6" is not a guarantee, and a truncation rule is a merge waiting to happen.
- **`guid` is a UUID v5** — SHA-1 over a namespace and the talk's name, so it is *derived*,
  not generated. Re-publishing a programme reproduces the same guids. A v4 would be stable
  only because it was generated once; a v5 is stable because the talk is the talk.

Stored as **16 raw bytes**, not 36 characters of text: text spends 8 bits per character to
carry 4, and the dashes carry nothing.

**Truncating a guid was considered and rejected on arithmetic.** A 4-character prefix
collides in **4.7%** of programmes at 400 talks (3 characters: 82%). Packing base-36 — 3
characters to 2 bytes, since the alphabet is exactly 36 — was the clever alternative, and it
is exact, but the guid makes the whole question moot: fixed width means nothing to truncate.

## What shipped

Simpler than what was designed below it, and the reason is worth keeping: the design that
follows assumed a lookup in the hot path of every list row, on a Cortex-M4 with no branch
predictor. Measured against the real thing, that is not where the time goes — a page is two
rows, the LVGL redraw costs orders of magnitude more than 400 16-byte compares, and
`isSaved` runs once per row, not once per frame.

```text
FILE   one 32-hex guid per line,  ~13 KB at 400    durable, shift-proof, human-readable
RAM    Guid mSaved[kMaxSaved] + count              exact, no collision arithmetic
```

`kMaxSaved` is `kMaxTalks` (400), so a full programme is never refused; the committed
programme has 204 talks, so a wearer cannot reach the cap. A guid in the file that is **not**
in the programme is kept, not treated as corruption: that is the dropped-talk case, and
keeping it is what makes the mark recoverable if the talk comes back. The saved list reports
that state as `N saved, gone`, and the filter's `Clear saved` row clears it.

### The design that was considered, and not built

Kept because the arithmetic is the argument, not because it shipped: a file of guids, sorted
by guid at startup, each `Talk` stamped with its `sortedIndex`, and a 50-byte bitset in RAM
so the per-row question is a bit test. It is exact and it is 128× smaller than a guid array.
It also needs `sortedIndex` on every `Talk`, a runtime sort, and a bitset kept in step with
the array — three moving parts to save a scan that costs nothing at two rows a page.

## Pitfalls, and what to do about them

- **Flash sector erase blocks 50-100 ms.** Rewriting the file on every toggle would hitch the
  UI. Buffer the write and defer it to idle.
- **Power loss mid-write corrupts the file.** A CRC32 line costs one line and turns "corrupt
  settings" into "no bookmarks, logged". The current header's claim — that a cut mid-write
  costs at worst the previous value — was true of a *fixed-width* file and stops being true
  now.
- **No `std::sort` in a C++17 constexpr context.** Sort at runtime; 400 items is nothing.
- **Binary search mispredicts on a Cortex-M4** (no branch predictor): ~9 flushes per lookup.
  Caching `sortedIndex` on the talk removes the search from the hot path entirely.
- **No STL in this layer.** `std::bitset` would work but does not match the surrounding
  style; `uint8_t[kMaxTalks/8]` does the same job.

## Build-time check

`embed-schedule.py` should assert that **every talk has a guid and that they are unique**. A
duplicate in the feed would silently merge two saved talks — the exact failure this design
exists to prevent — and it costs a sort at build time, where it is caught before shipping
rather than inferred later from a user's odd-looking list.

## The file format is a compatibility surface

The store has been in a released app since the 1.1.3x builds, so a user's file now exists on
a watch. Adding a line type is free; changing what an existing line means is not, and would
need a migration that reads the old meaning before it writes the new one.

## The saved list, and clearing it

The saved set answers *which talks*; the day and track filters answer *which part of the
programme*. They compose: `saved` narrows the list to the saved talks, and a track or day on
top narrows it again. That is the behaviour the user asked for, and it has one trap worth
naming — a saved talk on D2 under a `Day 3` filter is not on screen, and a bare "nothing here"
would read as "you saved nothing".

So the empty state carries the count taken **before** the filter (`ListPage::savedTotal`,
`Snapshot::savedCount`): `3 saved, none here`, with the filter named under it, and one press
clears the filter. The count is the honest part; the filter is the explanation.

Clearing is the one destructive act in the app, and it is deliberately awkward:

- the filter wheel's last row but one reads `Clear saved (N)` — the count says how much it
  would forget, so a user can check it against what they think they saved;
- the first `SELECT` only arms it (`Clear all? again`);
- any `UP`/`DOWN`/`BACK` disarms it, and only the second `SELECT` sends `ClearSaved`;
- the service clears the saved set (`UiSettings::clearSaved`) and pushes a fresh snapshot, so
  every screen that shows a saved mark redraws from one source.

Two implementation notes that the code alone does not make obvious: `onShow` runs again on
pushes the user did not cause, so resetting the arm there wipes the confirmation between the
two presses; and the framework delivers a RELEASE event as well as a press, so "any key other
than SELECT disarms" would disarm on the release of the very press that armed it. The disarm
names its keys.

## Where the pieces live

```text
Guid.hpp / Guid.cpp            the identity type, 16 bytes, parsing and formatting
Schedule.hpp / Schedule.cpp    Talk.guid, Talk.hasGuid; GUID <i> <guid>
UiSettings                     the saved set (guid-keyed), isSaved, clearSaved
bridge/wire.py                 emits one GUID record per talk (none at all for Halfnarp)
bridge/halfnarp.py             reads Halfnarp; gives each talk NO guid
Service / Message::ClearSaved  clears the set, persists, pushes a snapshot
FilterScreen                   the Clear saved (N) row, its arming, and its count
ListScreen                     the empty state's count, the gone state, and the press that clears the filter
```

## See also

- [README.md](../README.md#how-a-save-is-keyed) — the user-facing summary of a save
- [ARCHITECTURE.md](ARCHITECTURE.md) — the service, the snapshot builder and the message protocol
- [DATA-SOURCE.md](../DATA-SOURCE.md) — the feed whose `guid` keys a save
