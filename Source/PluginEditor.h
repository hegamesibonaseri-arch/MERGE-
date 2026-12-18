#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "UI/MergeLookAndFeel.h"
#include "UI/ChainPillBar.h"
#include "UI/InteractiveScopeComponent.h"
#include <array>
#include <memory>

class MergeAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit MergeAudioProcessorEditor(MergeAudioProcessor&);
    ~MergeAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void configureKnob(juce::Slider& s, juce::Label& lbl, const juce::String& name,
                       juce::Colour accent, double defaultVal);
    void configurePowerPill(juce::TextButton& btn, juce::Colour accent);
    void updatePowerPillVisuals();
    void updateContourVisuals(int contourIdx);
    void selectTab(int tabIndex);
    void rebuildChassisCache();
    void drawStereoLedMeter(juce::Graphics& g, juce::Rectangle<float> bounds) const;

    MergeAudioProcessor& processor;
    MergeLookAndFeel lnf;
    juce::Image chassisCache;

    // Header Bar
    juce::ComboBox presetBox;
    juce::TextButton undoBtn { "Undo" };
    juce::TextButton redoBtn { "Redo" };
    juce::TextButton abBtn { "A / B" };
    ChainPillBar chainBar;

    // Top Deck: Interactive Oscilloscope
    InteractiveScopeComponent scope;

    // Lower Deck: 3 Contextual Workspace Tabs + Independent Power Pills
    juce::TextButton tabM01 { "M01: TIME & GATE" };
    juce::TextButton tabM02 { "M02: CHORD-SWAY PITCH" };
    juce::TextButton tabM03 { "M03: SIDECHAIN PUMP" };
    juce::TextButton pwrM01 { "ON" };
    juce::TextButton pwrM02 { "ON" };
    juce::TextButton pwrM03 { "ON" };
    int activeTab = 1;

    // M01 Controls
    juce::Slider m01Sens, m01Mix, m01Thresh, m01DeClick;
    juce::Label lblM01Sens, lblM01Mix, lblM01Thresh, lblM01DeClick;
    juce::ComboBox m01GridBox, m01TrigBox, m01PatternBox;
    juce::ToggleButton m01HqBtn { "HQ" };

    // M02 Controls
    juce::Slider m02Sens, m02Mix, m02Glide;
    juce::Label lblM02Sens, lblM02Mix, lblM02Glide;
    juce::ComboBox m02KeyBox, m02ScaleBox;
    juce::ToggleButton m02MidiFollowBtn { "MIDI FOLLOW" };
    juce::ToggleButton m02PolyBtn { "POLY" };
    std::array<juce::TextButton, 4> m02ContourBtns {{
        juce::TextButton { "Sway & Bloom" },
        juce::TextButton { "Anticipate" },
        juce::TextButton { "Gravity Pull" },
        juce::TextButton { "Fretless" }
    }};

    // M03 Controls
    juce::Slider m03Sens, m03Mix, m03SubDuck, m03TopDuck, m03Smooth;
    juce::Label lblM03Sens, lblM03Mix, lblM03SubDuck, lblM03TopDuck, lblM03Smooth;
    juce::ComboBox m03RateBox, m03CrossoverBox;
    juce::ToggleButton m03ExtScBtn { "EXT SC" };

    // Master Strip
    juce::Slider inputTrimKnob, masterMixKnob, ceilingKnob;
    juce::Label lblTrim, lblMasterMix, lblCeiling;
    juce::ToggleButton limiterBtn { "LIMITER" };
    juce::Rectangle<int> ledMeterBounds;
    juce::Rectangle<int> workspaceDeckBounds;

    // Footer & Telemetry
    juce::ComboBox uiScaleBox;
    bool midiActiveLed = false;
    bool extScActiveLed = false;
    float outputPeakDb = -60.0f;

    // APVTS Attachments
    std::unique_ptr<SliderAtt> attTrim, attMasterMix, attCeiling;
    std::unique_ptr<ButtonAtt> attLim;

    std::unique_ptr<SliderAtt> attM01Sens, attM01Mix, attM01Thresh, attM01DeClick;
    std::unique_ptr<ComboAtt> attM01Grid, attM01Trig, attM01Pattern;
    std::unique_ptr<ButtonAtt> attM01Hq;

    std::unique_ptr<SliderAtt> attM02Sens, attM02Mix, attM02Glide;
    std::unique_ptr<ComboAtt> attM02Key, attM02Scale;
    std::unique_ptr<ButtonAtt> attM02MidiFollow, attM02Poly;
    std::unique_ptr<juce::ParameterAttachment> attM02Contour;

    std::unique_ptr<SliderAtt> attM03Sens, attM03Mix, attM03Sub, attM03Top, attM03Smooth;
    std::unique_ptr<ComboAtt> attM03Rate, attM03Crossover;
    std::unique_ptr<ButtonAtt> attM03ExtSc;

    std::unique_ptr<juce::ParameterAttachment> attPwrM01, attPwrM02, attPwrM03;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MergeAudioProcessorEditor)
};
