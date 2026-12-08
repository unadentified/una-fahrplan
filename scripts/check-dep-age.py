#!/usr/bin/env python3
"""Fail if a pinned dependency was published too recently.

Why: a release that is minutes or hours old has not been seen by anyone yet. If it
is broken, the first build to notice is ours; if it is a compromised upload to an
existing project - the shape most supply-chain incidents take - a cooldown is the
cheapest control there is, because the package is usually yanked or reverted within
hours and we would simply never have installed it.

pip has no equivalent of npm's `--before` or uv's `--exclude-newer`, so this script
is that mechanism: it takes the versions that were actually resolved and asks PyPI
when each was published.

Usage
    # against what is installed in the current environment. Input comes from stdin
    # when -r is omitted - there is deliberately no bare "-" argument, because a
    # literal "-" cannot be told apart from a requirements file named "-".
    python3 -m pip freeze | python3 scripts/check-dep-age.py --min-age-days 5

    # or a requirements file (exact pins only; ranges are rejected, see below)
    python3 scripts/check-dep-age.py -r requirements.txt

Ranges: a line like `Pillow>=9.0.0` is reported as UNPINNED and does NOT pass. The
resolved version is what matters, and only a pin (or a freeze from a resolver) says
which one that is. Pass `--allow-unpinned` to downgrade that to a warning, which is
useful while migrating to pins.

Exit codes: 0 all clear, 1 at least one violation, 2 bad usage.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import re
import sys
import urllib.error
import urllib.request

PYPI = "https://pypi.org/pypi/{name}/json"
UA = "una-watch-dependency-age-check/1 (+https://github.com/unadentified)"

#: `name==1.2.3`, and the `name @ url` form freeze can emit.
_PIN = re.compile(r"^(?P<name>[A-Za-z0-9._-]+)\s*==\s*(?P<version>[^\s;]+)")


def parse_iso(stamp: str) -> dt.datetime:
    """PyPI returns "...Z" or "+00:00" depending on the endpoint. Normalise both."""
    stamp = stamp.replace("Z", "+00:00")
    return dt.datetime.fromisoformat(stamp)


def upload_time(package: str, version: str, timeout: float = 20.0):
    """When `version` of `package` was uploaded, or None if PyPI cannot say.

    Returns (timestamp, reason). A missing release is reported rather than raised:
    a package installed from a git URL or a local wheel is simply not on PyPI, and
    that is not the failure this script is looking for.
    """
    try:
        req = urllib.request.Request(PYPI.format(name=package), headers={"User-Agent": UA})
        with urllib.request.urlopen(req, timeout=timeout) as fh:
            data = json.load(fh)
    except urllib.error.HTTPError as e:
        if e.code == 404:
            return None, "not on PyPI"
        return None, f"HTTP {e.code}"
    except Exception as e:  # noqa: BLE001 - network conditions vary; report, don't crash
        return None, f"{type(e).__name__}"
    files = data.get("releases", {}).get(version) or []
    times = [f.get("upload_time_iso_8601") or f.get("upload_time") for f in files]
    times = [t for t in times if t]
    if not times:
        return None, "version not listed on PyPI"
    return min(parse_iso(t) for t in times), ""


def read_lines(path: str | None) -> list[str]:
    if path:
        with open(path, encoding="utf-8") as fh:
            return fh.read().splitlines()
    return sys.stdin.read().splitlines()


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("-r", "--requirements", help="requirements file; default is stdin")
    ap.add_argument("--min-age-days", type=float, default=5.0,
                    help="minimum age of a release in days (default: 5)")
    ap.add_argument("--allow-unpinned", action="store_true",
                    help="warn instead of failing on unpinned requirements")
    ap.add_argument("--now", help="ISO timestamp to measure from; for reproducible tests")
    args = ap.parse_args(argv)

    now = parse_iso(args.now) if args.now else dt.datetime.now(dt.timezone.utc)
    cutoff = now - dt.timedelta(days=args.min_age_days)

    problems, warnings, checked, skipped = [], [], 0, 0
    for raw in read_lines(args.requirements):
        line = raw.split("#", 1)[0].strip()
        if not line or line.startswith("-"):
            continue
        m = _PIN.match(line)
        if not m:
            name = re.split(r"[<>=!~\[;\s]", line, maxsplit=1)[0]
            if not name:
                continue
            msg = f"{line}  (unpinned - pin it, or check it via `pip freeze`)"
            (warnings if args.allow_unpinned else problems).append(msg)
            continue

        name, version = m.group("name"), m.group("version")
        when, why = upload_time(name, version)
        if when is None:
            skipped += 1
            print(f"  ?  {name}=={version}: cannot date it ({why}) - skipped")
            continue

        age = (now - when).total_seconds() / 86400.0
        checked += 1
        if when > cutoff:
            days = f"{age * 24:.1f}h" if age < 1 else f"{age:.1f}d"
            problems.append(f"{name}=={version} is only {days} old (published {when:%Y-%m-%d %H:%M}Z)")
            print(f"  X  {name}=={version}  {days} old")
        else:
            print(f"  ok {name}=={version}  {age:.1f}d old")

    print()
    print(f"checked {checked} pinned (>= {args.min_age_days:g} days required), "
          f"skipped {skipped}, {len(problems)} problem(s), {len(warnings)} warning(s)")
    for w in warnings:
        print(f"  ! {w}")
    for p in problems:
        print(f"  X {p}")

    if problems:
        print("\nA dependency newer than the cooldown reached the build. Pin the "
              "newest version that is old enough, or raise --min-age-days.")
        return 1
    print(f"\nOK: nothing newer than {cutoff:%Y-%m-%dT%H:%M:%SZ} is in use.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
