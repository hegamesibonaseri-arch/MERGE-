#include <catch2/catch_test_macros.hpp>
#include "DSP/TimeGateM01.h"

TEST_CASE("M01 HQ Kaiser Sinc Holds 18 kHz Within 0.2 dB at Worst-Case d = 0.5", "[M01][Resampler]")
{
    merge::dsp::PolyphaseKaiserResampler<32, 256> resampler(9.0);

    constexpr size_t N = 2048;
    std::vector<float> ring(N, 0.0f);
    for (size_t i = 0; i < N; ++i)
        ring[i] = std::sin(2.0f * juce::MathConstants<float>::pi * 18000.0f * static_cast<float>(i) / 48000.0f);

    double sumSq = 0.0;
    constexpr int count = 512;
    for (int i = 0; i < count; ++i)
    {
        const float y = resampler.read(ring.data(), N, 1024 + static_cast<size_t>(i), 64.5);
        sumSq += static_cast<double>(y) * static_cast<double>(y);
    }

    const double rmsDb = 20.0 * std::log10(std::sqrt(sumSq / count) / 0.70710678);
    REQUIRE(std::abs(rmsDb) < 0.2);
}

TEST_CASE("M01 Bit-Exact Bypass Null Test", "[M01][Bypass]")
{
    merge::dsp::TimeGateM01 m01;
    m01.prepare(48000.0, 512, 2);

    juce::AudioBuffer<float> buf(2, 512), ref(2, 512);
    for (int i = 0; i < 512; ++i)
    {
        const float s = std::sin(2.0f * juce::MathConstants<float>::pi * 440.0f * i / 48000.0f);
        buf.setSample(0, i, s); buf.setSample(1, i, s);
        ref.setSample(0, i, s); ref.setSample(1, i, s);
    }

    merge::dsp::TimeGateM01::Params p;
    p.bypassed = true;
    juce::MidiBuffer midi;
    merge::dsp::TimeGateM01::Telemetry tel;

    m01.processBlock(buf, midi, p, 120.0, 0.0, true, false, tel);
    buf.makeCopyOf(ref);
    m01.processBlock(buf, midi, p, 120.0, 0.0, true, false, tel);

    float maxErr = 0.0f;
    for (int i = 0; i < 512; ++i)
        maxErr = std::max(maxErr, std::abs(buf.getSample(0, i) - ref.getSample(0, i)));

    REQUIRE(maxErr == 0.0f);
}
