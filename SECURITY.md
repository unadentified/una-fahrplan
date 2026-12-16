# Security policy

## Supported versions

The latest release only. Previous releases are not patched.

## Reporting a vulnerability

Report it privately through [GitHub Security Advisories][advisory] on this repository. Do not
open a public issue for a suspected vulnerability.

[advisory]: https://github.com/unadentified/una-fahrplan/security/advisories/new

Include the version or commit, the affected screen or script, and the steps to reproduce.
Expect a best-effort response; there is no fixed response time.

## What the app does at run time

The app has no network stack at run time. The programme is compiled into the binary, and the
watch reads its own copy with nothing to download or sideload. The network-facing code is the
build-time bake and bridge in this repository, which read public feeds.
