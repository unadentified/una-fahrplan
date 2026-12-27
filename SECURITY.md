# Security policy

## Security model

**The app itself.** At run time the watch app has no network stack, no external file input and
no secrets. It reads the programme compiled into its own binary, its own settings file
(`fahrplan/ui.txt`, where it keeps the saved set and the mascot toggle) and four buttons; the
only data it emits is the screen. An attacker with physical access to a watch in Developer mode has already
won: that mode is a full remote control (button presses, app installs, logs), which is why the
install notes say to turn it on only while flashing a build and to keep untrusted devices off
the port.

**Build time is the boundary that matters.** The programme is fetched over HTTPS from two public
feeds (`fahrplan.events.ccc.de`, `halfnarp.events.ccc.de`) and parsed by the bridge. That JSON is
untrusted input: it is parsed into the wire format and baked into C, never evaluated, never
passed through a shell, and the test fixtures are copies of the real feed so parser changes are
exercised against the thing that actually arrives. A truncated or unparseable feed must not yield
a schedule that looks complete — the app reports `PARTIAL SCHEDULE` or `OLD SCHEDULE` instead.

**Releases.** `.github/workflows/release.yml` builds from the tagged commit and publishes
exactly what the suites passed on. The build, walkthrough and release jobs hold no long-lived
secrets, only the job's `GITHUB_TOKEN`; the optional `publish` job runs only when the
repository variable `UNASTORE_PUBLISH` is `true` and reads the developer account's
`UNASTORE_EMAIL` and `UNASTORE_PASSWORD` from repository secrets into its environment (never
the command line and never printed). The `.uapp` in a release is the artefact the gate built,
not a rebuild.

**Dependencies.** The bridge and the scripts import the Python standard library, plus Pillow
and `qrcode` in the support-QR generator and pyelftools in the arm build; the SDK's
`una_watch.py` install tool needs `pyserial`. The C side is the UNA SDK and LVGL, pinned by the SDK. CI installs the two
Python packages as ranges but then checks every installed version is at least five days old
(`scripts/check-dep-age.py --min-age-days 5`), which closes the window in which a broken or
compromised upload does its damage.

## Supported versions

The latest app release only; previous releases are not patched.

The Python code follows the interpreters that still receive security fixes. As of December 2026
that is 3.11 to 3.15 — 3.11 in security-only mode until October 2027, 3.12 until October 2028,
3.13 until October 2029, 3.14 until October 2030, 3.15 until October 2031. Python 3.10 reached
end of life in October 2026 and is not supported. CI runs 3.13; the suites also pass on 3.14.

## Signed tags

Releases are tagged with an OpenPGP signature. Both public keys live in the repository, so a
reader can verify a tag without trusting GitHub's badge:

```bash
gpg --import .github/keys/unadentified-signing.asc .github/keys/hermes-signing.asc
git verify-tag v1.1.51
```

Tags through v1.1.50 were signed with the release key,
`B378 883A 69E5 1AAD 9CA4 2259 CC34 1A1E 949F EBB6`
(`.github/keys/unadentified-signing.asc`); v1.1.51 and the tags the release script makes are
signed with the machine key below. A good signature from either key means the tag was made
with that key and names the commit that was released.

Commits are signed with the machine's own identity
(`hermes <hermes@unadentified.art>`), whose public half is
`.github/keys/hermes-signing.asc` and whose fingerprint is
`77A2 6124 857D C82F 3155 43B0 42B5 20C3 6B0A 35A0`. Both keys are registered on the account, so
GitHub verifies both without being trusted for it:

```bash
git verify-commit HEAD
```

A signature says which key made a commit, not who read the change before it landed, and not that
the signer is the person whose name the identity borrows. The review is this project's own
process; the signature is the part a third party can check.

## What the repository enforces

- Secret scanning and push protection for provider patterns; non-provider patterns and
  validity checks are currently disabled in the repository settings.
- Dependabot alerts and security updates; `dependabot.yml` keeps the pinned actions current.
- Private vulnerability reporting, through the advisory form above.
- A ruleset on `main`: no deletion, no force push, linear history, and every commit signed.
- A ruleset on `v*` tags: no deletion, no update. A published release tag cannot be moved, so the
  commit a release names stays the commit that was released.
- Every commit and every release tag carries a signature that GitHub verifies, because both keys
  are registered on the account. The tags stay verifiable without GitHub, from the keys in this
  repository; the commits are GitHub's word unless you import the machine key and run
  `git verify-commit`.
- A release build names its inputs: the SDK is pinned by commit, the programme feed's bytes are
  hashed before they are compiled in, and that hash is written onto the release. The feed is the
  one input that does not live in this repository, so it is the one a reader cannot otherwise
  check.
- Workflow permissions are read-only by default; only the release job asks for `contents: write`.
- Every action is pinned by commit SHA, and the build containers are pinned to versioned tags
  (`python:3.13-slim`, `xanderhendriks/stm32cubeide:16.0`), not to digests.

## Reporting a vulnerability

Report it privately through [GitHub Security Advisories][advisory] on this repository. Do not
open a public issue for a suspected vulnerability.

[advisory]: https://github.com/unadentified/una-fahrplan/security/advisories/new

Include the version or commit, the affected screen or script, and the steps to reproduce.
Expect a best-effort response; there is no fixed response time.
