cmake_minimum_required(VERSION 3.16)

foreach(test_name IN ITEMS test_workspaceresolver test_projectscanner test_appsettings test_rustdeskbackup test_configbackup test_gitconfigmanager test_pendingpushmanager test_kanbanmanager test_projectplanmanager test_forgeapi)
    add_executable(${test_name} ${test_name}.cpp)
    target_link_libraries(${test_name} PRIVATE kore_core Qt${QT_VERSION_MAJOR}::Test Qt${QT_VERSION_MAJOR}::Widgets)
    add_test(NAME ${test_name} COMMAND ${test_name})
endforeach()

if(WIN32)
    get_target_property(_qt_qmake_location Qt6::qmake IMPORTED_LOCATION)
    if(_qt_qmake_location)
        get_filename_component(_qt_bin_dir "${_qt_qmake_location}" DIRECTORY)
    elseif(Qt6_DIR)
        get_filename_component(_qt_bin_dir "${Qt6_DIR}/../../../bin" ABSOLUTE)
    else()
        set(_qt_bin_dir "")
    endif()

    find_program(WINDEPLOYQT_EXECUTABLE NAMES windeployqt HINTS "${_qt_bin_dir}" REQUIRED)

    add_custom_target(kore_deploy_test_runtime ALL
        COMMAND "${CMAKE_COMMAND}"
            "-DTARGET_EXE=$<TARGET_FILE:test_rustdeskbackup>"
            "-DOUTPUT_DIR=$<TARGET_FILE_DIR:test_rustdeskbackup>"
            "-DWINDEPLOYQT=${WINDEPLOYQT_EXECUTABLE}"
            "-DQT_DLLS=$<TARGET_FILE:Qt6::Core>;$<TARGET_FILE:Qt6::Gui>;$<TARGET_FILE:Qt6::Widgets>;$<TARGET_FILE:Qt6::Test>"
            "-DCONFIG=$<CONFIG>"
            "-DFULL_APP=OFF"
            -P "${CMAKE_SOURCE_DIR}/cmake/DeployWindowsRuntime.cmake"
        DEPENDS test_rustdeskbackup
        COMMENT "Deploying bundled Qt 6 and MSVC CRT DLLs for Windows tests"
        VERBATIM
    )
endif()
