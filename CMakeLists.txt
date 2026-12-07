cmake_minimum_required(VERSION 3.25)

# ------------------------------------------------------------------------------
# macOS deployment target
#
# This must be the oldest macOS version Tune has to run on (the MacBook's version).
# It is deliberately a placeholder until that version is confirmed: configuring for
# macOS fails with a clear message until it is set (see CLAUDE.md, "Mac build").
# ------------------------------------------------------------------------------
set(TUNE_MACOS_DEPLOYMENT_TARGET "PLACEHOLDER" CACHE STRING
    "Oldest macOS version Tune must run on, e.g. 11.0")

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    if(TUNE_MACOS_DEPLOYMENT_TARGET STREQUAL "PLACEHOLDER")
        message(FATAL_ERROR
            "TUNE_MACOS_DEPLOYMENT_TARGET is still a placeholder. Set it to the MacBook's "
            "macOS version (e.g. -DTUNE_MACOS_DEPLOYMENT_TARGET=11.0) before building for Mac.")
    endif()
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${TUNE_MACOS_DEPLOYMENT_TARGET}" CACHE STRING "" FORCE)
endif()

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TUNE_VERSION)
string(STRIP "${TUNE_VERSION}" TUNE_VERSION)

project(Tune VERSION ${TUNE_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(TUNE_BUILD_TESTS "Build the engine test suite" ON)
option(TUNE_ENABLE_ASIO "Windows: build with ASIO support (downloads Steinberg's GPLv3 ASIO SDK)" ON)

# ------------------------------------------------------------------------------
# JUCE + Tracktion Engine (pinned git submodule, see CLAUDE.md)
# ------------------------------------------------------------------------------
set(TE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/tracktion_engine")
if(NOT EXISTS "${TE_DIR}/modules/juce/CMakeLists.txt")
    message(FATAL_ERROR "Submodules missing. Run:\n"
        "  git -c url.\"https://github.com/\".insteadOf=\"git@github.com:\" submodule update --init --recursive")
endif()

add_subdirectory("${TE_DIR}/modules/juce" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
add_subdirectory("${TE_DIR}/modules" "${CMAKE_BINARY_DIR}/tracktion" EXCLUDE_FROM_ALL)

include(cmake/Dependencies.cmake)
include(cmake/TuneDeps.cmake)

# ------------------------------------------------------------------------------
# Tune
# ------------------------------------------------------------------------------
add_subdirectory(src)

if(TUNE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
