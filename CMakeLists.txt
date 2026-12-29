cmake_minimum_required(VERSION 3.16)

project(kore VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    else()
        add_link_options(-static-libgcc -static-libstdc++)
    endif()
elseif(UNIX AND NOT APPLE)
    add_link_options(-static-libgcc -static-libstdc++)
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Test)
set(QT_VERSION_MAJOR 6)

add_library(kore_core STATIC
    src/ProjectInfo.h
    src/WorkspaceResolver.h
    src/WorkspaceResolver.cpp
    src/ProjectScanner.h
    src/ProjectScanner.cpp
    src/AppSettings.h
    src/AppSettings.cpp
    src/RustDeskBackupManager.h
    src/RustDeskBackupManager.cpp
    src/RepoBackupManager.h
    src/RepoBackupManager.cpp
    src/ConfigBackupManager.h
    src/ConfigBackupManager.cpp
    src/GitConfigManager.h
    src/GitConfigManager.cpp
    src/PendingPushManager.h
    src/PendingPushManager.cpp
    src/KanbanManager.h
    src/KanbanManager.cpp
    src/ProjectPlanManager.h
    src/ProjectPlanManager.cpp
    src/ForgeApi.h
    src/ForgeApi.cpp
)

target_include_directories(kore_core PUBLIC src)
target_link_libraries(kore_core PUBLIC Qt${QT_VERSION_MAJOR}::Widgets)

add_executable(kore
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/SettingsDialog.h
    src/SettingsDialog.cpp
    src/RustDeskBackupDialog.h
    src/RustDeskBackupDialog.cpp
    src/RepoBackupDialog.h
    src/RepoBackupDialog.cpp
    src/BackupCenterDialog.h
    src/BackupCenterDialog.cpp
    src/ConfigViewerDialog.h
    src/ConfigViewerDialog.cpp
    src/GitRemoteDialog.h
    src/GitRemoteDialog.cpp
    src/PendingPushDialog.h
    src/PendingPushDialog.cpp
    src/KanbanDialog.h
    src/KanbanDialog.cpp
    src/ProjectHubDialog.h
    src/ProjectHubDialog.cpp
    src/ForgeBrowserDialog.h
    src/ForgeBrowserDialog.cpp
    src/resources.qrc
)

if(APPLE)
    set(MACOS_ICNS_PATH "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/icon.icns")
    if(NOT EXISTS "${MACOS_ICNS_PATH}" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/generate-icns.sh")
        execute_process(
            COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/packaging/generate-icns.sh"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESULT_VARIABLE ICNS_GEN_RESULT
        )
    endif()

    if(EXISTS "${MACOS_ICNS_PATH}")
        set(MACOS_ICON_SOURCE assets/icons/icon.icns)
        set(MACOS_ICON_FILE icon.icns)
    else()
        set(MACOS_ICON_SOURCE assets/icons/icon.svg)
        set(MACOS_ICON_FILE icon.svg)
    endif()
    set_source_files_properties(${MACOS_ICON_SOURCE} PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources
    )
    target_sources(kore PRIVATE ${MACOS_ICON_SOURCE})
    set_target_properties(kore PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_ICON_FILE "${MACOS_ICON_FILE}"
        MACOSX_BUNDLE_BUNDLE_NAME "kore"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.kore.workspace"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
elseif(WIN32)
    set_target_properties(kore PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/icon.ico")
        target_sources(kore PRIVATE packaging/kore.rc)
    endif()
endif()

target_link_libraries(kore PRIVATE kore_core Qt${QT_VERSION_MAJOR}::Widgets)

include(GNUInstallDirs)
set(KORE_RUNTIME_INSTALL_DESTINATION ${CMAKE_INSTALL_BINDIR})
if(WIN32)
    set(KORE_RUNTIME_INSTALL_DESTINATION .)
endif()

install(TARGETS kore
    RUNTIME DESTINATION ${KORE_RUNTIME_INSTALL_DESTINATION}
    BUNDLE DESTINATION .
)

if(WIN32)
    qt_generate_deploy_app_script(
        TARGET kore
        OUTPUT_SCRIPT kore_deploy_script
        NO_TRANSLATIONS
    )
    install(SCRIPT ${kore_deploy_script})
elseif(UNIX AND NOT APPLE AND Qt6_VERSION VERSION_GREATER_EQUAL "6.5.0")
    qt_generate_deploy_app_script(
        TARGET kore
        OUTPUT_SCRIPT kore_deploy_script
        NO_TRANSLATIONS
    )
    install(SCRIPT ${kore_deploy_script})
endif()

if(UNIX AND NOT APPLE)
    install(FILES packaging/kore.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )
    install(FILES assets/icons/icon.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME kore.svg
    )
endif()

enable_testing()
add_subdirectory(tests)
