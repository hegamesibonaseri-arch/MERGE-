#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>

class ChordSwayEngine
{
public:
    static constexpr double monoLatencySec      = 0.012;
    static constexpr double polyLatencySec      = 0.024;
    static constexpr float kDetectionGateLinear = 0.003981f; // -48 dBFS
    static constexpr float kSwayOvershootGain   = 0.08f;
    static constexpr float kMaxHoldMs           = 1200.0f;
    static constexpr float kMinHoldMs           = 120.0f;
    static constexpr float kYinCmndfThreshold   = 0.15f;

    void prepare(double newSampleRate, int maxBlockSize)
    {
        sampleRate = std::max(8000.0, newSampleRate);

        fixedLatency = std::max(64, static_cast<int>(std::round(polyLatencySec * sampleRate)));
        polyWindowSamples = 2.0 * static_cast<double>(fixedLatency);
        monoWindowSamples = 2.0 * static_cast<double>(std::max(64, static_cast<int>(std::round(monoLatencySec * sampleRate))));

        delayLineLength = static_cast<int>(std::ceil(sampleRate * 0.25)) + 64;
        delayBuffer.setSize(2, delayLineLength, false, true, false);

        dryDelayLength = fixedLatency + 64;
        dryDelayBuffer.setSize(2, dryDelayLength, false, true, false);

        for (int i = 0; i < hannLutSize; ++i)
        {
            const float phase = static_cast<float>(i) / static_cast<float>(hannLutSize);
            hannLut[static_cast<size_t>(i)] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * phase));
        }

        juce::dsp::ProcessSpec spec{ sampleRate, static_cast<juce::uint32>(std::max(1, maxBlockSize)), 2 };
        antiImageFilter.prepare(spec);
        antiImageFilter.setType(juce::dsp::StateVariableTPTFilterType::lowpass);
        const float nyquistGuard = static_cast<float>(0.45 * sampleRate);
        cutoffSmoothed.reset(sampleRate / 16.0, 0.010);
        cutoffSmoothed.setCurrentAndTargetValue(nyquistGuard);
        antiImageFilter.setCutoffFrequency(nyquistGuard);

        yinDecimFactor = std::max(1, static_cast<int>(std::round(sampleRate / 24000.0)));
        yinEffectiveRate = sampleRate / static_cast<double>(yinDecimFactor);
        yinMinTau = std::max(2, static_cast<int>(std::floor(yinEffectiveRate / 1200.0)));
        yinMaxTau = std::min(384, static_cast<int>(std::ceil(yinEffectiveRate / 65.0)));
        yinCmndf.assign(static_cast<size_t>(yinMaxTau + 2), 1.0f);
        yinLpCoeff = static_cast<float>(1.0 - std::exp(-juce::MathConstants<double>::twoPi * (0.4 * yinEffectiveRate) / sampleRate));

        envAttack = std::exp(-1.0f / static_cast<float>(0.005 * sampleRate));
        envRelease = std::exp(-1.0f / static_cast<float>(0.080 * sampleRate));
        onsetFastAttack = std::exp(-1.0f / static_cast<float>(0.003 * sampleRate));
        onsetFastRelease = std::exp(-1.0f / static_cast<float>(0.020 * sampleRate));
        onsetSlowCoeff = std::exp(-1.0f / static_cast<float>(0.035 * sampleRate));
        onsetHoldoffSamples = static_cast<int>(std::round(0.040 * sampleRate));

        auto dcCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass(sampleRate, 5.0);
        dcL.coefficients = dcCoeffs;
        dcR.coefficients = dcCoeffs;

        mixSmoothed.reset(sampleRate, 0.020);
        reset();
    }

    void reset() noexcept
    {
        delayBuffer.clear();
        dryDelayBuffer.clear();
        antiImageFilter.reset();
        dcL.reset();
        dcR.reset();

        writePos = 0;
        dryWritePos = 0;
        grainPhase = 0.5;
        cachedPitchRatio = 1.0;

        envFollower = 0.0f;
        onsetFastEnv = 0.0f;
        onsetSlowEnv = 0.0f;
        onsetHoldoff = 0;
        sustainSamples = 0;
        swayEnvelope = 0.0f;
        currentSemitoneShift = 0.0f;
        targetSemitoneShift = 0.0f;
        activeMidiNotes.fill(false);
        wasPlaying = false;

        yinRing.fill(0.0f);
        yinSnapshot.fill(0.0f);
        yinWritePos = 0;
        yinLp = 0.0f;
        yinDecimCount = 0;
        yinFilled = 0;
        yinSamplesSinceSnapshot = 0;
        yinActive = false;
        yinRunningTau = 1;
        yinRunningSum = 0.0f;
        detectedPeriodSamples = sampleRate / 220.0;
        smoothedWindow = polyWindowSamples;
    }

    // Constant for both mono and poly mode: the plugin never changes its reported latency at runtime.
    int getLatencySamples() const noexcept
    {
        return std::max(64, static_cast<int>(std::round(polyLatencySec * sampleRate)));
    }

    void handleMidiBufferRange(const juce::MidiBuffer& midiMessages, int startSample, int numSamples) noexcept
    {
        const int endSample = startSample + numSamples;
        for (const auto metadata : midiMessages)
        {
            if (metadata.samplePosition < startSample || metadata.samplePosition >= endSample)
                continue;

            const auto msg = metadata.getMessage();
            if (msg.isAllNotesOff() || msg.isAllSoundOff())
            {
                activeMidiNotes.fill(false);
            }
            else if (msg.isNoteOn())
            {
                const int note = msg.getNoteNumber();
                if (note >= 0 && note < 128)
                    activeMidiNotes[static_cast<size_t>(note)] = true;
            }
            else if (msg.isNoteOff())
            {
                const int note = msg.getNoteNumber();
                if (note >= 0 && note < 128)
                    activeMidiNotes[static_cast<size_t>(note)] = false;
            }
        }
    }

    // Returns the semitone target. usedMidi is set when the target came from held MIDI notes.
    float resolveHarmonicTarget(int keyRoot, int scaleIndex, bool midiFollow, int contourIndex,
                                bool& usedMidi, int& chordRootPc) const noexcept
    {
        static constexpr std::array<std::array<int, 7>, 4> scales = {{
            {{0, 2, 4, 5, 7, 9, 11}},
            {{0, 2, 3, 5, 7, 8, 10}},
            {{0, 2, 3, 5, 7, 9, 10}},
            {{0, 3, 5, 7, 10, 12, 15}}
        }};

        usedMidi = false;
        chordRootPc = keyRoot;

        if (midiFollow)
        {
            int lowest = -1;
            for (int n = 0; n < 128; ++n)
            {
                if (activeMidiNotes[static_cast<size_t>(n)]) { lowest = n; break; }
            }

            if (lowest >= 0)
            {
                const int rootPc = lowest % 12;
                chordRootPc = rootPc;

                // nearest other chord tone (by pitch class) relative to the lowest held note, in [-6, +6]
                int best = 0;
                for (int n = lowest + 1; n < 128; ++n)
                {
                    if (!activeMidiNotes[static_cast<size_t>(n)])
                        continue;
                    int interval = ((n % 12) - rootPc + 12) % 12;
                    if (interval == 0)
                        continue;
                    if (interval > 6)
                        interval -= 12;
                    if (best == 0 || std::abs(interval) < std::abs(best))
                        best = interval;
                }

                if (best != 0)
                {
                    usedMidi = true;
                    return static_cast<float>(best);
                }
            }
        }

        const bool pent = (scaleIndex == 3);
        const auto& sc = scales[static_cast<size_t>(juce::jlimit(0, 3, scaleIndex))];
        const float third = static_cast<float>(sc[pent ? 1u : 2u]);
        const float fifth = static_cast<float>(sc[pent ? 3u : 4u]);
        return (contourIndex == 2) ? fifth : third;
    }

    static inline float applyContourCurve(float t, int contourIndex) noexcept
    {
        t = juce::jlimit(0.0f, 1.0f, t);
        const float sCurve = t * t * (3.0f - 2.0f * t);
        if (contourIndex == 0)
            return sCurve + std::sin(t * juce::MathConstants<float>::pi) * kSwayOvershootGain;
        if (contourIndex == 1)
            return t * t * t;
        return sCurve;
    }

    void process(juce::AudioBuffer<float>& buffer,
                 const juce::MidiBuffer& midiMessages,
                 int midiStartSample,
                 bool isPlaying,
                 bool bypass,
                 float sensitivity,
                 float mix,
                 int keyRoot,
                 int scaleIndex,
                 bool midiFollow,
                 int contourIndex,
                 float glideMs,
                 bool polyMode,
                 float& outSwayProgress,
                 float& outCurrentSemitones,
                 int& outSourceRoot,
                 int& outTargetRoot,
                 bool& outSustainActive,
                 bool& outMidiActive) noexcept
    {
        const int numChannels = std::min(buffer.getNumChannels(), 2);
        const int numSamples = buffer.getNumSamples();
        if (numChannels == 0 || numSamples == 0 || delayLineLength <= 16)
            return;

        if (wasPlaying && !isPlaying)
            activeMidiNotes.fill(false);
        wasPlaying = isPlaying;

        handleMidiBufferRange(midiMessages, midiStartSample, numSamples);
        mixSmoothed.setTargetValue(bypass ? 0.0f : mix);

        const int latency = fixedLatency;
        const double targetWindow = polyMode ? polyWindowSamples : monoWindowSamples;

        const float holdThresholdMs = kMaxHoldMs - sensitivity * (kMaxHoldMs - kMinHoldMs);
        const int holdThresholdSamples = static_cast<int>(std::round((holdThresholdMs * 0.001) * sampleRate));
        const float glideInc = 1.0f / std::max(1.0f, static_cast<float>((glideMs * 0.001) * sampleRate));

        bool usedMidi = false;
        int chordRootPc = keyRoot;
        const float resolvedTarget = resolveHarmonicTarget(keyRoot, scaleIndex, midiFollow, contourIndex, usedMidi, chordRootPc);
        const float nyquistGuard = static_cast<float>(0.45 * sampleRate);

        auto* delL = delayBuffer.getWritePointer(0);
        auto* delR = delayBuffer.getWritePointer(1);
        auto* dryDelL = dryDelayBuffer.getWritePointer(0);
        auto* dryDelR = dryDelayBuffer.getWritePointer(1);
        auto* audioL = buffer.getWritePointer(0);
        auto* audioR = (numChannels > 1) ? buffer.getWritePointer(1) : nullptr;

        for (int i = 0; i < numSamples; ++i)
        {
            const float inL = audioL[i];
            const float inR = (audioR != nullptr) ? audioR[i] : inL;

            dryDelL[dryWritePos] = inL;
            dryDelR[dryWritePos] = inR;
            int delayedDryIdx = dryWritePos - latency;
            if (delayedDryIdx < 0) delayedDryIdx += dryDelayLength;
            const float dryL = dryDelL[delayedDryIdx];
            const float dryR = dryDelR[delayedDryIdx];

            const float wetInL = dcL.processSample(inL);
            const float wetInR = (audioR != nullptr) ? dcR.processSample(inR) : wetInL;
            const float monoIn = 0.5f * (wetInL + wetInR);

            const float level = 0.5f * (std::abs(wetInL) + std::abs(wetInR));
            const float coeff = (level > envFollower) ? envAttack : envRelease;
            envFollower = coeff * envFollower + (1.0f - coeff) * level;

            // dual-envelope onset detector (independent of sample rate and block size)
            onsetFastEnv = ((level > onsetFastEnv) ? onsetFastAttack : onsetFastRelease) * onsetFastEnv
                         + (1.0f - ((level > onsetFastEnv) ? onsetFastAttack : onsetFastRelease)) * level;
            onsetSlowEnv = onsetSlowCoeff * onsetSlowEnv + (1.0f - onsetSlowCoeff) * level;

            if (onsetHoldoff > 0)
                --onsetHoldoff;

            bool isNewOnset = false;
            if (onsetHoldoff == 0)
            {
                const float flux = onsetFastEnv - onsetSlowEnv;
                if (flux > std::max(kDetectionGateLinear * 2.0f, onsetSlowEnv * 0.55f))
                {
                    isNewOnset = true;
                    onsetHoldoff = onsetHoldoffSamples;
                }
            }

            const bool isNoteActive = (envFollower > kDetectionGateLinear);

            if (!isNoteActive || isNewOnset)
            {
                sustainSamples = 0;
                swayEnvelope = std::max(0.0f, swayEnvelope - glideInc * 2.5f);
            }
            else
            {
                ++sustainSamples;
                if (sustainSamples >= holdThresholdSamples)
                {
                    targetSemitoneShift = resolvedTarget * (0.4f + 0.6f * sensitivity);
                    swayEnvelope = std::min(1.0f, swayEnvelope + glideInc);
                }
            }

            if (!polyMode)
                pushYinSample(monoIn);

            const float curvedProgress = applyContourCurve(swayEnvelope, contourIndex);
            currentSemitoneShift = targetSemitoneShift * curvedProgress;

            if ((i & 15) == 0)
            {
                cachedPitchRatio = std::pow(2.0, static_cast<double>(currentSemitoneShift) / 12.0);
                const float desiredCutoff = (cachedPitchRatio > 1.0)
                    ? std::clamp(static_cast<float>(nyquistGuard / cachedPitchRatio), 1200.0f, nyquistGuard)
                    : nyquistGuard;
                cutoffSmoothed.setTargetValue(desiredCutoff);
                antiImageFilter.setCutoffFrequency(cutoffSmoothed.getNextValue());
            }

            delL[writePos] = antiImageFilter.processSample(0, wetInL);
            delR[writePos] = antiImageFilter.processSample(1, wetInR);

            double windowTarget = targetWindow;
            if (!polyMode && detectedPeriodSamples > 16.0)
            {
                const double multiples = std::max(1.0, std::round(monoWindowSamples / detectedPeriodSamples));
                windowTarget = std::clamp(multiples * detectedPeriodSamples,
                                          monoWindowSamples * 0.5,
                                          monoWindowSamples * 1.25);
            }
            smoothedWindow += 0.002 * (windowTarget - smoothedWindow);
            const double activeWindow = smoothedWindow;

            if (std::abs(currentSemitoneShift) < 0.001f)
            {
                grainPhase += 0.002 * (0.5 - grainPhase);
            }
            else
            {
                const double phaseDelta = (1.0 - cachedPitchRatio) / std::max(32.0, activeWindow);
                grainPhase += phaseDelta;
                grainPhase = std::fmod(grainPhase, 1.0);
                if (grainPhase < 0.0) grainPhase += 1.0;
            }

            const double phaseA = grainPhase;
            const double phaseB = (phaseA >= 0.5) ? (phaseA - 0.5) : (phaseA + 0.5);

            const float winA = readHannLut(phaseA);
            const float winB = readHannLut(phaseB);

            const double centerOffset = static_cast<double>(latency);
            const double delayA = std::clamp(centerOffset + (phaseA - 0.5) * activeWindow, 2.0, static_cast<double>(delayLineLength - 6));
            const double delayB = std::clamp(centerOffset + (phaseB - 0.5) * activeWindow, 2.0, static_cast<double>(delayLineLength - 6));

            const float wetL = readCubicSafe(delL, static_cast<double>(writePos) - delayA, delayLineLength) * winA
                             + readCubicSafe(delL, static_cast<double>(writePos) - delayB, delayLineLength) * winB;
            const float wetR = readCubicSafe(delR, static_cast<double>(writePos) - delayA, delayLineLength) * winA
                             + readCubicSafe(delR, static_cast<double>(writePos) - delayB, delayLineLength) * winB;

            const float m = mixSmoothed.getNextValue();
            // Smooth unity blend below 0.05 st eliminates subtle dual-tap comb filtering at rest
            const float shiftBlend = juce::jlimit(0.0f, 1.0f, (std::abs(currentSemitoneShift) - 0.005f) / 0.045f);
            const float effMix = m * shiftBlend;
            audioL[i] = dryL * (1.0f - effMix) + wetL * effMix;
            if (audioR != nullptr)
                audioR[i] = dryR * (1.0f - effMix) + wetR * effMix;

            if (++writePos >= delayLineLength) writePos = 0;
            if (++dryWritePos >= dryDelayLength) dryWritePos = 0;
        }

        if (!polyMode)
            stepAmortizedYin(numSamples);

        bool anyHeld = false;
        for (const bool held : activeMidiNotes)
            if (held) { anyHeld = true; break; }

        outSwayProgress = swayEnvelope;
        outCurrentSemitones = currentSemitoneShift;
        outSourceRoot = usedMidi ? chordRootPc : keyRoot;
        outTargetRoot = ((usedMidi ? chordRootPc : keyRoot) + static_cast<int>(std::round(resolvedTarget)) + 120) % 12;
        outSustainActive = (sustainSamples >= holdThresholdSamples) && (swayEnvelope > 0.02f);
        outMidiActive = anyHeld;
    }

private:
    static constexpr int hannLutSize = 1024;
    static constexpr int hannLutMask = hannLutSize - 1;
    static constexpr int yinBufSize = 2048;
    static constexpr int yinBufMask = yinBufSize - 1;

    inline float readHannLut(double phase01) const noexcept
    {
        const double scaled = phase01 * static_cast<double>(hannLutSize);
        const int idx0 = static_cast<int>(scaled) & hannLutMask;
        const int idx1 = (idx0 + 1) & hannLutMask;
        const float frac = static_cast<float>(scaled - std::floor(scaled));
        return hannLut[static_cast<size_t>(idx0)] * (1.0f - frac) + hannLut[static_cast<size_t>(idx1)] * frac;
    }

    void pushYinSample(float monoSample) noexcept
    {
        yinLp += yinLpCoeff * (monoSample - yinLp);
        if (++yinDecimCount < yinDecimFactor)
            return;

        yinRing[static_cast<size_t>(yinWritePos)] = yinLp;
        yinDecimCount = 0;
        yinWritePos = (yinWritePos + 1) & yinBufMask;
        yinFilled = std::min(yinFilled + 1, yinBufSize);
        ++yinSamplesSinceSnapshot;
    }

    // Work is amortised by samples processed, so the update rate does not depend on the host block size.
    void stepAmortizedYin(int numSamples) noexcept
    {
        const int W = yinMaxTau;
        const int lagBudget = std::clamp((numSamples * W) / std::max(256, static_cast<int>(sampleRate * 0.020)), 4, W);

        if (!yinActive)
        {
            if (yinSamplesSinceSnapshot < W / 2 || yinFilled < 2 * W)
                return;

            const int base = (yinWritePos - 2 * W) & yinBufMask;
            for (int k = 0; k < 2 * W; ++k)
                yinSnapshot[static_cast<size_t>(k)] = yinRing[static_cast<size_t>((base + k) & yinBufMask)];

            yinSamplesSinceSnapshot = 0;
            yinActive = true;
            yinRunningTau = 1;
            yinRunningSum = 0.0f;
            yinCmndf[0] = 1.0f;
        }

        const int endTau = std::min(yinMaxTau, yinRunningTau + lagBudget - 1);
        for (int tau = yinRunningTau; tau <= endTau; ++tau)
        {
            float diffSum = 0.0f;
            for (int j = 0; j < W; j += 2)
            {
                const float d = yinSnapshot[static_cast<size_t>(j)] - yinSnapshot[static_cast<size_t>(j + tau)];
                diffSum += d * d;
            }
            yinRunningSum += diffSum;
            yinCmndf[static_cast<size_t>(tau)] = (yinRunningSum > 1.0e-12f)
                ? (diffSum * static_cast<float>(tau) / yinRunningSum)
                : 1.0f;
        }

        yinRunningTau = endTau + 1;
        if (yinRunningTau > yinMaxTau)
        {
            yinActive = false;
            yinRunningTau = 1;
            for (int tau = yinMinTau; tau < yinMaxTau; ++tau)
            {
                if (yinCmndf[static_cast<size_t>(tau)] < kYinCmndfThreshold &&
                    yinCmndf[static_cast<size_t>(tau)] <= yinCmndf[static_cast<size_t>(tau + 1)])
                {
                    // Parabolic interpolation around the CMNDF minimum for sub-sample pitch-period accuracy
                    double refinedTau = static_cast<double>(tau);
                    if (tau > yinMinTau && tau + 1 < yinMaxTau)
                    {
                        const double y0 = static_cast<double>(yinCmndf[static_cast<size_t>(tau - 1)]);
                        const double y1 = static_cast<double>(yinCmndf[static_cast<size_t>(tau)]);
                        const double y2 = static_cast<double>(yinCmndf[static_cast<size_t>(tau + 1)]);
                        const double denom = y0 - 2.0 * y1 + y2;
                        if (std::abs(denom) > 1.0e-12)
                            refinedTau += std::clamp(0.5 * (y0 - y2) / denom, -0.5, 0.5);
                    }
                    detectedPeriodSamples = refinedTau * static_cast<double>(yinDecimFactor);
                    break;
                }
            }
        }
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

    double sampleRate = 48000.0;
    int fixedLatency = 1152;
    double polyWindowSamples = 2304.0;
    double monoWindowSamples = 1152.0;
    int delayLineLength = 0;
    int dryDelayLength = 0;
    juce::AudioBuffer<float> delayBuffer;
    juce::AudioBuffer<float> dryDelayBuffer;
    int writePos = 0;
    int dryWritePos = 0;
    double grainPhase = 0.5;
    double cachedPitchRatio = 1.0;
    double smoothedWindow = 2304.0;

    std::array<float, hannLutSize> hannLut{};
    juce::dsp::StateVariableTPTFilter<float> antiImageFilter;
    juce::dsp::IIR::Filter<float> dcL, dcR;
    juce::SmoothedValue<float> cutoffSmoothed;

    std::array<float, yinBufSize> yinRing{};
    std::array<float, 1024> yinSnapshot{};
    std::vector<float> yinCmndf;
    int yinWritePos = 0;
    int yinDecimFactor = 2;
    double yinEffectiveRate = 24000.0;
    int yinMinTau = 20;
    int yinMaxTau = 384;
    float yinLp = 0.0f;
    float yinLpCoeff = 0.5f;
    int yinDecimCount = 0;
    int yinFilled = 0;
    int yinSamplesSinceSnapshot = 0;
    bool yinActive = false;
    int yinRunningTau = 1;
    float yinRunningSum = 0.0f;
    double detectedPeriodSamples = 218.0;

    float envFollower = 0.0f;
    float envAttack = 0.99f;
    float envRelease = 0.999f;

    float onsetFastEnv = 0.0f;
    float onsetSlowEnv = 0.0f;
    float onsetFastAttack = 0.9f;
    float onsetFastRelease = 0.99f;
    float onsetSlowCoeff = 0.999f;
    int onsetHoldoff = 0;
    int onsetHoldoffSamples = 1920;

    int sustainSamples = 0;
    float swayEnvelope = 0.0f;
    float currentSemitoneShift = 0.0f;
    float targetSemitoneShift = 0.0f;
    bool wasPlaying = false;
    std::array<bool, 128> activeMidiNotes{};

    juce::SmoothedValue<float> mixSmoothed;
};
