cmake_minimum_required(VERSION 3.25)

# ------------------------------------------------------------------------------
# macOS: deployment target and architecture (must be set before project())
#
# The target Mac is a 2019 16-inch MacBook Pro (Intel Core i7-9750H) on macOS 26 Tahoe,
# so builds are Intel (x86_64) only, for macOS 26.0 and later. See CLAUDE.md, "Mac build".
# ------------------------------------------------------------------------------
set(TUNE_MACOS_DEPLOYMENT_TARGET "26.0" CACHE STRING "Oldest macOS version Tune must run on")

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "${TUNE_MACOS_DEPLOYMENT_TARGET}" CACHE STRING "" FORCE)

    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "Mac architectures to build" FORCE)
    endif()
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

# Local fixes to the pinned Tracktion checkout, applied once (see cmake/patches/README.md).
file(GLOB TUNE_TRACKTION_PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/tracktion-*.patch")
find_package(Git REQUIRED)
foreach(patch IN LISTS TUNE_TRACKTION_PATCHES)
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace --reverse --check "${patch}"
                    WORKING_DIRECTORY "${TE_DIR}" RESULT_VARIABLE already_applied
                    OUTPUT_QUIET ERROR_QUIET)
    if(NOT already_applied EQUAL 0)
        execute_process(COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${patch}"
                        WORKING_DIRECTORY "${TE_DIR}" RESULT_VARIABLE patch_result)
        if(NOT patch_result EQUAL 0)
            message(FATAL_ERROR "Could not apply ${patch} to Tracktion. Was the submodule updated?")
        endif()
        message(STATUS "Applied ${patch}")
    endif()
endforeach()

# ------------------------------------------------------------------------------
# Release optimisation (macOS). -O3 comes from CMake's Release flags and JUCE's
# recommended config flags; ThinLTO and the CPU tuning are added here. x86_64 code
# targets Haswell (AVX2 + FMA) and is tuned for Skylake/Coffee Lake: every Intel Mac
# that runs macOS 26 has AVX2.
# ------------------------------------------------------------------------------
option(TUNE_LTO "Release builds: link-time optimisation (ThinLTO)" ON)
set(TUNE_X86_64_MARCH "haswell" CACHE STRING "Release builds: -march for x86_64 Mac code")
set(TUNE_X86_64_MTUNE "skylake" CACHE STRING "Release builds: -mtune for x86_64 Mac code")

if(APPLE)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64" AND TUNE_X86_64_MARCH)
        add_compile_options("$<$<CONFIG:Release>:-march=${TUNE_X86_64_MARCH};-mtune=${TUNE_X86_64_MTUNE}>")
    endif()

    if(TUNE_LTO)
        add_compile_options("$<$<CONFIG:Release>:-flto=thin>")
        add_link_options("$<$<CONFIG:Release>:-flto=thin>")
    endif()

    # Paint each dirty rectangle separately instead of macOS merging them into one: the
    # playhead, CPU meter and level meters sit far apart, and their union is most of the window.
    add_compile_definitions(JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1)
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
