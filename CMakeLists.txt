cmake_minimum_required(VERSION 3.22)

# macOS: universal binary + deployment target must be set before project()
if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment version")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
endif()

project(MERGE VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: static CRT so end users do not need the VC++ redistributable
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(MERGE_BUILD_CLAP "Build CLAP plugin format via clap-juce-extensions" ON)
option(MERGE_COPY_PLUGIN_AFTER_BUILD "Copy built plugins into the system plugin folders (may need admin rights)" OFF)
option(MERGE_BUILD_TESTS "Build the headless DSP / state self-test runner" ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

if(MERGE_BUILD_CLAP)
    # clap-juce-extensions publishes no semver tags matching 1.x; pin an exact commit on main.
    FetchContent_Declare(
        clap-juce-extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        6da5b6dc5b3c342c99409410c2251c3f95a0b761
    )
    FetchContent_MakeAvailable(clap-juce-extensions)
endif()

juce_add_plugin(MERGE
    COMPANY_NAME "Bespoke Audio"
    BUNDLE_ID "com.bespokeaudio.merge"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${MERGE_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Bspk
    PLUGIN_CODE Mrge
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "MERGE"
    VST3_CATEGORIES Fx "Pitch Shift" Dynamics
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "MERGE needs audio input access to process live audio in standalone mode."
)

if(MERGE_BUILD_CLAP)
    clap_juce_extensions_plugin(TARGET MERGE
        CLAP_ID "com.bespokeaudio.merge"
        CLAP_FEATURES audio-effect multi-effects pitch-shifter
    )
endif()

set(MERGE_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/DSP/Parameters.h
    Source/DSP/LockFreeTelemetry.h
    Source/DSP/FactoryPresets.h
    Source/DSP/TimeGateEngine.h
    Source/DSP/ChordSwayEngine.h
    Source/DSP/SidechainPumpEngine.h
    Source/UI/MergeLookAndFeel.h
    Source/UI/UnifiedScopeComponent.h
    Source/UI/PluginEditor.h
    Source/UI/PluginEditor.cpp
)
target_sources(MERGE PRIVATE ${MERGE_SOURCES})

target_compile_definitions(MERGE PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(MERGE PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(MERGE_BUILD_TESTS)
    juce_add_console_app(MERGE_Tests PRODUCT_NAME "MERGE Tests")

    target_sources(MERGE_Tests PRIVATE
        Tests/MergeSelfTest.cpp
        Source/PluginProcessor.cpp
        Source/UI/PluginEditor.cpp
    )

    target_compile_definitions(MERGE_Tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_Name="MERGE"
    )

    target_include_directories(MERGE_Tests PRIVATE Source)

    target_link_libraries(MERGE_Tests PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )

    enable_testing()
    add_test(NAME MergeSelfTest COMMAND MERGE_Tests)
endif()
