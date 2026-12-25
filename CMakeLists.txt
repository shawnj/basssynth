cmake_minimum_required(VERSION 3.25)

# Apple silicon, macOS 13+. Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS version")

project(BassSynth VERSION 0.3.0 LANGUAGES C CXX)

# The version shown in the app. CI sets it to the release number (for example
# 0.3.7) so the app matches its GitHub Release; local builds use the one above.
# To start a new release series, change MAJOR.MINOR in project() above.
if(NOT BASSSYNTH_VERSION)
    set(BASSSYNTH_VERSION "${PROJECT_VERSION}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BASSSYNTH_BUILD_APP "Build the JUCE application" ON)
option(BASSSYNTH_BUILD_TESTS "Build the engine unit tests" ON)

# ---------------------------------------------------------------------------
# Engine core: plain C++ with no JUCE dependency, so it is easy to unit test.
# ---------------------------------------------------------------------------
include(FetchContent)

add_library(basssynth_core INTERFACE)
target_include_directories(basssynth_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

if(BASSSYNTH_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(NOT BASSSYNTH_BUILD_APP)
    return()
endif()

# ---------------------------------------------------------------------------
# JUCE (AGPLv3). Pinned to a release tag; use -DJUCE_SOURCE_DIR=<path> to point
# at a local checkout instead of downloading.
# ---------------------------------------------------------------------------
set(JUCE_SOURCE_DIR "" CACHE PATH "Optional local JUCE checkout")
if(JUCE_SOURCE_DIR)
    add_subdirectory(${JUCE_SOURCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.6
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_gui_app(BassSynth
    PRODUCT_NAME "BassSynth"
    VERSION "${BASSSYNTH_VERSION}"
    COMPANY_NAME "BassSynth"
    BUNDLE_ID "io.github.shawnj.basssynth"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/icon-1024.png"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

# Shared by the app and the plugin.
set(BASSSYNTH_SHARED_SOURCES
    src/AppSettings.cpp
    src/engine/SynthEngine.cpp
    src/engine/PatternExporter.cpp
    src/project/Project.cpp
    src/session/SynthSession.cpp
    src/ui/EffectsPanel.cpp
    src/ui/ExportComponent.cpp
    src/ui/MidiMapEditor.cpp
    src/ui/PatternEditor.cpp
    src/ui/SynthPanel.cpp
    src/ui/SynthView.cpp
    src/ui/TransportBar.cpp)

target_sources(BassSynth PRIVATE
    ${BASSSYNTH_SHARED_SOURCES}
    src/Main.cpp
    src/MainComponent.cpp
    src/ui/SettingsComponent.cpp)

target_include_directories(BassSynth PRIVATE src)

target_compile_definitions(BassSynth PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:BassSynth,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:BassSynth,JUCE_VERSION>")

target_link_libraries(BassSynth
    PRIVATE
        basssynth_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# VST3 plugin: the same synth as an instrument for a DAW.
#
# DAWs find the plugin in saved projects by the two codes below, so they must
# never change.
# ---------------------------------------------------------------------------
juce_add_plugin(BassSynthPlugin
    PRODUCT_NAME "BassSynth"
    VERSION "${BASSSYNTH_VERSION}"
    COMPANY_NAME "BassSynth"
    BUNDLE_ID "io.github.shawnj.basssynth.plugin"
    PLUGIN_MANUFACTURER_CODE Shnj
    PLUGIN_CODE Bsy1
    FORMATS VST3
    VST3_CATEGORIES Instrument Synth
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(BassSynthPlugin PRIVATE
    ${BASSSYNTH_SHARED_SOURCES}
    src/plugin/PluginEditor.cpp
    src/plugin/PluginProcessor.cpp)

target_include_directories(BassSynthPlugin PRIVATE src)

target_compile_definitions(BassSynthPlugin PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(BassSynthPlugin
    PRIVATE
        basssynth_core
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Tests that need JUCE (file formats, JSON) live here rather than in tests/.
# ---------------------------------------------------------------------------
if(BASSSYNTH_BUILD_TESTS)
    juce_add_console_app(basssynth_project_tests PRODUCT_NAME "basssynth_project_tests")
    target_sources(basssynth_project_tests PRIVATE
        tests/project_tests.cpp
        src/project/Project.cpp)
    target_include_directories(basssynth_project_tests PRIVATE src)
    target_compile_definitions(basssynth_project_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(basssynth_project_tests
        PRIVATE
            basssynth_core
            juce::juce_core
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME project_tests COMMAND basssynth_project_tests)

    juce_add_console_app(basssynth_export_tests PRODUCT_NAME "basssynth_export_tests")
    target_sources(basssynth_export_tests PRIVATE
        tests/export_tests.cpp
        src/engine/PatternExporter.cpp
        src/engine/SynthEngine.cpp)
    target_include_directories(basssynth_export_tests PRIVATE src src/engine)
    target_compile_definitions(basssynth_export_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(basssynth_export_tests
        PRIVATE
            basssynth_core
            juce::juce_audio_formats
            juce::juce_events
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME export_tests COMMAND basssynth_export_tests)

    juce_add_console_app(basssynth_plugin_tests PRODUCT_NAME "basssynth_plugin_tests")
    target_sources(basssynth_plugin_tests PRIVATE
        tests/plugin_tests.cpp
        ${BASSSYNTH_SHARED_SOURCES}
        src/plugin/PluginEditor.cpp
        src/plugin/PluginProcessor.cpp)
    target_include_directories(basssynth_plugin_tests PRIVATE src)
    target_compile_definitions(basssynth_plugin_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(basssynth_plugin_tests
        PRIVATE
            basssynth_core
            juce::juce_audio_utils
            juce::juce_audio_formats
            juce::juce_audio_processors
            juce::juce_gui_extra
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    add_test(NAME plugin_tests COMMAND basssynth_plugin_tests)
endif()
