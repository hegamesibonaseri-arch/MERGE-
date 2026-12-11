#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "../PluginProcessor.h"
#include "../DSP/FactoryPresets.h"
#include "MergeLookAndFeel.h"
#include "UnifiedScopeComponent.h"
#include <array>
#include <vector>

class MergeAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    explicit MergeAudioProcessorEditor(MergeAudioProcessor&);
    ~MergeAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void setActiveWorkspace(int moduleIndex);
    void setupKnob(MergeRotarySlider& slider, juce::Label& label, const juce::String& text, double defaultVal);
    void updateAbButtonStyles();
    void syncFromProcessor();

    static constexpr int baseWidth = 1160;
    static constexpr int baseHeight = 700;

    MergeAudioProcessor& audioProcessor;
    MergeLookAndFeel mergeLnf;
    UnifiedScopeComponent unifiedScope;
    MergeOutputMeter outputMeter;

    int activeModuleTab = 1;

    // Header Controls
    juce::ComboBox presetBox;
    juce::TextButton prevPresetBtn{"<"}, nextPresetBtn{">"};
    juce::TextButton undoBtn{"Undo"}, redoBtn{"Redo"};
    juce::TextButton stateABtn{"A"}, stateBBtn{"B"};
    uint32_t lastStateRevision = 0;
    std::atomic<float>* pM1PatternRaw = nullptr;
    std::atomic<float>* pM2ContourRaw = nullptr;
    std::atomic<float>* pM3SensRaw = nullptr;
    MergeChainPillBar chainPillBar;

    // Open-Bezel Tabs & Power Toggles
    MergeWorkspaceTab tabM01{"[ M01: TIME & GATE ]", MergeColors::cyanM01, [this] { setActiveWorkspace(0); }};
    MergeWorkspaceTab tabM02{"[ M02: CHORD-SWAY PITCH ]", MergeColors::amberM02, [this] { setActiveWorkspace(1); }};
    MergeWorkspaceTab tabM03{"[ M03: SIDECHAIN PUMP ]", MergeColors::magentaM03, [this] { setActiveWorkspace(2); }};
    MergePowerToggle m1PowerToggle, m2PowerToggle, m3PowerToggle;

    // Module 01 Controls
    MergeRotarySlider m1SensSlider{MergeColors::cyanM01};
    MergeRotarySlider m1MixSlider{MergeColors::cyanM01};
    MergeRotarySlider m1ThreshSlider{MergeColors::cyanM01, [](double v) { return juce::String(v, 1) + " dB"; }};
    MergeRotarySlider m1DeclickSlider{MergeColors::cyanM01, [](double v) { return juce::String(v, 1) + " ms"; }};
    juce::Label m1SensLabel, m1MixLabel, m1ThreshLabel, m1DeclickLabel;
    juce::ComboBox m1GridBox, m1TrigBox;
    std::array<std::unique_ptr<MergeVectorCurveButton>, 4> m1PatternThumbs;

    // Module 02 Controls
    MergeRotarySlider m2SensSlider{MergeColors::amberM02, [](double v)
    {
        const int holdMs = juce::roundToInt(1200.0 - v * 1080.0);
        return "Hold: " + juce::String(holdMs) + " ms (" + juce::String(juce::roundToInt(v * 100.0)) + "%)";
    }};
    MergeRotarySlider m2MixSlider{MergeColors::amberM02};
    MergeRotarySlider m2GlideSlider{MergeColors::amberM02, [](double v) { return juce::String(juce::roundToInt(v)) + " ms"; }};
    juce::Label m2SensLabel, m2MixLabel, m2GlideLabel;
    juce::ComboBox m2KeyBox, m2ScaleBox;
    juce::ToggleButton m2MidiFollowBtn{"MIDI FOLLOW"}, m2PolyModeBtn{"POLY CHORD"};
    std::array<std::unique_ptr<MergeVectorCurveButton>, 4> m2ContourThumbs;

    // Module 03 Controls
    MergeRotarySlider m3SensSlider{MergeColors::magentaM03};
    MergeRotarySlider m3MixSlider{MergeColors::magentaM03};
    MergeRotarySlider m3SubDuckSlider{MergeColors::magentaM03};
    MergeRotarySlider m3TopDuckSlider{MergeColors::magentaM03};
    MergeRotarySlider m3SmoothSlider{MergeColors::magentaM03, [](double v) { return juce::String(v, 1) + " ms"; }};
    juce::Label m3SensLabel, m3MixLabel, m3SubDuckLabel, m3TopDuckLabel, m3SmoothLabel;
    juce::ComboBox m3RateBox, m3SubSafeBox;

    // Master Right Strip
    MergeRotarySlider inputTrimSlider{MergeColors::aluminumLight, [](double v) { return juce::String(v, 1) + " dB"; }};
    MergeRotarySlider masterMixSlider{MergeColors::cyanM01};
    MergeRotarySlider ceilingSlider{MergeColors::amberM02, [](double v) { return juce::String(v, 1) + " dB"; }};
    juce::Label inputTrimLabel, masterMixLabel, ceilingLabel;
    juce::ToggleButton limiterBtn{"LIMITER"};

    // Bottom Status Footer Controls
    juce::ComboBox uiScaleBox;
    bool midiActiveLed = false;
    bool extScActiveLed = false;
    int displayedCpuPct = 0;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> m1SensAtt, m1MixAtt, m1ThreshAtt, m1DeclickAtt;
    std::unique_ptr<ComboAttachment>  m1GridAtt, m1TrigAtt;

    std::unique_ptr<SliderAttachment> m2SensAtt, m2MixAtt, m2GlideAtt;
    std::unique_ptr<ComboAttachment>  m2KeyAtt, m2ScaleAtt;
    std::unique_ptr<ButtonAttachment> m2MidiFollowAtt, m2PolyModeAtt;

    std::unique_ptr<SliderAttachment> m3SensAtt, m3MixAtt, m3SubDuckAtt, m3TopDuckAtt, m3SmoothAtt;
    std::unique_ptr<ComboAttachment>  m3RateAtt, m3SubSafeAtt;

    std::unique_ptr<SliderAttachment> inputTrimAtt, masterMixAtt, ceilingAtt;
    std::unique_ptr<ButtonAttachment> limiterAtt;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MergeAudioProcessorEditor)
};
