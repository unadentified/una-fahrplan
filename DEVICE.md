# Device: UNA Watch

The constraints the UI is designed against. Kept here as a versioned file so a design
review can be grounded in them rather than in generic advice — the app-design pipeline
calls this out as a rule, because "review the design" with no device context produces
advice that does not apply.

## Display

| Property | Value | Consequence for design |
|---|---|---|
| Size | 240 × 240 px | Every layout decision is in pixels, not points |
| Shape | **Round, Ø216 circle** | The corners of a 240×240 box are *outside* the glass. Content near a corner is invisible. |
| Colour | **ABGR2222 — 2 bits per channel** | **4 levels per channel, 64 colours total.** Levels are 0x00, 0x40, 0x80, 0xC0. Anything else is rounded, so 8-bit colours cannot be reproduced. |
| No antialiasing budget | — | Text is crisp; small type degrades fast. |
| Pool | ~78 KB LVGL object pool | Widgets are the scarce resource, not flash. |

### Working out what fits in a circle

At vertical offset `dy` from the centre, the glass spans `2 * sqrt(108² - dy²)` px.
Some values worth not re-deriving:

| `dy` | usable width | from x = |
|---|---|---|
| 0 | 216 | 12 |
| 40 | 200 | 20 |
| 60 | 180 | 30 |
| 80 | 145 | 47 |
| 100 | 81 | 79 |

So a full-width element belongs near the middle, and anything at the top or bottom must
be inset hard. `scripts/designcheck.py` measures this rather than trusting the table.

## Input

Four buttons, **no touch**: L1, L2, R1, R2. Each reports a click; press/release codes
also arrive and must not be acted on (they would double-fire). A simultaneous
**L1R2 chord** is available.

**The simulator cannot send a chord.** `LvglHost` maps keys to individual buttons and
never emits the chord code. Any interaction reachable *only* by chord is therefore
unverifiable in the simulator — prefer a single button for anything that must be tested,
and treat a chord as a power-user extra.

## Type

The panel is 240 px wide and the circle leaves ~205 px of text at the middle, so the
number of characters that fit is decided by pixels, not by a character cap:

| Face | Size | Fits (~205 px) |
|---|---|---|
| Jersey 10 | 40 | ~9 characters |
| Hack | 16 | ~25 characters |

Titles are the recurring problem: a congress talk title is far longer than a row can
hold, which is why the list truncates by design and a detail screen shows the whole one.

## Colour

The 40C3 palette, quantised — see `gui/include/gui/Palette.hpp` for the mapping and
which of the guide's colours collapse into each other on this panel.

## Open

- No audio hardware on the sim host (KVM), so anything audible is unverifiable locally.
- Battery, wrist-detect and the sensor layer are simulated; their timing is not real.
