# The speakers submenu — the render, and the two things it found

Frame: `90-speakers-submenu.png` (talk 0 of a four-talk fixture, two speakers),
`91-speakers-none.png` (a talk with no PERSON record), `92-speakers-cut-at-a-name.png`
(a four-speaker talk, longer than the message field),
`93-speakers-probe-title-wraps.png` (the diagnostic probe).

Driver: `90-speakers-driver.txt`. Simulator: `--headless --script ... --out ... --fs-root ...`,
`una-sim`, exit 0. `scripts/designcheck.py` PASSES on all four frames.

## What the render found, both fixed

**1. The talk line wrapped to two lines and landed on the names band.** `Draw::label`
sets a width and no height, so a label in the dot mode keeps growing: a 56-character
title drew as two 180 px lines. The deterministic check cannot see this — it measures
colour, ink extents and glass containment, and all three were fine.

The probe settled what the pixels could not: a 45-character title (`93-speakers-probe-
title-wraps.png`) drew as TWO full-width lines, not one. Fixed by clamping the talk label
to one line (18 px of `hack_italic_14`, so the ellipsis fires) and starting the names at
y=112.

**2. The name list was cut mid-name.** The store cut at the byte cap, giving
"...Raquel Renno N..." — a chopped speaker, wrapped onto a third line that held only the
dots. The cut now lands on the last `, ` that fits: "erdgeist, Matthias Marx, ...".

## Reviewer finding that was rejected

A vision review of `90-speakers-submenu.png` reported the name lines OVERLAPPING and read
a speaker ("Frank Rieger") who is not in any fixture — the reading of rendered text was
unreliable, and its own reasoning was visibly unsure. The measured row profile says the
name lines are 17 px apart with a 5 px gap and no shared rows
(`superdetail: y113-127, y130-144`). The collision it was describing was real but was
the TITLE's second line, found by the probe above, not the names.

## Bands as rendered (probe frame, r<=100 px, so the bezel arcs are excluded)

| band | y | width |
| --- | --- | --- |
| heading SPEAKERS | 42-54 | 74 px |
| rule | 72-74 | 100 px |
| the talk, one line + dots | 86-95 | 179 px |
| the names, wrapped | 113-141 | <=185 px |
