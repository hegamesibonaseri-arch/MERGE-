#include <catch2/catch_test_macros.hpp>
#include "DSP/ChordSwayPitchM02.h"

TEST_CASE("M02 Bypass Preserves Exact 20.0 ms Impulse Delay", "[M02][PDC]")
{
    merge::dsp::ChordSwayPitchM02 m02;
    m02.prepare(48000.0, 2048, 2);

    juce::AudioBuffer<float> buf(2, 2048);
    buf.clear();
    buf.setSample(0, 100, 1.0f);
    buf.setSample(1, 100, 1.0f);

    merge::dsp::ChordSwayPitchM02::Params p;
    p.bypassed = true;
    juce::MidiBuffer midi;
    merge::dsp::ChordSwayPitchM02::Telemetry tel;

    juce::AudioBuffer<float> silence(2, 512);
    silence.clear();
    m02.processBlock(silence, midi, p, true, tel);

    m02.processBlock(buf, midi, p, true, tel);

    int peakIdx = -1;
    for (int i = 0; i < 2048; ++i)
        if (buf.getSample(0, i) == 1.0f)
            peakIdx = i;

    REQUIRE(peakIdx == 100 + 960);
}

TEST_CASE("M02 Mid-Linked WSOLA Maintains Positive Stereo Correlation on Mono Input", "[M02][Stereo]")
{
    merge::dsp::ChordSwayPitchM02 m02;
    m02.prepare(48000.0, 4096, 2);

    juce::AudioBuffer<float> buf(2, 4096);
    for (int i = 0; i < 4096; ++i)
    {
        const float s = 0.5f * std::sin(2.0f * juce::MathConstants<float>::pi * 220.0f * i / 48000.0f);
        buf.setSample(0, i, s);
        buf.setSample(1, i, s);
    }

    merge::dsp::ChordSwayPitchM02::Params p;
    p.bypassed = false;
    p.harmonicMix = 1.0f;
    p.sensitivity = 1.0f;
    p.polyChordMode = true;

    juce::MidiBuffer midi;
    merge::dsp::ChordSwayPitchM02::Telemetry tel;
    m02.processBlock(buf, midi, p, true, tel);

    double dot = 0.0, eL = 1e-12, eR = 1e-12;
    for (int i = 2048; i < 4096; ++i)
    {
        const double l = buf.getSample(0, i);
        const double r = buf.getSample(1, i);
        dot += l * r;
        eL += l * l;
        eR += r * r;
    }
    const double corr = dot / std::sqrt(eL * eR);
    REQUIRE(corr > 0.99);
}
