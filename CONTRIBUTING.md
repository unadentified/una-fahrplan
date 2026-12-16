# Contributing

Small, focused changes are welcome. The build is the documentation's source of truth, so run
the checks before opening a pull request.

## Build and test

Clone the SDK beside the repository and point `UNA_SDK` at it; the simulator and the watch
build both stop when it is unset.

```bash
git clone --depth 1 https://github.com/UNAWatch/una-sdk.git
git -C una-sdk submodule update --init --depth 1 ThirdParty/lvgl
export UNA_SDK="$PWD/una-sdk"
```

There are four test layers. The first three need no cross toolchain and run in CI on every
pull request; the fourth is the simulator walkthrough, which is slower.

```bash
bash render/release-check.sh --only host,scripts,bridge   # layers 1-3 and the gate
bash render/release-check.sh                              # the whole gate, then arm and package
python3 tools/walkthrough.py --depth 2 --out render/walk  # layer 4, every button at every depth
```

[`render/release-check.sh`](render/release-check.sh) is the single description of the gate and
names every step it skipped and why. The full commands for each layer are in
[README.md](README.md#tests); the layers are also listed in
[app/ARCHITECTURE.md](app/ARCHITECTURE.md#tests-in-four-layers).

## The bake rule

The programme is compiled into the app. A schedule correction means re-running
[`scripts/bake-schedule.py`](scripts/bake-schedule.py) (or its embed step), never editing
`ScheduleData.c`, `AbstractData.c` or any other generated data by hand. Generated data is
reproduced from the feed, and a hand edit is overwritten by the next bake.

## Commits and pull requests

- Keep commits small and say what changed; a reviewer should be able to read one commit
  without holding the whole branch in mind.
- Leave the tests green. A pull request that skips a layer says which and why.
- Do not commit secrets, tokens, credentials or private keys. Nothing in the app needs one.
- Device-facing strings are ASCII: the watch fonts carry `0x20`–`0x7E` only, and a character
  outside that range renders as a missing glyph. Non-ASCII text in the feed is folded to ASCII
  by the parser and escaped by the embed.

## Reporting

Bugs and feature requests go through the issue templates. Security problems go privately
through [SECURITY.md](SECURITY.md), not the public tracker.
