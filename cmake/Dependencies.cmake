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

# LAME 3.100 (LGPL 2; fine inside GPLv3 Tune), for MP3 export. Only the encoder library is
# built (no mpglib decoder, no frontend), with Tune's own config.h (cmake/lame).
FetchContent_Declare(lame
    URL      https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz
    URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lame) # no CMakeLists.txt in it: this only downloads

set(TUNE_LAME_SOURCES
    VbrTag.c bitstream.c encoder.c fft.c gain_analysis.c id3tag.c lame.c newmdct.c presets.c
    psymodel.c quantize.c quantize_pvt.c reservoir.c set_get.c tables.c takehiro.c util.c
    vbrquantize.c version.c mpglib_interface.c vector/xmm_quantize_sub.c)
list(TRANSFORM TUNE_LAME_SOURCES PREPEND "${lame_SOURCE_DIR}/libmp3lame/")
add_library(tune_lame STATIC ${TUNE_LAME_SOURCES})
target_include_directories(tune_lame
    PUBLIC  "${lame_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_LIST_DIR}/lame" "${lame_SOURCE_DIR}/libmp3lame")
target_compile_definitions(tune_lame PRIVATE HAVE_CONFIG_H _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(tune_lame PRIVATE /w)
else()
    target_compile_options(tune_lame PRIVATE -w)
endif()
