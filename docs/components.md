# kore Component Reference

This document provides a detailed breakdown of the core classes used in the `kore` implementation.

## 1. Core Application Classes

### 1.1 `main.cpp`
The entry point of the application. It initializes the `QApplication` instance and launches the `MainWindow`.

### 1.2 `MainWindow`
The primary controller and view of the application. It:
- Manages the main application lifecycle.
- Orchestrates the `ProjectScanner` to populate the UI.
- Handles user interaction with project cards.
- Manages the display and configuration of the `SettingsDialog`.

### 1.3 `AppSettings`
A singleton/service class responsible for managing application-wide configuration. It abstracts the complexity of platform-specific settings storage (e.g., macOS `.plist`, Windows Registry, or Linux INI files) and provides a unified API for reading and writing preferences.

## 2. Workspace & Discovery Components

### 2.1 `WorkspaceResolver`
A specialized utility class that implements the workspace detection logic. It traverses a predefined hierarchy of directories to identify the most appropriate root for the current user environment.

### 2.2 `ProjectScanner`
The engine responsible for filesystem traversal. It:
- Idents Git repositories by detecting `.git` directories.
- Groups projects based on directory depth to support the "Grouped View" feature.
- Collects metadata for each discovered project (path, size, modification time).

### 2.3 `ProjectInfo` (Header-only/Data Class)
A lightweight data structure used to represent the properties of a discovered project within the application's internal memory.

## 3. Specialized Feature Components

### 3.1 `RepoBackupManager`
The backend engine for the project backup functionality. It handles the logic of inspecting project status and managing generic repository backup tasks.

### 3.2 `RustDeskBackupManager`
A specialized manager for the RustDesk integration. It is responsible for:
- Inspecting active RustDesk client configurations.
- Generating timestamped `.tar.gz` backup bundles with structured manifests.
- Performing safe restoration of configuration files with automatic rollback snapshots and active process collision warnings.

### 3.3 `RustDeskBackupDialog`
The UI component (wizard) that provides the user interface for the RustDesk backup and migration workflow.

## 4. Dialog Components

### 4.1 `SettingsDialog`
A modal dialog used to allow users to customize the application's behavior, including workspace paths and command templates for IDE/CLI integration.

### 4.2 `RepoBackupDialog`
A dialog interface used to facilitate manual repository backup tasks.

### 4.3 `GitRemoteDialog`
A modal dialog (opened via `G`) for inspecting/editing repository remotes, toggling `.config/.workspace-clean.conf` skip rules, and running safe non-forced `git fetch` / `git push`.

### 4.4 `PendingPushManager` & `PendingPushDialog`
`PendingPushManager` (in `kore_core`) reads `<workspaceRoot>/.local/pendings/*.json`, validates live Git state (branch/HEAD staleness, configured remote, credential-free URLs), executes safe `git push <remote> <branch>:<target_ref>`, and removes entries on push or dismiss. `PendingPushDialog` (toggled via `P`) supports multi-selection (`Shift+W/S`/`Up/Down`, `Cmd/Ctrl+A`), `Left`/`Right` (`A`/`D`) action toggling, and `Enter`/`Space` batch execution.
