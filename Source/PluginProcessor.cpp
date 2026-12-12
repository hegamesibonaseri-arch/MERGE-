#include "PluginProcessor.h"
#include "UI/PluginEditor.h"
#include <cmath>
#include <algorithm>

MergeAudioProcessor::MergeAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)
          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, nullptr, "MERGE_STATE", MergeParams::createParameterLayout())
{
    bypassParam   = apvts.getParameter(MergeParams::hostBypassId);
    pHostBypass   = apvts.getRawParameterValue(MergeParams::hostBypassId);

    pInputTrim    = apvts.getRawParameterValue(MergeParams::inputTrimId);
    pMasterMix    = apvts.getRawParameterValue(MergeParams::masterMixId);
    pCeiling      = apvts.getRawParameterValue(MergeParams::ceilingId);
    pLimiterOn    = apvts.getRawParameterValue(MergeParams::limiterOnId);
    pChainOrder   = apvts.getRawParameterValue(MergeParams::chainOrderId);

    pM1Bypass     = apvts.getRawParameterValue(MergeParams::m1BypassId);
    pM1Sens       = apvts.getRawParameterValue(MergeParams::m1SensId);
    pM1Mix        = apvts.getRawParameterValue(MergeParams::m1MixId);
    pM1Thresh     = apvts.getRawParameterValue(MergeParams::m1ThreshId);
    pM1Grid       = apvts.getRawParameterValue(MergeParams::m1GridId);
    pM1Declick    = apvts.getRawParameterValue(MergeParams::m1DeclickId);
    pM1TrigMode   = apvts.getRawParameterValue(MergeParams::m1TrigModeId);
    pM1Pattern    = apvts.getRawParameterValue(MergeParams::m1PatternId);

    pM2Bypass     = apvts.getRawParameterValue(MergeParams::m2BypassId);
    pM2Sens       = apvts.getRawParameterValue(MergeParams::m2SensId);
    pM2Mix        = apvts.getRawParameterValue(MergeParams::m2MixId);
    pM2Key        = apvts.getRawParameterValue(MergeParams::m2KeyId);
    pM2Scale      = apvts.getRawParameterValue(MergeParams::m2ScaleId);
    pM2MidiFollow = apvts.getRawParameterValue(MergeParams::m2MidiFollowId);
    pM2Contour    = apvts.getRawParameterValue(MergeParams::m2ContourId);
    pM2GlideMs    = apvts.getRawParameterValue(MergeParams::m2GlideMsId);
    pM2PolyMode   = apvts.getRawParameterValue(MergeParams::m2PolyModeId);

    pM3Bypass     = apvts.getRawParameterValue(MergeParams::m3BypassId);
    pM3Sens       = apvts.getRawParameterValue(MergeParams::m3SensId);
    pM3Mix        = apvts.getRawParameterValue(MergeParams::m3MixId);
    pM3Rate       = apvts.getRawParameterValue(MergeParams::m3RateId);
    pM3SubSafe    = apvts.getRawParameterValue(MergeParams::m3SubSafeId);
    pM3SubDuck    = apvts.getRawParameterValue(MergeParams::m3SubDuckId);
    pM3TopDuck    = apvts.getRawParameterValue(MergeParams::m3TopDuckId);
    pM3Lookahead  = apvts.getRawParameterValue(MergeParams::m3LookaheadId);

    // latency is constant for the whole life of the plugin instance (24 ms at the current rate)
    fixedLatencySamples = chordSwayEngine.getLatencySamples();
    setLatencySamples(fixedLatencySamples);
}

double MergeAudioProcessor::getTailLengthSeconds() const
{
    const bool m1On = pM1Bypass->load(std::memory_order_relaxed) < 0.5f;
    const bool m2On = pM2Bypass->load(std::memory_order_relaxed) < 0.5f;
    const bool m3On = pM3Bypass->load(std::memory_order_relaxed) < 0.5f;
    if (m1On) return 4.0;
    if (m2On || m3On) return 0.1;
    return 0.0;
}

void MergeAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    isPrepared.store(false);

    const double safeRate = std::max(8000.0, sampleRate);
    maxPreparedBlockSize = std::max(samplesPerBlock, 1024);

    timeGateEngine.prepare(safeRate, maxPreparedBlockSize);
    chordSwayEngine.prepare(safeRate, maxPreparedBlockSize);
    sidechainPumpEngine.prepare(safeRate, maxPreparedBlockSize);

    juce::dsp::ProcessSpec spec{ safeRate, static_cast<juce::uint32>(maxPreparedBlockSize), 2 };
    safetyLimiter.prepare(spec);
    safetyLimiter.setRelease(50.0f);
    safetyLimiter.reset();
    limiterWasActive = false;

    fixedLatencySamples = chordSwayEngine.getLatencySamples();
    dryDelayLength = fixedLatencySamples + 64;
    masterDryDelayLine.setSize(2, dryDelayLength, false, true, false);
    alignedDryChunk.setSize(2, maxPreparedBlockSize, false, true, false);
    preLimiterChunk.setSize(2, maxPreparedBlockSize, false, true, false);
    masterDryDelayLine.clear();
    alignedDryChunk.clear();
    preLimiterChunk.clear();
    dryDelayWritePos = 0;

    inputGainSmoothed.reset(safeRate, 0.015);
    inputGainSmoothed.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(pInputTrim->load()));
    masterMixSmoothed.reset(safeRate, 0.015);
    masterMixSmoothed.setCurrentAndTargetValue(pMasterMix->load());
    limiterMixSmoothed.reset(safeRate, 0.005);
    limiterMixSmoothed.setCurrentAndTargetValue(pLimiterOn->load() > 0.5f ? 1.0f : 0.0f);
    hostBypassSmoothed.reset(safeRate, 0.005);
    hostBypassSmoothed.setCurrentAndTargetValue(pHostBypass->load() > 0.5f ? 1.0f : 0.0f);

    activeChainOrder = juce::jlimit(0, 5, static_cast<int>(pChainOrder->load()));
    pendingChainOrder = activeChainOrder;
    orderFadePos = 1.0f;
    orderFadeStep = 1.0f / static_cast<float>(std::max(16, static_cast<int>(std::round(0.003 * safeRate))));
    orderFadingOut = false;

    loadMeasurer.reset(safeRate, maxPreparedBlockSize);
    telemetryIntervalSamples = std::max(64, static_cast<int>(std::round(safeRate / 120.0)));
    telemetrySampleCounter = 0;
    accumPeakIn = accumOutL = accumOutR = 0.0f;
    lastSustainTriggered = false;

    setLatencySamples(fixedLatencySamples);
    isPrepared.store(true);
}

void MergeAudioProcessor::resetDspState() noexcept
{
    timeGateEngine.reset();
    chordSwayEngine.reset();
    sidechainPumpEngine.reset();
    safetyLimiter.reset();
    lastSustainTriggered = false;
}

void MergeAudioProcessor::releaseResources()
{
    isPrepared.store(false);
    resetDspState();
    masterDryDelayLine.clear();
    alignedDryChunk.clear();
    preLimiterChunk.clear();
    dryDelayWritePos = 0;
}

bool MergeAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();
    if (mainIn != mainOut)
        return false;
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& scIn = layouts.getChannelSet(true, 1);
        if (!scIn.isDisabled() && scIn != juce::AudioChannelSet::mono() && scIn != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void MergeAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    processInternal(buffer, midiMessages, false);
}

void MergeAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    // Latency-compensated bypass: the dry signal is delayed by exactly getLatencySamples().
    processInternal(buffer, midiMessages, true);
}

void MergeAudioProcessor::processInternal(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalIn = getTotalNumInputChannels();
    const int totalOut = getTotalNumOutputChannels();
    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear(ch, 0, buffer.getNumSamples());

    if (!isPrepared.load() || dryDelayLength <= 0)
        return; // not prepared yet: leave the audio untouched

    auto mainBus = getBusBuffer(buffer, true, 0);
    const int totalSamples = mainBus.getNumSamples();
    const int numMainChannels = std::min(mainBus.getNumChannels(), 2);
    if (totalSamples == 0 || numMainChannels == 0)
        return;

    juce::AudioProcessLoadMeasurer::ScopedTimer cpuTimer(loadMeasurer, totalSamples);

    juce::AudioBuffer<float> scBus;
    const bool hasSidechain = (getBusCount(true) > 1 && getBus(true, 1) != nullptr && getBus(true, 1)->isEnabled());
    if (hasSidechain)
        scBus = getBusBuffer(buffer, true, 1);

    // returns true when a non-finite sample was found; optionally clamps absurd finite values
    auto sanitizeBuffer = [](juce::AudioBuffer<float>& buf, int chLimit, bool clampRange) noexcept
    {
        bool foundNonFinite = false;
        const int chCount = std::min(buf.getNumChannels(), chLimit);
        const int n = buf.getNumSamples();
        for (int ch = 0; ch < chCount; ++ch)
        {
            auto* ptr = buf.getWritePointer(ch);
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(ptr[i]))
                {
                    ptr[i] = 0.0f;
                    foundNonFinite = true;
                }
                else if (clampRange)
                {
                    ptr[i] = juce::jlimit(-64.0f, 64.0f, ptr[i]);
                }
            }
        }
        return foundNonFinite;
    };

    sanitizeBuffer(mainBus, 2, true);
    if (hasSidechain && scBus.getNumChannels() > 0 && scBus.getNumSamples() > 0)
        sanitizeBuffer(scBus, 2, true);

    double bpm = 120.0;
    double hostPpq = 0.0;
    double beatsPerBar = 4.0;
    bool isPlaying = false;
    if (auto* ph = getPlayHead())
    {
        if (auto posInfo = ph->getPosition())
        {
            if (auto hostBpm = posInfo->getBpm()) bpm = std::clamp(*hostBpm, 20.0, 999.0);
            if (auto ppq = posInfo->getPpqPosition()) hostPpq = *ppq;
            if (auto ts = posInfo->getTimeSignature())
            {
                if (ts->numerator > 0 && ts->denominator > 0)
                    beatsPerBar = static_cast<double>(ts->numerator) * 4.0 / static_cast<double>(ts->denominator);
            }
            isPlaying = posInfo->getIsPlaying();
        }
    }

    const double beatsPerSample = (bpm / 60.0) / std::max(8000.0, getSampleRate());

    int offset = 0;
    while (offset < totalSamples)
    {
        const int chunkLen = std::min(maxPreparedBlockSize, totalSamples - offset);

        float* mainPtrs[2] = {
            mainBus.getWritePointer(0, offset),
            (numMainChannels > 1) ? mainBus.getWritePointer(1, offset) : nullptr
        };
        juce::AudioBuffer<float> mainChunk(mainPtrs, numMainChannels, chunkLen);

        juce::AudioBuffer<float> scChunkView;
        const juce::AudioBuffer<float>* scChunkPtr = nullptr;
        if (hasSidechain && scBus.getNumChannels() > 0 && scBus.getNumSamples() >= offset + chunkLen && chunkLen > 0)
        {
            const int scCh = std::min(scBus.getNumChannels(), 2);
            float* scPtrs[2] = {
                scBus.getWritePointer(0, offset),
                (scCh > 1) ? scBus.getWritePointer(1, offset) : nullptr
            };
            scChunkView.setDataToReferTo(scPtrs, scCh, chunkLen);
            scChunkPtr = &scChunkView;
        }

        const double chunkPpq = hostPpq + (static_cast<double>(offset) * beatsPerSample);
        processChunk(mainChunk, scChunkPtr, midiMessages, offset, bpm, beatsPerBar, chunkPpq, beatsPerSample, isPlaying, forceBypass);

        offset += chunkLen;
    }

    // If an internal filter state was poisoned the output contained NaN/Inf: self-heal immediately.
    if (sanitizeBuffer(mainBus, 2, false))
        resetDspState();
}

void MergeAudioProcessor::processChunk(juce::AudioBuffer<float>& mainChunk,
                                       const juce::AudioBuffer<float>* scChunk,
                                       const juce::MidiBuffer& midiMessages,
                                       int midiStartSample,
                                       double bpm,
                                       double beatsPerBar,
                                       double chunkPpq,
                                       double beatsPerSample,
                                       bool isPlaying,
                                       bool forceBypass) noexcept
{
    const int numSamples = mainChunk.getNumSamples();
    const int numChannels = std::min(mainChunk.getNumChannels(), 2);

    const float inputGainDb = pInputTrim->load(std::memory_order_relaxed);
    const float masterMix   = pMasterMix->load(std::memory_order_relaxed);
    const float ceilingDb   = pCeiling->load(std::memory_order_relaxed);
    const bool  limiterOn   = pLimiterOn->load(std::memory_order_relaxed) > 0.5f;
    const int   chainOrder  = static_cast<int>(pChainOrder->load(std::memory_order_relaxed));
    const bool  hostBypass  = forceBypass || pHostBypass->load(std::memory_order_relaxed) > 0.5f;

    const bool  m1Bypass    = pM1Bypass->load(std::memory_order_relaxed) > 0.5f;
    const float m1Sens      = pM1Sens->load(std::memory_order_relaxed);
    const float m1Mix       = pM1Mix->load(std::memory_order_relaxed);
    const float m1Thresh    = pM1Thresh->load(std::memory_order_relaxed);
    const int   m1Grid      = static_cast<int>(pM1Grid->load(std::memory_order_relaxed));
    const float m1Declick   = pM1Declick->load(std::memory_order_relaxed);
    const int   m1TrigMode  = static_cast<int>(pM1TrigMode->load(std::memory_order_relaxed));
    const int   m1Pattern   = static_cast<int>(pM1Pattern->load(std::memory_order_relaxed));

    const bool  m2Bypass    = pM2Bypass->load(std::memory_order_relaxed) > 0.5f;
    const float m2Sens      = pM2Sens->load(std::memory_order_relaxed);
    const float m2Mix       = pM2Mix->load(std::memory_order_relaxed);
    const int   m2Key       = static_cast<int>(pM2Key->load(std::memory_order_relaxed));
    const int   m2Scale     = static_cast<int>(pM2Scale->load(std::memory_order_relaxed));
    const bool  m2MidiFollow= pM2MidiFollow->load(std::memory_order_relaxed) > 0.5f;
    const int   m2Contour   = static_cast<int>(pM2Contour->load(std::memory_order_relaxed));
    const float m2GlideMs   = pM2GlideMs->load(std::memory_order_relaxed);
    const bool  m2PolyMode  = pM2PolyMode->load(std::memory_order_relaxed) > 0.5f;

    const bool  m3Bypass    = pM3Bypass->load(std::memory_order_relaxed) > 0.5f;
    const float m3Sens      = pM3Sens->load(std::memory_order_relaxed);
    const float m3Mix       = pM3Mix->load(std::memory_order_relaxed);
    const int   m3Rate      = static_cast<int>(pM3Rate->load(std::memory_order_relaxed));
    const int   m3SubSafe   = static_cast<int>(pM3SubSafe->load(std::memory_order_relaxed));
    const float m3SubDuck   = pM3SubDuck->load(std::memory_order_relaxed);
    const float m3TopDuck   = pM3TopDuck->load(std::memory_order_relaxed);
    const float m3SmoothMs  = pM3Lookahead->load(std::memory_order_relaxed);

    customCurveLut.acquireAudioSnapshot();

    hostBypassSmoothed.setTargetValue(hostBypass ? 1.0f : 0.0f);
    inputGainSmoothed.setTargetValue(juce::Decibels::decibelsToGain(inputGainDb));
    float peakIn = 0.0f;

    auto* dryRingL = masterDryDelayLine.getWritePointer(0);
    auto* dryRingR = masterDryDelayLine.getWritePointer(1);
    auto* alignedL = alignedDryChunk.getWritePointer(0);
    auto* alignedR = alignedDryChunk.getWritePointer(1);
    auto* audioL   = mainChunk.getWritePointer(0);
    auto* audioR   = (numChannels > 1) ? mainChunk.getWritePointer(1) : nullptr;

    for (int i = 0; i < numSamples; ++i)
    {
        const float g = inputGainSmoothed.getNextValue();
        const float rawL = audioL[i];
        const float rawR = (audioR != nullptr) ? audioR[i] : rawL;

        // the master dry path stores the untouched input, so Master Mix 0 % / bypass null exactly
        dryRingL[dryDelayWritePos] = rawL;
        dryRingR[dryDelayWritePos] = rawR;

        int readPos = dryDelayWritePos - fixedLatencySamples;
        if (readPos < 0) readPos += dryDelayLength;

        alignedL[i] = dryRingL[readPos];
        alignedR[i] = dryRingR[readPos];

        if (++dryDelayWritePos >= dryDelayLength)
            dryDelayWritePos = 0;

        const float sL = rawL * g;
        const float sR = (audioR != nullptr) ? (rawR * g) : sL;

        audioL[i] = sL;
        if (audioR != nullptr) audioR[i] = sR;
        peakIn = std::max(peakIn, std::max(std::abs(sL), std::abs(sR)));
    }

    TelemetryFrame frame{};
    frame.waveformPeak = peakIn;

    const int requestedOrder = juce::jlimit(0, 5, chainOrder);
    pendingChainOrder = requestedOrder;
    if (pendingChainOrder != activeChainOrder)
    {
        if (orderFadePos <= 0.0f)
        {
            activeChainOrder = pendingChainOrder;
            orderFadingOut = false;
        }
        else
        {
            orderFadingOut = true;
        }
    }
    else
    {
        orderFadingOut = false;
    }

    static constexpr int permutations[6][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
    };
    const auto& activeOrder = permutations[activeChainOrder];

    int accumulatedLatencySamples = 0;

    for (int slot = 0; slot < 3; ++slot)
    {
        const double slotPpq = chunkPpq - (static_cast<double>(accumulatedLatencySamples) * beatsPerSample);

        switch (activeOrder[slot])
        {
            case 0:
                timeGateEngine.process(mainChunk, &customCurveLut, midiMessages, midiStartSample,
                                       bpm, beatsPerBar, slotPpq, isPlaying,
                                       m1Bypass, m1Sens, m1Mix, m1Thresh, m1Grid,
                                       m1Declick, m1TrigMode, m1Pattern, lastSustainTriggered,
                                       frame.m1CursorPhase, frame.m1OffsetMs, frame.m1TransientFired);
                break;

            case 1:
                chordSwayEngine.process(mainChunk, midiMessages, midiStartSample, isPlaying,
                                        m2Bypass, m2Sens, m2Mix, m2Key, m2Scale,
                                        m2MidiFollow, m2Contour, m2GlideMs, m2PolyMode,
                                        frame.m2SwayProgress, frame.m2CurrentSemitones,
                                        frame.m2SourceChordRoot, frame.m2TargetChordRoot,
                                        frame.m2SustainActive, frame.midiNotesActive);
                lastSustainTriggered = frame.m2SustainActive;
                accumulatedLatencySamples += fixedLatencySamples;
                break;

            case 2:
                sidechainPumpEngine.process(mainChunk, &customCurveLut, scChunk, bpm, slotPpq, isPlaying,
                                            m3Bypass, m3Sens, m3Mix, m3Rate, m3SubSafe,
                                            m3SubDuck, m3TopDuck, m3SmoothMs,
                                            frame.m3GainReductionDb, frame.m3Phase, frame.extSidechainActive);
                break;
        }
    }

    // Click-free cosine micro-fade around serial chain permutation swaps (exact 24 ms PDC preserved)
    if (orderFadingOut || orderFadePos < 1.0f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            if (orderFadingOut)
                orderFadePos = std::max(0.0f, orderFadePos - orderFadeStep);
            else
                orderFadePos = std::min(1.0f, orderFadePos + orderFadeStep);

            const float gain = 0.5f * (1.0f - std::cos(orderFadePos * juce::MathConstants<float>::pi));
            audioL[i] *= gain;
            if (audioR != nullptr)
                audioR[i] *= gain;
        }
    }

    masterMixSmoothed.setTargetValue(masterMix);
    for (int i = 0; i < numSamples; ++i)
    {
        const float m = masterMixSmoothed.getNextValue();
        audioL[i] = alignedL[i] * (1.0f - m) + audioL[i] * m;
        if (audioR != nullptr)
            audioR[i] = alignedR[i] * (1.0f - m) + audioR[i] * m;
    }

    limiterMixSmoothed.setTargetValue(limiterOn ? 1.0f : 0.0f);
    if (limiterOn || limiterMixSmoothed.isSmoothing())
    {
        if (!limiterWasActive)
            safetyLimiter.reset();
        limiterWasActive = true;

        for (int ch = 0; ch < numChannels; ++ch)
            preLimiterChunk.copyFrom(ch, 0, mainChunk, ch, 0, numSamples);

        safetyLimiter.setThreshold(ceilingDb);
        juce::dsp::AudioBlock<float> block(mainChunk);
        juce::dsp::ProcessContextReplacing<float> context(block);
        safetyLimiter.process(context);

        // the limiter has no look-ahead; a final clamp guarantees the ceiling is never exceeded
        const float ceilingLin = juce::Decibels::decibelsToGain(ceilingDb);

        const auto* preL = preLimiterChunk.getReadPointer(0);
        const auto* preR = (numChannels > 1) ? preLimiterChunk.getReadPointer(1) : nullptr;
        for (int i = 0; i < numSamples; ++i)
        {
            const float lm = limiterMixSmoothed.getNextValue();
            const float limL = std::clamp(audioL[i], -ceilingLin, ceilingLin);
            audioL[i] = preL[i] * (1.0f - lm) + limL * lm;
            if (audioR != nullptr && preR != nullptr)
            {
                const float limR = std::clamp(audioR[i], -ceilingLin, ceilingLin);
                audioR[i] = preR[i] * (1.0f - lm) + limR * lm;
            }
        }
    }
    else
    {
        limiterWasActive = false;
    }

    if (hostBypassSmoothed.isSmoothing() || hostBypassSmoothed.getCurrentValue() > 0.0f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const float hb = hostBypassSmoothed.getNextValue();
            audioL[i] = audioL[i] * (1.0f - hb) + alignedL[i] * hb;
            if (audioR != nullptr)
                audioR[i] = audioR[i] * (1.0f - hb) + alignedR[i] * hb;
        }
    }

    accumPeakIn = std::max(accumPeakIn, peakIn);
    accumOutL   = std::max(accumOutL, mainChunk.getMagnitude(0, 0, numSamples));
    accumOutR   = std::max(accumOutR, (numChannels > 1) ? mainChunk.getMagnitude(1, 0, numSamples) : accumOutL);
    telemetrySampleCounter += numSamples;

    if (telemetrySampleCounter >= telemetryIntervalSamples)
    {
        frame.waveformPeak   = accumPeakIn;
        frame.outPeakL       = accumOutL;
        frame.outPeakR       = accumOutR;
        frame.cpuLoadPercent = static_cast<float>(loadMeasurer.getLoadAsPercentage());
        telemetryBuffer.push(frame);
        telemetrySampleCounter = 0;
        accumPeakIn = accumOutL = accumOutR = 0.0f;
    }
}

// ------------------------------------------------------------------ presets / curves

int MergeAudioProcessor::getNumPrograms()
{
    return std::max(1, static_cast<int>(MergePresetManager::getPresets().size()));
}

const juce::String MergeAudioProcessor::getProgramName(int index)
{
    const auto& presets = MergePresetManager::getPresets();
    if (index >= 0 && index < static_cast<int>(presets.size()))
        return presets[static_cast<size_t>(index)].name;
    return {};
}

void MergeAudioProcessor::setCurrentProgram(int index)
{
    if (index < 0 || index >= static_cast<int>(MergePresetManager::getPresets().size()))
        return;

    currentPresetIndex.store(index);
    resetCustomCurves();
    MergePresetManager::applyPreset(apvts, index);
    stateRevision.fetch_add(1, std::memory_order_acq_rel);
}

std::vector<ScopeSplineNode> MergeAudioProcessor::getSplineNodes() const
{
    const juce::ScopedLock sl(splineLock);
    return splineNodes;
}

void MergeAudioProcessor::commitSplineEdit(const std::vector<ScopeSplineNode>& nodes, int moduleIndex)
{
    {
        const juce::ScopedLock sl(splineLock);
        splineNodes = nodes;
    }

    std::array<float, DoubleBufferedCurveLut::lutSize> baked{};
    if (bakeSplineNodesToLut(nodes, moduleIndex, baked))
        customCurveLut.updateModuleCurve(moduleIndex, baked, true);
}

void MergeAudioProcessor::resetCustomCurves()
{
    for (int m = 0; m < 3; ++m)
        customCurveLut.setCustomEnabled(m, false);
}

// ------------------------------------------------------------------ state

void MergeAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    std::unique_ptr<juce::XmlElement> xml(apvts.copyState().createXml());
    if (xml == nullptr)
        return;

    xml->setAttribute("stateVersion", 2);
    xml->setAttribute("currentPreset", currentPresetIndex.load());

    auto* curves = xml->createNewChildElement("CUSTOM_CURVES");
    curves->setAttribute("m0", customCurveLut.isCustomEnabled(0));
    curves->setAttribute("m2", customCurveLut.isCustomEnabled(2));
    for (const auto& n : getSplineNodes())
    {
        auto* e = curves->createNewChildElement("NODE");
        e->setAttribute("x", static_cast<double>(n.normX));
        e->setAttribute("y", static_cast<double>(n.normY));
        e->setAttribute("owner", n.moduleOwner);
    }

    copyXmlToBinary(*xml, destData);
}

void MergeAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
        return;

    std::vector<ScopeSplineNode> nodes = defaultSplineNodes();
    bool enableM0 = false, enableM2 = false;

    if (auto* curves = xml->getChildByName("CUSTOM_CURVES"))
    {
        enableM0 = curves->getBoolAttribute("m0", false);
        enableM2 = curves->getBoolAttribute("m2", false);

        std::vector<ScopeSplineNode> loaded;
        for (auto* e : curves->getChildWithTagNameIterator("NODE"))
        {
            ScopeSplineNode n;
            n.normX = juce::jlimit(0.0f, 1.0f, static_cast<float>(e->getDoubleAttribute("x", 0.5)));
            n.normY = juce::jlimit(0.0f, 1.0f, static_cast<float>(e->getDoubleAttribute("y", 0.5)));
            n.moduleOwner = e->getIntAttribute("owner", 0);
            if (n.moduleOwner == 0 || n.moduleOwner == 2)
                loaded.push_back(n);
        }
        if (loaded.size() >= 2)
            nodes = std::move(loaded);

        xml->removeChildElement(curves, true);
    }

    const int preset = xml->getIntAttribute("currentPreset", 0);

    apvts.replaceState(juce::ValueTree::fromXml(*xml));

    {
        const juce::ScopedLock sl(splineLock);
        splineNodes = nodes;
    }

    // publish (or clear) the curves for the audio thread, independent of whether an editor is open
    const bool enable[3] = { enableM0, false, enableM2 };
    for (int m : { 0, 2 })
    {
        std::array<float, DoubleBufferedCurveLut::lutSize> baked{};
        if (bakeSplineNodesToLut(nodes, m, baked))
            customCurveLut.updateModuleCurve(m, baked, enable[m]);
        else
            customCurveLut.setCustomEnabled(m, false);
    }
    customCurveLut.setCustomEnabled(1, false);

    currentPresetIndex.store(juce::jlimit(0, getNumPrograms() - 1, preset));
    stateRevision.fetch_add(1, std::memory_order_acq_rel);
}

juce::MemoryBlock MergeAudioProcessor::captureState()
{
    juce::MemoryBlock block;
    getStateInformation(block);
    return block;
}

void MergeAudioProcessor::applyStateBlock(const juce::MemoryBlock& block)
{
    setStateInformation(block.getData(), static_cast<int>(block.getSize()));
}

void MergeAudioProcessor::pushUndoSnapshot()
{
    auto current = captureState();
    if (!undoStack.empty() && undoStack.back() == current)
        return;

    undoStack.push_back(std::move(current));
    if (undoStack.size() > maxUndoDepth)
        undoStack.erase(undoStack.begin());
    redoStack.clear();
}

bool MergeAudioProcessor::undo()
{
    if (undoStack.empty())
        return false;

    auto current = captureState();
    auto target = std::move(undoStack.back());
    undoStack.pop_back();
    redoStack.push_back(std::move(current));
    applyStateBlock(target);
    return true;
}

bool MergeAudioProcessor::redo()
{
    if (redoStack.empty())
        return false;

    auto current = captureState();
    auto target = std::move(redoStack.back());
    redoStack.pop_back();
    undoStack.push_back(std::move(current));
    applyStateBlock(target);
    return true;
}

void MergeAudioProcessor::switchAB(int target)
{
    target = juce::jlimit(0, 1, target);
    if (target == abActive)
        return;

    abSnapshot[abActive] = captureState();
    abValid[abActive] = true;
    abActive = target;

    if (abValid[target])
        applyStateBlock(abSnapshot[target]);
}

juce::AudioProcessorEditor* MergeAudioProcessor::createEditor()
{
    return new MergeAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MergeAudioProcessor();
}
