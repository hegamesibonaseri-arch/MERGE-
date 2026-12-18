#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/MergeEngine.h"
#include <array>
#include <vector>
#include <deque>
#include <algorithm>

struct SplineNode
{
    float x = 0.0f;       // 0.0 .. 1.0
    float y = 0.0f;       // 0.0 .. 1.0
    float tension = 0.0f; // -2.0 .. +2.0 (0 = linear)
};

class MergeAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kCurrentStateVersion = 3;
    static constexpr size_t kMaxUndoSteps = 32;

    MergeAudioProcessor();
    ~MergeAudioProcessor() override = default;

    //==============================================================================
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    juce::AudioProcessorParameter* getBypassParameter() const override;

    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) override;

    //==============================================================================
    // Processor-owned spline editing (Message Thread -> Lock-Free Audio LUT)
    void setM01SplineNodes(const std::vector<SplineNode>& nodes, bool recordUndo = true);
    void setM03SplineNodes(const std::vector<SplineNode>& nodes, bool recordUndo = true);

    const std::vector<SplineNode>& getM01SplineNodes() const noexcept { return m01Nodes; }
    const std::vector<SplineNode>& getM03SplineNodes() const noexcept { return m03Nodes; }

    //==============================================================================
    // State Recall (Backward compatible with stateVersion 2 and v2.0 stateVersion 3)
    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    //==============================================================================
    // A/B Compare & 32-Step Bounded UI Undo/Redo (Never pollutes DAW automation)
    void toggleAB();
    bool isSlotBActive() const noexcept { return slotBActive; }
    void pushUndoSnapshot();
    void undoUI();
    void redoUI();

    merge::dsp::MergeEngine& getEngine() noexcept { return engine; }
    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }

    //==============================================================================
    const juce::String getName() const override { return "MERGE"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.024; }

    int getNumPrograms() override { return 12; }
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

private:
    static std::array<float, 512> rasterizeSpline(const std::vector<SplineNode>& nodes) noexcept;
    static void writeSplineToXml(juce::XmlElement& parent, const juce::String& tag, const std::vector<SplineNode>& nodes);
    static void readSplineFromXml(const juce::XmlElement& parent, const juce::String& tag, std::vector<SplineNode>& nodes);
    void initDefaultSplines();
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void cacheAtomicPointers();

    merge::dsp::MergeEngine engine;
    juce::AudioProcessorValueTreeState apvts;

    std::vector<SplineNode> m01Nodes, m03Nodes;
    std::deque<juce::MemoryBlock> undoStack;
    int undoIndex = -1;
    int currentProgram = 0;

    juce::MemoryBlock abSlotState[2];
    bool slotBActive = false;

    std::atomic<float> *pMasterBypass = nullptr, *pRouting = nullptr, *pInputTrim = nullptr,
                       *pMasterMix = nullptr, *pCeiling = nullptr, *pLimiterOn = nullptr,
                       *pM01Bypass = nullptr, *pM01Mix = nullptr, *pM01Sens = nullptr,
                       *pM01Thresh = nullptr, *pM01DeClick = nullptr, *pM01Grid = nullptr,
                       *pM01TrigMode = nullptr, *pM01Pattern = nullptr, *pM01Hq = nullptr,
                       *pM02Bypass = nullptr, *pM02Mix = nullptr, *pM02Sens = nullptr,
                       *pM02Glide = nullptr, *pM02Key = nullptr, *pM02Scale = nullptr,
                       *pM02MidiFollow = nullptr, *pM02Poly = nullptr, *pM02Contour = nullptr,
                       *pM03Bypass = nullptr, *pM03Mix = nullptr, *pM03Sens = nullptr,
                       *pM03SubDuck = nullptr, *pM03TopDuck = nullptr, *pM03Smooth = nullptr,
                       *pM03Rate = nullptr, *pM03Crossover = nullptr, *pM03ExtSc = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MergeAudioProcessor)
};
