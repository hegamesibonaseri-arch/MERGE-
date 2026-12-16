#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "UI/MergeLookAndFeel.h"
#include "UI/ChainPillBar.h"
#include "UI/InteractiveScopeComponent.h"

class MergeAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit MergeAudioProcessorEditor(MergeAudioProcessor&);
    ~MergeAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void rebuildChassisCache();
    void selectTab(int tabIndex);
    void configureKnob(juce::Slider& s, juce::Colour accent, double defaultVal);

    MergeAudioProcessor& processor;
    MergeLookAndFeel lnf;
    juce::Image chassisCache;

    // Header Bar
    juce::ComboBox presetBox;
    juce::TextButton undoBtn { "Undo" }, redoBtn { "Redo" }, abBtn { "A / B" };
    ChainPillBar chainBar;

    // Top Deck: Interactive 60 Hz Oscilloscope
    InteractiveScopeComponent scope;

    // Lower Deck: 3 Contextual Workspace Tabs
    juce::TextButton tabM01 { "M01: TIME & GATE" };
    juce::TextButton tabM02 { "M02: CHORD-SWAY PITCH" };
    juce::TextButton tabM03 { "M03: SIDECHAIN PUMP" };
    int activeTab = 1;

    // Module Knobs
    juce::Slider m01Sens, m01Mix;
    juce::Slider m02Sens, m02Mix;
    juce::ToggleButton m02PolyBtn { "POLY CHORD" };
    juce::Slider m03Sens, m03Mix, m03SubDuck, m03TopDuck;

    // Right Master Strip
    juce::Slider inputTrimKnob, masterMixKnob, ceilingKnob;
    juce::ToggleButton limiterBtn { "LIMITER" };

    // Footer Status
    bool midiActiveLed = false;
    bool extScActiveLed = false;
    float outputPeakDb = -100.0f;

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SliderAtt> attTrim, attMasterMix, attCeiling;
    std::unique_ptr<SliderAtt> attM01Sens, attM01Mix, attM02Sens, attM02Mix;
    std::unique_ptr<SliderAtt> attM03Sens, attM03Mix, attM03Sub, attM03Top;
    std::unique_ptr<ButtonAtt> attLim, attM02Poly;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MergeAudioProcessorEditor)
};
