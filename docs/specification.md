# kore Project Specification

## 1. Overview

**kore** is a cross-platform desktop application designed for project management and workspace organization. It provides a centralized, intuitive "panel view" of a user's workspace, allowing for efficient navigation and management of multiple software projects.

## 2. Core Purpose

The primary goal of `kore` is to simplify the discovery and management of projects within a local development environment. It automates the identification of workspace roots and provides high-level metadata for each project to facilitate workflow efficiency.

## 3. Key Features

### 3.1 Workspace Management
- **Auto-Resolution:** The application automatically identifies the workspace root by checking common locations: `~/Workspace`, then `~/Projects`, and finally falling back to the user's home directory.
- **Manual Override:** Users can manually specify a custom workspace folder via the application settings.
- **Grouped View:** Projects are intelligently organized. Nested projects (e.g., `Workspace/work/service`) are grouped by their parent subfolders, while top-level Git repositories are displayed individually.

### 3.2 Project Information & Navigation
- **Metadata at a Glance:** Each project card displays essential information:
  - **On-disk size:** Helps manage storage.
  - **Last update time:** Uses the last commit time for Git repositories, or the most recent file modification for other projects.
  - **Last opened time:** Tracks usage patterns.
- **Workflow Integration:** Every project card includes quick-action buttons to launch the project in the user's preferred:
  - **IDE** (e.g., VS Code, CLion)
  - **CLI** (Terminal/Shell)
  - **Agent IDE** (Specialized development environments)
- **Configurable Templates:** Commands are triggered using configurable templates (e.g., `code %1`).

### 3.3 Specialized Functionality: RustDesk Integration
- **RustDesk Client Backup & Migration:** A dedicated feature to manage RustDesk configurations.
- **Inspection:** View active server addresses, active peers, address book data.
- **Backup:** Create portable, timestamped `.tar.gz` backup bundles with structured manifests.
- **Restoration:** Safely restore or import backups with automatic rollback snapshots and active process collision warnings.

### 3.4 User Experience & History
- **Recent Projects:** Automatically tracks and displays a list of recently opened projects.
- **Persistent Settings:** All configurations (workspace path, command templates, etc.) are stored using the platform's native storage mechanisms.

### 3.5 Keyboard Navigation & Modes
`kore` supports full keyboard-driven navigation across all views, with customizable game-style bindings in **Settings** (`NavigationKeybindings`):
- **Global / Main Window:**
  - `Q` / `E`: Focus Groups sidebar / Center list pane
  - `W` / `S` (or `Up` / `Down`): Move selection up/down
  - `A` / `D` (or `Left` / `Right`): Cycle quick-open action (`IDE`, `CLI`, `Agent`, `Files`) in Project Mode, or collapse/expand in File Mode
  - `Space` / `Enter`: Execute selected action (or preview file / connect SSH)
  - `PageUp` / `PageDown`: Step through groups
  - `/`: Focus search/filter input (`Esc` clears or returns focus to list)
  - `F`: Toggle File Mode (`Esc` exits)
  - `R`: Toggle Remote SSH Mode (`Esc` exits)
  - `G`: Open Git Remote & Push dialog for the selected repository
  - `P`: Toggle the Pending Push approval window (`PendingPushDialog`)
  - `K`: Open the local Kanban boards dialog (`KanbanDialog`)
  - `M`: Open the offline multi-repo Projects Hub (`ProjectHubDialog`)
- **Offline Projects Hub (`M`) & Shared `kore-deck` Store:**
  - Sibling JSON files under `<workspaceRoot>/.local/kore-deck/`: `kanban.json` and `projects.json` (`version: 1`), plus optional Markdown specs under `specs/<project-slug>/<spec-slug>.md`.
  - Atomic `QSaveFile` persistence; corrupt JSON or non-object roots are never overwritten.
  - Supports multi-repo projects matched against live workspace Git status, local/inline Markdown specs, versions (with `repoRefs`), milestones, features, chronological schedules with overdue detection, progress summaries, Markdown export, and optional card cross-links (`projectId`, `versionId`, `milestoneId`, `featureId`, `repoId`) serialized only when non-empty.
- **Pending Push Approval Window (`P`):**
  - Reads pending push requests from `<workspaceRoot>/.local/pendings/*.json`, verifies live Git state (branch, HEAD commit, remote URL, no embedded credentials), and executes safe non-forced `git push <remote> <branch>:<target_ref>`.
  - `W` / `S` or `Up` / `Down`: Navigate pending entries (`Shift` extends multi-selection; `Cmd/Ctrl+A` selects all)
  - `A` / `D` or `Left` / `Right`: Cycle/toggle active action (`Approve & Push`, `Dismiss`, `Remote Config`, `Refresh`)
  - `Enter` / `Space`: Execute the toggled action on all selected entries (with confirmation)
  - `Delete` / `Backspace`: Dismiss selected entry(s) without pushing
  - `G`: Open Git Remote & Push dialog for the current repository
  - `R` / `F5`: Refresh pending queue
  - `P` / `Esc` / `Ctrl+W`: Close/toggle the Pending Push window

## 4. Technical Specification

### 4.1 Technology Stack
- **Language:** C++ (C++17 standard)
- **UI Framework:** Qt 6 (Widgets module)
- **Build System:** CMake
- **Platform Support:** macOS (Native App), Linux (AppImage), Windows (Installer/Portable)

### 4.2 Architecture Overview
The application follows a standard Qt-based desktop architecture:
- **UI Layer:** Manages the main window, settings dialogs, and specialized backup wizards.
- **Logic Layer:** Handles workspace resolution, filesystem scanning, and backup management.
- **Data Layer:** Man's persistent configuration and tracking of recent projects.
