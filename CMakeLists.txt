cmake_minimum_required(VERSION 3.24)
project(MERGE VERSION 2.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MERGE_BUILD_AAX "Build Avid AAX Native target (requires AAX SDK & PACE signing)" OFF)
option(MERGE_ENABLE_SANITIZERS "Enable ASan + UBSan for MergeTests" OFF)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment version")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal Binary architectures")
    endif()
endif()

include(FetchContent)

# 1. Pin JUCE to 8.0.12 (avoids 8.0.13/develop Direct2D multi-editor paint regression)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.12
    GIT_SHALLOW    TRUE
)

# 2. CLAP 1.2.10 support via clap-juce-extensions
FetchContent_Declare(
    clap_juce_extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
    GIT_TAG        main
    GIT_SHALLOW    TRUE
)

# 3. Catch2 for automated DSP & PDC contract verification
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(JUCE clap_juce_extensions Catch2)

# Configure plugin formats
set(MERGE_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND MERGE_FORMATS AU)
endif()
if(MERGE_BUILD_AAX)
    list(APPEND MERGE_FORMATS AAX)
endif()

juce_add_plugin(MERGE
    COMPANY_NAME                "Bespoke Audio"
    BUNDLE_ID                   "com.bespokeaudio.merge"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    PLUGIN_MANUFACTURER_CODE    Bspk
    PLUGIN_CODE                 Mrge
    AU_MAIN_TYPE                kAudioUnitType_MusicEffect # aumf
    FORMATS                     ${MERGE_FORMATS}
    PRODUCT_NAME                "MERGE"
)

# Add CLAP target (CLAP 1.2.10)
clap_juce_extensions_plugin(
    TARGET MERGE
    CLAP_ID "com.bespokeaudio.merge"
    CLAP_FEATURES audio-effect multi-effects pitch-shifter delay
)

target_sources(MERGE PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/DSP/SidechainPumpM03.h
    Source/DSP/MasterTruePeakLimiter.h
    Source/DSP/TimeGateM01.h
    Source/DSP/ChordSwayPitchM02.h
    Source/DSP/MergeEngine.h
    Source/UI/MergeLookAndFeel.h
    Source/UI/ChainPillBar.h
    Source/UI/InteractiveScopeComponent.h
)

target_include_directories(MERGE PUBLIC Source)

target_compile_definitions(MERGE PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    # Strictly omit legacy JucePlugin_MaxNumInputChannels so AU aumf multi-bus sidechain validates cleanly
)

target_link_libraries(MERGE PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(MSVC)
    target_compile_options(MERGE PRIVATE /utf-8)
endif()

#==============================================================================
# Automated DSP, PDC & State Contract Test Suite (ctest)
#==============================================================================
enable_testing()

add_executable(MergeTests
    Tests/SidechainPumpM03Tests.cpp
    Tests/MasterTruePeakLimiterTests.cpp
    Tests/TimeGateM01Tests.cpp
    Tests/ChordSwayPitchM02Tests.cpp
    Tests/MergeEngineTests.cpp
    Tests/ProcessorStateTests.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_include_directories(MergeTests PRIVATE Source)

target_compile_definitions(MergeTests PRIVATE
    JUCE_STANDALONE_APPLICATION=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)

target_link_libraries(MergeTests PRIVATE
    Catch2::Catch2WithMain
    juce::juce_audio_utils
    juce::juce_dsp
)

if(MERGE_ENABLE_SANITIZERS AND NOT MSVC)
    target_compile_options(MergeTests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(MergeTests PRIVATE -fsanitize=address,undefined)
endif()

if(MSVC)
    target_compile_options(MergeTests PRIVATE /utf-8)
endif()

include(CTest)
include(Catch)
catch_discover_tests(MergeTests)
