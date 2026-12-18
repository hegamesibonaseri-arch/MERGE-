#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "MasterTruePeakLimiter.h"
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>

namespace merge::dsp
{

/**
 * Module 02: Chord-Sway Pitch (Amber)
 * Mid-Linked WSOLA pitch shifter bounded strictly to the 20.0 ms PDC budget.
 */
class ChordSwayPitchM02
{
public:
    enum class ScaleType { Major = 0, Minor, Dorian, Pentatonic };
    enum class Contour { SwayAndBloom = 0, Anticipate, GravityPull, Fretless };

    struct Params
    {
        bool bypassed = false;
        float sensitivity = 0.6f;
        float harmonicMix = 0.5f;
        float glideSpeedMs = 250.0f;
        int rootKey = 0;
        ScaleType scale = ScaleType::Minor;
        bool midiFollow = true;
        bool polyChordMode = true;
        Contour contour = Contour::SwayAndBloom;
    };

    struct Telemetry
    {
        float currentSemitones = 0.0f;
        bool sustainActive = false;
        bool midiInActive = false;
        float detectedPitchHz = 0.0f;
    };

    void prepare(double newSampleRate, int /*maxBlockSize*/, int numChannels)
    {
        sampleRate = std::max(1.0, newSampleRate);
        maxChannels = std::min(numChannels, 2);

        const auto budget = PdcBudget::compute(sampleRate);
        latencySamples = std::max(64, budget.m02Samples);

        ringSize = static_cast<size_t>(latencySamples * 4 + 256);
        dryDelaySize = static_cast<size_t>(latencySamples + 8);

        for (int ch = 0; ch < 2; ++ch)
        {
            ringBuffer[ch].assign(ringSize, 0.0f);
            dryDelayLine[ch].assign(dryDelaySize, 0.0f);
            svfIc1[ch] = 0.0;
            svfIc2[ch] = 0.0;
            dcX1[ch] = 0.0;
            dcY1[ch] = 0.0;
        }
        midRing.assign(ringSize, 0.0f);

        dcR = std::exp(-2.0 * juce::MathConstants<double>::pi * 20.0 / sampleRate);
        fastEnvCoeff = static_cast<float>(std::exp(-1.0 / (0.010 * sampleRate)));
        slowEnvCoeff = static_cast<float>(std::exp(-1.0 / (0.120 * sampleRate)));

        bypassRamp.reset(sampleRate, 0.005);
        mixRamp.reset(sampleRate, 0.005);

        reset();
    }

    void reset() noexcept
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            std::fill(ringBuffer[ch].begin(), ringBuffer[ch].end(), 0.0f);
            std::fill(dryDelayLine[ch].begin(), dryDelayLine[ch].end(), 0.0f);
            svfIc1[ch] = 0.0;
            svfIc2[ch] = 0.0;
            dcX1[ch] = 0.0;
            dcY1[ch] = 0.0;
        }
        std::fill(midRing.begin(), midRing.end(), 0.0f);
        heldNotes.fill(false);

        writePos = 0;
        dryWritePos = 0;

        grainLen = latencySamples;
        grainPhase[0] = 0;
        grainPhase[1] = grainLen / 2;
        grainDelay[0] = static_cast<double>(latencySamples);
        grainDelay[1] = static_cast<double>(latencySamples);

        fastEnv = 0.0f;
        slowEnv = 0.0f;
        sustainCounter = 0;
        sustainActive = false;
        glideProgress = 0.0f;
        vibratoPhase = 0.0;
        yinPeriodSamples = static_cast<int>(sampleRate / 220.0);
        yinCounter = 0;
        wasPlaying = false;
    }

    int getLatencySamples() const noexcept { return latencySamples; }

    void processBlock(juce::AudioBuffer<float>& buffer,
                      const juce::MidiBuffer& midi,
                      const Params& params,
                      bool hostIsPlaying,
                      Telemetry& outTelemetry) noexcept
    {
        juce::ScopedNoDenormals noDenormals;

        const int numSamples = buffer.getNumSamples();
        const int numCh = std::min(buffer.getNumChannels(), maxChannels);
        if (numSamples <= 0 || numCh <= 0 || ringSize == 0)
            return;

        if (wasPlaying && !hostIsPlaying)
            heldNotes.fill(false);
        wasPlaying = hostIsPlaying;

        for (const auto meta : midi)
        {
            const auto msg = meta.getMessage();
            if (msg.isNoteOn())
                heldNotes[static_cast<size_t>(msg.getNoteNumber())] = true;
            else if (msg.isNoteOff())
                heldNotes[static_cast<size_t>(msg.getNoteNumber())] = false;
            else if (msg.isAllNotesOff() || msg.isAllSoundOff())
                heldNotes.fill(false);
        }

        const bool anyMidiHeld = std::any_of(heldNotes.begin(), heldNotes.end(), [](bool b) { return b; });
        const float targetIntervalSt = computeTargetIntervalSemitones(params, anyMidiHeld);

        bypassRamp.setTargetValue(params.bypassed ? 0.0f : 1.0f);
        mixRamp.setTargetValue(std::clamp(params.harmonicMix, 0.0f, 1.0f));

        const float sens = std::clamp(params.sensitivity, 0.0f, 1.0f);
        const int holdThresholdSamples = static_cast<int>((1.200f - 1.080f * sens) * static_cast<float>(sampleRate));
        const float glideInc = 1.0f / std::max(1.0f, std::clamp(params.glideSpeedMs, 50.0f, 800.0f)
                                                         * 0.001f * static_cast<float>(sampleRate));
        const float glideDec = glideInc * 2.5f;

        if (params.bypassed && !bypassRamp.isSmoothing() && bypassRamp.getCurrentValue() == 0.0f)
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const size_t dryRead = (dryWritePos + dryDelaySize - static_cast<size_t>(latencySamples)) % dryDelaySize;
                for (int ch = 0; ch < numCh; ++ch)
                {
                    float s = buffer.getSample(ch, i);
                    if (!std::isfinite(s)) s = 0.0f;
                    dryDelayLine[ch][dryWritePos] = s;
                    ringBuffer[ch][writePos] = s;
                    buffer.setSample(ch, i, dryDelayLine[ch][dryRead]);
                }
                if (++dryWritePos >= dryDelaySize) dryWritePos = 0;
                if (++writePos >= ringSize) writePos = 0;
            }
            outTelemetry.currentSemitones = 0.0f;
            outTelemetry.sustainActive = false;
            outTelemetry.midiInActive = anyMidiHeld;
            return;
        }

        const int desiredGrainLen = params.polyChordMode
                                        ? latencySamples
                                        : std::clamp(yinPeriodSamples * 2,
                                                     static_cast<int>(0.008 * sampleRate),
                                                     latencySamples);
        grainLen = std::max(64, desiredGrainLen);

        float lastSemitones = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            float mono = 0.0f;
            const size_t dryRead = (dryWritePos + dryDelaySize - static_cast<size_t>(latencySamples)) % dryDelaySize;
            float delayedDry[2] { 0.0f, 0.0f };

            for (int ch = 0; ch < numCh; ++ch)
            {
                float s = buffer.getSample(ch, i);
                if (!std::isfinite(s)) s = 0.0f;
                ringBuffer[ch][writePos] = s;
                dryDelayLine[ch][dryWritePos] = s;
                delayedDry[ch] = dryDelayLine[ch][dryRead];
                mono += s;
            }
            mono /= static_cast<float>(numCh);
            midRing[writePos] = mono;

            if (!params.polyChordMode && (++yinCounter >= 128))
            {
                yinCounter = 0;
                yinPeriodSamples = estimateYinPeriod();
            }

            const float rect = std::abs(mono);
            fastEnv = fastEnvCoeff * fastEnv + (1.0f - fastEnvCoeff) * rect;
            slowEnv = slowEnvCoeff * slowEnv + (1.0f - slowEnvCoeff) * rect;

            const bool steadySignal = (fastEnv > 0.004f) && (std::abs(fastEnv - slowEnv) < 0.28f * slowEnv + 0.002f);
            if (steadySignal)
            {
                if (sustainCounter < holdThresholdSamples)
                    ++sustainCounter;
                sustainActive = (sustainCounter >= holdThresholdSamples);
            }
            else
            {
                sustainCounter = std::max(0, sustainCounter - 4);
                if (sustainCounter == 0)
                    sustainActive = false;
            }

            if (sustainActive)
                glideProgress = std::min(1.0f, glideProgress + glideInc);
            else
                glideProgress = std::max(0.0f, glideProgress - glideDec);

            vibratoPhase += 5.5 / sampleRate;
            if (vibratoPhase >= 1.0) vibratoPhase -= 1.0;

            const float contourVal = evaluateContour(params.contour, glideProgress, vibratoPhase);
            const float currentSt = targetIntervalSt * contourVal * (0.35f + 0.65f * sens);
            lastSemitones = currentSt;

            const double pitchRatio = std::pow(2.0, static_cast<double>(currentSt) / 12.0);
            const double delayStep = 1.0 - pitchRatio;

            float wetOut[2] { 0.0f, 0.0f };

            for (int g = 0; g < 2; ++g)
            {
                if (grainPhase[g] >= grainLen)
                {
                    grainPhase[g] = 0;
                    const double nominalStart = (pitchRatio > 1.0)
                                                    ? static_cast<double>(latencySamples)
                                                    : static_cast<double>(latencySamples / 2);
                    const int otherG = 1 - g;
                    const double bestOffset = findMidLinkedWsolaOffset(nominalStart, grainDelay[otherG]);
                    grainDelay[g] = std::clamp(bestOffset, 4.0, static_cast<double>(ringSize - 16));
                }

                const float phaseNorm = static_cast<float>(grainPhase[g]) / static_cast<float>(grainLen);
                const float win = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * phaseNorm));

                for (int ch = 0; ch < numCh; ++ch)
                    wetOut[ch] += win * readLinear(ringBuffer[ch].data(), grainDelay[g]);

                grainDelay[g] = std::clamp(grainDelay[g] + delayStep, 4.0, static_cast<double>(ringSize - 16));
                ++grainPhase[g];
            }

            const float activeWet = bypassRamp.getNextValue();
            const float totalWet = activeWet * mixRamp.getNextValue();
            const float totalDry = 1.0f - totalWet;

            const double aaCutoff = std::clamp(0.45 * sampleRate / std::max(1.0, pitchRatio),
                                               1000.0, 0.45 * sampleRate);
            const double svfG = std::tan(juce::MathConstants<double>::pi * aaCutoff / sampleRate);
            constexpr double svfK = 1.41421356237309504880;
            const double svfA1 = 1.0 / (1.0 + svfG * (svfG + svfK));
            const double svfA2 = svfG * svfA1;
            const double svfA3 = svfG * svfA2;

            for (int ch = 0; ch < numCh; ++ch)
            {
                double w = processAntiImagingSvf(ch, static_cast<double>(wetOut[ch]), svfA1, svfA2, svfA3);
                const double dcOut = w - dcX1[ch] + dcR * dcY1[ch];
                dcX1[ch] = w;
                dcY1[ch] = dcOut;

                buffer.setSample(ch, i, delayedDry[ch] * totalDry + static_cast<float>(dcOut) * totalWet);
            }

            if (++writePos >= ringSize) writePos = 0;
            if (++dryWritePos >= dryDelaySize) dryWritePos = 0;
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            if (!std::isfinite(svfIc1[ch]) || !std::isfinite(svfIc2[ch]))
            {
                svfIc1[ch] = 0.0;
                svfIc2[ch] = 0.0;
            }
            if (!std::isfinite(dcX1[ch]) || !std::isfinite(dcY1[ch]))
            {
                dcX1[ch] = 0.0;
                dcY1[ch] = 0.0;
            }
        }

        outTelemetry.currentSemitones = lastSemitones;
        outTelemetry.sustainActive = sustainActive;
        outTelemetry.midiInActive = anyMidiHeld;
        outTelemetry.detectedPitchHz = (yinPeriodSamples > 0)
                                           ? static_cast<float>(sampleRate / static_cast<double>(yinPeriodSamples))
                                           : 0.0f;
    }

private:
    inline float readLinear(const float* buf, double delay) const noexcept
    {
        const size_t i0 = (writePos + ringSize - static_cast<size_t>(delay)) % ringSize;
        const size_t i1 = (i0 == 0) ? (ringSize - 1) : (i0 - 1);
        const float frac = static_cast<float>(delay - std::floor(delay));
        return buf[i0] + frac * (buf[i1] - buf[i0]);
    }

    double findMidLinkedWsolaOffset(double nominalDelay, double refDelay) const noexcept
    {
        const int searchRad = std::min(static_cast<int>(0.003 * sampleRate), latencySamples / 4);
        const int corrLen = std::min(64, latencySamples / 8);

        double bestScore = -1e9;
        int bestLag = 0;

        for (int lag = -searchRad; lag <= searchRad; lag += 2)
        {
            const double candDelay = nominalDelay + static_cast<double>(lag);
            if (candDelay < 8.0 || candDelay >= static_cast<double>(ringSize - corrLen - 8))
                continue;

            double num = 0.0, denRef = 1e-9, denCand = 1e-9;
            for (int k = 0; k < corrLen; k += 2)
            {
                const size_t rIdx = (writePos + ringSize - static_cast<size_t>(refDelay) + static_cast<size_t>(k)) % ringSize;
                const size_t cIdx = (writePos + ringSize - static_cast<size_t>(candDelay) + static_cast<size_t>(k)) % ringSize;
                const double rv = static_cast<double>(midRing[rIdx]);
                const double cv = static_cast<double>(midRing[cIdx]);
                num += rv * cv;
                denRef += rv * rv;
                denCand += cv * cv;
            }

            const double score = num / std::sqrt(denRef * denCand);
            if (score > bestScore)
            {
                bestScore = score;
                bestLag = lag;
            }
        }

        return nominalDelay + static_cast<double>(bestLag);
    }

    int estimateYinPeriod() const noexcept
    {
        const int minTau = std::max(16, static_cast<int>(sampleRate / 1000.0));
        const int maxTau = std::min(latencySamples / 2, static_cast<int>(sampleRate / 80.0));
        const int win = std::min(128, maxTau);

        double runningSum = 0.0;
        int bestTau = yinPeriodSamples;
        double bestCmndf = 1.0;

        for (int tau = minTau; tau < maxTau; tau += 2)
        {
            double diff = 0.0;
            for (int j = 0; j < win; j += 2)
            {
                const size_t i0 = (writePos + ringSize - static_cast<size_t>(j)) % ringSize;
                const size_t i1 = (writePos + ringSize - static_cast<size_t>(j + tau)) % ringSize;
                const double d = static_cast<double>(midRing[i0] - midRing[i1]);
                diff += d * d;
            }
            runningSum += diff;
            const double cmndf = (runningSum > 1e-9) ? (diff * static_cast<double>(tau) / runningSum) : 1.0;
            if (cmndf < bestCmndf)
            {
                bestCmndf = cmndf;
                bestTau = tau;
                if (cmndf < 0.12)
                    break;
            }
        }
        return bestTau;
    }

    float computeTargetIntervalSemitones(const Params& params, bool anyMidiHeld) const noexcept
    {
        if (params.midiFollow && anyMidiHeld)
        {
            int lowest = -1;
            int nextChordTone = -1;
            for (int n = 0; n < 128; ++n)
            {
                if (heldNotes[static_cast<size_t>(n)])
                {
                    if (lowest < 0)
                        lowest = n;
                    else
                    {
                        nextChordTone = n;
                        break;
                    }
                }
            }
            if (lowest >= 0 && nextChordTone > lowest)
                return std::clamp(static_cast<float>(nextChordTone - lowest), -12.0f, 12.0f);
        }

        switch (params.scale)
        {
            case ScaleType::Major:      return (params.contour == Contour::GravityPull) ? 7.0f : 4.0f;
            case ScaleType::Minor:      return (params.contour == Contour::GravityPull) ? 7.0f : 3.0f;
            case ScaleType::Dorian:     return 3.0f;
            case ScaleType::Pentatonic: return 7.0f;
        }
        return 3.0f;
    }

    static inline float evaluateContour(Contour c, float u, double vibPhase) noexcept
    {
        const float smooth = 0.5f * (1.0f - std::cos(juce::MathConstants<float>::pi * u));
        switch (c)
        {
            case Contour::SwayAndBloom: return smooth;
            case Contour::Anticipate:   return (u * u * u) - 0.15f * std::sin(juce::MathConstants<float>::pi * u);
            case Contour::GravityPull:  return 1.0f - std::pow(1.0f - u, 3.0f);
            case Contour::Fretless:     return smooth + 0.04f * u * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * vibPhase));
        }
        return smooth;
    }

    inline double processAntiImagingSvf(int ch, double v0, double a1, double a2, double a3) noexcept
    {
        const double v3 = v0 - svfIc2[ch];
        const double v1 = a1 * svfIc1[ch] + a2 * v3;
        const double v2 = svfIc2[ch] + a2 * svfIc1[ch] + a3 * v3;

        svfIc1[ch] = 2.0 * v1 - svfIc1[ch];
        svfIc2[ch] = 2.0 * v2 - svfIc2[ch];
        return v2;
    }

    double sampleRate = 48000.0;
    int maxChannels = 2;
    int latencySamples = 960;
    size_t ringSize = 0;
    size_t dryDelaySize = 0;
    size_t writePos = 0;
    size_t dryWritePos = 0;

    std::array<std::vector<float>, 2> ringBuffer;
    std::array<std::vector<float>, 2> dryDelayLine;
    std::vector<float> midRing;
    std::array<bool, 128> heldNotes {};

    int grainLen = 960;
    int grainPhase[2] { 0, 480 };
    double grainDelay[2] { 960.0, 960.0 };

    double svfIc1[2] { 0.0, 0.0 };
    double svfIc2[2] { 0.0, 0.0 };
    double dcR = 0.997;
    double dcX1[2] { 0.0, 0.0 };
    double dcY1[2] { 0.0, 0.0 };

    float fastEnvCoeff = 0.99f, slowEnvCoeff = 0.999f;
    float fastEnv = 0.0f, slowEnv = 0.0f;
    int sustainCounter = 0;
    bool sustainActive = false;
    float glideProgress = 0.0f;
    double vibratoPhase = 0.0;
    int yinPeriodSamples = 218;
    int yinCounter = 0;
    bool wasPlaying = false;

    juce::LinearSmoothedValue<float> bypassRamp;
    juce::LinearSmoothedValue<float> mixRamp;
};

} // namespace merge::dsp
