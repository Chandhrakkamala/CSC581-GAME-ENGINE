# Milestone 4 validation record

Validation date: November 9, 2026. Feature branch:
`feature/relic-run-milestone-4`, based on Chandra's `ba3a026` plus the local
integration and improvement work. Code remains local until committed/pushed.

- Debug full-project build: **15/15 CTest suites passed**. Includes shared
  event/replay tests, both games, previous networking behavior, and the new
  between-frame input and delayed-connection behavior.
- Networking-disabled build: **8/8 suites passed**.
- Fresh individual source archive extracted to an empty build source directory:
  configured with `ENGINE_BUILD_CHANDHRA_GAME=OFF`, built all targets, and
  **13/13 suites passed**, including real TCP tests in text and binary.
- Runtime folder: `raghav_game` completed a bounded SDL render with developer
  PATH removed. `raghav_multiplayer --p2p` and `raghav_server --p2p` loaded their
  network DLL dependencies and returned the expected unsupported-mode error.
  This validates runtime loading; it is not a complete packaged multiplayer
  playthrough.
- Desktop Computer Use: window launch, brief Space jump, F5 recording, F6 end,
  F7 playback, F8 pause, and F9 return from paused playback were observed.
  This check reproduced the old missed-short-tap symptom before the input fix
  and observed the same inputs work afterward.
- Source whitespace/diff check passed. Four updated controlled renderer
  figures show the far-bank relay and historical replay. Report images are
  embedded in its PDF; the editable Markdown uses portable figure paths.

PR cleanup pass: expanded compressed C++ statements, added consistent braces
and spacing, removed redundant comments, and named recording limits and the
switch request interval. Both Debug configurations were rebuilt after cleanup;
the full 15-suite and networking-disabled 8-suite runs passed again. No new
desktop playthrough was performed for these readability changes.

Automated complete-route tests cover the original platform route. A complete
human multiplayer route, cross-machine network conditions, sustained overload,
and server-restart recovery without restarting clients remain unverified or
outside this milestone's supported scope. No benchmark or grade guarantee is
implied by these checks.
