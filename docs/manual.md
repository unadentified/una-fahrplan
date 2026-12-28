# 40C3 Fahrplan — how the app works

<details>
<summary>Contents</summary>

- [The four buttons](#the-four-buttons)
- [1. Home](#1-home)
- [2. The list](#2-the-list)
- [3. A talk](#3-a-talk)
- [4. The filter](#4-the-filter)
- [5. Your own selection](#5-your-own-selection)
- [6. About](#6-about)
- [If something looks wrong](#if-something-looks-wrong)
- [See also](#see-also)

</details>

The whole programme of the 40th Chaos Communication Congress, on your wrist, without a
phone: 204 talks, 5 rooms, 7 tracks, 4 days. Everything is baked into the app; it never
needs a connection.

## The four buttons

The case has four buttons: `UP` and `DOWN` on the left, upper and lower; `SELECT` and `BACK` on
the right. Most screens print what their buttons do in the strip at the foot, in that
button's own colour, so the hints are the manual while you learn. The talk screen keeps one
word in that band — `DOWN text` — and gives the line to the track when a long title needs
the space.

Two rules hold everywhere: **BACK goes back**, and **SELECT is the act** — open, pick, save.

**Holding `DOWN`** for half a second steps the day, the same as `DOWN` does on Home before the
congress opens. It works on the talk and in the filter, where a tap would otherwise scroll. While
the app is open it also owns that button: the watch's music shortcut comes back when you leave.

## 1. Home

What you see: the talk that is on now, or the next one, in large letters. Above it a pill
saying `SAVED` when the talk is one of yours (or `NOW` while it is running), and the room
it is in. Below it a bar for how far the talk has run, and how long until it starts.

In the whole programme the headline is the talk that is on now, or the next one if none is.
A congress is rarely that tidy: when several talks run at once the headline walks through
them by itself, changing every ten seconds, so every current talk gets its turn. Once the
congress has started, `DOWN` moves the headline on to the next running talk at once, without
waiting for the ten seconds. Saving a later talk never moves it, and the pill only says
whether the headline is one of yours. With `Saved only` switched on in the filter, the
headline only considers your saved talks, narrowed by the same day and track filters: the
saved talk running now if there is
one, otherwise the next saved talk ahead. It does not walk between several saved talks
running at once — that set is your own selection. With no saved talk on now or ahead it says so
honestly — `Nothing saved yet` with `0 saved` (or the active track, when one is set),
`2 saved, none here` with the active filter, `3 saved, gone` when those talks have left the
programme, or `Nothing more saved` when they have all finished.

- `UP` — **filter** (tracks, days, the `Saved only` switch and `Hide past`)
- `DOWN` — **next day** before the congress opens, **next event** once it has started. The
  strip under the countdown says which while the press will do something: `DOWN day` until
  the congress opens, `DOWN next` after. When it would do nothing (no programme, a gap, only
  one talk running, or after the congress) the strip shows no DOWN line and its arc is dark.
  Before it opens, the button steps the day filter,
  all → D1 → D2 … → all; a day filter is shown in front of the countdown, e.g.
  `D1 - in 14 days`, and with no day filter the line is just the countdown. Once the
  congress has started the day filter stays where it is and the button moves the headline to
  the next talk running now — the same file order the ten-second walk uses, wrapped round —
  and the walk carries on from there. It stays inside the active room, track and day filters,
  and with `Saved only` on it steps between your saved talks that are running now (that set
  does not walk by itself). With no talk running, or only one, the press changes nothing: a
  gap already shows the next talk ahead. After the congress has ended it does nothing either.
- `SELECT` — **the whole programme**, as a list. The saved set is opened from the filter instead
  (§5); this button does not carry the switch
- `BACK` — leave the app

## 2. The list

One talk at a time, two to a page, by title, with its start time under it. The line at the top
states what you are looking at — the track, or `SAVED` when the saved set is on, the day if
one is set, then the start time of the row the cursor is on:
`All tracks 11:35`, `All D3 00:25`, `SAVED All 11:35`, or `SAVED D3 11:35`. `All` is short
for `All tracks` whenever a day or the saved set already narrows the list: the full words
beside the time do not fit, and the fitter used to drop the time instead.

Talks that have already ended are hidden by default — `Hide past` is ON unless you switch it
off in the filter (§4). A talk that is still running stays in the list, so the day ahead is
what is left to walk. If everything in view has ended the list says `All talks past` — or
`3 saved, none ahead` for the saved set — and `SELECT` opens the filter where `Hide past` can
be switched off. The saved marks are kept either way.

With the saved set on and a track chosen, the header stacks: `SAVED` (or `SAVED D1` with a day
set) and the start time stay on the first line, and the track name is written under them in
full, centred, over one or two lines — `Art, Culture and` then `Beauty`, `Ethics, Society
and` then `Politics`. The track you chose is never shortened to an ellipsis to fit beside
the clock.

- `UP` / `DOWN` — scroll; at either end of a page it turns the page. Their arcs light while
  there are talks further in that direction and go dark at the top and the bottom of the
  whole list, so the list says "this is the end" before you press to find out.
- `SELECT` — open the selected talk. Hold it for three seconds instead to save or unsave the
  talk under the cursor: a ring around the edge of the watchface fills while you hold, and at
  the full ring the save toggles. Let go sooner and the ring disappears and the talk opens as
  usual.
- `UP` + `BACK` together — jump to whatever is running right now. Only meaningful while the
  congress is on; before it starts, the list stays where it is.
- `BACK` — back to Home

## 3. A talk

At the top, a pill saying `SAVED` or `NOT SAVED`, and the day and time the talk starts.
Then the full title, and under it, on one line, the length and the room (`40 min - inspect`).
The bottom row says `DOWN text`, which is the only act on this screen the arcs cannot name;
a title long enough to take the whole band puts the room there instead.

Long titles are set in a smaller face so they fit; only a title that is still too tall for
the glass starts to scroll slowly up and down by itself.

`DOWN` opens the talk's own text — what it is about, in the organisers' words, as plain text
(the feed's Markdown is stripped when the programme is baked). It takes the title's place, and
the header shrinks to the page count (`3/6`) so the abstract gets six lines a page, each as
wide as the round glass allows at that row. Lines break between words and after an existing
hyphen; only a single word wider than the whole line is split, and a page never ends with one
orphan line. The day and time stay on the title page. `UP` goes
back a page and, from the first page, back to the title; `BACK` leaves for the list. The text
is compiled into the app (deflated, one record per talk), so it is there with no connection
and no waiting.

Speaker credits are not shown. The Detail message has four bytes for them — the pool is 216
and the title took 144 — so the service can only send a placeholder, and the separate
Speakers screen could therefore only ever say "No speakers listed". They return when a
companion message carries them.

- `SELECT` — save / unsave this talk (the `SAVED` pill appears at once)
- `UP` — a page back in the text, or back to the title
- `DOWN` — the talk's text, or a page on
- `BACK` — back to the list, from any page

## 4. The filter

One wheel, top to bottom: the **saved switch** (`Saved only`, ON or OFF), the **Hide past
switch** (ON or OFF), the **day** — `Day: all`, or `Day 1` … `Day 4` — then `All tracks`, the
seven tracks, `Clear saved`, and `About` last.
The switch sits first because it is a mode, not a filter: it decides *which* talks the list
walks, while everything under it narrows *which part of the programme*. Switch it on and the
same day and track rows narrow your saved talks — pick `Ethics` and the list shows only the
talks you saved in it.

`Hide past` is ON by default: the list leaves out talks that have already ended, so it starts
with what is on now and ahead. Switch it off to see the whole day, including talks that have
finished. It applies to the saved set too: with both switches on, the list is your saved talks
that are still running or ahead; the ones that ended stay saved and come back when `Hide past`
is switched off (or when the day filter is cleared).

The day sits at the top and cycles in place: `SELECT` on it walks all → D1 → D2 … → all and
leaves you there, so you can narrow by track in the same visit. It used to be a block of rows
below the tracks, which on a filter wheel that shows two rows at a time meant nobody ever found it.

The caption above the wheel names what is in force (`FILTER All tracks`, `FILTER Ethics, Soc
D2`). It is a caption, not a row: it does not move when you scroll.

- `UP` / `DOWN` — scroll
- `DOWN` held — next day, without leaving the filter
- `SELECT` — pick. A **day** cycles and stays put. A track takes you straight to the list,
  filtered.
- `SELECT` on **Saved only** or **Hide past** flips that switch and stays here, so a day and a
  track can be set in the same visit. The caption above says which mode is in force:
  `FILTER …` or `SAVED …`.
- `SELECT` on **About** opens it; `BACK` returns to the filter.

## 5. Your own selection

Saving a talk is your own curation, separate from the programme: the switch at the top of the
filter puts both the list and Home's headline on the talks you marked, and the caption then
says `SAVED …`.

A talk is saved either from its own screen (`SELECT`, which flips the `SAVED` / `NOT SAVED`
pill) or straight from the list: press and hold `SELECT` on a row for three seconds. A ring
around the edge of the watchface fills as you hold; at three seconds the save toggles — a
second hold un-saves — and the row shows its state. Let go before three seconds and the ring
vanishes and the talk opens as a normal tap.

The switch lives on the filter, so the filter is where the saved set is opened: with `Saved only`
ON, `SELECT` on `All tracks` — or on one track — takes you to the list of your talks, headed
`SAVED All` (or `SAVED D3` with a day set; pick a track as well and the header stacks the
track name underneath, as section 2 describes). `BACK` out of the filter leaves the switch as it
was, but `SELECT` on Home always opens the whole programme; it does not carry the switch.

Saved composes with the day and the track: the filters answer *which part of the programme*,
saved answers *which talks*, and together they answer *which of my talks*. The same holds on
Home: with the switch on, its headline picks only your saved talks under the active day and
track filters. The one trap is an empty list — a saved talk on D2 under a `Day 3` filter is not
shown — so when nothing matches the list says `3 saved, none here` with the filter under it,
and `SELECT` clears that filter. Home says the same thing (`3 saved, none here` with the
active filter under it) instead of claiming nothing is saved. The count says your talks exist;
the filter says why they are not on screen.

A save can also outlive its talk. When a revised programme no longer contains a talk you
marked — cancelled, or re-issued under a new identity — the mark is kept, because it comes
back if the talk does. The list then says `1 saved, gone` with `SELECT opens filter` under
it, not `Nothing saved yet`: those saves exist but there is no row to draw, and `SELECT`
takes you to the screen whose `Clear saved (N)` row is where they can be forgotten.

The filter wheel's last row but one is `Clear saved (3)`: it says how many you have, and
`SELECT` on it asks once (`Clear all? again`) before the second `SELECT` forgets them. Any
other button disarms it, so a stray press cannot do it. It is the only destructive act in
the app, and it is not undoable.

## 6. About

Two pages. Page 1 says what the app is, and where the programme data comes from (`Data:
c3voc/pretalx`). Page 2 is a QR code to the Gesellschaft für Freiheitsrechte, which defends
fundamental rights in court; it is the maintainer's choice rather than the congress's, and the
watch makes no request to draw it — the link opens only if you scan it. `UP` turns the page, and
`BACK` returns to the filter. It is one row away: `About` is the last row of the filter wheel,
and `SELECT` on it opens this screen directly.

## If something looks wrong

- **A talk is missing** — check the day filter on Home (shown in front of the countdown when
  one is set), and the caption in the filter. Both narrow the list.
- **The list is empty** — you are probably on your saved set (the header says `SAVED …`) with
  nothing marked in it. Switch `Saved only` off to get back to the programme.
- **The list says `1 saved, gone`** — the talk you marked is no longer in the programme on the
  watch. The save is kept in case it returns; `Clear saved (N)` in the filter forgets it.
- **A title starts scrolling** — it is longer than the glass can show at once; it walks up,
  rests, and comes back.

## See also

- [README](../README.md) — what the app is, and how to build and test it
- [DEVICE.md](../DEVICE.md) — the screen the layouts are designed against
