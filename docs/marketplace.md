# 40C3 Fahrplan — marketplace listing

## Name

40C3 Fahrplan

## Tagline (60 characters max)

The 40C3 programme on your wrist, without the phone.

## Short description

The whole 40C3 programme on your watch: browse by track and day, read a talk in full, and keep
your own list of what you refuse to miss. Works offline — the programme is in the app.

## Long description

The congress programme is 204 talks across four days, seven tracks and five rooms, and the
printed plan does not survive a day in a backpack. This app puts the whole thing on the watch.

**Browse it your way.** The list shows two talks at a time with their start times, and the
filter narrows by track, by day, or both. The caption at the top always says which filter is
in force, so you never have to remember what you set three screens ago.

**Read a talk in full.** The detail screen shows the whole title — never truncated — with the
length, the room and the track. Long titles drop to a smaller face rather than being cut, and
only a title that is still too tall scrolls slowly.

**Keep your own list.** Save a talk with one button and the switch at the top of the filter
shows only your talks. That list composes with the filters: pick a track and you see the talks
you saved in it, and when a filter hides them all the list says how many you have saved
(`3 saved, none here`) instead of pretending you saved nothing. One press on that line clears
the filter. When the list has served its purpose, `Clear saved` forgets the lot — it asks
once before it does.

**Made for the watch, not shrunk onto it.** Four buttons, one wheel, no touch targets to miss.
Every screen names its buttons, and the arcs around the edge show what each one does. While
the app is open it takes over the lower-left button for its day shortcut; the watch's music
control comes back when you leave.

**Offline.** The programme is compiled into the app, so it works in a hall with no signal and
there is nothing to download or side-load.

## Screenshots

| Path | What it shows |
|---|---|
| [`screens/home.png`](screens/home.png) | what is on now, and how long until the next one |
| [`screens/list.png`](screens/list.png) | the programme, with start times |
| [`screens/talk.png`](screens/talk.png) | one talk in full |
| [`screens/summary.png`](screens/summary.png) | a talk's text, paged |
| [`screens/filter.png`](screens/filter.png) | saved switch, day and track in one wheel |
| [`screens/about.png`](screens/about.png) | what the app is, and where the data comes from |

## Category

Events / Reference

## What it does not do

- No live updates: the programme is whatever the app was built with.
- No phone companion: the app is self-contained.
- No notifications for saved talks.

## Buttons, in one place

The case prints `UP` and `DOWN` on the left, `SELECT` and `BACK` on the right. Each screen
also prints these beside the button they refer to.

| Button | Home | List | Talk | Filter |
| --- | --- | --- | --- | --- |
| UP | filter | scroll | speakers | scroll |
| DOWN | next day | scroll | text or page on; next day (hold) | scroll / next day (hold) |
| SELECT | whole programme | open | save / unsave | pick |
| BACK | leave | back | back | back |

## See also

- [README.md](../README.md) — what the app is, and how to install it
- [manual.md](manual.md) — the user manual
- [DEVICE.md](../DEVICE.md) — the screen the UI is designed against
