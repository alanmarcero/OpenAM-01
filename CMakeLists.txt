# FAKE5 — the plugin (VST3, AU on the Mac) and the standalone app, with JUCE 8.
#   cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --config Release
# JUCE comes from GitHub (or -DFAKE5_JUCE_DIR=/path/to/JUCE).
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
project(FAKE5 VERSION ${PLUGIN_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(FAKE5_JUCE_DIR "" CACHE PATH "a JUCE checkout (empty: from GitHub)")
if(FAKE5_JUCE_DIR)
    add_subdirectory(${FAKE5_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.9
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

set(FAKE5_FORMATS VST3 Standalone)
if(FAKE5_LOCAL_TEST)
    set(FAKE5_FORMATS VST3)
endif()
if(APPLE)
    list(APPEND FAKE5_FORMATS AU)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND FAKE5_FORMATS LV2)
endif()

juce_add_plugin(Fake5
    PRODUCT_NAME "FAKE5"
    COMPANY_NAME "swtdr34mz"
    BUNDLE_ID "com.swtdr34mz.fake5"
    LV2URI "https://github.com/swtdr34mz-afk/FAKE5"
    PLUGIN_MANUFACTURER_CODE Swtd
    PLUGIN_CODE Fak5
    FORMATS ${FAKE5_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED FALSE)

juce_add_binary_data(Fake5Data SOURCES
    fonts/FiraSans-SemiBold.ttf
    fonts/FiraSans-Bold.ttf
    fonts/FiraSans-ExtraBold.ttf
    fonts/AnonymousPro-Bold.ttf
    res/swtdr34mz-tag.png
    swtd-hw/synths/sequential-take-5.json)

target_sources(Fake5 PRIVATE
    swtd-remote/SwtdRemote.cpp swtd-hw/SwtdHw.cpp src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/Look.cpp
    dsp/Engine.cpp
    dsp/Params.cpp
    dsp/Presets.cpp
    dsp/SyxImport.cpp)

target_include_directories(Fake5 PRIVATE dsp src swtd-remote swtd-hw)

target_compile_definitions(Fake5 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(Fake5 PRIVATE
    Fake5Data
    juce::juce_audio_utils
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# the hardware link against a pretend Take 5 (tests/hw_tests.cpp): -DFAKE5_HWTEST=ON
option(FAKE5_HWTEST "build fake5_hw_tests" OFF)
if(FAKE5_HWTEST)
    juce_add_console_app(Fake5HwTests PRODUCT_NAME "fake5_hw_tests")
    target_sources(Fake5HwTests PRIVATE tests/hw_tests.cpp swtd-hw/SwtdHw.cpp dsp/Params.cpp dsp/Presets.cpp dsp/SyxImport.cpp)
    target_include_directories(Fake5HwTests PRIVATE dsp swtd-hw)
    target_compile_definitions(Fake5HwTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
    target_link_libraries(Fake5HwTests PRIVATE juce::juce_audio_devices juce::juce_gui_basics juce::juce_recommended_config_flags)
endif()

# a picture of the editor, without a window (tools/snapshot.cpp): -DFAKE5_SNAPSHOT=ON
option(FAKE5_SNAPSHOT "build Fake5Shot, the editor's picture" OFF)
if(FAKE5_SNAPSHOT)
    juce_add_console_app(Fake5Shot PRODUCT_NAME "Fake5Shot")
    target_sources(Fake5Shot PRIVATE tools/snapshot.cpp swtd-remote/SwtdRemote.cpp swtd-hw/SwtdHw.cpp src/PluginProcessor.cpp src/PluginEditor.cpp src/ui/Look.cpp
        dsp/Engine.cpp dsp/Params.cpp dsp/Presets.cpp dsp/SyxImport.cpp)
    target_include_directories(Fake5Shot PRIVATE dsp src swtd-remote swtd-hw)
    target_compile_definitions(Fake5Shot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1
        JucePlugin_Build_Standalone=0)
    target_link_libraries(Fake5Shot PRIVATE Fake5Data juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
