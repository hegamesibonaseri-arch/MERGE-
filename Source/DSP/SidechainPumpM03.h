#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>

namespace merge::dsp
{

/**
 * Cytomic ZDF (Zero-Delay Feedback) 2nd-Order Low-Shelf SVF.
 * Unconditionally stable under audio-rate modulation; reduces identically
 * to H(z) = 1.0 (0.00 dB, 0.00 deg) when gainDb == 0.0.
 */
struct ZdfLowShelf
{
    void reset() noexcept
    {
        ic1 = 0.0;
        ic2 = 0.0;
    }

    void update(double sampleRate, double cutoffHz, double stageGainDb) noexcept
    {
        constexpr double k = 1.41421356237309504880; // 1 / Q for Butterworth Q = 1/sqrt(2)

        const double clampedDb = std::clamp(stageGainDb, -48.0, 48.0);
        const double A = std::pow(10.0, clampedDb / 40.0);

        const double fc = std::clamp(cutoffHz, 20.0, 0.45 * sampleRate);
        const double g = std::tan(juce::MathConstants<double>::pi * fc / sampleRate) / std::sqrt(A);

        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;

        m0 = 1.0;
        m1 = k * (A - 1.0);
        m2 = (A * A) - 1.0;
    }

    void copyCoeffsFrom(const ZdfLowShelf& other) noexcept
    {
        a1 = other.a1;
        a2 = other.a2;
        a3 = other.a3;
        m0 = other.m0;
        m1 = other.m1;
        m2 = other.m2;
    }

    inline double processSample(double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;

        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;

        return m0 * v0 + m1 * v1 + m2 * v2;
    }

    void sanitizeState() noexcept
    {
        if (!std::isfinite(ic1) || !std::isfinite(ic2))
            reset();
    }

    double ic1 = 0.0, ic2 = 0.0;
    double a1 = 0.0, a2 = 0.0, a3 = 0.0;
    double m0 = 1.0, m1 = 0.0, m2 = 0.0;
};

/**
 * Simple 1st-order DC Blocker (20 Hz HPF) strictly for the M03 wet path.
 */
struct WetDcBlocker
{
    void prepare(double sampleRate) noexcept
    {
        const double fc = 20.0;
        r = std::exp(-2.0 * juce::MathConstants<double>::pi * fc / std::max(1.0, sampleRate));
        reset();
    }

    void reset() noexcept { x1 = 0.0; y1 = 0.0; }

    inline double processSample(double x) noexcept
    {
        const double y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }

    void sanitizeState() noexcept
    {
        if (!std::isfinite(x1) || !std::isfinite(y1))
            reset();
    }

    double r = 0.997, x1 = 0.0, y1 = 0.0;
};

/**
 * Module 03: Sidechain Pump (Dynamic Phase Dual-Cascaded Low-Shelf)
 * Zero-latency, bit-exact bypass, lock-free spline LUT, mono/stereo EXT SC.
 */
class SidechainPumpM03
{
public:
    static constexpr size_t kLutSize = 512;
    static constexpr float kMaxDuckDb = -36.0f;

    struct Params
    {
        bool bypassed = false;
        float sensitivity = 1.0f;     // 0.0 .. 1.0 (overall depth)
        float mix = 1.0f;             // 0.0 .. 1.0 (parallel dry/wet)
        float subDuck = 0.25f;        // 0.0 .. 1.0
        float topDuck = 1.0f;         // 0.0 .. 1.0
        int crossoverIndex = 2;       // 0=OFF, 1=80Hz, 2=120Hz, 3=160Hz
        float smoothingMs = 2.0f;     // 0.0 .. 5.0 ms
        float rateBeats = 1.0f;       // 2.0 (1/2), 1.0 (1/4), 0.5 (1/8), 0.25 (1/16)
        bool useExternalSc = false;
        float scThresholdLin = 0.05f; // ~ -26 dBFS trigger threshold
    };

    struct Telemetry
    {
        float peakGrDb = 0.0f;
        float phase = 0.0f;
        float extScPeak = 0.0f;
        bool extScActive = false;
    };

    SidechainPumpM03()
    {
        for (size_t i = 0; i < kLutSize; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(kLutSize - 1);
            const float duck = std::pow(1.0f - x, 2.2f);
            curveLut[0][i] = duck;
            curveLut[1][i] = duck;
        }
    }

    void prepare(double newSampleRate, int /*maxBlockSize*/, int numChannels) noexcept
    {
        sampleRate = std::max(1.0, newSampleRate);
        maxChannels = std::min(numChannels, 2);

        bypassRamp.reset(sampleRate, 0.005);
        mixRamp.reset(sampleRate, 0.005);

        for (int ch = 0; ch < 2; ++ch)
        {
            shelfStage1[ch].reset();
            shelfStage2[ch].reset();
            dcBlocker[ch].prepare(sampleRate);
        }

        smoothedSubDb = 0.0;
        smoothedTopDb = 0.0;
        scOneShotPhase = 1.0;
        scTriggered = false;
        scHoldoffSamples = 0;
    }

    void updateSplineCurveFromUI(const std::array<float, kLutSize>& newCurve) noexcept
    {
        const int writeIdx = 1 - activeLutIndex.load(std::memory_order_relaxed);
        curveLut[static_cast<size_t>(writeIdx)] = newCurve;
        activeLutIndex.store(writeIdx, std::memory_order_release);
    }

    void processBlock(juce::AudioBuffer<float>& mainBuffer,
                      const juce::AudioBuffer<float>* extScBuffer,
                      const Params& params,
                      double hostBpm,
                      double hostPpq,
                      bool hostIsPlaying,
                      Telemetry& outTelemetry) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = mainBuffer.getNumSamples();
        const int numCh = std::min(mainBuffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0)
            return;

        const double safeBpm = (std::isfinite(hostBpm) && hostBpm >= 20.0 && hostBpm <= 999.0)
                                   ? hostBpm
                                   : 120.0;

        const double beatsPerSec = safeBpm / 60.0;
        const double cycleBeats = std::max(0.0625, static_cast<double>(params.rateBeats));
        const double phaseInc = (beatsPerSec / cycleBeats) / sampleRate;

        const double smoothSec = std::clamp(static_cast<double>(params.smoothingMs), 0.0, 5.0) * 0.001;
        const double smoothAlpha = (smoothSec <= 1e-6)
                                       ? 1.0
                                       : (1.0 - std::exp(-1.0 / (smoothSec * sampleRate)));

        constexpr std::array<double, 4> kCrossoverFreqs { 0.0, 80.0, 120.0, 160.0 };
        const double crossoverHz = kCrossoverFreqs[static_cast<size_t>(std::clamp(params.crossoverIndex, 0, 3))];
        const bool useSplit = (crossoverHz > 0.0);

        bypassRamp.setTargetValue(params.bypassed ? 0.0f : 1.0f);
        mixRamp.setTargetValue(std::clamp(params.mix, 0.0f, 1.0f));

        if (params.bypassed && !bypassRamp.isSmoothing() && bypassRamp.getCurrentValue() == 0.0f)
        {
            smoothedSubDb = 0.0;
            smoothedTopDb = 0.0;
            outTelemetry.peakGrDb = 0.0f;
            outTelemetry.extScActive = false;
            return;
        }

        const int lutIdx = activeLutIndex.load(std::memory_order_acquire);
        const auto& lut = curveLut[static_cast<size_t>(lutIdx)];

        double currentPhase = hostIsPlaying
                                  ? std::fmod(std::max(0.0, hostPpq) / cycleBeats, 1.0)
                                  : freeRunPhase;

        float maxGrDb = 0.0f;
        float maxScPeak = 0.0f;

        const int numScCh = (extScBuffer != nullptr) ? extScBuffer->getNumChannels() : 0;
        const bool hasValidSc = params.useExternalSc && (extScBuffer != nullptr)
                                && (numScCh > 0) && (extScBuffer->getNumSamples() >= numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            double evalPhase = currentPhase;

            if (hasValidSc)
            {
                float scSample = 0.0f;
                for (int c = 0; c < numScCh; ++c)
                    scSample = std::max(scSample, std::abs(extScBuffer->getSample(c, i)));

                if (!std::isfinite(scSample))
                    scSample = 0.0f;

                maxScPeak = std::max(maxScPeak, scSample);

                if (scHoldoffSamples > 0)
                    --scHoldoffSamples;

                if (scSample >= params.scThresholdLin && scHoldoffSamples == 0)
                {
                    scOneShotPhase = 0.0;
                    scTriggered = true;
                    scHoldoffSamples = static_cast<int>(0.025 * sampleRate);
                }

                if (scTriggered)
                {
                    evalPhase = scOneShotPhase;
                    scOneShotPhase += phaseInc;
                    if (scOneShotPhase >= 1.0)
                    {
                        scOneShotPhase = 1.0;
                        scTriggered = false;
                    }
                }
                else
                {
                    evalPhase = 1.0;
                }
            }
            else
            {
                currentPhase += phaseInc;
                if (currentPhase >= 1.0)
                    currentPhase -= 1.0;
            }

            const float rawDuck = (hasValidSc && !scTriggered) ? 0.0f : sampleLut(lut, evalPhase);
            const double depth = std::clamp(static_cast<double>(params.sensitivity), 0.0, 1.0);
            const double targetSubDb = static_cast<double>(rawDuck) * depth
                                       * std::clamp(static_cast<double>(params.subDuck), 0.0, 1.0)
                                       * static_cast<double>(kMaxDuckDb);
            const double targetTopDb = static_cast<double>(rawDuck) * depth
                                       * std::clamp(static_cast<double>(params.topDuck), 0.0, 1.0)
                                       * static_cast<double>(kMaxDuckDb);

            smoothedSubDb += smoothAlpha * (targetSubDb - smoothedSubDb);
            smoothedTopDb += smoothAlpha * (targetTopDb - smoothedTopDb);

            const double topGainLin = std::pow(10.0, smoothedTopDb / 20.0);
            const double stageDiffDb = useSplit ? (0.5 * (smoothedSubDb - smoothedTopDb)) : 0.0;

            maxGrDb = std::min(maxGrDb, static_cast<float>(std::min(smoothedSubDb, smoothedTopDb)));

            const float activeWet = bypassRamp.getNextValue();
            const float parallelMix = mixRamp.getNextValue();
            const float totalWet = activeWet * parallelMix;
            const float totalDry = 1.0f - totalWet;

            const bool applyShelf = useSplit && std::abs(stageDiffDb) > 1e-4;
            if (applyShelf)
            {
                shelfStage1[0].update(sampleRate, crossoverHz, stageDiffDb);
                shelfStage2[0].copyCoeffsFrom(shelfStage1[0]);
                if (numCh > 1)
                {
                    shelfStage1[1].copyCoeffsFrom(shelfStage1[0]);
                    shelfStage2[1].copyCoeffsFrom(shelfStage1[0]);
                }
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                float drySample = mainBuffer.getSample(ch, i);
                if (!std::isfinite(drySample))
                    drySample = 0.0f;

                double wet = static_cast<double>(drySample) * topGainLin;

                if (applyShelf)
                    wet = shelfStage2[ch].processSample(shelfStage1[ch].processSample(wet));

                wet = dcBlocker[ch].processSample(wet);

                mainBuffer.setSample(ch, i, drySample * totalDry + static_cast<float>(wet) * totalWet);
            }
        }

        freeRunPhase = currentPhase;

        for (int ch = 0; ch < numCh; ++ch)
        {
            shelfStage1[ch].sanitizeState();
            shelfStage2[ch].sanitizeState();
            dcBlocker[ch].sanitizeState();
        }

        outTelemetry.peakGrDb = maxGrDb;
        outTelemetry.phase = static_cast<float>(hasValidSc ? scOneShotPhase : currentPhase);
        outTelemetry.extScPeak = maxScPeak;
        outTelemetry.extScActive = (maxScPeak > 0.00025f);
    }

private:
    static inline float sampleLut(const std::array<float, kLutSize>& lut, double phase) noexcept
    {
        const double clamped = std::clamp(phase, 0.0, 1.0);
        const double fIdx = clamped * static_cast<double>(kLutSize - 1);
        const size_t idx0 = static_cast<size_t>(fIdx);
        const size_t idx1 = std::min(idx0 + 1, kLutSize - 1);
        const float frac = static_cast<float>(fIdx - static_cast<double>(idx0));
        return lut[idx0] + frac * (lut[idx1] - lut[idx0]);
    }

    double sampleRate = 48000.0;
    int maxChannels = 2;

    ZdfLowShelf shelfStage1[2];
    ZdfLowShelf shelfStage2[2];
    WetDcBlocker dcBlocker[2];

    juce::LinearSmoothedValue<float> bypassRamp;
    juce::LinearSmoothedValue<float> mixRamp;

    std::array<std::array<float, kLutSize>, 2> curveLut;
    std::atomic<int> activeLutIndex { 0 };

    double smoothedSubDb = 0.0;
    double smoothedTopDb = 0.0;
    double freeRunPhase = 0.0;
    double scOneShotPhase = 1.0;
    bool scTriggered = false;
    int scHoldoffSamples = 0;
};

} // namespace merge::dsp
