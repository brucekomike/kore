# Build and Installation Guide

This guide covers the requirements and procedures for building and installing `kore` from source.

## 1. Requirements

To build `kore`, ensure the following dependencies are installed on your system:

- **CMake**: Version 3.16 or higher.
- **C++ Compiler**: A compiler supporting the C++17 standard (e.g., GCC 7+, Clang 5+, or MSVC 2017+).
- **Qt 6**: The application requires the Qt 6 framework, specifically the **Widgets** and **Test** modules.

## 2. Building from Source

The preferred method for building the application is using CMake.

### 2.1 Standard Build Process

From the root of the repository, run the following commands:

```bash
# Configure the build directory
cmake -B build -S .

# Compile the application
cmake --build build
```

### 2.2 Using the Quick-Build Helper

A convenience script is provided in the `bin/` directory for rapid builds:

```bash
./bin/build
```

## 3. Testing

The project includes a comprehensive test suite. To run the tests, use `ctest` within the build directory:

```bash
cd build
ctest --output-on-failure
```

## 4. Output and Artifacts

Depending on your platform and build configuration, the output will vary:

### 4.1 macOS
The build process produces a native macOS application bundle located at:
`build/kore.app`

### 4.2 Linux
Tagged releases are packaged into Linux **AppImages**, which allow for easy distribution and execution without system-wide installation.

### 4.3 Windows
On Windows, building automatically deploys Qt 6 and app-local MSVC CRT DLLs
into the test output directory (`cmake/DeployWindowsRuntime.cmake`), so `ctest`
runs directly without adding Qt to `PATH`.

Run `packaging\package-windows.ps1` (or tagged release CI) to build **two**
self-contained artifacts with bundled Qt and app-local MSVC CRT DLLs (no
`vc_redist.x64.exe`):
- `kore-windows.exe`: unified Inno Setup 6 installer supporting **System-wide
  (All Users)**, **Per-user (Current User)**, and **Portable** extraction
  (`/PORTABLE` flag or wizard mode page; no shortcuts, registry entries, or
  uninstaller).
- `kore-windows-monolithic.exe`: single-file self-extracting launcher.

## 5. Troubleshooting

- **Qt Missing**: If CMake fails to find Qt 6, ensure that the `Qt6Config.cmake` file is in your system's `CMAKE_MODULE_PATH` or provide the path manually using `-DCMAKE_PREFIX_PATH=/path/to/qt6`.
- **Compiler Version**: If you encounter C++17 related errors, verify your compiler version with `g++ --version` or `clang++ --version`.
