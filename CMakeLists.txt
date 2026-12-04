cmake_minimum_required(VERSION 3.22)

project(CMDR VERSION 0.7.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(CMDR_BUILD_PLUGIN "Build the plugin (VST3 + standalone) with JUCE" ON)
option(CMDR_BUILD_TESTS "Build the automated tests" ON)

# ---------------------------------------------------------------------------
# Coeur de CMDR : moteur de commandes, réglages, écran ASCII.
# Sans JUCE, pour resservir dans l'appli autonome et la future version en
# ligne de commande.
# ---------------------------------------------------------------------------
add_library(cmdr_core STATIC
    src/core/Text.cpp
    src/core/Params.cpp
    src/core/Engine.cpp
    src/core/ArpNotes.cpp
    src/core/Monitor.cpp
    src/core/Pattern.cpp
    src/dsp/Arp.cpp
    src/dsp/Bass.cpp
    src/dsp/Kick.cpp
    src/dsp/Perc.cpp
    src/dsp/Sherm.cpp)
target_include_directories(cmdr_core PUBLIC src)
target_compile_definitions(cmdr_core PUBLIC CMDR_VERSION="${PROJECT_VERSION}")
if(MSVC)
    target_compile_options(cmdr_core PRIVATE /W4 /utf-8)
else()
    target_compile_options(cmdr_core PRIVATE -Wall -Wextra)
endif()

if(CMDR_BUILD_TESTS)
    enable_testing()
    add_executable(cmdr_tests tests/CoreTests.cpp)
    target_link_libraries(cmdr_tests PRIVATE cmdr_core)
    if(MSVC)
        target_compile_options(cmdr_tests PRIVATE /utf-8)
    endif()
    add_test(NAME cmdr_core_tests COMMAND cmdr_tests)
endif()

# ---------------------------------------------------------------------------
# Plugin
# ---------------------------------------------------------------------------
if(CMDR_BUILD_PLUGIN)
    include(FetchContent)

    # Dossier JUCE local possible : cmake -DCMDR_JUCE_DIR=chemin/vers/JUCE
    set(CMDR_JUCE_DIR "" CACHE PATH "Existing JUCE folder (otherwise downloaded automatically)")
    if(CMDR_JUCE_DIR)
        add_subdirectory(${CMDR_JUCE_DIR} juce)
    else()
        FetchContent_Declare(juce
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.4
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(juce)
    endif()

    # Sur Mac : aussi en Audio Unit (Logic, GarageBand ; Ableton lit les deux).
    if(APPLE)
        set(CMDR_FORMATS VST3 AU Standalone)
    else()
        set(CMDR_FORMATS VST3 Standalone)
    endif()

    juce_add_plugin(CMDR
        PRODUCT_NAME "CMDR"
        COMPANY_NAME "CMDR"
        BUNDLE_ID "fr.cmdr.cmdr"
        PLUGIN_MANUFACTURER_CODE Cmdr
        PLUGIN_CODE Cmd1
        FORMATS ${CMDR_FORMATS}
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        VST3_CATEGORIES Instrument Synth
        COPY_PLUGIN_AFTER_BUILD FALSE)

    # Police et dessins ASCII intégrés au plugin.
    # Un .txt ajouté dans ascii/ est pris en compte à la compilation suivante.
    file(GLOB CMDR_ASCII_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ascii/*.txt")
    juce_add_binary_data(cmdr_assets
        HEADER_NAME CmdrAssets.h
        NAMESPACE CmdrAssets
        SOURCES
            resources/fonts/DejaVuSansMono.ttf
            ${CMDR_ASCII_FILES})

    target_sources(CMDR PRIVATE
        src/plugin/PluginProcessor.cpp
        src/plugin/ToneSynth.cpp
        src/ui/PluginEditor.cpp
        src/ui/AsciiArt.cpp
        src/ui/MonitorWindow.cpp)

    target_compile_definitions(CMDR PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

    if(MSVC)
        target_compile_options(CMDR PRIVATE /utf-8)
    endif()

    target_link_libraries(CMDR
        PRIVATE
            cmdr_core
            cmdr_assets
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# Outil de développement : captures d'écran et extraits audio sans DAW.
if(CMDR_BUILD_PLUGIN AND CMDR_BUILD_TESTS)
    juce_add_console_app(cmdr_devtool PRODUCT_NAME "cmdr_devtool")
    target_sources(cmdr_devtool PRIVATE tools/DevTool.cpp)
    target_compile_definitions(cmdr_devtool PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(cmdr_devtool PRIVATE CMDR juce::juce_audio_formats)
    if(MSVC)
        target_compile_options(cmdr_devtool PRIVATE /utf-8)
    endif()
endif()
