#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "LockFreeTelemetry.h"
#include <cmath>
#include <algorithm>

class SidechainPumpEngine
{
public:
    static constexpr float kExtScTriggerHigh     = 0.08f;
    static constexpr float kExtScTriggerLow      = 0.03f;
    static constexpr double kPocketEndPhase      = 0.04;
    static constexpr double kReleaseEndPhase     = 0.42;
    static constexpr double kLookaheadRampSec    = 0.0015;

    void prepare(double newSampleRate, int maxBlockSize)
    {
        sampleRate = std::max(8000.0, newSampleRate);
        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(std::max(1, maxBlockSize)), 2 };

        lowPass.prepare(spec);
        highPass.prepare(spec);
        lowPass.setType(juce::dsp::LinkwitzRileyFilterType::lowpass);
        highPass.setType(juce::dsp::LinkwitzRileyFilterType::highpass);
        currentCrossoverHz = -1.0f;
        updateCrossover(120.0f);

        auto dcCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, 10.0);
        dcL.coefficients = dcCoeffs;
        dcR.coefficients = dcCoeffs;

        lastSmoothingMs = 1.5f;
        updateGainCoeff(lastSmoothingMs);
        mixSmoothed.reset(sampleRate, 0.015);
        depthSmoothed.reset(sampleRate, 0.010);
        subDuckSmoothed.reset(sampleRate, 0.010);
        topDuckSmoothed.reset(sampleRate, 0.010);
        crossoverMixSmoothed.reset(sampleRate, 0.010);
        bypassSmoothed.reset(sampleRate, 0.010);
        bypassSmoothed.setCurrentAndTargetValue(1.0f);

        scAttackCoeff = std::exp(-1.0f / static_cast<float>(0.0005 * sampleRate));
        scReleaseCoeff = std::exp(-1.0f / static_cast<float>(0.040 * sampleRate));
        reset();
    }

    void reset() noexcept
    {
        lowPass.reset();
        highPass.reset();
        dcL.reset();
        dcR.reset();
        localPhase = 0.0;
        extScEnv = 0.0f;
        extScTriggered = false;
        extScPhase = 1.0;
        gainSub = gainTop = gainFull = 1.0f;
    }

    void updateCrossover(float freqHz) noexcept
    {
        if (std::abs(freqHz - currentCrossoverHz) > 0.5f)
        {
            currentCrossoverHz = freqHz;
            lowPass.setCutoffFrequency(freqHz);
            highPass.setCutoffFrequency(freqHz);
        }
    }

    static inline float evaluatePumpCurve(double phase, double rampWidth = 0.015) noexcept
    {
        if (phase < kPocketEndPhase)
            return 0.0f;
        if (phase < kReleaseEndPhase)
        {
            const float t = static_cast<float>((phase - kPocketEndPhase) / (kReleaseEndPhase - kPocketEndPhase));
            return t * t * (3.0f - 2.0f * t);
        }
        const double rampStart = 1.0 - std::clamp(rampWidth, 0.0005, 0.12);
        if (phase > rampStart)
        {
            const float t = static_cast<float>((1.0 - phase) / std::max(1.0e-6, 1.0 - rampStart));
            return juce::jlimit(0.0f, 1.0f, t);
        }
        return 1.0f;
    }

    void process(juce::AudioBuffer<float>& buffer,
                 const DoubleBufferedCurveLut* curveLut,
                 const juce::AudioBuffer<float>* externalSidechain,
                 double bpm,
                 double hostPpq,
                 bool isPlaying,
                 bool bypass,
                 float sensitivityDepth,
                 float mix,
                 int rateChoice,
                 int subSafeChoice,
                 float subDuckAmount,
                 float topDuckAmount,
                 float smoothingMs,
                 float& outPeakGainReductionDb,
                 float& outPhase,
                 bool& outExtScActive) noexcept
    {
        mixSmoothed.setTargetValue(mix);
        bypassSmoothed.setTargetValue(bypass ? 0.0f : 1.0f);
        depthSmoothed.setTargetValue(sensitivityDepth);
        subDuckSmoothed.setTargetValue(subDuckAmount);
        topDuckSmoothed.setTargetValue(topDuckAmount);

        const bool useCrossover = (subSafeChoice > 0);
        crossoverMixSmoothed.setTargetValue(useCrossover ? 1.0f : 0.0f);

        if (std::abs(smoothingMs - lastSmoothingMs) > 1.0e-4f)
        {
            lastSmoothingMs = smoothingMs;
            updateGainCoeff(smoothingMs); // changes the coefficient only; the gain state is never reset
        }

        const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 20.0, 999.0);
        const double beatsPerCycle = (rateChoice == 0) ? 2.0 : (rateChoice == 1) ? 1.0 : (rateChoice == 2) ? 0.5 : 0.25;
        const double samplesPerCycle = (60.0 / safeBpm) * beatsPerCycle * sampleRate;
        const double phaseInc = 1.0 / std::max(1.0, samplesPerCycle);
        const double fixedRampWidth = std::clamp((kLookaheadRampSec * sampleRate) / std::max(1.0, samplesPerCycle), 0.0005, 0.12);

        if (isPlaying && std::isfinite(hostPpq))
        {
            double wrapped = std::fmod(hostPpq / beatsPerCycle, 1.0);
            if (wrapped < 0.0) wrapped += 1.0;
            localPhase = wrapped;
        }

        if (useCrossover)
        {
            const float freq = (subSafeChoice == 1) ? 80.0f : (subSafeChoice == 2) ? 120.0f : 160.0f;
            updateCrossover(freq);
        }

        const int numChannels = std::min(buffer.getNumChannels(), 2);
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0)
            return;

        const bool hasExtSc = (externalSidechain != nullptr
                               && externalSidechain->getNumChannels() > 0
                               && externalSidechain->getNumSamples() >= numSamples);
        const float* scL = hasExtSc ? externalSidechain->getReadPointer(0) : nullptr;
        const float* scR = (hasExtSc && externalSidechain->getNumChannels() > 1) ? externalSidechain->getReadPointer(1) : scL;
        const bool useCustomLut = (curveLut != nullptr && curveLut->isCustomEnabledAudio(2));

        float minGainObserved = 1.0f;
        bool extActive = false;

        float* chPtr[2] = { buffer.getWritePointer(0), (numChannels > 1) ? buffer.getWritePointer(1) : nullptr };

        for (int i = 0; i < numSamples; ++i)
        {
            double activePhase = localPhase;

            if (hasExtSc)
            {
                const float scPeak = 0.5f * (std::abs(scL[i]) + std::abs(scR[i]));
                const float c = (scPeak > extScEnv) ? scAttackCoeff : scReleaseCoeff;
                extScEnv = c * extScEnv + (1.0f - c) * scPeak;
                if (extScEnv > 0.001f)
                    extActive = true;

                if (extScEnv > kExtScTriggerHigh && !extScTriggered)
                {
                    extScTriggered = true;
                    extScPhase = 0.0;
                }
                else if (extScEnv < kExtScTriggerLow)
                {
                    extScTriggered = false;
                }

                if (extScPhase < 1.0)
                {
                    activePhase = extScPhase;
                    extScPhase = std::min(1.0, extScPhase + phaseInc);
                }
            }

            const float depth = depthSmoothed.getNextValue();
            const float subAmt = subDuckSmoothed.getNextValue();
            const float topAmt = topDuckSmoothed.getNextValue();
            const float xoverMix = crossoverMixSmoothed.getNextValue();
            const float bypassGain = bypassSmoothed.getNextValue();

            const float rawCurve = useCustomLut
                ? curveLut->sampleAudio(2, activePhase)
                : evaluatePumpCurve(activePhase, fixedRampWidth);

            const float attenuation = (1.0f - rawCurve) * depth;

            gainSub  = gainCoeff * gainSub  + (1.0f - gainCoeff) * (1.0f - attenuation * subAmt);
            gainTop  = gainCoeff * gainTop  + (1.0f - gainCoeff) * (1.0f - attenuation * topAmt);
            gainFull = gainCoeff * gainFull + (1.0f - gainCoeff) * (1.0f - attenuation);
            const float m = mixSmoothed.getNextValue();

            const float effectiveWetGain = (1.0f - xoverMix) * gainFull + xoverMix * std::min(gainSub, gainTop);
            const float effectiveTotalGain = (1.0f - bypassGain) + bypassGain * ((1.0f - m) + m * effectiveWetGain);
            minGainObserved = std::min(minGainObserved, effectiveTotalGain);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float dry = chPtr[ch][i];
                const float x = (ch == 0) ? dcL.processSample(dry) : dcR.processSample(dry);

                const float lowBand  = lowPass.processSample(ch, x);
                const float highBand = highPass.processSample(ch, x);

                const float xAligned = lowBand + highBand;
                const float wetCrossed = lowBand * gainSub + highBand * gainTop;
                const float outCrossed = xAligned * (1.0f - m) + wetCrossed * m;
                const float outFullBand = dry * (1.0f - m) + (x * gainFull) * m;

                const float wetModuleOut = outFullBand * (1.0f - xoverMix) + outCrossed * xoverMix;
                chPtr[ch][i] = dry * (1.0f - bypassGain) + wetModuleOut * bypassGain;
            }

            localPhase += phaseInc;
            if (localPhase >= 1.0)
                localPhase -= 1.0;
        }

        outPeakGainReductionDb = juce::Decibels::gainToDecibels(std::max(0.0001f, minGainObserved));
        outPhase = static_cast<float>(localPhase);
        outExtScActive = extActive;
    }

private:
    void updateGainCoeff(float smoothingMs) noexcept
    {
        // Minimum 0.35 ms floor guarantees zero zipper noise on live spline drags even at 0 ms
        const double smoothSec = std::max(0.00035, static_cast<double>(smoothingMs) * 0.001);
        // time constant of one third of the smoothing time, so ~95% is reached within it
        gainCoeff = std::exp(-1.0f / static_cast<float>(std::max(1.0, (smoothSec / 3.0) * sampleRate)));
    }

    double sampleRate = 48000.0;
    double localPhase = 0.0;
    float currentCrossoverHz = 120.0f;
    float lastSmoothingMs = 1.5f;

    float extScEnv = 0.0f;
    float scAttackCoeff = 0.9f;
    float scReleaseCoeff = 0.99f;
    bool extScTriggered = false;
    double extScPhase = 1.0;

    float gainCoeff = 0.9f;
    float gainSub = 1.0f, gainTop = 1.0f, gainFull = 1.0f;

    juce::dsp::LinkwitzRileyFilter<float> lowPass;
    juce::dsp::LinkwitzRileyFilter<float> highPass;
    juce::dsp::IIR::Filter<float> dcL, dcR;

    juce::SmoothedValue<float> mixSmoothed;
    juce::SmoothedValue<float> depthSmoothed;
    juce::SmoothedValue<float> subDuckSmoothed;
    juce::SmoothedValue<float> topDuckSmoothed;
    juce::SmoothedValue<float> crossoverMixSmoothed;
    juce::SmoothedValue<float> bypassSmoothed;
};
