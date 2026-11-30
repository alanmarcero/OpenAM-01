# The MPC skin's renderer: the VST3's own panel and art (src/PluginEditor.cpp, src/ui/Look.cpp) on the MPC's pages, every control cut out at every
# value it can take (film strips, button images, LED rows), with a manifest for make_skin.py.
#   cmake -S mpc/skin -B build-skin -DFAKE5_JUCE_DIR=/path/to/JUCE && cmake --build build-skin
#   build-skin/fake5_skin_render_artefacts/Release/fake5_skin_render mpc/build/skin-render
#   python3 mpc/skin/make_skin.py mpc/build/skin-render mpc/plugin/skins
# (Only when the pages change: the result, mpc/plugin/skins/, is kept in the repository.)
cmake_minimum_required(VERSION 3.22)
project(Fake5SkinRender VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(FAKE5_JUCE_DIR "" CACHE PATH "a JUCE checkout (empty: from GitHub)")
if(FAKE5_JUCE_DIR)
    add_subdirectory(${FAKE5_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.9 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

set(R ${CMAKE_CURRENT_SOURCE_DIR}/../..)
juce_add_console_app(fake5_skin_render PRODUCT_NAME "fake5_skin_render")
juce_add_binary_data(Fake5SkinData SOURCES
    ${R}/fonts/FiraSans-SemiBold.ttf
    ${R}/fonts/FiraSans-Bold.ttf
    ${R}/fonts/FiraSans-ExtraBold.ttf
    ${R}/fonts/AnonymousPro-Bold.ttf
    ${R}/res/swtdr34mz-tag.png
    ${R}/swtd-hw/synths/sequential-take-5.json)
target_sources(fake5_skin_render PRIVATE render_skin.cpp ${R}/src/ui/Look.cpp ${R}/swtd-remote/SwtdRemote.cpp ${R}/swtd-hw/SwtdHw.cpp ${R}/src/PluginProcessor.cpp
    ${R}/src/PluginEditor.cpp ${R}/dsp/Engine.cpp ${R}/dsp/Params.cpp ${R}/dsp/Presets.cpp ${R}/dsp/SyxImport.cpp)
target_include_directories(fake5_skin_render PRIVATE ${R}/dsp ${R}/src ${R}/swtd-remote ${R}/swtd-hw)
target_compile_definitions(fake5_skin_render PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_ALSA=0 JUCE_JACK=0 JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0
    JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XSHM=0 JUCE_USE_XRENDER=0 JUCE_USE_XCURSOR=0
    JUCE_MODAL_LOOPS_PERMITTED=0 JUCE_STANDALONE_APPLICATION=1 JucePlugin_Build_Standalone=0)
target_link_libraries(fake5_skin_render PRIVATE Fake5SkinData juce::juce_audio_utils juce::juce_recommended_config_flags)
