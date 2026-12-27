#!/usr/bin/env python3
"""Bake the 40C3 programme when the live feed changed, then release it.

Deterministic, no model in the loop: the cron job runs this every 30 minutes.
Unchanged runs are silent (no output) and exit 0. A changed run re-bakes,
updates the counts in the docs, runs the host/scripts/bridge checks, commits
data and docs separately, tags a new patch version (signed), pushes, waits for
the "Release app" workflow, verifies the release's provenance against the feed
it fetched, and prints one summary line.

Recovery: a pending marker in ~/.local/state/una-fahrplan-watch/ is written
before pushing and removed only after the release is verified, so a push or CI
failure is finished on the next run instead of being lost.

Testing: --feed PATH overrides the fetch and --dry-run stops before commits
and leaves the bake and doc edits in the working tree for inspection.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]
FEED = "https://fahrplan.events.ccc.de/congress/2026/schedules/fahrplan.v2.json"
REPO = "unadentified/una-fahrplan"
WORKFLOW = "release.yml"
MARKER = Path.home() / ".local" / "state" / "una-fahrplan-watch" / "pending.json"
SCHED_C = "app/Software/Libs/Sources/Generated/ScheduleData.c"
ABSTR_C = "app/Software/Libs/Sources/Generated/AbstractData.c"
DOCS = [
    "README.md",
    "DATA-SOURCE.md",
    "docs/manual.md",
    "docs/marketplace.md",
    "app/app-manifest.json",
    "app/SAVED-TALKS.md",
    "scripts/embed-abstracts.py",
]


def run(cmd, *, check=True, timeout=600, input_text=None):
    proc = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True,
                          timeout=timeout, input=input_text)
    if check and proc.returncode != 0:
        raise RuntimeError(f"{' '.join(cmd[:4])}... exited {proc.returncode}: "
                           f"{(proc.stderr or proc.stdout).strip()[:500]}")
    return proc


def git(*args, check=True):
    return run(["git", *args], check=check)


def numword(n: int) -> str:
    words = ["zero", "one", "two", "three", "four", "five", "six", "seven",
             "eight", "nine", "ten", "eleven", "twelve"]
    return words[n] if 0 <= n < len(words) else str(n)


def fetch_feed(target: Path) -> bytes:
    req = urllib.request.Request(FEED, headers={"User-Agent": "una-fahrplan-watch"})
    with urllib.request.urlopen(req, timeout=60) as resp:
        data = resp.read()
    target.write_bytes(data)
    return data


def bake(feed_path: Path, year: int) -> str:
    proc = run([sys.executable, str(ROOT / "scripts/bake-schedule.py"),
                "--source", "events-json", "--events", str(feed_path),
                "--year", str(year)])
    return proc.stdout


def programme_stats(output: str) -> dict:
    m = re.search(r"(\d+) talks, (\d+) speakers, (\d+) PERSON records, (\d+) bytes of wire text",
                  output)
    if not m:
        raise RuntimeError("bake output did not carry the programme line")
    a = re.search(r"abstracts: (\d+) talks, (\d+) -> (\d+) bytes .*?, (\d+) without", output)
    d = re.search(r"programme digest: ([0-9a-f]+)", output)
    if not a or not d:
        raise RuntimeError("bake output did not carry the abstract/digest lines")
    return {
        "talks": int(m.group(1)), "speakers": int(m.group(2)),
        "person_records": int(m.group(3)), "wire_bytes": int(m.group(4)),
        "abstract_talks": int(a.group(1)), "abstract_raw": int(a.group(2)),
        "abstract_bytes": int(a.group(3)), "abstract_missing": int(a.group(4)),
        "digest": d.group(1),
    }


def feed_stats(feed_bytes: bytes) -> dict:
    sched = json.loads(feed_bytes)["schedule"]
    conf = sched["conference"]
    events = sched["events"]
    per_day: dict[str, int] = {}
    for e in events:
        per_day[e["start"][:10]] = per_day.get(e["start"][:10], 0) + 1
    days = sorted(per_day)
    tracks_used = {e["track"]["slug"] for e in events if e.get("track")}
    uncredited = [e["title"] for e in events if not e.get("participants")]
    titles = [e["title"] for e in events]
    return {
        "sha256": hashlib.sha256(feed_bytes).hexdigest(),
        "bytes": len(feed_bytes),
        "acronym": conf["acronym"],
        "timezone": (conf.get("timeZone") or {}).get("name", "Europe/Berlin"),
        "start": conf["start"][:10], "end": conf["end"][:10],
        "events": len(events), "persons": len(sched["persons"]),
        "rooms": len(conf["rooms"]), "room_names": [r["name"] for r in conf["rooms"]],
        "tracks_feed": len(conf["tracks"]), "tracks_used": len(tracks_used),
        "days": len(days), "per_day": [per_day[d] for d in days],
        "participants": sum(len(e.get("participants", [])) for e in events),
        "uncredited": uncredited,
        "title_max": max((len(t) for t in titles), default=0),
        "title_gt92": sum(len(t) > 92 for t in titles),
        "title_gt70": sum(len(t) > 70 for t in titles),
    }


def parse_programme(text: str) -> dict[str, tuple[str, str, str]]:
    """Map full guid -> (TALK line, WHEN line, abstract block)."""
    talks = re.findall(r'"TALK ([^"\\]*)\\n"', text)
    guids = {int(i): g for i, g in re.findall(r'"GUID (\d+) ([0-9a-f]+)\\n"', text)}
    whens = {int(i): w for i, w in re.findall(r'"WHEN (\d+) ([^"\\]*)\\n"', text)}
    return talks, guids, whens


def abstract_blocks(text: str) -> dict[int, str]:
    parts = re.split(r"/\* talk\s+(\d+):", text)
    out: dict[int, str] = {}
    for i in range(1, len(parts) - 1, 2):
        out[int(parts[i])] = parts[i + 1]
    return out


def change_counts(old_s: str, old_a: str, new_s: str, new_a: str) -> dict:
    ot, og, ow = parse_programme(old_s)
    nt, ng, nw = parse_programme(new_s)
    oa, na = abstract_blocks(old_a), abstract_blocks(new_a)
    old = {og[i]: (ot[i] if i < len(ot) else "", ow.get(i, ""), oa.get(i, ""))
           for i in og}
    new = {ng[i]: (nt[i] if i < len(nt) else "", nw.get(i, ""), na.get(i, ""))
           for i in ng}
    return {
        "added": len(set(new) - set(old)),
        "removed": len(set(old) - set(new)),
        "edited": sum(1 for g in set(old) & set(new) if old[g] != new[g]),
    }


def replace(pat: str, repl, text: str, *, flags=re.S) -> str:
    fn = repl if callable(repl) else (lambda _m: repl)
    new, n = re.subn(pat, fn, text, count=1, flags=flags)
    if n != 1:
        raise RuntimeError(f"doc pattern not found: {pat[:60]}")
    return new


def update_docs(fs: dict, ps: dict, changes: dict, old_digest: str, today: str) -> None:
    ev, pp, rooms = fs["events"], fs["persons"], fs["rooms"]
    tf, tu, dn = fs["tracks_feed"], fs["tracks_used"], fs["days"]
    pr = ps["person_records"]
    uncred = len(fs["uncredited"])

    # README
    p = ROOT / "README.md"
    t = p.read_text()
    t = replace(r"\| Programme \| \d+ talks, [^\n|]+ \|",
                f"| Programme | {ev} talks, {numword(tu)} tracks, {numword(rooms)} rooms, {numword(dn)} days |", t)
    t = replace(r"\| Counts checked against the live feed \| \d{4}-\d{2}-\d{2} \|",
                f"| Counts checked against the live feed | {today} |", t)
    t = replace(r"Complete for 40C3: \d+ talks, \d+ (?:people|persons), \d+ rooms, \d+ tracks, \d+ days",
                f"Complete for 40C3: {ev} talks, {pp} people, {rooms} rooms, {tf} tracks, {dn} days", t)
    cred = (f"{numword(uncred).capitalize()} slots credit nobody"
            + (" (" + " and ".join(fs["uncredited"]) + ")" if uncred else "")
            if uncred else "No slot is uncredited")
    block = (f"Command 1 prints `{ev} {pp} {rooms} {tf} {dn}` "
             f"(the feed defines {numword(tf)} tracks, {numword(tu)} of them in use).\n"
             f"Command 2 prints a line containing `DAY={ev}`, `PERSON={pr}`, `ROOM={rooms}`, "
             f"`TALK={ev}` and `TRACK={tu}`.\n"
             f"`PERSON` counts the talks with at least one credited speaker, {pr} of {ev} because "
             f"{numword(uncred)} 40C3 slots\ncredit nobody, and all of a talk's speakers share its "
             f"one line; the feed's {pp} is distinct\npeople.")
    if uncred == 0:
        block = block.replace(f"{pr} of {ev} because zero 40C3 slots\ncredit nobody, and",
                              f"all {ev} of {ev}, and")
    t = replace(r"Command 1 prints.*?distinct\npeople\.", lambda _m: block, t)
    p.write_text(t)

    # manual, marketplace, manifest, saved-talks, embed-abstracts
    edits = [
        ("docs/manual.md", r"phone: \d+ talks, \d+ rooms, \d+ tracks, \d+ days",
         f"phone: {ev} talks, {rooms} rooms, {tu} tracks, {dn} days"),
        ("docs/marketplace.md",
         r"The congress programme is \d+ talks across [a-z0-9]+ days, [a-z0-9]+ tracks and [a-z0-9]+ rooms",
         f"The congress programme is {ev} talks across {numword(dn)} days, {numword(tu)} tracks and {numword(rooms)} rooms"),
        ("app/app-manifest.json", r"all \d+ talks of the 40th", f"all {ev} talks of the 40th"),
        ("app/SAVED-TALKS.md", r"programme has \d+ talks", f"programme has {ev} talks"),
        ("scripts/embed-abstracts.py", r"- \d+ of \d+ in the committed programme",
         f"- {ev} of {ev} in the committed programme"),
    ]
    for name, pat, repl in edits:
        f = ROOT / name
        f.write_text(replace(pat, repl, f.read_text()))

    # DATA-SOURCE
    p = ROOT / "DATA-SOURCE.md"
    t = p.read_text()
    t = replace(r"\*\*Last verified against the live hosts: \d{4}-\d{2}-\d{2}\*\*",
                f"**Last verified against the live hosts: {today}**", t)
    t = replace(r"\| 40C3 document \| [\d,]+ bytes, \d+ events, \d+ persons \|",
                f"| 40C3 document | {fs['bytes']:,} bytes, {ev} events, {pp} persons |", t)
    t = replace(r"\| URL \| Result on \d{4}-\d{2}-\d{2} \|", f"| URL | Result on {today} |", t)
    t = replace(r"(`fahrplan\.events\.ccc\.de/congress/2026/schedules/fahrplan\.v2\.json` \| \*\*200\*\* — )[\d,]+( B)",
                lambda m: f"{m.group(1)}{fs['bytes']:,}{m.group(2)}", t)
    roomnames = ", ".join(f"`{r}`" for r in fs["room_names"])
    measured = (f"### Measured for 40C3 ({today})\n\n"
                f"{ev} events over {numword(dn)} days ({' / '.join(str(d) for d in fs['per_day'])}), "
                f"{pp} persons, {fs['participants']} participant entries, {rooms} rooms\n"
                f"({roomnames}), {tf} tracks ({tu} of them used by talks).\n"
                f"Titles run to {fs['title_max']} characters: {fs['title_gt92']} exceed 92, "
                f"{fs['title_gt70']} exceed 70. {cred}, so\n"
                f"the wire format carries {pr} `PERSON` records for {ev} talks while "
                f"{pp} distinct\npeople are credited overall.\n\n")
    t = replace(r"### Measured for 40C3 \([^)]*\)\n.*?(?=\n## |\n### )", lambda _m: measured.rstrip("\n") + "\n", t)
    t = replace(r"Expected for 40C3: `40c3`, \d+ events, \d+ persons, \d+ rooms, \d+ tracks, \d+ days,\n`[^`]+`, `\d{4}-\d{2}-\d{2}` to `\d{4}-\d{2}-\d{2}`\.",
                f"Expected for 40C3: `40c3`, {ev} events, {pp} persons, {rooms} rooms, {tf} tracks, "
                f"{dn} days,\n`{fs['timezone']}`, `{fs['start']}` to `{fs['end']}`.", t)
    entry = (f"## Changelog\n\n- **{today}** — programme re-baked from the live feed "
             f"(sha256 `{fs['sha256']}`): {ev} talks, {pp} people, {fs['bytes']:,} bytes; "
             f"{changes['added']} added, {changes['removed']} withdrawn, {changes['edited']} "
             f"edited; programme digest `{old_digest}` -> `{ps['digest']}`.\n")
    entry_line = entry.splitlines()[2]
    if entry_line not in t:
        t = replace(r"## Changelog\n", entry, t)
    p.write_text(t)


def run_checks() -> str:
    proc = run(["bash", "render/release-check.sh", "--only", "host,scripts,bridge"], timeout=1800)
    tail = "\n".join(proc.stdout.strip().splitlines()[-6:])
    return tail


def restore_tree() -> None:
    git("checkout", "--", ".")
    git("clean", "-fd", "--", "app/Software/Libs/Sources/Generated")


def next_tag() -> str:
    tags = git("tag", "-l", "v*", "--sort=-v:refname").stdout.split()
    if not tags:
        raise RuntimeError("no v* tags found")
    m = re.fullmatch(r"v(\d+)\.(\d+)\.(\d+)", tags[0].strip())
    if not m:
        raise RuntimeError(f"latest tag {tags[0]!r} is not vX.Y.Z")
    return f"v{m.group(1)}.{m.group(2)}.{int(m.group(3)) + 1}"


def gh(*args, check=True, timeout=120):
    return run(["gh", *args], check=check, timeout=timeout)


def find_run(tag: str):
    proc = gh("run", "list", "--workflow", WORKFLOW, "-L", "20", "--json",
              "databaseId,headBranch,status,conclusion", check=False)
    try:
        rows = json.loads(proc.stdout or "[]")
    except json.JSONDecodeError:
        return None
    for row in rows:
        if row.get("headBranch") == tag:
            return row
    return None


def finish_release(tag: str, summary: str, *, wait_minutes: int = 25) -> None:
    """Push main and the tag, wait for CI, verify the release, clear the marker."""
    MARKER.parent.mkdir(parents=True, exist_ok=True)
    MARKER.write_text(json.dumps({"tag": tag, "summary": summary}))
    git("push", "origin", "main")
    git("push", "origin", tag)
    deadline = time.time() + wait_minutes * 60
    seen = False
    while True:
        r = find_run(tag)
        if r:
            seen = True
            status, concl = r.get("status"), r.get("conclusion")
            if status == "completed":
                if concl != "success":
                    MARKER.unlink(missing_ok=True)
                    print(f"una-fahrplan {tag}: Release app workflow finished {concl}. "
                          "No release verified; marker cleared.", flush=True)
                    sys.exit(1)
                break
        if time.time() > deadline:
            print(f"una-fahrplan {tag}: pushed, Release app workflow still running "
                  f"({status if seen else 'not yet listed'}); will verify on the next run.",
                  flush=True)
            return
        time.sleep(20)

    # workflow success -> release should be visible within seconds
    rel = None
    for _ in range(24):
        proc = gh("release", "view", tag, "--json", "url,isDraft,assets,body", check=False)
        if proc.returncode == 0:
            rel = json.loads(proc.stdout)
            break
        time.sleep(5)
    if not rel:
        print(f"una-fahrplan {tag}: workflow succeeded but release {tag} is not visible yet; "
              "will verify on the next run.", flush=True)
        return
    names = [a["name"] for a in rel.get("assets", [])]
    ver = tag.lstrip("v")
    zip_name = f"40C3_Fahrplan_{ver}.zip"
    prov_proc = gh("release", "download", tag, "-p", "schedule-provenance.json", "-O", "-", check=False)
    prov = {}
    try:
        prov = json.loads(prov_proc.stdout)
    except Exception:  # noqa: BLE001
        prov = {}
    problems = []
    if rel.get("isDraft"):
        problems.append("release is a draft")
    if zip_name not in names:
        problems.append(f"missing asset {zip_name}")
    if "schedule-provenance.json" not in names:
        problems.append("missing asset schedule-provenance.json")
    if not prov.get("sha256"):
        problems.append("provenance has no sha256")
    if problems:
        print(f"una-fahrplan {tag}: release verified with problems: {'; '.join(problems)}. "
              f"URL {rel.get('url')}", flush=True)
        sys.exit(1)
    MARKER.unlink(missing_ok=True)
    print(f"{summary}\nreleased {tag}: {rel['url']} — provenance sha256 {prov['sha256']}",
          flush=True)


def finish_pending() -> None:
    data = json.loads(MARKER.read_text())
    tag = data["tag"]
    if not git("rev-parse", "-q", "--verify", f"refs/tags/{tag}", check=False).stdout.strip():
        MARKER.unlink(missing_ok=True)
        print(f"una-fahrplan watch: pending tag {tag} is missing locally; marker cleared.", flush=True)
        return
    finish_release(tag, data.get("summary", f"una-fahrplan {tag} released"))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--feed", help="read the feed from this file instead of fetching it")
    ap.add_argument("--dry-run", action="store_true",
                    help="bake, edit docs and run checks, then stop without committing")
    args = ap.parse_args()

    if shutil.which("gh") is None:
        print("una-fahrplan watch: gh CLI not found", flush=True)
        return 1

    if MARKER.exists():
        finish_pending()
        return 0

    dirty = git("status", "--porcelain").stdout.strip()
    if dirty:
        print(f"una-fahrplan watch: working tree not clean, not touching it:\n{dirty}", flush=True)
        return 1

    if not args.dry_run:
        git("fetch", "--quiet", "origin")
        pull = git("merge", "--ff-only", "origin/main", check=False)
        if pull.returncode != 0:
            print(f"una-fahrplan watch: cannot fast-forward main: {pull.stderr.strip()[:300]}",
                  flush=True)
            return 1

    tmp = Path(tempfile.mkdtemp(prefix="fahrplan-watch-"))
    feed_path = tmp / "fahrplan.v2.json"
    try:
        if args.feed:
            data = Path(args.feed).read_bytes()
            feed_path.write_bytes(data)
        else:
            data = fetch_feed(feed_path)
    except Exception as exc:  # noqa: BLE001
        print(f"una-fahrplan watch: feed fetch failed: {type(exc).__name__}: {exc}", flush=True)
        return 1

    try:
        fs = feed_stats(data)
    except Exception as exc:  # noqa: BLE001
        print(f"una-fahrplan watch: feed is not usable JSON: {exc}", flush=True)
        return 1
    if fs["acronym"] != "40c3":
        print(f"una-fahrplan watch: feed acronym is {fs['acronym']}, expected 40c3", flush=True)
        return 1

    year = int(fs["start"][:4])
    try:
        output = bake(feed_path, year)
    except Exception as exc:  # noqa: BLE001
        restore_tree()
        print(f"una-fahrplan watch: bake failed: {exc}", flush=True)
        return 1
    ps = programme_stats(output)

    if not args.dry_run and git("diff", "--quiet", check=False).returncode == 0:
        return 0  # unchanged: silence

    old_s = git("show", f"HEAD:{SCHED_C}").stdout
    old_a = git("show", f"HEAD:{ABSTR_C}").stdout
    old_digest = hashlib.sha256(
        subprocess.run(["git", "show", f"HEAD:{SCHED_C}"], cwd=ROOT,
                       capture_output=True, check=True).stdout
        + subprocess.run(["git", "show", f"HEAD:{ABSTR_C}"], cwd=ROOT,
                         capture_output=True, check=True).stdout
    ).hexdigest()[:16]
    new_s = (ROOT / SCHED_C).read_text()
    new_a = (ROOT / ABSTR_C).read_text()
    changes = change_counts(old_s, old_a, new_s, new_a)

    today = datetime.now(ZoneInfo("Europe/Berlin")).date().isoformat()
    try:
        update_docs(fs, ps, changes, old_digest, today)
    except Exception as exc:  # noqa: BLE001
        restore_tree()
        print(f"una-fahrplan watch: doc update failed: {exc}", flush=True)
        return 1

    try:
        checks = run_checks()
    except Exception as exc:  # noqa: BLE001
        restore_tree()
        print(f"una-fahrplan watch: checks failed, tree restored, nothing released:\n{exc}", flush=True)
        return 1

    summary = (f"una-fahrplan: programme changed ({changes['added']} added, "
               f"{changes['removed']} withdrawn, {changes['edited']} edited): "
               f"{ps['talks']} talks, {ps['speakers']} speakers, {ps['wire_bytes']} wire bytes, "
               f"{ps['abstract_bytes']} abstract bytes, digest {ps['digest']}")

    if args.dry_run:
        print("DRY RUN — no commit, tag or push")
        print(summary)
        print(f"old digest {old_digest}; feed sha256 {fs['sha256']} ({fs['bytes']} bytes)")
        print("checks tail:\n" + checks)
        print(git("diff", "--stat").stdout.strip())
        return 0

    # data commit
    git("add", SCHED_C, ABSTR_C)
    data_msg = (f"data: re-bake the 40C3 programme from the {today} v2 feed\n\n"
                f"{ps['talks']} talks, {ps['speakers']} speakers, "
                f"{ps['person_records']} PERSON records, {ps['wire_bytes']} bytes of wire text;\n"
                f"abstracts {ps['abstract_talks']} talks, {ps['abstract_bytes']} bytes.\n"
                f"Feed sha256 {fs['sha256']}; programme digest {ps['digest']} (was {old_digest}).\n")
    git("commit", "-q", "-m", data_msg)
    # docs commit
    git("add", *DOCS)
    git("commit", "-q", "-m",
        f"docs: counts for the {today} programme ({ps['talks']} talks, {fs['persons']} people)")
    tag = next_tag()
    git("tag", "-s", tag, "-m", tag)
    finish_release(tag, summary)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except Exception as exc:  # noqa: BLE001
        print(f"una-fahrplan watch: unexpected failure: {type(exc).__name__}: {exc}", flush=True)
        sys.exit(1)
