# Third-party code fetched at configure time. Every download is pinned by hash or tag.
include(FetchContent)

# Steinberg ASIO SDK 2.3.4 (dual licensed: proprietary or GPLv3; Tune uses it under GPLv3).
# Only the headers in /common are used, by JUCE's ASIO device type.
if(WIN32 AND TUNE_ENABLE_ASIO)
    FetchContent_Declare(asiosdk
        URL      https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
        URL_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(asiosdk)
    set(TUNE_ASIO_INCLUDE_DIR "${asiosdk_SOURCE_DIR}/common")
endif()

if(TUNE_BUILD_TESTS)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.16.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
endif()
