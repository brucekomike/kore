# kore Architecture

## 1. High-Level Overview

`kore` is built as a modular C++ application utilizing the Qt 6 framework. The architecture separates the user interface (UI) from the core business logic to ensure testability and maintainability.

## 2. Layered Architecture

### 2.1 UI Layer (Qt Widgets)
The UI layer handles user interaction, event processing, and presentation of project data.
- **`MainWindow`**: The central component. Manages the main application window, the project grid/list, and the sidebar/toolbar.
- **`SettingsDialog`**: Provides a user interface for configuring workspace paths, command templates, and RustDesk settings.
- **`RustDeskBackupDialog`**: A specialized wizard for managing the RustDesk backup and migration workflow.
- **`KanbanDialog`**: Resizable dialog for local workspace-scoped Kanban boards with optional project link badges and selectors.
- **`ProjectHubDialog`**: Six-tab offline multi-repo project management dialog (Overview & Repos, Specs, Versions & Milestones, Features, Schedule, Task Board).

### 2.2 Logic Layer (Core Services)
This layer contains the "brains" of the application, responsible for filesystem interaction and data processing.
- **`WorkspaceResolver`**: Responsible for the logic of locating the workspace root (the hierarchy of `~/Workspace` -> `~/Projects` -> `$HOME`).
- **`ProjectScanner`**: Scans the resolved workspace directory. It identifies Git repositories and other project structures to populate the project list.
- **`RepoBackupManager` & `RustDeskBackupManager`**: Orchestrate the logic for inspecting, bundling, and restoring RustDesk client configurations.
- **`AppSettings`**: An abstraction layer for interacting with the platform-specific persistent storage (e.g., macOS preferences, Windows Registry, or Linux INI files).
- **`KanbanManager`**: Local atomic JSON store (`<workspace>/.local/kore-deck/kanban.json`) for boards, stacks, labels, and cards (with optional project-link keys).
- **`ProjectPlanManager`**: Sibling atomic JSON store (`<workspace>/.local/kore-deck/projects.json`) sharing its schema with the `kore-deck` CLI for multi-repo projects, local Markdown specs, versions, milestones, features, schedules, progress rollups, and Markdown export.

### 2.3 Data & Persistence Layer
- **Project Metadata:** Real-time calculation of disk size and modification times.
- **User History:** Tracking of recently accessed project paths.
- **Platform Settings:** Persistent storage of user preferences.

## 3. Component Interaction Flow

### 3.1 Project Discovery Flow
1. `WorkspaceResolver` identifies the root directory.
2. `ProjectScanner` traverses the directory tree.
3. `ProjectScanner` detects Git repositories or other project structures.
4. Found projects are passed to `MainWindow` to be rendered as project cards.

### 3.2 Command Execution Flow
1. User clicks an action button (IDE/CLI/Agent).
2. `MainWindow` retrieves the configured template from `AppSettings`.
3. The template is populated with the project path (replenishing the `%1` placeholder).
4. The resulting command is executed via a system process call.
