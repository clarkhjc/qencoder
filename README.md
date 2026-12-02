# QEncoder

**A Qt 6 / C++17 batch video transcoding client for macOS — a friendly GUI over `ffmpeg`.**

[![CI](https://github.com/clarkhjc/qencoder/actions/workflows/build.yml/badge.svg)](https://github.com/clarkhjc/qencoder/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-yellow.svg)](LICENSE)
![Platform](https://img.shields.io/badge/platform-macOS%2012%2B-blue)
![C++](https://img.shields.io/badge/C%2B%2B-17-blue)
![Qt](https://img.shields.io/badge/Qt-6.8%2B-41cd52)

QEncoder turns repetitive `ffmpeg` commands into a desktop workflow: batch import,
reusable presets, a concurrent task queue with pause/resume/cancel, real-time
progress, atomic output files, and SQLite-backed task recovery.

<br>

![QEncoder main window](docs/screenshots/main-light.png)

## Features

- **Batch import** — add files or recursively scan folders; 20+ media formats;
  task preview; collision-safe output names.
- **Presets** — create, edit, clone, import/export JSON; stream copy;
  aspect-ratio-preserving scaling; resolution and codec validation.
- **Task queue** — configurable concurrency (default `CPU-1`); queue-wide and
  per-task start/pause/resume/stop/remove/clear; explicit state machine;
  late callbacks cannot overwrite a user cancellation.
- **Transcoding** — video/audio codec, preset, CRF, bitrate, resolution, FPS,
  sample rate, channels, extra arguments; asynchronous `ffprobe`/`ffmpeg`.
- **Progress** — parses `ffmpeg -progress pipe:1`; shows percentage, elapsed
  time, and speed; line-buffered parsing avoids chunk-boundary bugs.
- **Safe output** — writes `.part.<ext>`, then atomically renames on success;
  cleans up on failure/cancel; avoids accidental overwrites.
- **Persistence** — SQLite task queue with order-preserving upserts, throttled
  progress writes, restart recovery, and in-memory fallback.
- **UI** — `QAbstractTableModel` + `QTableView` with four custom delegates;
  dark/light/pink QSS themes; runtime SVG icon tinting; macOS `.app` bundle.

## Architecture

- `TaskQueue` — concurrency, scheduling, pause/resume/cancel, state machine.
- `TranscodeWorker` — async `QProcess` orchestration, progress parsing,
  atomic output, process error handling.
- `TaskStore` — SQLite persistence and restart recovery.
- `TaskTableModel` — view model with custom roles and incremental
  `dataChanged` notifications; delegates draw status, progress, time/speed,
  and action buttons without per-row widgets.

## Requirements

- macOS 12+
- Qt 6.8+ and CMake 3.16+
- C++17 compiler
- `ffmpeg` and `ffprobe` in `PATH` (or configure their directory in Settings)
- For tests, an `ffmpeg` build with `libx264`

## Build & Run

```bash
brew install qt ffmpeg

cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build build --parallel
ctest --test-dir build --output-on-failure
open build/QEncoder.app
```

## Tests

```bash
ctest --test-dir build --output-on-failure
```

- `smoke_test` — argument building, progress parsing, queue concurrency,
  cancellation races, pause/resume, task persistence, and end-to-end transcode.
- `gui_check` — offscreen GUI check and restart recovery.

## Packaging

```bash
cmake --build build --target deploy_macos
# -> build/QEncoder.dmg
```

The DMG contains `QEncoder.app` and an `Applications` shortcut. Optional
signing and notarization targets are configured through local CMake cache
variables; credentials are never committed.

## Data & Configuration

- Task database: `QStandardPaths::AppDataLocation` (normally
  `~/Library/Application Support/QEncoder/.../tasks.db`).
- Settings and presets use `QSettings`; presets can be imported/exported as JSON.

| Variable | Purpose |
| --- | --- |
| `QENCODER_TASK_DB` | Override the SQLite task database path |
| `QENCODER_FFMPEG_DIR` | Directory containing `ffmpeg` / `ffprobe` |
| `QENCODER_THEMES_DIR` | Directory containing the `.qss` theme files |

## Project Layout

```text
src/core/       TaskQueue, TranscodeWorker, TaskStore, MediaProbe
src/presets/    PresetManager
src/settings/   Settings, ThemeManager
src/ui/         MainWindow, dialogs, TaskTableModel, delegates
tests/          smoke_test, gui_check
themes/         dark.qss, light.qss, pink.qss
```

## Limitations

- Interrupted encodes restart from the beginning; segment-based resume is not implemented.
- Pause/resume is supported on Unix-like systems only.
- Workers are event-driven on the GUI thread; very large queues would benefit
  from a worker thread pool.
- Distribution signing/notarization requires local credentials.

## License

[MIT](LICENSE)

---

Built with [Qt](https://www.qt.io/) and [FFmpeg](https://ffmpeg.org/).
Not affiliated with either project.
