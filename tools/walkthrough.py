#!/usr/bin/env python3
"""Exhaustive simulator walkthrough: every button, every depth, measured.

Why: pressing an app by hand finds a dead day indicator or an inert long press only if someone
happens to press exactly that. This enumerates instead of hoping, and judges each step by whether
the screen CHANGED - a step that yields a pixel-identical frame is a defect nobody had to notice.

Run from the repo root, with UNA_SDK pointing at an SDK checkout:
    UNA_SDK=../una-sdk python3 tools/walkthrough.py --depth 2 --out render/walk

`--native` runs a simulator built on this host instead of the `una-sim` container - fewer
moving parts, and what CI does, because its job builds the simulator itself.

`--out` takes any directory: a relative one is under the repo root, an absolute one may be
anywhere (`--out /tmp/walk`), and it is created if missing. A directory outside the repo is
mounted into the container at /out rather than reached through /work.

Exit code 1 on any dead step or crash, so it works as a gate; 2 when it cannot run at all
(no simulator binary, no docker where it is needed, no frames) - that is not a pass either.
"""
import argparse
import hashlib
import itertools
import os
import pathlib
import shutil
import subprocess
import sys

BUTTONS = ["L1", "L2", "R1", "R2"]


def step_tokens():
    out = []
    for b in BUTTONS:
        out.append(f"click {b}")
        out.append(f"hold {b} 900")   # above the 500 ms tap cutoff so the two never overlap
    return out


def spec_for(seq, start_ms=2000, gap_ms=1500):
    lines, t = [], start_ms
    for i, step in enumerate(seq):
        lines.append(f"{t} {step}")
        # 1000 ms, not 600: the list animates its scroll, so a frame grabbed 600 ms after the key
        # can land mid-animation. Two identical runs then differ by a few pixels of scroll offset,
        # and a mid-flight frame can also hide a step that genuinely changed nothing.
        lines.append(f"{t + (1400 if step.startswith('hold') else 1000)} screenshot step{i:02d}.png")
        t += gap_ms
    lines.append(f"{t} exit")
    return "\n".join(lines) + "\n"


def container_paths(root, out_dir):
    """Where the run directory is inside the container, and any extra mount it needs.

    The container gets the repository at /work, so a run directory inside it is simply
    /work/<relative path>. `--out` may also name a directory outside the repository - a
    scratch path under /tmp, say - and then the relative form does not exist; it is
    mounted at /out instead. The alternative, resolving /work/../.. back to the host
    filesystem, lands somewhere the container does not have.
    """
    try:
        return f"/work/{out_dir.relative_to(root).as_posix()}", []
    except ValueError:
        return "/out", ["-v", f"{out_dir}:/out"]


def run_native(specs, root, out_dir, sim_dir, binary):
    """Run the simulator on this host, one sequence at a time.

    For CI, where the simulator is built in the job and SDL2 is installed there: a container
    would add an image to maintain for no isolation the runner does not already give.
    """
    specs_dir = out_dir / "specs"
    shutil.rmtree(specs_dir, ignore_errors=True)
    specs_dir.mkdir(parents=True)
    index = []
    for i, seq in enumerate(specs):
        (specs_dir / f"{i:03d}.txt").write_text(spec_for(seq))
        index.append({"id": f"{i:03d}", "seq": seq})

    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    exe = root / sim_dir / "build" / "bin" / binary
    exits = {}
    for entry in index:
        i = entry["id"]
        frames = out_dir / "frames" / i
        frames.mkdir(parents=True, exist_ok=True)
        result = subprocess.run(
            [str(exe), "--script", str(specs_dir / f"{i}.txt"), "--headless",
             "--out", str(frames)],
            cwd=str(root / sim_dir), env=env,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        exits[i] = result.returncode
    (out_dir / "exits.txt").write_text("".join(f"{k} {v}\n" for k, v in exits.items()))
    return index, exits


def run_all(specs, root, out_dir, sim_dir, binary, native=False):
    """One container for every sequence - docker start-up would otherwise dominate."""
    if native:
        return run_native(specs, root, out_dir, sim_dir, binary)
    sdk = os.environ.get("UNA_SDK")
    if not sdk:
        print("FAIL: set UNA_SDK to the SDK checkout (it is mounted read-only at /una-sdk)")
        return None, None
    out, extra_mounts = container_paths(root, out_dir)
    specs_dir = out_dir / "specs"
    shutil.rmtree(specs_dir, ignore_errors=True)
    specs_dir.mkdir(parents=True)
    index = []
    for i, seq in enumerate(specs):
        (specs_dir / f"{i:03d}.txt").write_text(spec_for(seq))
        index.append({"id": f"{i:03d}", "seq": seq})

    runner = out_dir / "run.sh"
    runner.write_text(
        "#!/bin/bash\nset -u\n"
        f"cd /work/{sim_dir}\n"          # container path, NOT the host path
        f"for f in {out}/specs/*.txt; do\n"
        "  id=$(basename \"$f\" .txt)\n"
        f"  d={out}/frames/$id\n"
        "  mkdir -p \"$d\"\n"
        f"  SDL_VIDEODRIVER=dummy build/bin/{binary} --script \"$f\" --headless --out \"$d\""
        " >/dev/null 2>&1\n"
        f"  echo \"$id $?\" >> {out}/exits.txt\n"
        "done\n"
    )
    (out_dir / "exits.txt").unlink(missing_ok=True)
    cmd = ["docker", "run", "--rm", "--user", f"{os.getuid()}:{os.getgid()}",
           "-e", "HOME=/tmp", "-v", f"{root}:/work"]
    cmd += extra_mounts
    cmd += ["-v", f"{sdk}:/una-sdk:ro", "-e", "UNA_SDK=/una-sdk",
            "-w", out, "una-sim", "bash", f"{out}/run.sh"]
    try:
        subprocess.run(cmd, check=False)
    except FileNotFoundError:
        print("FAIL: docker is not on PATH - the walkthrough runs the simulator in the "
              "'una-sim' image")
        return None, None
    exits_file = out_dir / "exits.txt"
    if not exits_file.exists():
        print("FAIL: no exits.txt - the simulator container did not start (image 'una-sim'?)")
        return None, None
    exits = {}
    for line in exits_file.read_text().split("\n"):
        if line.strip():
            i, code = line.split()
            exits[i] = int(code)
    return index, exits


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()[:12]


def analyse(index, exits, out_dir):
    rows = []
    for entry in index:
        i, seq = entry["id"], entry["seq"]
        hashes = [digest(f) for f in sorted((out_dir / "frames" / i).glob("step*.png"))]
        code = exits.get(i, -1)
        rows.append({
            "id": i, "seq": seq, "exit": code, "frames": len(hashes), "hashes": hashes,
            "dead": [n for n in range(1, len(hashes)) if hashes[n] == hashes[n - 1]],
            # Non-zero is a crash. Zero with no frames is the app leaving on purpose (R2 on
            # Home), which is an outcome to record, not a defect. But frames missing altogether
            # while later sequences produced them means the harness is broken, not the app.
            "crashed": code > 0,
            "exited": code == 0 and not hashes,
        })
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=".")
    ap.add_argument("--sim-dir", default="app/Software/Apps/LVGL-GUI/simulator")
    ap.add_argument("--binary", default=None,
                    help="simulator binary in build/bin; auto-detected when omitted")
    ap.add_argument("--depth", type=int, default=2)
    ap.add_argument("--out", default="render/walk")
    ap.add_argument("--native", action="store_true",
                    help="run the simulator on this host instead of in the una-sim container; "
                         "CI uses this, because the job builds the simulator itself")
    args = ap.parse_args()

    root = pathlib.Path(args.root).resolve()
    # --out is a directory, relative to the repo root unless it is absolute, and any path
    # is accepted: a scratch directory outside the checkout is exactly what you want when
    # the run should not land in the tree. It is created rather than assumed to exist.
    out_dir = pathlib.Path(args.out)
    if not out_dir.is_absolute():
        out_dir = root / out_dir
    out_dir = out_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    if args.binary is None:
        # The binary is named after APP_NAME, not the repo, so a hardcoded default is wrong for
        # every app but one. Auto-detect instead: a run that cannot find it exits 127 on all
        # sequences and used to report "no frames", which reads like a broken app.
        found = sorted((root / args.sim_dir / "build" / "bin").glob("*LVGLSimulator"))
        if not found:
            print("FAIL: no simulator binary in build/bin - build it first")
            return 2
        args.binary = found[0].name
    steps = step_tokens()
    specs = [list(s) for d in range(1, args.depth + 1) for s in itertools.product(steps, repeat=d)]
    print(f"{len(specs)} sequences, {len(steps)} step kinds, depth <= {args.depth}")

    index, exits = run_all(specs, root, out_dir, args.sim_dir, args.binary, native=args.native)
    if index is None:
        return 2
    if exits and all(code == 127 for code in exits.values()):
        print(f"FAIL: every sequence exited 127 - {args.binary} not found in build/bin")
        return 2
    rows = analyse(index, exits, out_dir)
    dead = [r for r in rows if r["dead"]]
    crashes = [r for r in rows if r["crashed"]]
    exited = [r for r in rows if r["exited"]]
    if not any(r["frames"] for r in rows):
        print("FAIL: no frames at all - the runner is wrong, not the app")
        return 2

    report = out_dir / "report.md"
    with report.open("w") as fh:
        fh.write(f"# Simulator walkthrough\n\n{len(rows)} sequences, depth {args.depth}.\n\n")
        fh.write(f"Dead steps: {len(dead)}\n\n")
        for r in dead:
            fh.write(f"- `{' -> '.join(r['seq'])}` (steps {r['dead']})\n")
        fh.write(f"\nCrashes: {len(crashes)}\n\n")
        for r in crashes:
            fh.write(f"- `{' -> '.join(r['seq'])}` exit {r['exit']}\n")
        fh.write(f"\nLeft the app on purpose: {len(exited)}\n\n")
        fh.write("\n## Every sequence\n\n")
        for r in rows:
            fh.write(f"- `{' -> '.join(r['seq'])}` exit {r['exit']} frames {r['frames']} "
                     f"dead {r['dead']}\n")
    print(f"dead {len(dead)}  crashes {len(crashes)}  exited {len(exited)}  -> {report}")
    for r in dead[:15]:
        print("  dead:", " -> ".join(r["seq"]), "at", r["dead"])
    for r in crashes[:15]:
        print("  crash:", " -> ".join(r["seq"]), "exit", r["exit"])
    return 1 if (dead or crashes) else 0


if __name__ == "__main__":
    sys.exit(main())
