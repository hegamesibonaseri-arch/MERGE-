#include <catch2/catch_test_macros.hpp>
#include "DSP/SidechainPumpM03.h"

TEST_CASE("M03 Bit-Exact Bypass Null Test", "[M03][Bypass]")
{
    merge::dsp::SidechainPumpM03 m03;
    m03.prepare(48000.0, 512, 2);

    juce::AudioBuffer<float> buf(2, 512), ref(2, 512);
    for (int i = 0; i < 512; ++i)
    {
        const float s = std::sin(2.0f * juce::MathConstants<float>::pi * 120.0f * i / 48000.0f);
        buf.setSample(0, i, s); buf.setSample(1, i, s);
        ref.setSample(0, i, s); ref.setSample(1, i, s);
    }

    merge::dsp::SidechainPumpM03::Params p;
    p.bypassed = true;
    p.crossoverIndex = 2;
    merge::dsp::SidechainPumpM03::Telemetry tel;

    m03.processBlock(buf, nullptr, p, 120.0, 0.0, true, tel);
    buf.makeCopyOf(ref);
    m03.processBlock(buf, nullptr, p, 120.0, 0.0, true, tel);

    float maxErr = 0.0f;
    for (int i = 0; i < 512; ++i)
        maxErr = std::max(maxErr, std::abs(buf.getSample(0, i) - ref.getSample(0, i)));

    REQUIRE(maxErr == 0.0f);
}

TEST_CASE("M03 Dynamic Phase Idle 50% Parallel Mix Has Zero 120 Hz Notch", "[M03][Phase]")
{
    merge::dsp::SidechainPumpM03 m03;
    m03.prepare(48000.0, 4096, 2);

    juce::AudioBuffer<float> buf(2, 4096);
    for (int i = 0; i < 4096; ++i)
    {
        const float s = std::sin(2.0f * juce::MathConstants<float>::pi * 120.0f * i / 48000.0f);
        buf.setSample(0, i, s);
        buf.setSample(1, i, s);
    }

    merge::dsp::SidechainPumpM03::Params p;
    p.bypassed = false;
    p.sensitivity = 0.0f;
    p.mix = 0.5f;
    p.crossoverIndex = 2;
    merge::dsp::SidechainPumpM03::Telemetry tel;

    m03.processBlock(buf, nullptr, p, 120.0, 0.0, true, tel);

    double sumSq = 0.0;
    for (int i = 2048; i < 4096; ++i)
        sumSq += buf.getSample(0, i) * buf.getSample(0, i);
    const double rmsDb = 20.0 * std::log10(std::sqrt(sumSq / 2048.0) / 0.70710678);

    REQUIRE(std::abs(rmsDb) < 0.05);
}
