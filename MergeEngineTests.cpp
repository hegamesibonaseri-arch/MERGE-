#include <catch2/catch_test_macros.hpp>
#include "DSP/MergeEngine.h"

TEST_CASE("All 6 Serial Permutations Maintain Exact 24.0 ms Impulse Latency", "[Engine][PDC]")
{
    for (int r = 0; r < 6; ++r)
    {
        merge::dsp::MergeEngine engine;
        engine.prepare(48000.0, 2048, 2);

        merge::dsp::MergeEngine::MasterParams p;
        p.routing = static_cast<merge::dsp::MergeEngine::RoutingOrder>(r);
        p.masterMix = 1.0f;
        p.m01.bypassed = true;
        p.m02.bypassed = true;
        p.m03.bypassed = true;
        p.limiterEnabled = false;

        juce::MidiBuffer midi;
        juce::AudioBuffer<float> settle(2, 512);
        settle.clear();
        engine.processBlock(settle, nullptr, midi, p, 120.0, 0.0, true);

        juce::AudioBuffer<float> buf(2, 2048);
        buf.clear();
        buf.setSample(0, 100, 1.0f);
        buf.setSample(1, 100, 1.0f);

        engine.processBlock(buf, nullptr, midi, p, 120.0, 0.0, true);

        int peakIdx = -1;
        for (int i = 0; i < 2048; ++i)
            if (buf.getSample(0, i) == 1.0f)
                peakIdx = i;

        REQUIRE(peakIdx == 100 + 1152);
    }
}

TEST_CASE("Master Mix 0% Outputs Bit-Exact 24 ms Delayed Raw Dry Even With +12 dB Trim", "[Engine][Null]")
{
    merge::dsp::MergeEngine engine;
    engine.prepare(48000.0, 2048, 2);

    merge::dsp::MergeEngine::MasterParams p;
    p.inputTrimDb = 12.0f;
    p.masterMix = 0.0f;
    p.m01.bypassed = false;
    p.m02.bypassed = false;
    p.m03.bypassed = false;

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> settle(2, 512);
    settle.clear();
    engine.processBlock(settle, nullptr, midi, p, 120.0, 0.0, true);

    juce::AudioBuffer<float> buf(2, 2048);
    buf.clear();
    buf.setSample(0, 50, 0.75f);
    buf.setSample(1, 50, 0.75f);

    engine.processBlock(buf, nullptr, midi, p, 120.0, 0.0, true);

    REQUIRE(buf.getSample(0, 50 + 1152) == 0.75f);
    REQUIRE(buf.getSample(1, 50 + 1152) == 0.75f);
}
