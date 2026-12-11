#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

namespace MergeParams
{
    // Global & Chain Routing
    inline constexpr auto inputTrimId   = "input_trim";
    inline constexpr auto masterMixId   = "master_mix";
    inline constexpr auto ceilingId     = "output_ceiling";
    inline constexpr auto limiterOnId   = "limiter_on";
    inline constexpr auto chainOrderId  = "chain_order";
    inline constexpr auto hostBypassId  = "host_bypass";

    // Module 01: Time & Gate
    inline constexpr auto m1BypassId    = "m1_bypass";
    inline constexpr auto m1SensId      = "m1_sens";
    inline constexpr auto m1MixId       = "m1_mix";
    inline constexpr auto m1ThreshId    = "m1_thresh";
    inline constexpr auto m1GridId      = "m1_grid";
    inline constexpr auto m1DeclickId   = "m1_declick";
    inline constexpr auto m1TrigModeId  = "m1_trig_mode";
    inline constexpr auto m1PatternId   = "m1_pattern";

    // Module 02: Chord-Sway Pitch
    inline constexpr auto m2BypassId    = "m2_bypass";
    inline constexpr auto m2SensId      = "m2_sens";
    inline constexpr auto m2MixId       = "m2_mix";
    inline constexpr auto m2KeyId       = "m2_key";
    inline constexpr auto m2ScaleId     = "m2_scale";
    inline constexpr auto m2MidiFollowId= "m2_midi_follow";
    inline constexpr auto m2ContourId   = "m2_contour";
    inline constexpr auto m2GlideMsId   = "m2_glide_ms";
    inline constexpr auto m2PolyModeId  = "m2_poly_mode";

    // Module 03: Sidechain Pump
    inline constexpr auto m3BypassId    = "m3_bypass";
    inline constexpr auto m3SensId      = "m3_sens";
    inline constexpr auto m3MixId       = "m3_mix";
    inline constexpr auto m3RateId      = "m3_rate";
    inline constexpr auto m3SubSafeId   = "m3_sub_safe";
    inline constexpr auto m3SubDuckId   = "m3_sub_duck";
    inline constexpr auto m3TopDuckId   = "m3_top_duck";
    inline constexpr auto m3LookaheadId = "m3_lookahead";

    inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

        // Global
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{inputTrimId, 1}, "Input Trim", -24.0f, 24.0f, 0.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{masterMixId, 1}, "Master Mix", 0.0f, 1.0f, 1.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{ceilingId, 1}, "Output Ceiling", -12.0f, 0.0f, -0.3f));
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{limiterOnId, 1}, "Limiter", true));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{chainOrderId, 1}, "Chain Order",
            juce::StringArray{"M1->M2->M3", "M1->M3->M2", "M2->M1->M3", "M2->M3->M1", "M3->M1->M2", "M3->M2->M1"}, 0));

        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{hostBypassId, 1}, "Bypass", false));

        // Module 01
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{m1BypassId, 1}, "M01 Bypass", false));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m1SensId, 1}, "M01 Sensitivity", 0.0f, 1.0f, 0.65f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m1MixId, 1}, "M01 Mix", 0.0f, 1.0f, 0.85f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m1ThreshId, 1}, "M01 Transient Threshold", -48.0f, 0.0f, -18.0f));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m1GridId, 1}, "M01 Grid",
            juce::StringArray{"1/2 Bar", "1 Bar", "2 Bars", "4 Bars"}, 1));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m1DeclickId, 1}, "M01 De-Click (ms)", 0.0f, 10.0f, 4.0f));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m1TrigModeId, 1}, "M01 Trigger Mode",
            juce::StringArray{"Host Sync", "Transient", "MIDI Trig", "M02 Sustain Link"}, 1));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m1PatternId, 1}, "M01 Pattern",
            juce::StringArray{"Half-Speed", "Stutter 1/16", "Tape-Stop", "Reverse"}, 1));

        // Module 02
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{m2BypassId, 1}, "M02 Bypass", false));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m2SensId, 1}, "M02 Sensitivity", 0.0f, 1.0f, 0.72f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m2MixId, 1}, "M02 Mix", 0.0f, 1.0f, 1.0f));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m2KeyId, 1}, "M02 Key",
            juce::StringArray{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 0));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m2ScaleId, 1}, "M02 Scale",
            juce::StringArray{"Major", "Minor", "Dorian", "Pentatonic"}, 1));
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{m2MidiFollowId, 1}, "M02 MIDI Follow", true));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m2ContourId, 1}, "M02 Contour",
            juce::StringArray{"Sway & Bloom", "Anticipate Next", "Gravity Pull", "Fretless Slide"}, 0));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m2GlideMsId, 1}, "M02 Glide Speed (ms)", 50.0f, 800.0f, 240.0f));
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{m2PolyModeId, 1}, "M02 Poly Chord Mode", true));

        // Module 03
        params.push_back(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID{m3BypassId, 1}, "M03 Bypass", false));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m3SensId, 1}, "M03 Sensitivity", 0.0f, 1.0f, 0.80f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m3MixId, 1}, "M03 Mix", 0.0f, 1.0f, 0.90f));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m3RateId, 1}, "M03 Rate",
            juce::StringArray{"1/2", "1/4", "1/8", "1/16"}, 1));
        params.push_back(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{m3SubSafeId, 1}, "M03 Sub-Safe Crossover",
            juce::StringArray{"OFF", "80 Hz", "120 Hz", "160 Hz"}, 2));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m3SubDuckId, 1}, "M03 Sub Duck", 0.0f, 1.0f, 1.0f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m3TopDuckId, 1}, "M03 Top Duck", 0.0f, 1.0f, 0.55f));
        params.push_back(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{m3LookaheadId, 1}, "M03 Smoothing (ms)", 0.0f, 5.0f, 1.5f));

        return { params.begin(), params.end() };
    }
}
