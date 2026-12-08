# Saved talks: the identity, the file, and the lookup

The wearer marks talks to walk the day with. This is how that set is stored, why it is stored
this way, and what was rejected getting here. It changed twice in one session, and both
reversals were for good reasons — so the reasons are the point of this note.

## The requirement

A bookmark must survive talks being **added, removed or reordered** in a later programme
revision. 40C3 publishes its feed once and revises it; a talk can be cancelled, moved, or
re-coded between revisions, and the watch re-bakes from the feed.

## What was wrong with the first design

A bitmask over the programme's talk **indices**, one bit per talk, 50 bytes. Compact, fixed
width, no identity type needed.

But a programme position is not an identity. Drop one talk and every later talk moves up a
slot, so the wearer's marks silently come to point at **different talks**. No error, nothing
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

## The design

Durability and lookup speed are separated, which is the part that changed last:

```
FILE   one 32-hex guid per line,  ~13 KB at 400    durable, shift-proof, human-readable
RAM    uint8_t bits[kMaxTalks/8],  50 BYTES        O(1) per row
```

At startup, sort the programme by guid, stamp each `Talk` with its `sortedIndex`, then parse
the file: for each guid, binary-search the sorted mapping and set a bit. The list screen's
per-row question — "is this row bookmarked?" — becomes **a bit test**, not a scan.

A guid in the file that is **not in the programme is kept, not treated as corruption.** That
is the dropped-talk case, and keeping it is what makes the mark recoverable if the talk comes
back. Nothing dangles, because no bit is set for it.

Memory: 50 bytes of RAM, not the 6.4 KB a guid array would need — a 128x saving that keeps
the compactness the original bitmask had, with the correctness it never had.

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
rather than inferred later from a wearer's odd-looking list.

## Migration

None needed: nothing has shipped with saved talks in it. That window closes the moment the
store version ships, and the cost of getting this wrong is a wearer losing their marks with
no way to tell why.

## Where the pieces live

```
Guid.hpp / Guid.cpp            the identity type, 16 bytes, parsing and formatting
Schedule.hpp / Schedule.cpp    Talk.guid, Talk.hasGuid, Talk.sortedIndex; GUID <i> <guid> records
bridge/wire.py                 emits one GUID record per talk
UiSettings (or a SavedTalks)   the file, the bitset, and the guid-to-index resolution
```
