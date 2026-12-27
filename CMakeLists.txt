# OpenAM-01: the plugin (VST3, AU on the Mac, LV2 on Linux) and the standalone app, with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
# JUCE comes from GitHub (or -DOPENAM01_JUCE_DIR=/path/to/JUCE).
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    endif()
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# the version: the release's own number (VERSION), also the one the DAW shows in the plugin's info
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PLUGIN_VERSION LIMIT_COUNT 1)
string(STRIP "${PLUGIN_VERSION}" PLUGIN_VERSION)
project(OpenAM01 VERSION ${PLUGIN_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/Zc:lambda)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/cmake/OpenAMSuite.cmake)

set(OPENAM01_JUCE_DIR "" CACHE PATH "a JUCE checkout (empty: from GitHub)")
if(OPENAM01_JUCE_DIR)
    add_subdirectory(${OPENAM01_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

set(OPENAM01_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND OPENAM01_FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND OPENAM01_FORMATS LV2)
endif()

juce_add_plugin(OpenAm01
    PRODUCT_NAME "OpenAM-01"
    COMPANY_NAME "Alan Marcero"
    BUNDLE_ID "com.alanmarcero.openam01"
    LV2URI "https://github.com/alanmarcero/OpenAM-01"
    PLUGIN_MANUFACTURER_CODE Amrc
    PLUGIN_CODE Oam1
    FORMATS ${OPENAM01_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    MICROPHONE_PERMISSION_ENABLED FALSE)

juce_add_binary_data(OpenAm01Data SOURCES
    fonts/FiraSans-SemiBold.ttf
    fonts/PublicSans-Bold.ttf)

set(OPENAM01_SOURCES
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/Look.cpp
    dsp/Engine.cpp
    dsp/Params.cpp
    dsp/Presets.cpp
    dsp/Prm.cpp)

target_sources(OpenAm01 PRIVATE ${OPENAM01_SOURCES})
target_include_directories(OpenAm01 PRIVATE dsp src)

target_compile_definitions(OpenAm01 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(OpenAm01 PRIVATE
    OpenAm01Data
    juce::juce_audio_utils
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

openam_configure_audio_drivers(OpenAm01)
openam_attach_low_latency_standalone(OpenAm01 "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
openam_add_clap_target(OpenAm01 "com.alanmarcero.openam01" instrument synthesizer mono poly)
openam_sign_macos_bundles(OpenAm01)

# a picture of the editor, without a window, and the plugin driven as a host would (tools/snapshot.cpp):
#   -DOPENAM01_SNAPSHOT=ON
option(OPENAM01_SNAPSHOT "build OpenAm01Shot, the editor's picture" OFF)
if(OPENAM01_SNAPSHOT)
    juce_add_console_app(OpenAm01Shot PRODUCT_NAME "OpenAm01Shot")
    target_sources(OpenAm01Shot PRIVATE tools/snapshot.cpp ${OPENAM01_SOURCES})
    target_include_directories(OpenAm01Shot PRIVATE dsp src)
    target_compile_definitions(OpenAm01Shot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
        JucePlugin_Build_Standalone=0 JUCE_MODAL_LOOPS_PERMITTED=1
        JucePlugin_VersionString="${PLUGIN_VERSION}")
    target_link_libraries(OpenAm01Shot PRIVATE OpenAm01Data juce::juce_audio_utils juce::juce_recommended_config_flags)
    if(MSVC)
        target_link_options(OpenAm01Shot PRIVATE /STACK:8388608)
    endif()
endif()

enable_testing()
add_executable(openam01_engine_tests tests/engine_tests.cpp dsp/Engine.cpp dsp/Params.cpp dsp/Presets.cpp dsp/Prm.cpp)
target_include_directories(openam01_engine_tests PRIVATE dsp)
target_compile_definitions(openam01_engine_tests PRIVATE _USE_MATH_DEFINES AM_PATCH_DIR="${CMAKE_CURRENT_SOURCE_DIR}/patches")
if(MSVC)
    target_link_options(openam01_engine_tests PRIVATE /STACK:8388608)
endif()
add_test(NAME openam01_engine_tests COMMAND openam01_engine_tests)
if(OPENAM01_SNAPSHOT)
    add_test(NAME openam01_host_shot COMMAND OpenAm01Shot "${CMAKE_CURRENT_BINARY_DIR}/ctest_shot.png" 0.75 0)
endif()
