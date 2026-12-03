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
