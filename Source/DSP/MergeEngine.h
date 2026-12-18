#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "TimeGateM01.h"
#include "ChordSwayPitchM02.h"
#include "SidechainPumpM03.h"
#include "MasterTruePeakLimiter.h"
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
#include <algorithm>

namespace merge::dsp
{

/**
 * Lock-free, cache-line-padded SPSC ring buffer for Audio -> UI oscilloscope telemetry.
 */
template <typename T, size_t Capacity>
class LockFreeSpscQueue
{
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of 2");

public:
    bool push(const T& item) noexcept
    {
        const size_t w = writeIdx.load(std::memory_order_relaxed);
        const size_t nextW = (w + 1) & (Capacity - 1);
        if (nextW == readIdx.load(std::memory_order_acquire))
            return false;

        buffer[w] = item;
        writeIdx.store(nextW, std::memory_order_release);
        return true;
    }

    bool pop(T& outItem) noexcept
    {
        const size_t r = readIdx.load(std::memory_order_relaxed);
        if (r == writeIdx.load(std::memory_order_acquire))
            return false;

        outItem = buffer[r];
        readIdx.store((r + 1) & (Capacity - 1), std::memory_order_release);
        return true;
    }

    void reset() noexcept
    {
        writeIdx.store(0, std::memory_order_relaxed);
        readIdx.store(0, std::memory_order_relaxed);
    }

private:
    alignas(64) std::atomic<size_t> writeIdx { 0 };
    alignas(64) std::atomic<size_t> readIdx { 0 };
    std::array<T, Capacity> buffer {};
};

struct ScopeTelemetryFrame
{
    float audioPeak = 0.0f;
    float extScPeak = 0.0f;
    float m01OffsetMs = 0.0f;
    float m01Phase = 0.0f;
    float m02Semitones = 0.0f;
    float m03PeakGrDb = 0.0f;
    float m03Phase = 0.0f;
    float limiterGrDb = 0.0f;
    float outputPeakDb = -100.0f;
    float outputTruePeakDbTP = -100.0f;
    bool midiInActive = false;
    bool extScActive = false;
    bool m01GridLocked = true;
};

/**
 * MERGE v2.0 Master DSP Engine
 * Wires M01, M02, M03 across all 6 serial permutations with constant 24.0 ms PDC,
 * bit-exact Master Mix 0% / Host Bypass, and lock-free SPSC oscilloscope telemetry.
 */
class MergeEngine
{
public:
    enum class RoutingOrder : int
    {
        M1_M2_M3 = 0,
        M1_M3_M2 = 1,
        M2_M1_M3 = 2,
        M2_M3_M1 = 3,
        M3_M1_M2 = 4,
        M3_M2_M1 = 5
    };

    struct MasterParams
    {
        RoutingOrder routing = RoutingOrder::M1_M2_M3;
        float inputTrimDb = 0.0f;
        float masterMix = 1.0f;
        float ceilingDbTP = -0.3f;
        bool limiterEnabled = true;
        TimeGateM01::Params m01;
        ChordSwayPitchM02::Params m02;
        SidechainPumpM03::Params m03;
    };

    void prepare(double newSampleRate, int maxBlockSize, int numChannels)
    {
        sampleRate = std::max(1.0, newSampleRate);
        maxChannels = std::min(numChannels, 2);
        const int safeMaxBlock = std::max(maxBlockSize, 4096);

        budget = PdcBudget::compute(sampleRate);

        m01.prepare(sampleRate, safeMaxBlock, maxChannels);
        m02.prepare(sampleRate, safeMaxBlock, maxChannels);
        m03.prepare(sampleRate, safeMaxBlock, maxChannels);
        limiter.prepare(sampleRate, maxChannels);

        dryDelaySize = static_cast<size_t>(budget.totalSamples + 16);
        for (int ch = 0; ch < 2; ++ch)
            dryDelayLine[ch].assign(dryDelaySize, 0.0f);
        dryWritePos = 0;

        dryBlockScratch.setSize(maxChannels, safeMaxBlock, false, true, true);

        inputTrimRamp.reset(sampleRate, 0.005);
        masterMixRamp.reset(sampleRate, 0.005);
        routeFadeSamplesTotal = std::max(1, static_cast<int>(0.008 * sampleRate));
        routeFadeRemaining = 0;
        lastRouting = RoutingOrder::M1_M2_M3;
        lastM02Sustain = false;

        telemetryQueue.reset();
    }

    int getTotalLatencySamples() const noexcept { return budget.totalSamples; }

    void updateM01SplineFromUI(const std::array<float, TimeGateM01::kLutSize>& lut) noexcept
    {
        m01.updateSplineCurveFromUI(lut);
    }

    void updateM03SplineFromUI(const std::array<float, SidechainPumpM03::kLutSize>& lut) noexcept
    {
        m03.updateSplineCurveFromUI(lut);
    }

    bool popTelemetry(ScopeTelemetryFrame& outFrame) noexcept
    {
        return telemetryQueue.pop(outFrame);
    }

    void processBlockBypassed(juce::AudioBuffer<float>& mainBuffer) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = mainBuffer.getNumSamples();
        const int numCh = std::min(mainBuffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0 || dryDelaySize == 0)
            return;

        float outPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const size_t readPos = (dryWritePos + dryDelaySize - static_cast<size_t>(budget.totalSamples)) % dryDelaySize;
            for (int ch = 0; ch < numCh; ++ch)
            {
                float s = mainBuffer.getSample(ch, i);
                if (!std::isfinite(s)) s = 0.0f;
                dryDelayLine[ch][dryWritePos] = s;
                const float outS = dryDelayLine[ch][readPos];
                outPeak = std::max(outPeak, std::abs(outS));
                mainBuffer.setSample(ch, i, outS);
            }
            if (++dryWritePos >= dryDelaySize)
                dryWritePos = 0;
        }

        ScopeTelemetryFrame frame;
        frame.audioPeak = outPeak;
        frame.outputPeakDb = 20.0f * std::log10(std::max(outPeak, 1e-5f));
        frame.outputTruePeakDbTP = frame.outputPeakDb;
        telemetryQueue.push(frame);
    }

    void processBlock(juce::AudioBuffer<float>& mainBuffer,
                      const juce::AudioBuffer<float>* extScBuffer,
                      const juce::MidiBuffer& midi,
                      const MasterParams& params,
                      double hostBpm,
                      double hostPpq,
                      bool hostIsPlaying) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = mainBuffer.getNumSamples();
        const int numCh = std::min(mainBuffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0 || numSamples > dryBlockScratch.getNumSamples())
            return;

        float blockAudioPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const size_t readPos = (dryWritePos + dryDelaySize - static_cast<size_t>(budget.totalSamples)) % dryDelaySize;
            for (int ch = 0; ch < numCh; ++ch)
            {
                float raw = mainBuffer.getSample(ch, i);
                if (!std::isfinite(raw)) raw = 0.0f;
                blockAudioPeak = std::max(blockAudioPeak, std::abs(raw));

                dryDelayLine[ch][dryWritePos] = raw;
                dryBlockScratch.setSample(ch, i, dryDelayLine[ch][readPos]);
                mainBuffer.setSample(ch, i, raw);
            }
            if (++dryWritePos >= dryDelaySize)
                dryWritePos = 0;
        }

        if (params.routing != lastRouting)
        {
            lastRouting = params.routing;
            routeFadeRemaining = routeFadeSamplesTotal;
        }

        const float trimLin = std::pow(10.0f, std::clamp(params.inputTrimDb, -24.0f, 24.0f) / 20.0f);
        inputTrimRamp.setTargetValue(trimLin);
        for (int i = 0; i < numSamples; ++i)
        {
            const float g = inputTrimRamp.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
                mainBuffer.setSample(ch, i, mainBuffer.getSample(ch, i) * g);
        }

        static constexpr std::array<std::array<int, 3>, 6> kPermutations {{
            { 1, 2, 3 },
            { 1, 3, 2 },
            { 2, 1, 3 },
            { 2, 3, 1 },
            { 3, 1, 2 },
            { 3, 2, 1 }
        }};

        TimeGateM01::Telemetry t01 {};
        ChordSwayPitchM02::Telemetry t02 {};
        SidechainPumpM03::Telemetry t03 {};

        const auto& order = kPermutations[static_cast<size_t>(std::clamp(static_cast<int>(params.routing), 0, 5))];
        for (int modId : order)
        {
            if (modId == 1)
                m01.processBlock(mainBuffer, midi, params.m01, hostBpm, hostPpq, hostIsPlaying, lastM02Sustain, t01);
            else if (modId == 2)
            {
                m02.processBlock(mainBuffer, midi, params.m02, hostIsPlaying, t02);
                lastM02Sustain = t02.sustainActive;
            }
            else if (modId == 3)
                m03.processBlock(mainBuffer, extScBuffer, params.m03, hostBpm, hostPpq, hostIsPlaying, t03);
        }

        MasterTruePeakLimiter::Telemetry tLim {};
        limiter.processBlock(mainBuffer, params.ceilingDbTP, params.limiterEnabled, tLim);

        masterMixRamp.setTargetValue(std::clamp(params.masterMix, 0.0f, 1.0f));

        const bool isPureDry = (params.masterMix == 0.0f && !masterMixRamp.isSmoothing()
                                && masterMixRamp.getCurrentValue() == 0.0f);

        float postMixPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float mix = masterMixRamp.getNextValue();
            float routeGain = 1.0f;
            if (routeFadeRemaining > 0)
            {
                const float u = 1.0f - (static_cast<float>(routeFadeRemaining)
                                        / static_cast<float>(routeFadeSamplesTotal));
                routeGain = std::sin(juce::MathConstants<float>::halfPi * u);
                --routeFadeRemaining;
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                const float dry = dryBlockScratch.getSample(ch, i);
                float finalOut = dry;
                if (!isPureDry)
                {
                    const float wet = mainBuffer.getSample(ch, i) * routeGain;
                    finalOut = dry * (1.0f - mix) + wet * mix;
                }
                mainBuffer.setSample(ch, i, finalOut);
                postMixPeak = std::max(postMixPeak, std::abs(finalOut));
            }
        }

        ScopeTelemetryFrame frame;
        frame.audioPeak = blockAudioPeak;
        frame.extScPeak = t03.extScPeak;
        frame.m01OffsetMs = t01.currentOffsetMs;
        frame.m01Phase = t01.cyclePhase;
        frame.m02Semitones = t02.currentSemitones;
        frame.m03PeakGrDb = t03.peakGrDb;
        frame.m03Phase = t03.phase;
        frame.limiterGrDb = tLim.gainReductionDb;
        frame.outputPeakDb = 20.0f * std::log10(std::max(postMixPeak, 1e-5f));
        frame.outputTruePeakDbTP = isPureDry ? frame.outputPeakDb : tLim.outputTruePeakDbTP;
        frame.midiInActive = t02.midiInActive;
        frame.extScActive = t03.extScActive;
        frame.m01GridLocked = t01.gridLocked;

        telemetryQueue.push(frame);
    }

private:
    double sampleRate = 48000.0;
    int maxChannels = 2;
    PdcBudget budget;

    TimeGateM01 m01;
    ChordSwayPitchM02 m02;
    SidechainPumpM03 m03;
    MasterTruePeakLimiter limiter;

    std::array<std::vector<float>, 2> dryDelayLine;
    size_t dryDelaySize = 0;
    size_t dryWritePos = 0;
    juce::AudioBuffer<float> dryBlockScratch;

    juce::LinearSmoothedValue<float> inputTrimRamp;
    juce::LinearSmoothedValue<float> masterMixRamp;

    RoutingOrder lastRouting = RoutingOrder::M1_M2_M3;
    int routeFadeSamplesTotal = 384;
    int routeFadeRemaining = 0;
    bool lastM02Sustain = false;

    LockFreeSpscQueue<ScopeTelemetryFrame, 1024> telemetryQueue;
};

} // namespace merge::dsp
