#include "PluginEditor.h"

MergeAudioProcessorEditor::MergeAudioProcessorEditor(MergeAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      unifiedScope(p.customCurveLut),
      chainPillBar(p.apvts),
      m1PowerToggle(p.apvts, MergeParams::m1BypassId, MergeColors::cyanM01),
      m2PowerToggle(p.apvts, MergeParams::m2BypassId, MergeColors::amberM02),
      m3PowerToggle(p.apvts, MergeParams::m3BypassId, MergeColors::magentaM03)
{
    setOpaque(true);
    setLookAndFeel(&mergeLnf);

    addAndMakeVisible(unifiedScope);
    addAndMakeVisible(outputMeter);
    addAndMakeVisible(chainPillBar);

    const auto& presets = MergePresetManager::getPresets();
    for (int i = 0; i < static_cast<int>(presets.size()); ++i)
        presetBox.addItem("[" + presets[static_cast<size_t>(i)].category + "] " + presets[static_cast<size_t>(i)].name, i + 1);

    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedItemIndex();
        if (idx >= 0)
            audioProcessor.setCurrentProgram(idx);
    };
    presetBox.setSelectedItemIndex(juce::jlimit(0, juce::jmax(0, presetBox.getNumItems() - 1), audioProcessor.getCurrentProgram()), juce::dontSendNotification);
    addAndMakeVisible(presetBox);

    prevPresetBtn.onClick = [this]
    {
        presetBox.setSelectedItemIndex((presetBox.getSelectedItemIndex() - 1 + presetBox.getNumItems()) % presetBox.getNumItems());
    };
    nextPresetBtn.onClick = [this]
    {
        presetBox.setSelectedItemIndex((presetBox.getSelectedItemIndex() + 1) % presetBox.getNumItems());
    };
    addAndMakeVisible(prevPresetBtn);
    addAndMakeVisible(nextPresetBtn);

    undoBtn.onClick = [this] { audioProcessor.undo(); };
    redoBtn.onClick = [this] { audioProcessor.redo(); };
    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);

    stateABtn.onClick = [this] { audioProcessor.switchAB(0); syncFromProcessor(); updateAbButtonStyles(); };
    stateBBtn.onClick = [this] { audioProcessor.switchAB(1); syncFromProcessor(); updateAbButtonStyles(); };
    addAndMakeVisible(stateABtn);
    addAndMakeVisible(stateBBtn);
    updateAbButtonStyles();

    addAndMakeVisible(tabM01);
    addAndMakeVisible(tabM02);
    addAndMakeVisible(tabM03);
    addAndMakeVisible(m1PowerToggle);
    addAndMakeVisible(m2PowerToggle);
    addAndMakeVisible(m3PowerToggle);

    setupKnob(m1SensSlider, m1SensLabel, "SENSITIVITY", 0.65);
    setupKnob(m1MixSlider, m1MixLabel, "MIX (DRY/WET)", 0.85);
    setupKnob(m1ThreshSlider, m1ThreshLabel, "THRESHOLD", -18.0);
    setupKnob(m1DeclickSlider, m1DeclickLabel, "DE-CLICK", 4.0);

    m1GridBox.addItemList({"1/2 Bar", "1 Bar", "2 Bars", "4 Bars"}, 1);
    m1TrigBox.addItemList({"Host Sync", "Transient", "MIDI Trig", "M02 Sustain Link"}, 1);
    addChildComponent(m1GridBox);
    addChildComponent(m1TrigBox);

    static const char* m1PatNames[4] = { "Half-Speed", "Stutter 1/16", "Tape-Stop", "Reverse" };
    for (int i = 0; i < 4; ++i)
    {
        m1PatternThumbs[static_cast<size_t>(i)] = std::make_unique<MergeVectorCurveButton>(
            m1PatNames[i], i, MergeColors::cyanM01, [this, i]
            {
                audioProcessor.customCurveLut.setCustomEnabled(0, false);
                if (auto* param = audioProcessor.apvts.getParameter(MergeParams::m1PatternId))
                {
                    param->beginChangeGesture();
                    param->setValueNotifyingHost(static_cast<float>(i) / 3.0f);
                    param->endChangeGesture();
                }
            });
        addChildComponent(*m1PatternThumbs[static_cast<size_t>(i)]);
    }

    m1SensAtt    = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m1SensId, m1SensSlider);
    m1MixAtt     = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m1MixId, m1MixSlider);
    m1ThreshAtt  = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m1ThreshId, m1ThreshSlider);
    m1DeclickAtt = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m1DeclickId, m1DeclickSlider);
    m1GridAtt    = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m1GridId, m1GridBox);
    m1TrigAtt    = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m1TrigModeId, m1TrigBox);

    setupKnob(m2SensSlider, m2SensLabel, "SENSITIVITY", 0.72);
    setupKnob(m2MixSlider, m2MixLabel, "HARMONIC MIX", 1.0);
    setupKnob(m2GlideSlider, m2GlideLabel, "GLIDE SPEED", 240.0);

    m2KeyBox.addItemList({"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}, 1);
    m2ScaleBox.addItemList({"Major", "Minor", "Dorian", "Pentatonic"}, 1);
    m2MidiFollowBtn.setColour(juce::ToggleButton::tickColourId, MergeColors::amberM02);
    m2PolyModeBtn.setColour(juce::ToggleButton::tickColourId, MergeColors::amberM02);
    addChildComponent(m2KeyBox);
    addChildComponent(m2ScaleBox);
    addChildComponent(m2MidiFollowBtn);
    addChildComponent(m2PolyModeBtn);

    static const char* m2ContourNames[4] = { "Sway & Bloom", "Anticipate", "Gravity Pull", "Fretless" };
    for (int i = 0; i < 4; ++i)
    {
        m2ContourThumbs[static_cast<size_t>(i)] = std::make_unique<MergeVectorCurveButton>(
            m2ContourNames[i], i, MergeColors::amberM02, [this, i]
            {
                if (auto* param = audioProcessor.apvts.getParameter(MergeParams::m2ContourId))
                {
                    param->beginChangeGesture();
                    param->setValueNotifyingHost(static_cast<float>(i) / 3.0f);
                    param->endChangeGesture();
                }
            });
        addChildComponent(*m2ContourThumbs[static_cast<size_t>(i)]);
    }

    m2SensAtt       = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m2SensId, m2SensSlider);
    m2MixAtt        = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m2MixId, m2MixSlider);
    m2GlideAtt      = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m2GlideMsId, m2GlideSlider);
    m2KeyAtt        = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m2KeyId, m2KeyBox);
    m2ScaleAtt      = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m2ScaleId, m2ScaleBox);
    m2MidiFollowAtt = std::make_unique<ButtonAttachment>(audioProcessor.apvts, MergeParams::m2MidiFollowId, m2MidiFollowBtn);
    m2PolyModeAtt   = std::make_unique<ButtonAttachment>(audioProcessor.apvts, MergeParams::m2PolyModeId, m2PolyModeBtn);

    setupKnob(m3SensSlider, m3SensLabel, "SENSITIVITY", 0.80);
    setupKnob(m3MixSlider, m3MixLabel, "MIX (PARALLEL)", 0.90);
    setupKnob(m3SubDuckSlider, m3SubDuckLabel, "SUB DUCK", 1.0);
    setupKnob(m3TopDuckSlider, m3TopDuckLabel, "TOP DUCK", 0.55);
    setupKnob(m3SmoothSlider, m3SmoothLabel, "SMOOTHING", 1.5);

    m3RateBox.addItemList({"1/2 Beat", "1/4 Beat", "1/8 Beat", "1/16 Beat"}, 1);
    m3SubSafeBox.addItemList({"Sub-Safe: OFF", "X-Over: 80 Hz", "X-Over: 120 Hz", "X-Over: 160 Hz"}, 1);
    addChildComponent(m3RateBox);
    addChildComponent(m3SubSafeBox);

    m3SensAtt    = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m3SensId, m3SensSlider);
    m3MixAtt     = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m3MixId, m3MixSlider);
    m3SubDuckAtt = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m3SubDuckId, m3SubDuckSlider);
    m3TopDuckAtt = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m3TopDuckId, m3TopDuckSlider);
    m3SmoothAtt  = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::m3LookaheadId, m3SmoothSlider);
    m3RateAtt    = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m3RateId, m3RateBox);
    m3SubSafeAtt = std::make_unique<ComboAttachment>(audioProcessor.apvts, MergeParams::m3SubSafeId, m3SubSafeBox);

    setupKnob(inputTrimSlider, inputTrimLabel, "INPUT TRIM", 0.0);
    setupKnob(masterMixSlider, masterMixLabel, "MASTER MIX", 1.0);
    setupKnob(ceilingSlider, ceilingLabel, "CEILING", -0.3);
    limiterBtn.setColour(juce::ToggleButton::tickColourId, MergeColors::magentaM03);

    addAndMakeVisible(inputTrimSlider);
    addAndMakeVisible(inputTrimLabel);
    addAndMakeVisible(masterMixSlider);
    addAndMakeVisible(masterMixLabel);
    addAndMakeVisible(ceilingSlider);
    addAndMakeVisible(ceilingLabel);
    addAndMakeVisible(limiterBtn);

    inputTrimAtt = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::inputTrimId, inputTrimSlider);
    masterMixAtt = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::masterMixId, masterMixSlider);
    ceilingAtt   = std::make_unique<SliderAttachment>(audioProcessor.apvts, MergeParams::ceilingId, ceilingSlider);
    limiterAtt   = std::make_unique<ButtonAttachment>(audioProcessor.apvts, MergeParams::limiterOnId, limiterBtn);

    uiScaleBox.addItemList({"85%", "100%", "125%", "150%"}, 1);
    uiScaleBox.setSelectedItemIndex(1, juce::dontSendNotification);
    uiScaleBox.onChange = [this]
    {
        static constexpr float scales[4] = { 0.85f, 1.0f, 1.25f, 1.50f };
        const float s = scales[juce::jlimit(0, 3, uiScaleBox.getSelectedItemIndex())];
        setSize(juce::jlimit(980, 1920, juce::roundToInt(baseWidth * s)),
                juce::jlimit(600, 1200, juce::roundToInt(baseHeight * s)));
    };
    addAndMakeVisible(uiScaleBox);

    pM1PatternRaw = audioProcessor.apvts.getRawParameterValue(MergeParams::m1PatternId);
    pM2ContourRaw = audioProcessor.apvts.getRawParameterValue(MergeParams::m2ContourId);
    pM3SensRaw    = audioProcessor.apvts.getRawParameterValue(MergeParams::m3SensId);

    unifiedScope.onNodesEdited = [this](const std::vector<ScopeSplineNode>& n, int moduleIndex)
    {
        audioProcessor.commitSplineEdit(n, moduleIndex);
    };
    syncFromProcessor();
    updateAbButtonStyles();

    addMouseListener(this, true);
    setResizable(true, true);
    setResizeLimits(980, 600, 1920, 1200);
    setSize(baseWidth, baseHeight);
    setActiveWorkspace(1);
    startTimerHz(60);
}

MergeAudioProcessorEditor::~MergeAudioProcessorEditor()
{
    stopTimer();
    removeMouseListener(this);
    setLookAndFeel(nullptr);
}

void MergeAudioProcessorEditor::setupKnob(MergeRotarySlider& slider, juce::Label& label,
                                          const juce::String& text, double defaultVal)
{
    slider.setDoubleClickReturnValue(true, defaultVal);
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    label.setColour(juce::Label::textColourId, MergeColors::textMuted);

    addChildComponent(slider);
    addChildComponent(label);
}

void MergeAudioProcessorEditor::mouseDown(const juce::MouseEvent& e)
{
    // capture the state before any user gesture, except on the undo/redo/A-B buttons themselves
    const auto* c = e.originalComponent;
    if (c == &undoBtn || c == &redoBtn || c == &stateABtn || c == &stateBBtn
        || c == &tabM01 || c == &tabM02 || c == &tabM03 || c == &uiScaleBox)
        return;
    audioProcessor.pushUndoSnapshot();
}

void MergeAudioProcessorEditor::syncFromProcessor()
{
    lastStateRevision = audioProcessor.getStateRevision();
    unifiedScope.setNodesForDisplay(audioProcessor.getSplineNodes());
    if (presetBox.getNumItems() > 0)
        presetBox.setSelectedItemIndex(juce::jlimit(0, presetBox.getNumItems() - 1, audioProcessor.getCurrentProgram()), juce::dontSendNotification);
}

void MergeAudioProcessorEditor::updateAbButtonStyles()
{
    const bool isStateB = (audioProcessor.getActiveAB() == 1);
    stateABtn.setColour(juce::TextButton::buttonColourId, !isStateB ? MergeColors::amberM02.withAlpha(0.35f) : juce::Colour(0xff232730));
    stateBBtn.setColour(juce::TextButton::buttonColourId,  isStateB ? MergeColors::amberM02.withAlpha(0.35f) : juce::Colour(0xff232730));
    stateABtn.repaint();
    stateBBtn.repaint();
}

void MergeAudioProcessorEditor::setActiveWorkspace(int moduleIndex)
{
    activeModuleTab = moduleIndex;
    unifiedScope.setActiveModuleTab(moduleIndex);

    tabM01.setActive(moduleIndex == 0);
    tabM02.setActive(moduleIndex == 1);
    tabM03.setActive(moduleIndex == 2);

    const bool showM1 = (moduleIndex == 0);
    const bool showM2 = (moduleIndex == 1);
    const bool showM3 = (moduleIndex == 2);

    m1SensSlider.setVisible(showM1);   m1SensLabel.setVisible(showM1);
    m1MixSlider.setVisible(showM1);    m1MixLabel.setVisible(showM1);
    m1ThreshSlider.setVisible(showM1); m1ThreshLabel.setVisible(showM1);
    m1DeclickSlider.setVisible(showM1);m1DeclickLabel.setVisible(showM1);
    m1GridBox.setVisible(showM1);      m1TrigBox.setVisible(showM1);
    for (auto& t : m1PatternThumbs) t->setVisible(showM1);

    m2SensSlider.setVisible(showM2);   m2SensLabel.setVisible(showM2);
    m2MixSlider.setVisible(showM2);    m2MixLabel.setVisible(showM2);
    m2GlideSlider.setVisible(showM2);  m2GlideLabel.setVisible(showM2);
    m2KeyBox.setVisible(showM2);       m2ScaleBox.setVisible(showM2);
    m2MidiFollowBtn.setVisible(showM2);m2PolyModeBtn.setVisible(showM2);
    for (auto& t : m2ContourThumbs) t->setVisible(showM2);

    m3SensSlider.setVisible(showM3);   m3SensLabel.setVisible(showM3);
    m3MixSlider.setVisible(showM3);    m3MixLabel.setVisible(showM3);
    m3SubDuckSlider.setVisible(showM3);m3SubDuckLabel.setVisible(showM3);
    m3TopDuckSlider.setVisible(showM3);m3TopDuckLabel.setVisible(showM3);
    m3SmoothSlider.setVisible(showM3); m3SmoothLabel.setVisible(showM3);
    m3RateBox.setVisible(showM3);      m3SubSafeBox.setVisible(showM3);

    resized();
    repaint();
}

void MergeAudioProcessorEditor::timerCallback()
{
    if (audioProcessor.getStateRevision() != lastStateRevision)
        syncFromProcessor();

    const int m1Pat = static_cast<int>(pM1PatternRaw->load());
    const int m2Con = static_cast<int>(pM2ContourRaw->load());
    for (int i = 0; i < 4; ++i)
    {
        m1PatternThumbs[static_cast<size_t>(i)]->setSelected(i == m1Pat);
        m2ContourThumbs[static_cast<size_t>(i)]->setSelected(i == m2Con);
    }

    bool scopeNeedsRepaint = unifiedScope.stepAnimations();

    TelemetryFrame frame{};
    if (audioProcessor.telemetryBuffer.popLatest(frame))
    {
        const float m3S = pM3SensRaw->load();

        m1SensSlider.setAudioActivityLevel(frame.m1TransientFired ? 1.0f : 0.0f);
        m2SensSlider.setAudioActivityLevel(frame.m2SustainActive ? frame.m2SwayProgress : 0.0f);
        m3SensSlider.setAudioActivityLevel(juce::jlimit(0.0f, 1.0f, std::abs(frame.m3GainReductionDb) / 18.0f));

        outputMeter.setLevels(frame.outPeakL, frame.outPeakR);

        const bool newMidi = frame.midiNotesActive;
        const bool newSc   = frame.extSidechainActive;
        const int  newCpu  = juce::roundToInt(frame.cpuLoadPercent);

        if (newMidi != midiActiveLed || newSc != extScActiveLed || newCpu != displayedCpuPct)
        {
            midiActiveLed = newMidi;
            extScActiveLed = newSc;
            displayedCpuPct = newCpu;
            repaint(0, getHeight() - 34, getWidth(), 34);
        }

        unifiedScope.updateTelemetry(frame, m1Pat, m3S);
        scopeNeedsRepaint = true;
    }

    if (scopeNeedsRepaint)
        unifiedScope.repaint();
}

void MergeAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(MergeColors::chassisDark);

    auto headerArea = bounds.withHeight(60.0f);
    juce::ColourGradient alumGrad(MergeColors::aluminumLight.brighter(0.05f), 0.0f, 0.0f,
                                  MergeColors::aluminumDark, 0.0f, 60.0f, false);
    alumGrad.addColour(0.45, MergeColors::aluminumLight);
    g.setGradientFill(alumGrad);
    g.fillRect(headerArea);

    // Subtle horizontal brushed-aluminum grain and machined bevel edges
    for (float y = 2.0f; y < 58.0f; y += 3.0f)
    {
        g.setColour(juce::Colours::white.withAlpha(0.045f));
        g.drawHorizontalLine(static_cast<int>(y), 0.0f, bounds.getWidth());
    }
    g.setColour(juce::Colours::white.withAlpha(0.55f));
    g.drawHorizontalLine(0, 0.0f, bounds.getWidth());
    g.setColour(juce::Colours::black.withAlpha(0.42f));
    g.drawHorizontalLine(59, 0.0f, bounds.getWidth());

    g.setColour(juce::Colour(0xff14161a));
    g.setFont(juce::FontOptions(22.0f, juce::Font::bold));
    g.drawText("MERGE", 18, 6, 140, 26, juce::Justification::centredLeft);

    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.drawText("3-MODULE HYBRID FX PROCESSOR (TIME • PITCH • PUMP)", 18, 33, 330, 16, juce::Justification::centredLeft);

    auto footerArea = bounds.withTrimmedTop(bounds.getHeight() - 34.0f);
    juce::ColourGradient footerGrad(MergeColors::aluminumLight, 0.0f, footerArea.getY(),
                                    MergeColors::aluminumDark.darker(0.06f), 0.0f, footerArea.getBottom(), false);
    g.setGradientFill(footerGrad);
    g.fillRect(footerArea);
    for (float y = footerArea.getY() + 2.0f; y < footerArea.getBottom() - 2.0f; y += 3.0f)
    {
        g.setColour(juce::Colours::white.withAlpha(0.04f));
        g.drawHorizontalLine(static_cast<int>(y), 0.0f, bounds.getWidth());
    }
    g.setColour(juce::Colours::white.withAlpha(0.45f));
    g.drawHorizontalLine(static_cast<int>(footerArea.getY()), 0.0f, bounds.getWidth());
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.drawHorizontalLine(static_cast<int>(footerArea.getBottom()) - 1, 0.0f, bounds.getWidth());

    auto drawStatusLed = [&](float x, bool isLit, juce::Colour litCol, const juce::String& label)
    {
        const float cy = footerArea.getCentreY();
        if (isLit)
        {
            g.setColour(litCol.withAlpha(0.32f));
            g.fillEllipse(x - 2.5f, cy - 7.0f, 14.0f, 14.0f);
        }
        g.setColour(isLit ? litCol : juce::Colour(0xff525866));
        g.fillEllipse(x, cy - 4.5f, 9.0f, 9.0f);
        if (isLit)
        {
            g.setColour(juce::Colours::white.withAlpha(0.60f));
            g.fillEllipse(x + 2.0f, cy - 3.0f, 3.0f, 3.0f);
        }
        g.setColour(juce::Colour(0xff1c1f24));
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText(label, static_cast<int>(x + 14.0f), static_cast<int>(footerArea.getY()), 125, 34, juce::Justification::centredLeft);
    };

    drawStatusLed(20.0f,  midiActiveLed,  MergeColors::ledGreen, "MIDI IN: ACTIVE");
    drawStatusLed(155.0f, extScActiveLed, MergeColors::cyanM01,  "EXT SC: ACTIVE");

    const int latencyMs = juce::roundToInt((audioProcessor.getLatencySamples() / std::max(1.0, audioProcessor.getSampleRate())) * 1000.0);
    g.setColour(juce::Colour(0xff1c1f24));
    g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::bold));
    g.drawText("PDC: " + juce::String(latencyMs) + " ms   |   CPU: " + juce::String(displayedCpuPct) + "%",
               295, static_cast<int>(footerArea.getY()), 190, 34, juce::Justification::centredLeft);
    g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
    g.drawText("UI SCALE:", static_cast<int>(footerArea.getRight() - 255.0f), static_cast<int>(footerArea.getY()), 65, 34, juce::Justification::centredRight);

    auto bodyArea = bounds.withTrimmedTop(60.0f).withTrimmedBottom(34.0f);
    auto rightStrip = bodyArea.removeFromRight(126.0f);
    g.setColour(MergeColors::panelCharcoal);
    g.fillRect(rightStrip);
    g.setColour(juce::Colour(0xff343942));
    g.drawVerticalLine(static_cast<int>(rightStrip.getX()), rightStrip.getY(), rightStrip.getBottom());

    auto mainDeck = bodyArea.reduced(14.0f, 10.0f);
    const float scopeH = mainDeck.getHeight() * 0.54f;
    auto workspaceBox = mainDeck.withTrimmedTop(scopeH + 44.0f);
    const juce::Colour activeAccent = (activeModuleTab == 0) ? MergeColors::cyanM01
                                    : (activeModuleTab == 1) ? MergeColors::amberM02
                                                             : MergeColors::magentaM03;
    g.setColour(MergeColors::workspaceBg);
    g.fillRoundedRectangle(workspaceBox, 6.0f);
    g.setColour(activeAccent.withAlpha(0.55f));
    g.drawRoundedRectangle(workspaceBox, 6.0f, 1.2f);
}

void MergeAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop(60).reduced(14, 6);
    header.removeFromLeft(330);

    auto topRow = header.removeFromTop(24);
    presetBox.setBounds(topRow.removeFromLeft(220).reduced(2, 1));
    prevPresetBtn.setBounds(topRow.removeFromLeft(26).reduced(1, 1));
    nextPresetBtn.setBounds(topRow.removeFromLeft(26).reduced(1, 1));
    topRow.removeFromLeft(8);
    undoBtn.setBounds(topRow.removeFromLeft(46).reduced(2, 1));
    redoBtn.setBounds(topRow.removeFromLeft(46).reduced(2, 1));
    stateBBtn.setBounds(topRow.removeFromRight(32).reduced(1, 1));
    stateABtn.setBounds(topRow.removeFromRight(32).reduced(1, 1));

    header.removeFromTop(2);
    chainPillBar.setBounds(header.removeFromRight(330));

    auto footer = area.removeFromBottom(34).reduced(14, 5);
    uiScaleBox.setBounds(footer.removeFromRight(180).removeFromLeft(78));

    auto masterStrip = area.removeFromRight(126).reduced(10, 10);
    auto placeMasterKnob = [&](MergeRotarySlider& s, juce::Label& l)
    {
        auto slot = masterStrip.removeFromTop(96);
        l.setBounds(slot.removeFromTop(14));
        s.setBounds(slot);
        masterStrip.removeFromTop(4);
    };
    placeMasterKnob(inputTrimSlider, inputTrimLabel);
    placeMasterKnob(masterMixSlider, masterMixLabel);
    placeMasterKnob(ceilingSlider, ceilingLabel);

    limiterBtn.setBounds(masterStrip.removeFromBottom(26).reduced(4, 1));
    masterStrip.removeFromBottom(4);
    outputMeter.setBounds(masterStrip.reduced(16, 2));

    auto mainDeck = area.reduced(14, 10);
    const int scopeHeight = static_cast<int>(mainDeck.getHeight() * 0.54f);
    unifiedScope.setBounds(mainDeck.removeFromTop(scopeHeight));
    mainDeck.removeFromTop(8);

    auto tabRow = mainDeck.removeFromTop(36);
    const int tabW = (tabRow.getWidth() - 16) / 3;
    auto layoutTab = [&](MergeWorkspaceTab& tab, MergePowerToggle& pwr, int idx)
    {
        auto box = tabRow.removeFromLeft(tabW);
        tab.setBounds(box);
        pwr.setBounds(box.removeFromRight(46).reduced(4, 7));
        if (idx < 2) tabRow.removeFromLeft(8);
    };
    layoutTab(tabM01, m1PowerToggle, 0);
    layoutTab(tabM02, m2PowerToggle, 1);
    layoutTab(tabM03, m3PowerToggle, 2);

    auto deck = mainDeck.reduced(12, 8);
    const int heroSize = juce::jlimit(96, 122, deck.getHeight() - 26);
    const int secSize  = juce::jlimit(72, 86,  deck.getHeight() - 48);

    auto placeKnob = [](juce::Rectangle<int> col, MergeRotarySlider& s, juce::Label& l, int sz)
    {
        auto box = col.withSizeKeepingCentre(sz, sz + 18);
        s.setBounds(box.removeFromTop(sz));
        l.setBounds(box);
    };

    auto layout2x2Thumbs = [](juce::Rectangle<int> area2x2, auto& thumbs)
    {
        const int halfW = (area2x2.getWidth() - 6) / 2;
        const int halfH = (area2x2.getHeight() - 6) / 2;
        if (thumbs[0] != nullptr) thumbs[0]->setBounds(area2x2.getX(), area2x2.getY(), halfW, halfH);
        if (thumbs[1] != nullptr) thumbs[1]->setBounds(area2x2.getX() + halfW + 6, area2x2.getY(), halfW, halfH);
        if (thumbs[2] != nullptr) thumbs[2]->setBounds(area2x2.getX(), area2x2.getY() + halfH + 6, halfW, halfH);
        if (thumbs[3] != nullptr) thumbs[3]->setBounds(area2x2.getX() + halfW + 6, area2x2.getY() + halfH + 6, halfW, halfH);
    };

    if (activeModuleTab == 0)
    {
        placeKnob(deck.removeFromLeft(heroSize + 6), m1SensSlider, m1SensLabel, heroSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(heroSize + 6), m1MixSlider, m1MixLabel, heroSize);
        deck.removeFromLeft(12);
        placeKnob(deck.removeFromLeft(secSize + 4), m1ThreshSlider, m1ThreshLabel, secSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(secSize + 4), m1DeclickSlider, m1DeclickLabel, secSize);
        deck.removeFromLeft(14);

        auto rightZone = deck;
        auto dropCol = rightZone.removeFromRight(juce::jlimit(130, 170, rightZone.getWidth() / 2)).reduced(0, 16);
        m1GridBox.setBounds(dropCol.removeFromTop(28));
        dropCol.removeFromTop(10);
        m1TrigBox.setBounds(dropCol.removeFromTop(28));

        rightZone.removeFromRight(10);
        layout2x2Thumbs(rightZone.reduced(0, 6), m1PatternThumbs);
    }
    else if (activeModuleTab == 1)
    {
        placeKnob(deck.removeFromLeft(heroSize + 6), m2SensSlider, m2SensLabel, heroSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(heroSize + 6), m2MixSlider, m2MixLabel, heroSize);
        deck.removeFromLeft(10);
        placeKnob(deck.removeFromLeft(secSize + 6), m2GlideSlider, m2GlideLabel, secSize);
        deck.removeFromLeft(12);

        auto midCol = deck.removeFromLeft(juce::jlimit(165, 200, deck.getWidth() / 2)).reduced(0, 6);
        auto keyRow = midCol.removeFromTop(28);
        m2KeyBox.setBounds(keyRow.removeFromLeft(68));
        keyRow.removeFromLeft(6);
        m2ScaleBox.setBounds(keyRow);
        midCol.removeFromTop(8);
        m2MidiFollowBtn.setBounds(midCol.removeFromTop(28));
        midCol.removeFromTop(6);
        m2PolyModeBtn.setBounds(midCol.removeFromTop(28));

        deck.removeFromLeft(12);
        layout2x2Thumbs(deck.reduced(0, 6), m2ContourThumbs);
    }
    else if (activeModuleTab == 2)
    {
        placeKnob(deck.removeFromLeft(heroSize + 6), m3SensSlider, m3SensLabel, heroSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(heroSize + 6), m3MixSlider, m3MixLabel, heroSize);
        deck.removeFromLeft(10);
        placeKnob(deck.removeFromLeft(secSize + 4), m3SubDuckSlider, m3SubDuckLabel, secSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(secSize + 4), m3TopDuckSlider, m3TopDuckLabel, secSize);
        deck.removeFromLeft(6);
        placeKnob(deck.removeFromLeft(secSize + 4), m3SmoothSlider, m3SmoothLabel, secSize);
        deck.removeFromLeft(12);

        auto rightCol = deck.reduced(0, 18);
        m3RateBox.setBounds(rightCol.removeFromTop(30));
        rightCol.removeFromTop(10);
        m3SubSafeBox.setBounds(rightCol.removeFromTop(30));
    }
}
