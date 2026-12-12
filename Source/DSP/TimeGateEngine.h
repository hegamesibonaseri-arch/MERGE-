#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include "LockFreeTelemetry.h"
#include <cmath>
#include <limits>
#include <algorithm>

class TimeGateEngine
{
public:
    static constexpr double kJumpDetectSamples   = 48.0;
    static constexpr double kRingSeconds         = 24.0;
    static constexpr double kSixteenthPhase      = 0.0625;
    static constexpr double kStutterWindowPhase  = 0.25;
    static constexpr double kBeat4StartPhase     = 0.75;
    static constexpr double kBeat4SpanPhase      = 0.25;
    static constexpr double kTapeStopMaxOffset   = 0.125;

    void prepare(double newSampleRate, int /*maxBlockSize*/)
    {
        sampleRate = std::max(8000.0, newSampleRate);

        maxBufferSamples = static_cast<int>(std::ceil(sampleRate * kRingSeconds)) + 16;
        ringBuffer.setSize(2, maxBufferSamples, false, true, false);

        fastCoeff = std::exp(-1.0f / static_cast<float>(0.002 * sampleRate));
        slowCoeff = std::exp(-1.0f / static_cast<float>(0.040 * sampleRate));
        lutSmoothCoeff = std::exp(-1.0 / std::max(1.0, 0.003 * sampleRate));
        auto dcCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, 5.0);
        dcL.coefficients = dcCoeffs;
        dcR.coefficients = dcCoeffs;
        mixSmoothed.reset(sampleRate, 0.015);
        reset();
    }

    void reset() noexcept
    {
        ringBuffer.clear();
        dcL.reset();
        dcR.reset();
        writePos = 0;
        localPhase = 0.0;
        fastEnv = 0.0f;
        slowEnv = 0.0f;
        crossfadeSamplesRemaining = 0;
        crossfadeTotalSamples = 1;
        oldReadOffsetSamples = 0.0;
        previousReadOffsetSamples = 0.0;
        smoothedLutOffsetSamples = 0.0;
        prevExternalSustain = false;
    }

    static inline float readCubicSafe(const float* buf, double exactIndex, int bufSize) noexcept
    {
        if (buf == nullptr || bufSize <= 4 || !std::isfinite(exactIndex))
            return 0.0f;

        const double sizeD = static_cast<double>(bufSize);
        if (exactIndex < 0.0)
        {
            exactIndex += sizeD;
            if (exactIndex < 0.0)
                exactIndex = std::fmod(exactIndex, sizeD) + sizeD;
        }
        else if (exactIndex >= sizeD)
        {
            exactIndex -= sizeD;
            if (exactIndex >= sizeD)
                exactIndex = std::fmod(exactIndex, sizeD);
        }
        if (exactIndex >= sizeD || exactIndex < 0.0)
            exactIndex = 0.0;

        const int i1 = static_cast<int>(exactIndex);
        const float frac = static_cast<float>(exactIndex - static_cast<double>(i1));

        const int i0 = (i1 == 0) ? (bufSize - 1) : (i1 - 1);
        const int i2 = (i1 + 1 >= bufSize) ? 0 : (i1 + 1);
        const int i3 = (i2 + 1 >= bufSize) ? 0 : (i2 + 1);

        const float y0 = buf[i0];
        const float y1 = buf[i1];
        const float y2 = buf[i2];
        const float y3 = buf[i3];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    static inline double evaluateTimeOffset(double phase, int patternIndex) noexcept
    {
        switch (patternIndex)
        {
            case 0:
                return phase * 0.5;
            case 1:
                if (phase < kStutterWindowPhase)
                    return std::floor(phase / kSixteenthPhase) * kSixteenthPhase;
                return 0.0;
            case 2:
                if (phase < kBeat4StartPhase)
                    return 0.0;
                {
                    const double t = (phase - kBeat4StartPhase) / kBeat4SpanPhase;
                    return kTapeStopMaxOffset * (t * t);
                }
            case 3:
                if (phase < kBeat4StartPhase)
                    return 0.0;
                return 2.0 * (phase - kBeat4StartPhase);
            default:
                return 0.0;
        }
    }

    // trigMode: 0 Host Sync, 1 Transient, 2 MIDI Trig, 3 M02 Sustain Link
    void process(juce::AudioBuffer<float>& buffer,
                 const DoubleBufferedCurveLut* curveLut,
                 const juce::MidiBuffer& midiMessages,
                 int midiStartSample,
                 double bpm,
                 double beatsPerBar,
                 double hostPpq,
                 bool isPlaying,
                 bool bypass,
                 float sensitivity,
                 float mix,
                 float threshDb,
                 int gridChoice,
                 float declickMs,
                 int trigMode,
                 int patternIndex,
                 bool externalSustainTrigger,
                 float& outCursorPhase,
                 float& outOffsetMs,
                 bool& outTransientFired) noexcept
    {
        mixSmoothed.setTargetValue(bypass ? 0.0f : mix);
        outTransientFired = false;

        const bool sustainRisingEdge = externalSustainTrigger && !prevExternalSustain;
        prevExternalSustain = externalSustainTrigger;

        const int numChannels = std::min(buffer.getNumChannels(), 2);
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0 || maxBufferSamples <= 16)
            return;

        const double safeBpm = std::clamp(std::isfinite(bpm) ? bpm : 120.0, 20.0, 999.0);
        const double safeBeatsPerBar = (std::isfinite(beatsPerBar) && beatsPerBar >= 1.0) ? std::min(beatsPerBar, 32.0) : 4.0;
        const double bars = (gridChoice == 0) ? 0.5 : (gridChoice == 1) ? 1.0 : (gridChoice == 2) ? 2.0 : 4.0;
        const double beatsPerCycle = bars * safeBeatsPerBar;
        const double samplesPerBeat = (60.0 / safeBpm) * sampleRate;
        const double cycleSamples = std::min(static_cast<double>(maxBufferSamples - 16), beatsPerCycle * samplesPerBeat);
        const double phaseInc = 1.0 / std::max(1.0, cycleSamples);

        if (isPlaying && trigMode == 0 && std::isfinite(hostPpq))
        {
            double wrapped = std::fmod(hostPpq / beatsPerCycle, 1.0);
            if (wrapped < 0.0) wrapped += 1.0;
            localPhase = wrapped;
        }

        const float threshLin = juce::Decibels::decibelsToGain(threshDb);
        const int requestedDeclickSamples = std::max(1, static_cast<int>(std::round((declickMs * 0.001) * sampleRate)));
        const double jumpThreshold = std::max(kJumpDetectSamples, 0.001 * sampleRate);
        const bool useCustomLut = (curveLut != nullptr && curveLut->isCustomEnabledAudio(0));

        // sample-accurate MIDI note-on walk (only used in MIDI Trig mode)
        auto midiIt = midiMessages.findNextSamplePosition(midiStartSample);
        const auto midiEnd = midiMessages.end();
        const int midiRangeEnd = midiStartSample + numSamples;
        auto advanceToNextNoteOn = [&]() noexcept -> int
        {
            while (midiIt != midiEnd)
            {
                const auto md = *midiIt;
                if (md.samplePosition >= midiRangeEnd)
                    return std::numeric_limits<int>::max();
                if (md.getMessage().isNoteOn())
                    return md.samplePosition;
                ++midiIt;
            }
            return std::numeric_limits<int>::max();
        };
        int nextNoteOnSample = (trigMode == 2) ? advanceToNextNoteOn() : std::numeric_limits<int>::max();

        auto* ringL = ringBuffer.getWritePointer(0);
        auto* ringR = ringBuffer.getWritePointer(1);
        auto* audioL = buffer.getWritePointer(0);
        auto* audioR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = audioL[i];
            const float inR = (audioR != nullptr) ? audioR[i] : inL;

            const float wetInL = dcL.processSample(inL);
            const float wetInR = (audioR != nullptr) ? dcR.processSample(inR) : wetInL;

            ringL[writePos] = wetInL;
            ringR[writePos] = wetInR;

            const float monoAbs = 0.5f * (std::abs(wetInL) + std::abs(wetInR));
            fastEnv = fastCoeff * fastEnv + (1.0f - fastCoeff) * monoAbs;
            slowEnv = slowCoeff * slowEnv + (1.0f - slowCoeff) * monoAbs;

            bool triggerReset = false;
            if (trigMode == 1 && sensitivity > 0.01f)
            {
                const float flux = fastEnv - slowEnv;
                const float adaptiveThresh = threshLin * (1.5f - sensitivity);
                if (flux > adaptiveThresh && localPhase > 0.06)
                    triggerReset = true;
            }
            else if (trigMode == 2)
            {
                while (nextNoteOnSample <= midiStartSample + i)
                {
                    triggerReset = true;
                    ++midiIt;
                    nextNoteOnSample = advanceToNextNoteOn();
                }
            }
            else if (trigMode == 3 && sustainRisingEdge && i == 0)
            {
                triggerReset = true;
            }

            if (triggerReset)
            {
                localPhase = 0.0;
                outTransientFired = true;
            }

            const double normOffset = useCustomLut
                ? static_cast<double>(curveLut->sampleAudio(0, localPhase)) * 0.5
                : evaluateTimeOffset(localPhase, patternIndex);

            const double rawTargetOffset = std::clamp(normOffset * cycleSamples, 0.0, static_cast<double>(maxBufferSamples - 8));
            // Smooth custom-spline offsets (3 ms one-pole) to prevent zipper noise during live node drags
            if (useCustomLut)
                smoothedLutOffsetSamples = lutSmoothCoeff * smoothedLutOffsetSamples + (1.0 - lutSmoothCoeff) * rawTargetOffset;
            else
                smoothedLutOffsetSamples = rawTargetOffset;
            const double targetOffsetSamples = smoothedLutOffsetSamples;

            // Start a de-click crossfade only on genuine discontinuities, and never while one is running.
            if (crossfadeSamplesRemaining == 0 && std::abs(targetOffsetSamples - previousReadOffsetSamples) > jumpThreshold)
            {
                oldReadOffsetSamples = previousReadOffsetSamples;
                crossfadeTotalSamples = requestedDeclickSamples;
                crossfadeSamplesRemaining = requestedDeclickSamples;
            }

            const double readIdxNew = static_cast<double>(writePos) - targetOffsetSamples;
            float wetL = readCubicSafe(ringL, readIdxNew, maxBufferSamples);
            float wetR = readCubicSafe(ringR, readIdxNew, maxBufferSamples);

            if (crossfadeSamplesRemaining > 0)
            {
                const float t = 1.0f - (static_cast<float>(crossfadeSamplesRemaining) / static_cast<float>(crossfadeTotalSamples));
                const float fadeIn = std::sin(t * juce::MathConstants<float>::halfPi);
                const float fadeOut = std::cos(t * juce::MathConstants<float>::halfPi);

                // the outgoing head keeps its offset, i.e. keeps playing at normal speed
                const double readIdxOld = static_cast<double>(writePos) - oldReadOffsetSamples;
                const float oldL = readCubicSafe(ringL, readIdxOld, maxBufferSamples);
                const float oldR = readCubicSafe(ringR, readIdxOld, maxBufferSamples);

                wetL = wetL * fadeIn + oldL * fadeOut;
                wetR = wetR * fadeIn + oldR * fadeOut;
                --crossfadeSamplesRemaining;
            }

            previousReadOffsetSamples = targetOffsetSamples;

            const float m = mixSmoothed.getNextValue();
            audioL[i] = inL * (1.0f - m) + wetL * m;
            if (audioR != nullptr)
                audioR[i] = inR * (1.0f - m) + wetR * m;

            if (++writePos >= maxBufferSamples)
                writePos = 0;

            localPhase += phaseInc;
            if (localPhase >= 1.0)
                localPhase -= 1.0;
        }

        outCursorPhase = static_cast<float>(localPhase);
        outOffsetMs = -static_cast<float>((previousReadOffsetSamples / sampleRate) * 1000.0);
    }

private:
    double sampleRate = 48000.0;
    int maxBufferSamples = 0;
    juce::AudioBuffer<float> ringBuffer;
    int writePos = 0;
    double localPhase = 0.0;

    float fastEnv = 0.0f, slowEnv = 0.0f;
    float fastCoeff = 0.99f, slowCoeff = 0.999f;

    int crossfadeSamplesRemaining = 0;
    int crossfadeTotalSamples = 1;
    double oldReadOffsetSamples = 0.0;
    double previousReadOffsetSamples = 0.0;
    double smoothedLutOffsetSamples = 0.0;
    double lutSmoothCoeff = 0.99;

    bool prevExternalSustain = false;

    juce::dsp::IIR::Filter<float> dcL, dcR;
    juce::SmoothedValue<float> mixSmoothed;
};
