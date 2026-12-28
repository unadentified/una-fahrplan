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

**Browse it your way.** The list shows one talk at a time, two to a page, with its start time,
and the filter narrows by track, by day, or both. Talks that have ended are hidden by default;
`Hide past` is ON in the filter until you switch it off to see the whole day. When several
talks run at once, Home's headline walks through the current ones by itself — unless you are
in your saved set, where the talk you chose stays put. With the saved set on, the top caption
keeps the mode and day beside the time and wraps a track name too long for one line underneath
rather than cutting it, so you never have to remember what you set three screens ago.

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
| [`screens/filter.png`](screens/filter.png) | saved and Hide past switches, day and track in one wheel |
| [`screens/about.png`](screens/about.png) | what the app is, and where the data comes from |

## Category

Events / Reference

## What it does not do

- No live updates: the programme is whatever the app was built with.
- No phone companion: the app is self-contained.
- No notifications for saved talks.

## Buttons, in one place

The case prints `UP` and `DOWN` on the left, `SELECT` and `BACK` on the right. Most screens
print these beside the button they refer to; List leaves it to the lit arcs and the row text,
and Boot has a single act and prints nothing for it.

| Button | Home | List | Talk | Filter |
| --- | --- | --- | --- | --- |
| UP | filter | scroll | previous page of text | scroll |
| DOWN | next day; next event once the congress is on | scroll | text or page on; next day (hold) | scroll / next day (hold) |
| SELECT | whole programme | open | save / unsave | pick |
| BACK | leave | back | back | back |

## Publishing a new version

Three steps, of which the last is a person's.

| Step | Who does it |
| --- | --- |
| Build, package, attach the zip to a GitHub release | `.github/workflows/release.yml`, on a `v*` tag |
| Upload the zip to the portal, request its release | the same workflow's `publish` job, if it is switched on |
| Approve the release | an administrator at apps.unawatch.com; there is no API for it |

### Switching the upload on

Off by default. Two repository settings turn it on, and the `publish` job does nothing until
both exist:

- secrets `UNASTORE_EMAIL` and `UNASTORE_PASSWORD` — the developer account's, because the portal
  issues no API key and no app-scoped token;
- variable `UNASTORE_PUBLISH` set to `true`.

With them in place, a `v*` tag builds, releases on GitHub, uploads `scripts/publish-store.py`'s
package to the portal and requests the release. Without them the zip sits on the GitHub release
and nothing is uploaded, which is the default state.

### What the script talks to

| Request | Purpose |
| --- | --- |
| `POST /developer/auth/login` | email and password in, access token out |
| `POST /developer/app/390AAE237CD87A65/upload` | multipart: the zip as `file`, a description as `description` |
| `PUT /developer/app/390AAE237CD87A65/versions/<id>/release` | asks for the release |
| `…/release/approve` | **not called**: this is the administrator's act |

`390AAE237CD87A65` is this app's portal id; it is also `APP_ID` in
`app/Software/Apps/FahrplanLVGL-CMake/CMakeLists.txt`. The upload and release routes are the ones
the portal's own client calls; the host and the login route were confirmed without an account
(a wrong password answers 401), and the first real run confirms the rest.

### Running it by hand

```bash
UNASTORE_EMAIL=… UNASTORE_PASSWORD=… python3 scripts/publish-store.py dist/*.zip --release
```

`--dry-run` prints what it would send and sends nothing. The password comes from the environment
and never from an argument, so it does not appear in the process list; the script does not print
it, and it is used for nothing but the login.

Exit codes, in the order a failure can happen: `2` credentials missing (nothing attempted),
`3` login rejected, `4` upload refused or answered without a version id, `5` uploaded but the
release request was refused. On `5` the version exists in the portal and can be released there by
hand; re-running the script would upload a second copy.

## See also

- [README.md](../README.md) — what the app is, and how to install it
- [manual.md](manual.md) — the user manual
- [DEVICE.md](../DEVICE.md) — the screen the UI is designed against
