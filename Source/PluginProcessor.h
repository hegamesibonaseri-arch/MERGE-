#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "DSP/Parameters.h"
#include "DSP/LockFreeTelemetry.h"
#include "DSP/FactoryPresets.h"
#include "DSP/TimeGateEngine.h"
#include "DSP/ChordSwayEngine.h"
#include "DSP/SidechainPumpEngine.h"
#include <atomic>
#include <vector>

class MergeAudioProcessor : public juce::AudioProcessor
{
public:
    MergeAudioProcessor();
    ~MergeAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPresetIndex.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // ----- custom curve (spline) state, owned here so it is saved with the project -----
    std::vector<ScopeSplineNode> getSplineNodes() const;
    void commitSplineEdit(const std::vector<ScopeSplineNode>& nodes, int moduleIndex);
    void resetCustomCurves();

    // ----- editor helpers (message thread only) -----
    void pushUndoSnapshot();
    bool undo();
    bool redo();
    void switchAB(int target);
    int getActiveAB() const noexcept { return abActive; }
    uint32_t getStateRevision() const noexcept { return stateRevision.load(std::memory_order_acquire); }

    int getFixedLatencySamples() const noexcept { return fixedLatencySamples; }

    juce::AudioProcessorValueTreeState apvts;
    LockFreeTelemetryBuffer telemetryBuffer;
    DoubleBufferedCurveLut customCurveLut;

private:
    void processInternal(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, bool forceBypass);

    void processChunk(juce::AudioBuffer<float>& mainChunk,
                      const juce::AudioBuffer<float>* scChunk,
                      const juce::MidiBuffer& midiMessages,
                      int midiStartSample,
                      double bpm,
                      double beatsPerBar,
                      double chunkPpq,
                      double beatsPerSample,
                      bool isPlaying,
                      bool forceBypass) noexcept;

    void resetDspState() noexcept;
    void applyStateBlock(const juce::MemoryBlock& block);
    juce::MemoryBlock captureState();

    juce::AudioProcessorParameter* bypassParam = nullptr;
    std::atomic<float>* pHostBypass  = nullptr;

    std::atomic<float>* pInputTrim   = nullptr;
    std::atomic<float>* pMasterMix   = nullptr;
    std::atomic<float>* pCeiling     = nullptr;
    std::atomic<float>* pLimiterOn   = nullptr;
    std::atomic<float>* pChainOrder  = nullptr;

    std::atomic<float>* pM1Bypass    = nullptr;
    std::atomic<float>* pM1Sens      = nullptr;
    std::atomic<float>* pM1Mix       = nullptr;
    std::atomic<float>* pM1Thresh    = nullptr;
    std::atomic<float>* pM1Grid      = nullptr;
    std::atomic<float>* pM1Declick   = nullptr;
    std::atomic<float>* pM1TrigMode  = nullptr;
    std::atomic<float>* pM1Pattern   = nullptr;

    std::atomic<float>* pM2Bypass    = nullptr;
    std::atomic<float>* pM2Sens      = nullptr;
    std::atomic<float>* pM2Mix       = nullptr;
    std::atomic<float>* pM2Key       = nullptr;
    std::atomic<float>* pM2Scale     = nullptr;
    std::atomic<float>* pM2MidiFollow= nullptr;
    std::atomic<float>* pM2Contour   = nullptr;
    std::atomic<float>* pM2GlideMs   = nullptr;
    std::atomic<float>* pM2PolyMode  = nullptr;

    std::atomic<float>* pM3Bypass    = nullptr;
    std::atomic<float>* pM3Sens      = nullptr;
    std::atomic<float>* pM3Mix       = nullptr;
    std::atomic<float>* pM3Rate      = nullptr;
    std::atomic<float>* pM3SubSafe   = nullptr;
    std::atomic<float>* pM3SubDuck   = nullptr;
    std::atomic<float>* pM3TopDuck   = nullptr;
    std::atomic<float>* pM3Lookahead = nullptr;

    TimeGateEngine timeGateEngine;
    ChordSwayEngine chordSwayEngine;
    SidechainPumpEngine sidechainPumpEngine;

    juce::dsp::Limiter<float> safetyLimiter;

    juce::AudioBuffer<float> masterDryDelayLine;
    juce::AudioBuffer<float> alignedDryChunk; // ch0/1 raw aligned dry
    juce::AudioBuffer<float> preLimiterChunk;
    int dryDelayLength = 0;
    int dryDelayWritePos = 0;
    int maxPreparedBlockSize = 1024;
    int fixedLatencySamples = 0;
    std::atomic<bool> isPrepared{ false };

    juce::AudioProcessLoadMeasurer loadMeasurer;
    int telemetrySampleCounter = 0;
    int telemetryIntervalSamples = 400;
    float accumPeakIn = 0.0f, accumOutL = 0.0f, accumOutR = 0.0f;

    juce::SmoothedValue<float> inputGainSmoothed;
    juce::SmoothedValue<float> masterMixSmoothed;
    juce::SmoothedValue<float> limiterMixSmoothed;
    juce::SmoothedValue<float> hostBypassSmoothed;
    bool limiterWasActive = false;

    int activeChainOrder = 0;
    int pendingChainOrder = 0;
    float orderFadePos = 1.0f;
    float orderFadeStep = 0.007f;
    bool orderFadingOut = false;

    bool lastSustainTriggered = false;

    // custom curves / presets / A-B / undo (message-thread state)
    juce::CriticalSection splineLock;
    std::vector<ScopeSplineNode> splineNodes = defaultSplineNodes();
    std::atomic<int> currentPresetIndex{ 0 };
    std::atomic<uint32_t> stateRevision{ 0 };

    juce::MemoryBlock abSnapshot[2];
    bool abValid[2] = { false, false };
    int abActive = 0;

    std::vector<juce::MemoryBlock> undoStack, redoStack;
    static constexpr size_t maxUndoDepth = 32;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MergeAudioProcessor)
};
