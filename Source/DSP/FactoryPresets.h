#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include <vector>

struct MergePresetData
{
    juce::String name;
    juce::String category;
    int chainOrder = 0;
    float inputTrim = 0.0f;
    float masterMix = 1.0f;
    float ceiling = -0.3f;

    bool m1Bypass = false;
    float m1Sens = 0.65f;
    float m1Mix = 0.35f;
    int m1Grid = 1;
    float m1Declick = 4.0f;
    int m1TrigMode = 1;
    int m1Pattern = 1;

    bool m2Bypass = false;
    float m2Sens = 0.72f;
    float m2Mix = 1.0f;
    int m2Key = 0;
    int m2Scale = 1;
    bool m2MidiFollow = true;
    int m2Contour = 0;
    float m2GlideMs = 240.0f;
    bool m2PolyMode = true;

    bool m3Bypass = false;
    float m3Sens = 0.80f;
    float m3Mix = 0.90f;
    int m3Rate = 1;
    int m3SubSafe = 2;
    float m3SubDuck = 1.0f;
    float m3TopDuck = 0.55f;
    float m3Lookahead = 1.5f;

    bool limiterOn = true;
    float m1Thresh = -18.0f;
};

class MergePresetManager
{
public:
    static const std::vector<MergePresetData>& getPresets()
    {
        static const std::vector<MergePresetData> presets = {
            { "Harmonic Drift & Pump",   "Hybrid", 0, 0.0f, 1.00f, -0.3f,  false, 0.65f, 0.35f, 1, 4.0f, 1, 1,  false, 0.72f, 1.00f, 0, 1, true,  0, 240.0f, true,   false, 0.80f, 0.90f, 1, 2, 1.00f, 0.55f, 1.5f },
            { "Sustain Stutter Bloom",   "Hybrid", 2, 0.0f, 0.95f, -0.3f,  false, 0.85f, 0.75f, 1, 4.0f, 3, 1,  false, 0.78f, 0.55f, 5, 1, true,  1, 300.0f, false,  false, 0.65f, 0.75f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "Velvet Tape & Sidechain", "Hybrid", 0, 1.0f, 1.00f, -0.5f,  false, 0.20f, 1.00f, 2, 6.0f, 0, 2,  false, 0.60f, 0.80f, 3, 0, false, 3, 350.0f, true,   false, 0.60f, 0.80f, 1, 2, 0.90f, 0.40f, 2.0f },

            { "Neo-Soul Chord Glide",    "Pitch",  2, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  false, 0.82f, 1.00f, 8, 0, true,  0, 220.0f, true,   true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "Pedal Steel Anticipation","Pitch",  2, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  false, 0.70f, 1.00f, 7, 0, true,  1, 260.0f, false,  true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "Octave Shimmer Swell",    "Pitch",  3, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  false, 0.64f, 0.45f, 2, 1, false, 2, 350.0f, false,  true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },

            { "1/16 Transient Stutter",  "Time",   0, 0.0f, 1.00f, -0.3f,  false, 0.88f, 1.00f, 1, 4.0f, 1, 1,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "End-of-Bar Tape-Stop",    "Time",   0, 0.0f, 1.00f, -0.3f,  false, 0.00f, 1.00f, 1, 4.0f, 0, 2,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "Half-Speed Trap Flip",    "Time",   0, 1.5f, 0.85f, -0.3f,  false, 0.15f, 0.85f, 1, 4.0f, 0, 0,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   true,  0.00f, 0.00f, 1, 0, 1.00f, 1.00f, 1.5f },

            { "Sub-Safe House Duck",     "Pump",   0, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   false, 0.85f, 1.00f, 1, 2, 1.00f, 0.35f, 1.5f },
            { "Heavy Festival Pump",     "Pump",   0, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   false, 1.00f, 1.00f, 1, 0, 1.00f, 1.00f, 1.5f },
            { "UK Garage 2-Step Bounce", "Pump",   0, 0.0f, 1.00f, -0.3f,  true,  0.00f, 0.00f, 1, 4.0f, 0, 0,  true,  0.00f, 0.00f, 0, 1, false, 0, 200.0f, true,   false, 0.75f, 0.90f, 0, 2, 1.00f, 0.70f, 1.5f }
        };
        return presets;
    }

    static void applyPreset(juce::AudioProcessorValueTreeState& apvts, int index)
    {
        const auto& list = getPresets();
        if (index < 0 || index >= static_cast<int>(list.size()))
            return;

        const auto& p = list[static_cast<size_t>(index)];

        auto setParam01 = [&](const char* id, float norm01)
        {
            if (auto* param = apvts.getParameter(id))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, norm01));
                param->endChangeGesture();
            }
        };

        auto setFloat = [&](const char* id, float val)
        {
            if (auto* param = apvts.getParameter(id))
                setParam01(id, param->convertTo0to1(val));
        };

        auto setBool = [&](const char* id, bool val)
        {
            setParam01(id, val ? 1.0f : 0.0f);
        };

        auto setChoice = [&](const char* id, int choiceIdx)
        {
            if (auto* param = apvts.getParameter(id))
                setParam01(id, param->convertTo0to1(static_cast<float>(choiceIdx)));
        };

        setChoice(MergeParams::chainOrderId, p.chainOrder);
        setFloat(MergeParams::inputTrimId, p.inputTrim);
        setFloat(MergeParams::masterMixId, p.masterMix);
        setFloat(MergeParams::ceilingId, p.ceiling);
        setBool(MergeParams::limiterOnId, p.limiterOn);

        setBool(MergeParams::m1BypassId, p.m1Bypass);
        setFloat(MergeParams::m1SensId, p.m1Sens);
        setFloat(MergeParams::m1MixId, p.m1Mix);
        setFloat(MergeParams::m1ThreshId, p.m1Thresh);
        setChoice(MergeParams::m1GridId, p.m1Grid);
        setFloat(MergeParams::m1DeclickId, p.m1Declick);
        setChoice(MergeParams::m1TrigModeId, p.m1TrigMode);
        setChoice(MergeParams::m1PatternId, p.m1Pattern);

        setBool(MergeParams::m2BypassId, p.m2Bypass);
        setFloat(MergeParams::m2SensId, p.m2Sens);
        setFloat(MergeParams::m2MixId, p.m2Mix);
        setChoice(MergeParams::m2KeyId, p.m2Key);
        setChoice(MergeParams::m2ScaleId, p.m2Scale);
        setBool(MergeParams::m2MidiFollowId, p.m2MidiFollow);
        setChoice(MergeParams::m2ContourId, p.m2Contour);
        setFloat(MergeParams::m2GlideMsId, p.m2GlideMs);
        setBool(MergeParams::m2PolyModeId, p.m2PolyMode);

        setBool(MergeParams::m3BypassId, p.m3Bypass);
        setFloat(MergeParams::m3SensId, p.m3Sens);
        setFloat(MergeParams::m3MixId, p.m3Mix);
        setChoice(MergeParams::m3RateId, p.m3Rate);
        setChoice(MergeParams::m3SubSafeId, p.m3SubSafe);
        setFloat(MergeParams::m3SubDuckId, p.m3SubDuck);
        setFloat(MergeParams::m3TopDuckId, p.m3TopDuck);
        setFloat(MergeParams::m3LookaheadId, p.m3Lookahead);
    }
};
