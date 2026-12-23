cmake_minimum_required(VERSION 3.22)
project(MATTER VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Path to a JUCE checkout (8.x). Override with -DJUCE_DIR=/path/to/JUCE
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE" CACHE PATH "JUCE source directory")
add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)

option(MATTER_BUILD_TOOLS "Build snapshot / host test tools" ON)

set(MATTER_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND MATTER_FORMATS AU)
endif()

juce_add_plugin(MATTER
    COMPANY_NAME "MATTER Instruments"
    BUNDLE_ID com.matterinstruments.matter
    PLUGIN_MANUFACTURER_CODE Mttr
    PLUGIN_CODE Mtr1
    PRODUCT_NAME "MATTER"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    FORMATS ${MATTER_FORMATS})

target_sources(MATTER PRIVATE
    Source/Plugin/PluginProcessor.cpp
    Source/Plugin/PluginEditor.cpp)

target_include_directories(MATTER PRIVATE Source)

# Linux build hosts without X11 extension / ALSA headers still build the plug-in.
# On macOS / Windows these definitions are ignored.
set(MATTER_JUCE_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
if(UNIX AND NOT APPLE)
    option(MATTER_MINIMAL_LINUX_DEPS "Disable optional X11 extensions and ALSA (headless build hosts)" OFF)
    if(MATTER_MINIMAL_LINUX_DEPS)
        list(APPEND MATTER_JUCE_DEFS JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XSHM=0
                                     JUCE_USE_XRENDER=0 JUCE_USE_XCURSOR=0 JUCE_ALSA=0 JUCE_JACK=0)
    endif()
endif()

target_compile_definitions(MATTER PUBLIC ${MATTER_JUCE_DEFS})

target_link_libraries(MATTER
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

if(MATTER_BUILD_TOOLS)
    # Renders the editor (with live engine state) to a PNG — used for GUI review in CI.
    juce_add_gui_app(MatterSnapshot PRODUCT_NAME "MatterSnapshot")
    target_sources(MatterSnapshot PRIVATE Tools/Snapshot.cpp Source/Plugin/PluginProcessor.cpp Source/Plugin/PluginEditor.cpp)
    target_include_directories(MatterSnapshot PRIVATE Source)
    target_compile_definitions(MatterSnapshot PRIVATE ${MATTER_JUCE_DEFS} JucePlugin_Name="MATTER" JucePlugin_IsSynth=1
        JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0)
    target_link_libraries(MatterSnapshot PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

    # Loads the built VST3 through JUCE's hosting layer and exercises it like a DAW would.
    juce_add_console_app(MatterHostTest PRODUCT_NAME "MatterHostTest")
    target_sources(MatterHostTest PRIVATE Tools/HostTest.cpp)
    target_compile_definitions(MatterHostTest PRIVATE ${MATTER_JUCE_DEFS} JUCE_PLUGINHOST_VST3=1)
    target_link_libraries(MatterHostTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()

# ---- DSP / system test suites (plain C++, no JUCE) -------------------------------------
option(MATTER_BUILD_TESTS "Build the DSP and system test suites (ctest)" ON)
if(MATTER_BUILD_TESTS)
    enable_testing()
    set(MATTER_TEST_OUT "${CMAKE_CURRENT_SOURCE_DIR}/Tests/out")
    foreach(t proofs interaction_tests math_behaviour_tests recording_tests visualizer_tests preset_tests effects_tests)
        add_executable(matter_${t} Tests/${t}.cpp)
        target_include_directories(matter_${t} PRIVATE Source Tests)
        if(MSVC)
            target_compile_definitions(matter_${t} PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS NOMINMAX)
            target_compile_options(matter_${t} PRIVATE /O2 /bigobj /utf-8)
        else()
            target_compile_options(matter_${t} PRIVATE -O3)
        endif()
    endforeach()
    # proofs / interaction / math write their logs into a directory, the others into a file
    add_test(NAME proofs COMMAND matter_proofs ${MATTER_TEST_OUT} WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME interaction COMMAND matter_interaction_tests ${MATTER_TEST_OUT} WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME math_behaviour COMMAND matter_math_behaviour_tests ${MATTER_TEST_OUT} WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME recording COMMAND matter_recording_tests ${MATTER_TEST_OUT}/recording_results.tsv WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME visualizer COMMAND matter_visualizer_tests ${MATTER_TEST_OUT}/visualizer_results.tsv WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME presets COMMAND matter_preset_tests ${MATTER_TEST_OUT}/preset_results.tsv WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    add_test(NAME effects COMMAND matter_effects_tests ${MATTER_TEST_OUT}/effects_results.tsv WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
    set_tests_properties(proofs interaction math_behaviour recording visualizer presets effects PROPERTIES TIMEOUT 1800)
endif()
