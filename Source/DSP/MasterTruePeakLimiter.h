#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace merge::dsp
{

/**
 * Exact constant 24 ms PDC partitioner across 44.1 kHz - 192 kHz.
 * Guarantees M02 + Limiter == Total PDC with zero rounding drift.
 */
struct PdcBudget
{
    int totalSamples = 1152;    // 24.0 ms
    int limiterSamples = 192;   //  4.0 ms
    int m02Samples = 960;       // 20.0 ms

    static PdcBudget compute(double sampleRate) noexcept
    {
        PdcBudget b;
        const double sr = std::max(1.0, sampleRate);
        b.totalSamples   = static_cast<int>(std::llround(0.024 * sr));
        b.limiterSamples = static_cast<int>(std::llround(0.004 * sr));
        b.m02Samples     = std::max(0, b.totalSamples - b.limiterSamples);
        return b;
    }
};

/**
 * Zero-allocation O(1) amortized monotonic minimum queue for lookahead gain smoothing.
 */
class FixedMonotonicMinQueue
{
public:
    void prepare(int maxWindowSize)
    {
        capacity = static_cast<size_t>(std::max(16, maxWindowSize + 4));
        indices.assign(capacity, 0);
        values.assign(capacity, 0.0f);
        reset();
    }

    void reset() noexcept
    {
        head = 0;
        tail = 0;
        count = 0;
        sampleCounter = 0;
    }

    inline float pushAndGetMin(float val, int windowSize) noexcept
    {
        const uint64_t idx = sampleCounter++;

        while (count > 0)
        {
            const size_t backPos = (tail + capacity - 1) % capacity;
            if (values[backPos] >= val)
            {
                tail = backPos;
                --count;
            }
            else
            {
                break;
            }
        }

        indices[tail] = idx;
        values[tail] = val;
        tail = (tail + 1) % capacity;
        ++count;

        const uint64_t minValidIdx = (idx >= static_cast<uint64_t>(windowSize))
                                         ? (idx - static_cast<uint64_t>(windowSize) + 1)
                                         : 0;
        while (count > 0 && indices[head] < minValidIdx)
        {
            head = (head + 1) % capacity;
            --count;
        }

        return (count > 0) ? values[head] : 0.0f;
    }

private:
    std::vector<uint64_t> indices;
    std::vector<float> values;
    size_t capacity = 0;
    size_t head = 0, tail = 0, count = 0;
    uint64_t sampleCounter = 0;
};

/**
 * 4x Polyphase FIR True-Peak Detector (48-tap Kaiser-windowed sinc, 12 taps/phase).
 * Evaluates 0, 0.25, 0.5, and 0.75 sub-sample offsets per ITU-R BS.1770-4/-5.
 */
class PolyphaseTruePeakDetector
{
public:
    static constexpr int kPhases = 4;
    static constexpr int kTapsPerPhase = 12;

    PolyphaseTruePeakDetector()
    {
        buildKaiserPolyphaseTable();
        reset();
    }

    void reset() noexcept
    {
        for (auto& chHist : history)
            chHist.fill(0.0f);
        writePos = 0;
    }

    inline float processSampleStereo(float inL, float inR, bool isStereo) noexcept
    {
        history[0][static_cast<size_t>(writePos)] = inL;
        if (isStereo)
            history[1][static_cast<size_t>(writePos)] = inR;

        float maxTp = std::max(std::abs(inL), isStereo ? std::abs(inR) : 0.0f);

        for (int p = 1; p < kPhases; ++p)
        {
            float sumL = 0.0f;
            float sumR = 0.0f;
            int idx = writePos;

            for (int k = 0; k < kTapsPerPhase; ++k)
            {
                const float coeff = coeffs[static_cast<size_t>(p)][static_cast<size_t>(k)];
                sumL += coeff * history[0][static_cast<size_t>(idx)];
                if (isStereo)
                    sumR += coeff * history[1][static_cast<size_t>(idx)];

                if (--idx < 0)
                    idx = kTapsPerPhase - 1;
            }

            maxTp = std::max(maxTp, std::abs(sumL));
            if (isStereo)
                maxTp = std::max(maxTp, std::abs(sumR));
        }

        if (++writePos >= kTapsPerPhase)
            writePos = 0;

        return maxTp;
    }

private:
    static double besselI0(double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        const double halfX = 0.5 * x;
        for (int k = 1; k <= 20; ++k)
        {
            term *= (halfX / k) * (halfX / k);
            sum += term;
            if (term < 1e-12 * sum)
                break;
        }
        return sum;
    }

    void buildKaiserPolyphaseTable() noexcept
    {
        constexpr int totalTaps = kPhases * kTapsPerPhase;
        constexpr double beta = 6.5;
        const double invI0Beta = 1.0 / besselI0(beta);
        const double mid = 0.5 * static_cast<double>(totalTaps - 1);

        for (int p = 0; p < kPhases; ++p)
        {
            double phaseSum = 0.0;
            for (int k = 0; k < kTapsPerPhase; ++k)
            {
                const int n = k * kPhases + p;
                const double t = (static_cast<double>(n) - mid) / static_cast<double>(kPhases);
                const double sinc = (std::abs(t) < 1e-9)
                                        ? 1.0
                                        : (std::sin(juce::MathConstants<double>::pi * t)
                                           / (juce::MathConstants<double>::pi * t));

                const double norm = (static_cast<double>(n) - mid) / mid;
                const double win = besselI0(beta * std::sqrt(std::max(0.0, 1.0 - norm * norm))) * invI0Beta;
                const double h = sinc * win;
                coeffs[static_cast<size_t>(p)][static_cast<size_t>(k)] = static_cast<float>(h);
                phaseSum += h;
            }

            const float invSum = (std::abs(phaseSum) > 1e-9) ? static_cast<float>(1.0 / phaseSum) : 1.0f;
            for (int k = 0; k < kTapsPerPhase; ++k)
                coeffs[static_cast<size_t>(p)][static_cast<size_t>(k)] *= invSum;
        }
    }

    std::array<std::array<float, kTapsPerPhase>, kPhases> coeffs {};
    std::array<std::array<float, kTapsPerPhase>, 2> history {};
    int writePos = 0;
};

/**
 * 4.0 ms ITU-R BS.1770-4/-5 True-Peak Lookahead Master Limiter.
 * Preserves exact 4.0 ms delay even when bypassed so total 24 ms PDC never drifts.
 */
class MasterTruePeakLimiter
{
public:
    struct Telemetry
    {
        float gainReductionDb = 0.0f;
        float outputSamplePeakDb = -100.0f;
        float outputTruePeakDbTP = -100.0f;
    };

    void prepare(double newSampleRate, int numChannels)
    {
        sampleRate = std::max(1.0, newSampleRate);
        maxChannels = std::min(numChannels, 2);

        const auto budget = PdcBudget::compute(sampleRate);
        lookaheadSamples = std::max(1, budget.limiterSamples);

        delayBufferSize = lookaheadSamples + 4;
        for (int ch = 0; ch < 2; ++ch)
            delayLine[ch].assign(static_cast<size_t>(delayBufferSize), 0.0f);

        minQueue.prepare(lookaheadSamples + 2);
        ceilingRamp.reset(sampleRate, 0.005);

        fastRelCoeff = static_cast<float>(std::exp(-1.0 / (0.015 * sampleRate)));
        slowRelCoeff = static_cast<float>(std::exp(-1.0 / (0.150 * sampleRate)));

        reset();
    }

    void reset() noexcept
    {
        for (auto& buf : delayLine)
            std::fill(buf.begin(), buf.end(), 0.0f);
        delayWritePos = 0;
        minQueue.reset();
        tpDetector.reset();
        outTpDetector.reset();
        smoothedGrDb = 0.0f;
        slowHoldGrDb = 0.0f;
    }

    int getLatencySamples() const noexcept { return lookaheadSamples; }

    void processBlock(juce::AudioBuffer<float>& buffer,
                      float ceilingDbTP,
                      bool limiterEnabled,
                      Telemetry& outTelemetry) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = buffer.getNumSamples();
        const int numCh = std::min(buffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0)
            return;

        const float clampedCeil = std::clamp(ceilingDbTP, -12.0f, 0.0f);
        if (std::abs(ceilingRamp.getTargetValue() - clampedCeil) > 1e-6f)
            ceilingRamp.setCurrentAndTargetValue(clampedCeil);

        const bool isStereo = (numCh >= 2);

        float maxGrDb = 0.0f;
        float maxSamplePeak = 0.0f;
        float maxTpPeak = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            float inL = buffer.getSample(0, i);
            float inR = isStereo ? buffer.getSample(1, i) : 0.0f;
            if (!std::isfinite(inL)) inL = 0.0f;
            if (!std::isfinite(inR)) inR = 0.0f;

            delayLine[0][static_cast<size_t>(delayWritePos)] = inL;
            if (isStereo)
                delayLine[1][static_cast<size_t>(delayWritePos)] = inR;

            const int readPos = (delayWritePos + delayBufferSize - lookaheadSamples) % delayBufferSize;
            const float delL = delayLine[0][static_cast<size_t>(readPos)];
            const float delR = isStereo ? delayLine[1][static_cast<size_t>(readPos)] : 0.0f;

            if (++delayWritePos >= delayBufferSize)
                delayWritePos = 0;

            const float tpLin = tpDetector.processSampleStereo(inL, inR, isStereo);
            const float ceilDb = ceilingRamp.getNextValue();
            const float ceilLin = std::pow(10.0f, ceilDb / 20.0f);

            const float tpDb = 20.0f * std::log10(std::max(tpLin, 1e-6f));
            const float reqGrDb = std::min(0.0f, ceilDb - tpDb);

            const float targetGrDb = minQueue.pushAndGetMin(reqGrDb, lookaheadSamples + 1);

            if (targetGrDb < smoothedGrDb)
            {
                smoothedGrDb = targetGrDb;
                slowHoldGrDb = std::min(slowHoldGrDb, targetGrDb);
            }
            else
            {
                slowHoldGrDb = slowRelCoeff * slowHoldGrDb + (1.0f - slowRelCoeff) * targetGrDb;
                const float releaseTarget = std::min(targetGrDb, slowHoldGrDb);
                smoothedGrDb = fastRelCoeff * smoothedGrDb + (1.0f - fastRelCoeff) * releaseTarget;
            }

            if (!limiterEnabled)
            {
                buffer.setSample(0, i, delL);
                if (isStereo)
                    buffer.setSample(1, i, delR);

                const float outTpLin = outTpDetector.processSampleStereo(delL, delR, isStereo);
                maxSamplePeak = std::max(maxSamplePeak, std::max(std::abs(delL), std::abs(delR)));
                maxTpPeak = std::max(maxTpPeak, outTpLin);
                continue;
            }

            const float gainLin = std::pow(10.0f, smoothedGrDb / 20.0f);
            float outL = std::clamp(delL * gainLin, -ceilLin, ceilLin);
            float outR = isStereo ? std::clamp(delR * gainLin, -ceilLin, ceilLin) : 0.0f;

            float outTpLin = outTpDetector.processSampleStereo(outL, outR, isStereo);
            if (outTpLin > ceilLin && outTpLin > 1e-9f)
            {
                const float trimScale = ceilLin / outTpLin;
                outL = std::clamp(outL * trimScale, -ceilLin, ceilLin);
                outR = isStereo ? std::clamp(outR * trimScale, -ceilLin, ceilLin) : 0.0f;
                outTpLin = ceilLin;
            }

            buffer.setSample(0, i, outL);
            if (isStereo)
                buffer.setSample(1, i, outR);

            maxGrDb = std::min(maxGrDb, smoothedGrDb);
            maxSamplePeak = std::max(maxSamplePeak, std::max(std::abs(outL), std::abs(outR)));
            maxTpPeak = std::max(maxTpPeak, outTpLin);
        }

        outTelemetry.gainReductionDb = maxGrDb;
        outTelemetry.outputSamplePeakDb = 20.0f * std::log10(std::max(maxSamplePeak, 1e-5f));
        outTelemetry.outputTruePeakDbTP = 20.0f * std::log10(std::max(maxTpPeak, 1e-5f));
    }

private:
    double sampleRate = 48000.0;
    int maxChannels = 2;
    int lookaheadSamples = 192;
    int delayBufferSize = 196;
    int delayWritePos = 0;

    std::array<std::vector<float>, 2> delayLine;
    FixedMonotonicMinQueue minQueue;
    PolyphaseTruePeakDetector tpDetector;
    PolyphaseTruePeakDetector outTpDetector;
    juce::LinearSmoothedValue<float> ceilingRamp;

    float fastRelCoeff = 0.998f;
    float slowRelCoeff = 0.9998f;
    float smoothedGrDb = 0.0f;
    float slowHoldGrDb = 0.0f;
};

} // namespace merge::dsp
