#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>
#include <vector>
#include <cmath>
#include <algorithm>

namespace merge::dsp
{

/**
 * Polyphase Kaiser-Windowed Sinc Resampler (256 phases, 16-tap Eco or 32-tap HQ).
 * Eliminates cubic interpolation's -8.41 dB @ 20 kHz half-sample roll-off.
 */
template <int NumTaps, int NumPhases = 256>
class PolyphaseKaiserResampler
{
public:
    static constexpr int kHalfTaps = NumTaps / 2;

    explicit PolyphaseKaiserResampler(double kaiserBeta)
    {
        buildTable(kaiserBeta);
    }

    inline float read(const float* ring, size_t ringSize, size_t writePos, double delaySamples) const noexcept
    {
        const double minDelay = static_cast<double>(kHalfTaps + 1);
        const double maxDelay = static_cast<double>(ringSize - NumTaps - 2);
        const double d = std::clamp(delaySamples, minDelay, maxDelay);

        const size_t intDelay = static_cast<size_t>(d);
        const double frac = d - static_cast<double>(intDelay);

        const double phaseF = frac * static_cast<double>(NumPhases);
        const int p0 = std::min(static_cast<int>(phaseF), NumPhases - 1);
        const int p1 = p0 + 1;
        const float alpha = static_cast<float>(phaseF - static_cast<double>(p0));

        size_t idx = (writePos + ringSize - intDelay + static_cast<size_t>(kHalfTaps - 1)) % ringSize;

        float sum0 = 0.0f;
        float sum1 = 0.0f;

        const auto& row0 = table[static_cast<size_t>(p0)];
        const auto& row1 = table[static_cast<size_t>(p1)];

        for (int k = 0; k < NumTaps; ++k)
        {
            const float s = ring[idx];
            sum0 += row0[static_cast<size_t>(k)] * s;
            sum1 += row1[static_cast<size_t>(k)] * s;

            if (idx == 0)
                idx = ringSize - 1;
            else
                --idx;
        }

        return sum0 + alpha * (sum1 - sum0);
    }

private:
    static double besselI0(double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        const double halfX = 0.5 * x;
        for (int k = 1; k <= 24; ++k)
        {
            term *= (halfX / k) * (halfX / k);
            sum += term;
            if (term < 1e-13 * sum)
                break;
        }
        return sum;
    }

    void buildTable(double beta) noexcept
    {
        const double invI0 = 1.0 / besselI0(beta);
        const double halfSpan = 0.5 * static_cast<double>(NumTaps);

        for (int p = 0; p <= NumPhases; ++p)
        {
            const double mu = static_cast<double>(p) / static_cast<double>(NumPhases);
            double sum = 0.0;

            for (int k = 0; k < NumTaps; ++k)
            {
                const double t = (static_cast<double>(k) - static_cast<double>(kHalfTaps - 1)) - mu;
                const double sinc = (std::abs(t) < 1e-9)
                                        ? 1.0
                                        : (std::sin(juce::MathConstants<double>::pi * t)
                                           / (juce::MathConstants<double>::pi * t));

                const double norm = t / halfSpan;
                const double arg = std::max(0.0, 1.0 - norm * norm);
                const double win = besselI0(beta * std::sqrt(arg)) * invI0;
                const double h = sinc * win;

                table[static_cast<size_t>(p)][static_cast<size_t>(k)] = static_cast<float>(h);
                sum += h;
            }

            const float invSum = (std::abs(sum) > 1e-9) ? static_cast<float>(1.0 / sum) : 1.0f;
            for (int k = 0; k < NumTaps; ++k)
                table[static_cast<size_t>(p)][static_cast<size_t>(k)] *= invSum;
        }
    }

    std::array<std::array<float, NumTaps>, NumPhases + 1> table {};
};

/**
 * Speed-Adaptive 2nd-Order Butterworth Cytomic ZDF SVF Low-Pass Filter.
 */
struct ZdfAntiAliasLpf
{
    void reset() noexcept { ic1 = 0.0; ic2 = 0.0; }

    inline float processSample(float x, double sampleRate, double speed) noexcept
    {
        if (speed <= 1.02)
            return x;

        const double fc = std::clamp(0.45 * sampleRate / speed, 80.0, 0.45 * sampleRate);
        const double g = std::tan(juce::MathConstants<double>::pi * fc / sampleRate);
        constexpr double k = 1.41421356237309504880;

        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;

        const double v0 = static_cast<double>(x);
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;

        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;

        return static_cast<float>(v2);
    }

    void sanitizeState() noexcept
    {
        if (!std::isfinite(ic1) || !std::isfinite(ic2))
            reset();
    }

    double ic1 = 0.0, ic2 = 0.0;
};

/**
 * Module 01: Time & Gate (Cyan)
 */
class TimeGateM01
{
public:
    static constexpr size_t kLutSize = 512;

    enum class TriggerMode { HostSync = 0, Transient, MidiTrig, M02SustainLink };
    enum class Pattern { HalfSpeed = 0, Stutter16th, TapeStop, Reverse, CustomSpline };

    struct Params
    {
        bool bypassed = false;
        float sensitivity = 0.5f;
        float mix = 1.0f;
        float thresholdDb = -24.0f;
        float deClickMs = 4.0f;
        float gridBars = 1.0f;
        TriggerMode triggerMode = TriggerMode::HostSync;
        Pattern pattern = Pattern::HalfSpeed;
        bool hqResampler = true;
    };

    struct Telemetry
    {
        float currentOffsetMs = 0.0f;
        float cyclePhase = 0.0f;
        bool gridLocked = true;
        bool transientTriggered = false;
    };

    TimeGateM01() : resamplerEco(7.5), resamplerHq(9.0)
    {
        curveLut[0].fill(0.0f);
        curveLut[1].fill(0.0f);
    }

    void prepare(double newSampleRate, int /*maxBlockSize*/, int numChannels)
    {
        sampleRate = std::max(1.0, newSampleRate);
        maxChannels = std::min(numChannels, 2);

        ringSize = static_cast<size_t>(std::ceil(24.0 * sampleRate)) + 64;
        for (int ch = 0; ch < 2; ++ch)
        {
            ringBuffer[ch].assign(ringSize, 0.0f);
            aaLpf[ch].reset();
            dcR = std::exp(-2.0 * juce::MathConstants<double>::pi * 20.0 / sampleRate);
            dcX1[ch] = 0.0;
            dcY1[ch] = 0.0;
        }

        bypassRamp.reset(sampleRate, 0.005);
        mixRamp.reset(sampleRate, 0.005);

        hfcCoeff = static_cast<float>(std::exp(-2.0 * juce::MathConstants<double>::pi * 2000.0 / sampleRate));
        fastEnvCoeff = static_cast<float>(std::exp(-1.0 / (0.002 * sampleRate)));
        slowEnvCoeff = static_cast<float>(std::exp(-1.0 / (0.045 * sampleRate)));

        reset();
    }

    void reset() noexcept
    {
        for (auto& buf : ringBuffer)
            std::fill(buf.begin(), buf.end(), 0.0f);
        for (int ch = 0; ch < 2; ++ch)
        {
            aaLpf[ch].reset();
            dcX1[ch] = 0.0;
            dcY1[ch] = 0.0;
        }

        writePos = 0;
        currentDelay = 32.0;
        prevDelay = 32.0;
        fadeOldDelay = 32.0;
        fadeSamplesRemaining = 0;
        fadeTotalSamples = 1;

        cyclePhase = 0.0;
        hfcPrevIn = 0.0f;
        hfcPrevOut = 0.0f;
        fastEnv = 0.0f;
        slowEnv = 0.0f;
        transientHoldoff = 0;
        prevM02Sustain = false;
    }

    void updateSplineCurveFromUI(const std::array<float, kLutSize>& newCurve) noexcept
    {
        const int writeIdx = 1 - activeLutIndex.load(std::memory_order_relaxed);
        curveLut[static_cast<size_t>(writeIdx)] = newCurve;
        activeLutIndex.store(writeIdx, std::memory_order_release);
    }

    void processBlock(juce::AudioBuffer<float>& buffer,
                      const juce::MidiBuffer& midi,
                      const Params& params,
                      double hostBpm,
                      double hostPpq,
                      bool hostIsPlaying,
                      bool m02SustainActive,
                      Telemetry& outTelemetry) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = buffer.getNumSamples();
        const int numCh = std::min(buffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0 || ringSize == 0)
            return;

        bypassRamp.setTargetValue(params.bypassed ? 0.0f : 1.0f);
        mixRamp.setTargetValue(std::clamp(params.mix, 0.0f, 1.0f));

        if (params.bypassed && !bypassRamp.isSmoothing() && bypassRamp.getCurrentValue() == 0.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                for (int ch = 0; ch < numCh; ++ch)
                {
                    float s = buffer.getSample(ch, i);
                    ringBuffer[ch][writePos] = std::isfinite(s) ? s : 0.0f;
                }
                if (++writePos >= ringSize)
                    writePos = 0;
            }
            outTelemetry.currentOffsetMs = 0.0f;
            outTelemetry.transientTriggered = false;
            return;
        }

        const double safeBpm = (std::isfinite(hostBpm) && hostBpm >= 20.0 && hostBpm <= 999.0)
                                   ? hostBpm
                                   : 120.0;
        const double cycleBeats = std::clamp(static_cast<double>(params.gridBars), 0.5, 4.0) * 4.0;
        const double cycleSamples = (cycleBeats * 60.0 / safeBpm) * sampleRate;
        const double phaseInc = 1.0 / std::max(1.0, cycleSamples);

        const float threshLin = std::pow(10.0f, std::clamp(params.thresholdDb, -48.0f, 0.0f) / 20.0f);
        const float sensScale = 2.2f - 1.4f * std::clamp(params.sensitivity, 0.0f, 1.0f);
        const double jumpThresholdSamples = 0.001 * sampleRate;
        const int deClickSamples = std::max(1, static_cast<int>(std::llround(
            std::clamp(static_cast<double>(params.deClickMs), 0.0, 10.0) * 0.001 * sampleRate)));

        const int lutIdx = activeLutIndex.load(std::memory_order_acquire);
        const auto& lut = curveLut[static_cast<size_t>(lutIdx)];

        const bool m02RisingEdge = (m02SustainActive && !prevM02Sustain);
        prevM02Sustain = m02SustainActive;
        if (params.triggerMode == TriggerMode::M02SustainLink && m02RisingEdge)
            cyclePhase = 0.0;

        auto midiIt = midi.begin();
        bool anyTransient = false;

        if (params.triggerMode == TriggerMode::HostSync && hostIsPlaying)
            cyclePhase = std::fmod(std::max(0.0, hostPpq) / cycleBeats, 1.0);

        for (int i = 0; i < numSamples; ++i)
        {
            if (params.triggerMode == TriggerMode::MidiTrig)
            {
                while (midiIt != midi.end() && (*midiIt).samplePosition <= i)
                {
                    if ((*midiIt).getMessage().isNoteOn())
                        cyclePhase = 0.0;
                    ++midiIt;
                }
            }

            float monoIn = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
            {
                float s = buffer.getSample(ch, i);
                if (!std::isfinite(s)) s = 0.0f;
                ringBuffer[ch][writePos] = s;
                monoIn += s;
            }
            monoIn /= static_cast<float>(numCh);

            if (params.triggerMode == TriggerMode::Transient)
            {
                const float hfc = hfcCoeff * (hfcPrevOut + monoIn - hfcPrevIn);
                hfcPrevIn = monoIn;
                hfcPrevOut = hfc;

                const float rect = std::abs(hfc);
                fastEnv = fastEnvCoeff * fastEnv + (1.0f - fastEnvCoeff) * rect;
                slowEnv = slowEnvCoeff * slowEnv + (1.0f - slowEnvCoeff) * rect;

                if (transientHoldoff > 0)
                    --transientHoldoff;

                const float flux = fastEnv - sensScale * slowEnv;
                if (flux > threshLin && transientHoldoff == 0)
                {
                    cyclePhase = 0.0;
                    transientHoldoff = static_cast<int>(0.040 * sampleRate);
                    anyTransient = true;
                }
            }

            const double normOffset = evaluatePatternOffset(params.pattern, cyclePhase, lut);
            const double targetDelay = std::clamp(normOffset * cycleSamples, 32.0,
                                                  static_cast<double>(ringSize - 64));

            if (std::abs(targetDelay - currentDelay) > jumpThresholdSamples && deClickSamples > 1)
            {
                fadeOldDelay = currentDelay;
                fadeTotalSamples = deClickSamples;
                fadeSamplesRemaining = deClickSamples;
            }

            prevDelay = currentDelay;
            currentDelay = targetDelay;

            const double instSpeed = std::abs(1.0 - (currentDelay - prevDelay));
            const float activeWet = bypassRamp.getNextValue();
            const float totalWet = activeWet * mixRamp.getNextValue();
            const float totalDry = 1.0f - totalWet;

            float fadeAlpha = 1.0f;
            if (fadeSamplesRemaining > 0)
            {
                const float progress = 1.0f - (static_cast<float>(fadeSamplesRemaining)
                                               / static_cast<float>(fadeTotalSamples));
                fadeAlpha = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * progress));
                --fadeSamplesRemaining;
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                const float drySample = ringBuffer[ch][writePos];
                const float* ringPtr = ringBuffer[ch].data();

                float wetSample = params.hqResampler
                                      ? resamplerHq.read(ringPtr, ringSize, writePos, currentDelay)
                                      : resamplerEco.read(ringPtr, ringSize, writePos, currentDelay);

                if (fadeAlpha < 1.0f)
                {
                    const float oldSample = params.hqResampler
                                                ? resamplerHq.read(ringPtr, ringSize, writePos, fadeOldDelay)
                                                : resamplerEco.read(ringPtr, ringSize, writePos, fadeOldDelay);
                    wetSample = oldSample * (1.0f - fadeAlpha) + wetSample * fadeAlpha;
                }

                wetSample = aaLpf[ch].processSample(wetSample, sampleRate, instSpeed);

                const double dcOut = static_cast<double>(wetSample) - dcX1[ch] + dcR * dcY1[ch];
                dcX1[ch] = static_cast<double>(wetSample);
                dcY1[ch] = dcOut;

                buffer.setSample(ch, i, drySample * totalDry + static_cast<float>(dcOut) * totalWet);
            }

            if (++writePos >= ringSize)
                writePos = 0;

            cyclePhase += phaseInc;
            if (cyclePhase >= 1.0)
                cyclePhase -= 1.0;
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            aaLpf[ch].sanitizeState();
            if (!std::isfinite(dcX1[ch]) || !std::isfinite(dcY1[ch]))
            {
                dcX1[ch] = 0.0;
                dcY1[ch] = 0.0;
            }
        }

        outTelemetry.currentOffsetMs = static_cast<float>(-currentDelay * 1000.0 / sampleRate);
        outTelemetry.cyclePhase = static_cast<float>(cyclePhase);
        outTelemetry.gridLocked = (params.triggerMode == TriggerMode::HostSync);
        outTelemetry.transientTriggered = anyTransient;
    }

private:
    static inline double evaluatePatternOffset(Pattern pat, double phase,
                                               const std::array<float, kLutSize>& lut) noexcept
    {
        switch (pat)
        {
            case Pattern::HalfSpeed:    return 0.5 * phase;
            case Pattern::Stutter16th:  return std::fmod(phase, 0.0625);
            case Pattern::TapeStop:     return 0.5 * phase * phase;
            case Pattern::Reverse:      return std::min(1.0, 2.0 * phase);
            case Pattern::CustomSpline:
            {
                const double fIdx = std::clamp(phase, 0.0, 1.0) * static_cast<double>(kLutSize - 1);
                const size_t i0 = static_cast<size_t>(fIdx);
                const size_t i1 = std::min(i0 + 1, kLutSize - 1);
                const double frac = fIdx - static_cast<double>(i0);
                return static_cast<double>(lut[i0]) + frac * static_cast<double>(lut[i1] - lut[i0]);
            }
        }
        return 0.0;
    }

    double sampleRate = 48000.0;
    int maxChannels = 2;
    size_t ringSize = 0;
    size_t writePos = 0;

    std::array<std::vector<float>, 2> ringBuffer;
    PolyphaseKaiserResampler<16, 256> resamplerEco;
    PolyphaseKaiserResampler<32, 256> resamplerHq;
    ZdfAntiAliasLpf aaLpf[2];

    double dcR = 0.997;
    double dcX1[2] { 0.0, 0.0 };
    double dcY1[2] { 0.0, 0.0 };

    juce::LinearSmoothedValue<float> bypassRamp;
    juce::LinearSmoothedValue<float> mixRamp;

    std::array<std::array<float, kLutSize>, 2> curveLut;
    std::atomic<int> activeLutIndex { 0 };

    double currentDelay = 32.0;
    double prevDelay = 32.0;
    double fadeOldDelay = 32.0;
    int fadeSamplesRemaining = 0;
    int fadeTotalSamples = 1;

    double cyclePhase = 0.0;
    float hfcCoeff = 0.8f;
    float fastEnvCoeff = 0.99f;
    float slowEnvCoeff = 0.999f;
    float hfcPrevIn = 0.0f, hfcPrevOut = 0.0f;
    float fastEnv = 0.0f, slowEnv = 0.0f;
    int transientHoldoff = 0;
    bool prevM02Sustain = false;
};

} // namespace merge::dsp
