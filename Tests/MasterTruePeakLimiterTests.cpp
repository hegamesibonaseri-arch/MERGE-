#include <catch2/catch_test_macros.hpp>
#include "DSP/MasterTruePeakLimiter.h"

TEST_CASE("PDC Budget Sums to Exact 24 ms Across All Sample Rates", "[PDC]")
{
    constexpr double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 };
    for (double sr : rates)
    {
        const auto b = merge::dsp::PdcBudget::compute(sr);
        REQUIRE(b.m02Samples + b.limiterSamples == b.totalSamples);
        REQUIRE(b.totalSamples == static_cast<int>(std::llround(0.024 * sr)));
    }
}

TEST_CASE("Limiter Preserves Exact 4.0 ms Impulse Delay When Bypassed", "[Limiter][PDC]")
{
    merge::dsp::MasterTruePeakLimiter lim;
    lim.prepare(48000.0, 2);

    juce::AudioBuffer<float> buf(2, 512);
    buf.clear();
    buf.setSample(0, 10, 1.0f);
    buf.setSample(1, 10, 1.0f);

    merge::dsp::MasterTruePeakLimiter::Telemetry tel;
    lim.processBlock(buf, -1.0f, false, tel);

    int peakIdx = -1;
    for (int i = 0; i < 512; ++i)
        if (buf.getSample(0, i) == 1.0f)
            peakIdx = i;

    REQUIRE(peakIdx == 10 + 192);
}

TEST_CASE("Limiter Clamps Worst-Case Inter-Sample Peak Burst Below Ceiling", "[Limiter][TruePeak]")
{
    merge::dsp::MasterTruePeakLimiter lim;
    lim.prepare(48000.0, 2);

    juce::AudioBuffer<float> buf(2, 1024);
    for (int i = 0; i < 1024; ++i)
    {
        const float s = (i % 4 == 0 || i % 4 == 1) ? 1.0f : -1.0f;
        buf.setSample(0, i, s);
        buf.setSample(1, i, s);
    }

    merge::dsp::MasterTruePeakLimiter::Telemetry tel;
    lim.processBlock(buf, -1.0f, true, tel);

    REQUIRE(tel.gainReductionDb < -3.5f);
    REQUIRE(tel.outputTruePeakDbTP <= -0.95f);
}
