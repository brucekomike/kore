# DeployWindowsRuntime.cmake
#
# Reusable CMake script (-P) that deploys Qt 6 runtime DLLs/plugins and
# app-local MSVC CRT DLLs into OUTPUT_DIR without shipping vc_redist.x64.exe.
#
# Required variables:
#   TARGET_EXE   Path to an executable linked against Qt 6 (used by windeployqt)
#   OUTPUT_DIR   Directory to populate (e.g. build/tests or staging)
#   WINDEPLOYQT  Path to windeployqt.exe
#
# Optional variables:
#   QT_DLLS      Semicolon-separated list of explicit Qt DLL paths to copy first
#   CONFIG       Build configuration (Debug, Release, RelWithDebInfo, MinSizeRel)
#   FULL_APP     ON for full GUI staging; OFF (default) skips software GL/DXC

if(NOT DEFINED TARGET_EXE OR TARGET_EXE STREQUAL "")
    message(FATAL_ERROR "DeployWindowsRuntime.cmake: TARGET_EXE is required")
endif()
if(NOT DEFINED OUTPUT_DIR OR OUTPUT_DIR STREQUAL "")
    message(FATAL_ERROR "DeployWindowsRuntime.cmake: OUTPUT_DIR is required")
endif()
if(NOT DEFINED WINDEPLOYQT OR WINDEPLOYQT STREQUAL "")
    message(FATAL_ERROR "DeployWindowsRuntime.cmake: WINDEPLOYQT is required")
endif()
if(NOT EXISTS "${TARGET_EXE}")
    message(FATAL_ERROR "DeployWindowsRuntime.cmake: TARGET_EXE not found: ${TARGET_EXE}")
endif()
if(NOT EXISTS "${WINDEPLOYQT}")
    message(FATAL_ERROR "DeployWindowsRuntime.cmake: WINDEPLOYQT not found: ${WINDEPLOYQT}")
endif()

if(NOT DEFINED CONFIG OR CONFIG STREQUAL "")
    set(CONFIG "Release")
endif()
if(NOT DEFINED FULL_APP)
    set(FULL_APP OFF)
endif()

string(TOUPPER "${CONFIG}" _cfg_upper)
set(_is_debug FALSE)
if(_cfg_upper STREQUAL "DEBUG")
    set(_is_debug TRUE)
endif()

file(MAKE_DIRECTORY "${OUTPUT_DIR}")

# Copy explicitly requested Qt DLLs (ensures Qt6Test.dll etc. are always present)
if(DEFINED QT_DLLS AND NOT QT_DLLS STREQUAL "")
    foreach(_dll IN LISTS QT_DLLS)
        if(_dll STREQUAL "")
            continue()
        endif()
        if(EXISTS "${_dll}")
            get_filename_component(_dll_name "${_dll}" NAME)
            file(COPY_FILE "${_dll}" "${OUTPUT_DIR}/${_dll_name}" ONLY_IF_DIFFERENT)
        else()
            message(WARNING "DeployWindowsRuntime.cmake: Qt DLL not found: ${_dll}")
        endif()
    endforeach()
endif()

# Run windeployqt with --no-compiler-runtime so we bundle app-local CRT DLLs instead of vc_redist.x64.exe
set(_wdq_args --no-translations --no-compiler-runtime)
if(_is_debug)
    list(APPEND _wdq_args --debug)
else()
    list(APPEND _wdq_args --release)
endif()
if(NOT FULL_APP)
    list(APPEND _wdq_args --no-opengl-sw --no-system-d3d-compiler)
endif()
list(APPEND _wdq_args --dir "${OUTPUT_DIR}" "${TARGET_EXE}")

execute_process(
    COMMAND "${WINDEPLOYQT}" ${_wdq_args}
    RESULT_VARIABLE _wdq_res
    OUTPUT_VARIABLE _wdq_out
    ERROR_VARIABLE _wdq_err
)
if(NOT _wdq_res EQUAL 0)
    message(FATAL_ERROR
        "windeployqt failed (exit ${_wdq_res})\n"
        "STDOUT:\n${_wdq_out}\n"
        "STDERR:\n${_wdq_err}"
    )
endif()

# Discover MSVC CRT DLL directory
set(_crt_dirs "")
if(DEFINED ENV{VCToolsRedistDir} AND NOT "$ENV{VCToolsRedistDir}" STREQUAL "")
    file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _env_redist)
    if(_is_debug)
        file(GLOB _env_crt LIST_DIRECTORIES TRUE "${_env_redist}/debug_nonredist/x64/Microsoft.VC*.DebugCRT")
        list(APPEND _crt_dirs ${_env_crt})
    endif()
    file(GLOB _env_crt_rel LIST_DIRECTORIES TRUE "${_env_redist}/x64/Microsoft.VC*.CRT")
    list(APPEND _crt_dirs ${_env_crt_rel})
endif()

# Auto-discover VS 2026 (18) and VS 2022 Redist folders when VCToolsRedistDir is unset
foreach(_vs_glob
    "C:/Program Files/Microsoft Visual Studio/18/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT"
    "C:/Program Files (x86)/Microsoft Visual Studio/2022/*/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT"
)
    file(GLOB _found LIST_DIRECTORIES TRUE "${_vs_glob}")
    if(_found)
        list(SORT _found ORDER DESCENDING)
        list(APPEND _crt_dirs ${_found})
    endif()
endforeach()

if(_is_debug)
    foreach(_vs_dbg_glob
        "C:/Program Files/Microsoft Visual Studio/18/*/VC/Redist/MSVC/*/debug_nonredist/x64/Microsoft.VC*.DebugCRT"
        "C:/Program Files (x86)/Microsoft Visual Studio/2022/*/VC/Redist/MSVC/*/debug_nonredist/x64/Microsoft.VC*.DebugCRT"
    )
        file(GLOB _found_dbg LIST_DIRECTORIES TRUE "${_vs_dbg_glob}")
        if(_found_dbg)
            list(SORT _found_dbg ORDER DESCENDING)
            list(PREPEND _crt_dirs ${_found_dbg})
        endif()
    endforeach()
endif()

if(NOT _is_debug)
    list(APPEND _crt_dirs "C:/Windows/System32")
endif()

if(_is_debug)
    set(_crt_dlls
        vcruntime140d.dll
        vcruntime140_1d.dll
        msvcp140d.dll
        msvcp140_1d.dll
        vcruntime140.dll
        vcruntime140_1.dll
        msvcp140.dll
        msvcp140_1.dll
    )
else()
    set(_crt_dlls
        vcruntime140.dll
        vcruntime140_1.dll
        msvcp140.dll
        msvcp140_1.dll
    )
endif()

foreach(_crt_name IN LISTS _crt_dlls)
    set(_copied FALSE)
    foreach(_dir IN LISTS _crt_dirs)
        set(_candidate "${_dir}/${_crt_name}")
        if(EXISTS "${_candidate}")
            file(COPY_FILE "${_candidate}" "${OUTPUT_DIR}/${_crt_name}" ONLY_IF_DIFFERENT)
            set(_copied TRUE)
            break()
        endif()
    endforeach()
    if(NOT _copied AND NOT _is_debug)
        message(WARNING "DeployWindowsRuntime.cmake: MSVC CRT DLL not found: ${_crt_name}")
    endif()
endforeach()

# Ensure stale vc_redist.x64.exe is never kept in app-local bundles
set(_stale_redist "${OUTPUT_DIR}/vc_redist.x64.exe")
if(EXISTS "${_stale_redist}")
    file(REMOVE "${_stale_redist}")
endif()

message(STATUS "Deployed Windows Qt + MSVC CRT runtime to ${OUTPUT_DIR} (CONFIG=${CONFIG}, FULL_APP=${FULL_APP})")
