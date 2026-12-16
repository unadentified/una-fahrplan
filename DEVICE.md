# Device: UNA Watch

The constraints the UI is designed against, kept in the repository so that a design review is
grounded in measurements rather than in generic advice: "review the design" with no device
context produces advice that does not apply.

## Display

| Property | Value | Consequence for design |
|---|---|---|
| Size | 240 × 240 px | Every layout decision is in pixels, not points |
| Shape | **Round. Glass Ø238; the app lays out inside a Ø216 content circle** | The bezel overlaps the display by 1 px per side, so the glass is Ø238, not Ø240 (`Utilities/Simulator/Skins/make_skins.py`: `HOLE_ON_SCREEN = 238`, "a touch under 240"). The app's own layouts sit inside Ø216 — the platform's *rim* convention, not its glass: the kernel's home screen draws its two rings at r ≈ 108.66 (`Docs/writing-a-clockface.md`). Corners stay out of bounds; type stays inside the content circle. |
| Colour | **ABGR2222 — 2 bits per channel** | **4 levels per channel, 64 colours total.** Levels are 0x00, 0x40, 0x80, 0xC0. Anything else is rounded, so 8-bit colours cannot be reproduced. |
| No antialiasing budget | — | Text is crisp; small type degrades fast. |
| Pool | ~78 KB LVGL object pool | Widgets are the scarce resource, not flash. |

### Working out what fits in a circle

At vertical offset `dy` from the centre, a circle of radius `r` spans `2 * sqrt(r² - dy²)`
px. Two circles matter, and they are not the same one:

- **the glass, r = 119 (Ø238)** — what the watch actually shows. Ink out here is under
  the bezel, and that is a defect.
- **the content circle, r = 108 (Ø216)** — where the app's own layouts sit, following the
  platform's rim rings. Its 11 px of margin inside the glass is deliberate headroom, not
  a bezel: it is the same circle the platform's own faces draw their rims on.

| `dy` | glass (Ø238) | from x = | content circle (Ø216) | from x = |
|---|---|---|---|---|
| 0 | 238 | 1 | 216 | 12 |
| 40 | 224 | 8 | 200 | 20 |
| 60 | 205 | 17 | 180 | 30 |
| 80 | 176 | 32 | 145 | 47 |
| 100 | 129 | 55 | 81 | 79 |

So a full-width element belongs near the middle, and anything at the top or bottom must
be inset hard. [`scripts/designcheck.py`](scripts/designcheck.py) measures this rather than
trusting the table: it fails nothing inside the glass, and reports ink between the two
circles as the platform's rim band rather than as content sliding under the bezel.

### Where these numbers come from

Kept as citations so a review can check them rather than trust them:

- **Glass Ø238** — the SDK's own simulator: `Libs/Header/SDK/Simulator/WatchHAL.hpp`
  (`kGlassRadius = 119.0f`, "the screen hole's radius (238 px across)"), and
  `Utilities/Simulator/Skins/make_skins.py` (`HOLE_ON_SCREEN = 238`).
- **Rim rings at r ≈ 108.66** — `Docs/Examples/ClockfacePeak-Architecture.md` and
  `Docs/writing-a-clockface.md` ("two rim rings of radius ~108 fit in 3600, which is what
  the kernel's home screen declares").
- **The platform's receding level is `0x404040`** (`SDK::GUI::Color::GRAY_DARK`, `#555555`
  as a render scales it) — used by the platform's own widgets for exactly the job this app
  uses it for: `TimerRing`'s track, `Battery`'s empty segments, `Title`'s rule and
  `ScrollIndicator` (`Libs/Source/GUI/LVGL/*.cpp`). A surface drawn in it matches the watch; the 3:1 non-text floor is a
  WCAG rule the platform itself does not follow for these. Brightening it to `0x808080`
  (the next level up, 7.4:1) is one line if that is ever preferred.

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

The 40C3 palette, quantised — see
[`gui/include/gui/Palette.hpp`](app/Software/Apps/LVGL-GUI/gui/include/gui/Palette.hpp) for
the mapping and which of the guide's colours collapse into each other on this panel.

## Open

- No audio hardware on the sim host (KVM), so anything audible is unverifiable locally.
- Battery, wrist-detect and the sensor layer are simulated; their timing is not real.

## See also

- [README.md](README.md) — the app and the screens drawn against this device
- [app/ARCHITECTURE.md](app/ARCHITECTURE.md) — the layers that turn these limits into layout
- [docs/manual.md](docs/manual.md) — the user manual
