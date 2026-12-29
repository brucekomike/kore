# kore

a projects managing software.

A cross-platform Qt desktop application that gives you a panel view of your
workspace folder (auto-resolved to `~/Workspace` or `~/Projects`, or a
custom folder of your choosing).

## Features

- Auto-resolves the workspace root (`~/Workspace`, then `~/Projects`, falling
  back to your home folder), with an optional manual override.
- Grouped view: projects nested one folder deep (e.g. `Workspace/work/service`)
  are grouped by that subfolder; top-level git repositories are shown
  ungrouped.
- Recently opened projects list, tracked automatically whenever you open a
  project through kore.
- Repo basics at a glance: on-disk size, last update time (last commit time
  for git repositories, otherwise the most recent file modification), and
  last opened time.
- **Git Hosting browser**: GitHub and GitLab tabs discover authenticated
  accounts from the local `gh` and `glab` CLIs, list their repositories or
  projects, and open selected entries in a browser. Kore does not store or
  request forge credentials.
- Each project card has buttons to open it in your configured IDE, CLI, or
  agent IDE. All three commands are configurable via
  **Settings**.
- **Keyboard Navigation & Pending Push Queue (`P`)**: Full keyboard navigation
  (`Q`/`E` panes, `W`/`S` move, `A`/`D` actions, `Space`/`Enter` open, `/` search,
  `F` File Mode, `R` Remote Mode, `G` Git Remote & Push, `P` toggle Pending Push
  approval window, `K` Kanban boards, `M` offline multi-repo Projects Hub with
  multi-select and `Left`/`Right` (`A`/`D`) action toggle for
  `<workspace>/.local/pendings/*.json`).
- **Offline Projects Hub (`M`) & Local Kanban (`K`)**: Local-only multi-repo
  project management stored in `<workspace>/.local/kore-deck/projects.json`
  alongside `kanban.json` (plus optional Markdown specs under
  `.local/kore-deck/specs/`). Tracks repos matched against live workspace Git
  status, specs, versions, milestones, features, unified schedules with overdue
  detection, progress rollups, Markdown export, and bidirectional Kanban card
  links (preserving the legacy 9-key serialization for unlinked cards).
- **RustDesk Client Backup & Migration**: Inspects active RustDesk client
  configurations (server addresses, active peers, address book data), creates
  portable timestamped `.tar.gz` backup bundles with structured manifests,
  and safely restores or imports backups with automatic rollback snapshots
  and active process collision warnings.

## Building

Requirements: CMake >= 3.16, a C++17 compiler, and Qt 6 (Widgets + Test
modules).

```sh
cmake -B build -S .
cmake --build build
```

Or use the quick-build helper:

```sh
./bin/build
```

This produces the `kore` executable, plus a `kore_tests` test suite runnable
via `ctest`:

```sh
cd build
ctest --output-on-failure
```

On macOS, the application is generated as `build/kore.app`.

Tagged releases build a Linux AppImage, a macOS DMG, and two Windows
artifacts: a unified `.exe` installer (`kore-windows.exe` with System-wide,
Per-user, and Portable options) and a monolithic single-file `.exe`
(`kore-windows-monolithic.exe`). Both Windows artifacts bundle the Qt and
app-local MSVC CRT runtime DLLs directly (no separate `vc_redist.x64.exe`).
Windows test builds also deploy the required Qt and MSVC CRT DLLs into the
test output directory so `ctest` runs without modifying `PATH`.
The Linux AppImage includes the desktop file and icon metadata, and can run
without installing files into system XDG directories.

## Configuration

Open **Settings** from the toolbar to configure:

- The workspace folder (leave empty to auto-detect).
- The command used to open a project in your IDE, CLI, or agent IDE. Use `%1`
  as a placeholder for the project path — it is
  automatically shell-quoted before substitution, so do not wrap it in your
  own quotes, e.g. `code %1`.
- IDE and agent IDE command templates can be auto-detected from installed
  applications in **Settings**.

Settings are persisted using Qt's native per-platform storage (the Windows
registry, macOS preferences, or an INI file under `~/.config` on Linux).
Recent history is stored in the same application settings. Individual recent
projects can be removed from the context menu, or the full history can be
cleared from **Settings**.
