#include "PluginEditor.h"

MergeAudioProcessorEditor::MergeAudioProcessorEditor(MergeAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processor(p),
      chainBar(p),
      scope(p)
{
    setLookAndFeel(&lnf);
    setResizable(true, true);
    setResizeLimits(880, 540, 1760, 1080);
    setSize(1020, 620);

    const juce::Colour cyan(0xff00e5ff), amber(0xffffb300), magenta(0xffff3b9a), gold(0xffd4af37);

    // Header Controls
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        presetBox.addItem(processor.getProgramName(i), i + 1);
    presetBox.setSelectedId(processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        processor.setCurrentProgram(presetBox.getSelectedId() - 1);
        chainBar.syncFromProcessor();
        scope.repaint();
    };
    addAndMakeVisible(presetBox);

    addAndMakeVisible(undoBtn);
    addAndMakeVisible(redoBtn);
    addAndMakeVisible(abBtn);
    addAndMakeVisible(chainBar);

    undoBtn.onClick = [this] { processor.undoUI(); chainBar.syncFromProcessor(); scope.repaint(); };
    redoBtn.onClick = [this] { processor.redoUI(); chainBar.syncFromProcessor(); scope.repaint(); };
    abBtn.onClick   = [this]
    {
        processor.toggleAB();
        abBtn.setButtonText(processor.isSlotBActive() ? "B / A" : "A / B");
        chainBar.syncFromProcessor();
        scope.repaint();
    };

    // Interactive Scope + Footer & LED Meter Telemetry Hook
    addAndMakeVisible(scope);
    scope.onTelemetryUpdate = [this](const merge::dsp::ScopeTelemetryFrame& f)
    {
        const bool prevMidi = midiActiveLed;
        const bool prevSc = extScActiveLed;
        const float prevPeak = outputPeakDb;

        midiActiveLed = f.midiInActive;
        extScActiveLed = f.extScActive;

        constexpr float kDecayDbPerFrame = 3.2f; // ~96 dB/s smooth fall at 30 Hz
        if (f.outputPeakDb >= outputPeakDb)
            outputPeakDb = f.outputPeakDb;
        else
            outputPeakDb = std::max(-60.0f, outputPeakDb - kDecayDbPerFrame);

        if (midiActiveLed != prevMidi || extScActiveLed != prevSc || std::abs(outputPeakDb - prevPeak) > 0.05f)
        {
            repaint(0, getHeight() - 32, getWidth(), 32);
            repaint(ledMeterBounds);
        }
    };

    // Contextual Tabs + Independent Illuminated Power Pills
    for (auto* b : { &tabM01, &tabM02, &tabM03 })
        addAndMakeVisible(b);
    tabM01.onClick = [this] { selectTab(0); };
    tabM02.onClick = [this] { selectTab(1); };
    tabM03.onClick = [this] { selectTab(2); };

    configurePowerPill(pwrM01, cyan);
    configurePowerPill(pwrM02, amber);
    configurePowerPill(pwrM03, magenta);

    // M01 Controls
    configureKnob(m01Sens,    lblM01Sens,    "SENSITIVITY", cyan, 0.5);
    configureKnob(m01Mix,     lblM01Mix,     "MIX",         cyan, 1.0);
    configureKnob(m01Thresh,  lblM01Thresh,  "THRESHOLD",   cyan, -24.0);
    configureKnob(m01DeClick, lblM01DeClick, "DE-CLICK",    cyan, 4.0);

    m01GridBox.addItemList({ "1/2 Bar", "1 Bar", "2 Bars", "4 Bars" }, 1);
    m01TrigBox.addItemList({ "Host Sync", "Transient", "MIDI Trig", "M02 Sustain" }, 1);
    m01PatternBox.addItemList({ "Half-Speed", "Stutter 1/16", "Tape-Stop", "Reverse", "Custom Spline" }, 1);
    for (auto* c : { &m01GridBox, &m01TrigBox, &m01PatternBox })
        addChildComponent(c);
    addChildComponent(m01HqBtn);

    // M02 Controls
    configureKnob(m02Sens,  lblM02Sens,  "SENSITIVITY",  amber, 0.6);
    configureKnob(m02Mix,   lblM02Mix,   "HARMONIC MIX", amber, 0.5);
    configureKnob(m02Glide, lblM02Glide, "GLIDE SPEED",  amber, 250.0);

    m02KeyBox.addItemList({ "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 1);
    m02ScaleBox.addItemList({ "Major", "Minor", "Dorian", "Pentatonic" }, 1);
    addChildComponent(m02KeyBox);
    addChildComponent(m02ScaleBox);
    addChildComponent(m02MidiFollowBtn);
    addChildComponent(m02PolyBtn);

    for (size_t i = 0; i < m02ContourBtns.size(); ++i)
    {
        addChildComponent(m02ContourBtns[i]);
        m02ContourBtns[i].onClick = [this, i]
        {
            if (attM02Contour != nullptr)
                attM02Contour->setValueAsCompleteGesture(static_cast<float>(i));
        };
    }

    // M03 Controls
    configureKnob(m03Sens,    lblM03Sens,    "SENSITIVITY", magenta, 0.8);
    configureKnob(m03Mix,     lblM03Mix,     "MIX",         magenta, 1.0);
    configureKnob(m03SubDuck, lblM03SubDuck, "SUB DUCK",    magenta, 0.25);
    configureKnob(m03TopDuck, lblM03TopDuck, "TOP DUCK",    magenta, 1.0);
    configureKnob(m03Smooth,  lblM03Smooth,  "SMOOTHING",   magenta, 2.0);

    m03RateBox.addItemList({ "1/2 Beat", "1/4 Beat", "1/8 Beat", "1/16 Beat" }, 1);
    m03CrossoverBox.addItemList({ "Sub-Safe: OFF", "Sub-Safe: 80 Hz", "Sub-Safe: 120 Hz", "Sub-Safe: 160 Hz" }, 1);
    addChildComponent(m03RateBox);
    addChildComponent(m03CrossoverBox);
    addChildComponent(m03ExtScBtn);

    // Master Strip
    configureKnob(inputTrimKnob, lblTrim,      "INPUT TRIM", gold,  0.0);
    configureKnob(masterMixKnob, lblMasterMix, "MASTER MIX", cyan,  1.0);
    configureKnob(ceilingKnob,   lblCeiling,   "CEILING",    amber, -0.3);
    for (auto* c : { static_cast<juce::Component*>(&inputTrimKnob), static_cast<juce::Component*>(&lblTrim),
                     static_cast<juce::Component*>(&masterMixKnob), static_cast<juce::Component*>(&lblMasterMix),
                     static_cast<juce::Component*>(&ceilingKnob),   static_cast<juce::Component*>(&lblCeiling) })
        c->setVisible(true);
    addAndMakeVisible(limiterBtn);

    // Footer UI Scale
    uiScaleBox.addItemList({ "UI SCALE: 100%", "UI SCALE: 125%", "UI SCALE: 150%" }, 1);
    uiScaleBox.setSelectedId(1, juce::dontSendNotification);
    uiScaleBox.onChange = [this]
    {
        constexpr std::array<float, 3> kScales { 1.0f, 1.25f, 1.5f };
        const float sc = kScales[static_cast<size_t>(std::clamp(uiScaleBox.getSelectedId() - 1, 0, 2))];
        setSize(static_cast<int>(1020.0f * sc), static_cast<int>(620.0f * sc));
    };
    addAndMakeVisible(uiScaleBox);

    // Wire APVTS Attachments
    auto& vts = processor.getApvts();
    attTrim      = std::make_unique<SliderAtt>(vts, "input_trim",   inputTrimKnob);
    attMasterMix = std::make_unique<SliderAtt>(vts, "master_mix",   masterMixKnob);
    attCeiling   = std::make_unique<SliderAtt>(vts, "ceiling",      ceilingKnob);
    attLim       = std::make_unique<ButtonAtt>(vts, "limiter_on",   limiterBtn);

    attM01Sens    = std::make_unique<SliderAtt>(vts, "m01_sens",      m01Sens);
    attM01Mix     = std::make_unique<SliderAtt>(vts, "m01_mix",       m01Mix);
    attM01Thresh  = std::make_unique<SliderAtt>(vts, "m01_thresh",    m01Thresh);
    attM01DeClick = std::make_unique<SliderAtt>(vts, "m01_declick",   m01DeClick);
    attM01Grid    = std::make_unique<ComboAtt> (vts, "m01_grid",      m01GridBox);
    attM01Trig    = std::make_unique<ComboAtt> (vts, "m01_trig_mode", m01TrigBox);
    attM01Pattern = std::make_unique<ComboAtt> (vts, "m01_pattern",   m01PatternBox);
    attM01Hq      = std::make_unique<ButtonAtt>(vts, "m01_hq",        m01HqBtn);

    attM02Sens       = std::make_unique<SliderAtt>(vts, "m02_sens",        m02Sens);
    attM02Mix        = std::make_unique<SliderAtt>(vts, "m02_mix",         m02Mix);
    attM02Glide      = std::make_unique<SliderAtt>(vts, "m02_glide",       m02Glide);
    attM02Key        = std::make_unique<ComboAtt> (vts, "m02_key",         m02KeyBox);
    attM02Scale      = std::make_unique<ComboAtt> (vts, "m02_scale",       m02ScaleBox);
    attM02MidiFollow = std::make_unique<ButtonAtt>(vts, "m02_midi_follow", m02MidiFollowBtn);
    attM02Poly       = std::make_unique<ButtonAtt>(vts, "m02_poly",        m02PolyBtn);

    if (auto* pCont = vts.getParameter("m02_contour"))
    {
        attM02Contour = std::make_unique<juce::ParameterAttachment>(
            *pCont, [this](float v) { updateContourVisuals(static_cast<int>(std::lround(v))); });
        attM02Contour->sendInitialUpdate();
    }

    attM03Sens      = std::make_unique<SliderAtt>(vts, "m03_sens",      m03Sens);
    attM03Mix       = std::make_unique<SliderAtt>(vts, "m03_mix",       m03Mix);
    attM03Sub       = std::make_unique<SliderAtt>(vts, "m03_sub_duck",  m03SubDuck);
    attM03Top       = std::make_unique<SliderAtt>(vts, "m03_top_duck",  m03TopDuck);
    attM03Smooth    = std::make_unique<SliderAtt>(vts, "m03_smooth",    m03Smooth);
    attM03Rate      = std::make_unique<ComboAtt> (vts, "m03_rate",      m03RateBox);
    attM03Crossover = std::make_unique<ComboAtt> (vts, "m03_crossover", m03CrossoverBox);
    attM03ExtSc     = std::make_unique<ButtonAtt>(vts, "m03_ext_sc",    m03ExtScBtn);

    // Inverted Power Pills: ON = bypass parameter 0.0f
    auto bindPower = [this, &vts](const juce::String& id, juce::TextButton& btn,
                                  std::unique_ptr<juce::ParameterAttachment>& att)
    {
        if (auto* param = vts.getParameter(id))
        {
            att = std::make_unique<juce::ParameterAttachment>(
                *param, [this](float) { updatePowerPillVisuals(); });
            btn.onClick = [param]
            {
                const bool currentlyBypassed = param->getValue() >= 0.5f;
                param->setValueNotifyingHost(currentlyBypassed ? 0.0f : 1.0f);
            };
            att->sendInitialUpdate();
        }
    };
    bindPower("m01_bypass", pwrM01, attPwrM01);
    bindPower("m02_bypass", pwrM02, attPwrM02);
    bindPower("m03_bypass", pwrM03, attPwrM03);

    selectTab(1);
}

MergeAudioProcessorEditor::~MergeAudioProcessorEditor()
{
    setLookAndFeel(nullptr);
}

void MergeAudioProcessorEditor::configureKnob(juce::Slider& s, juce::Label& lbl, const juce::String& name,
                                              juce::Colour accent, double defaultVal)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 16);
    s.setColour(juce::Slider::rotarySliderFillColourId, accent);
    s.setDoubleClickReturnValue(true, defaultVal);
    addChildComponent(s);

    lbl.setText(name, juce::dontSendNotification);
    lbl.setJustificationType(juce::Justification::centred);
    lbl.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::bold)));
    lbl.setColour(juce::Label::textColourId, juce::Colour(0xffcbd5e1));
    addChildComponent(lbl);
}

void MergeAudioProcessorEditor::configurePowerPill(juce::TextButton& btn, juce::Colour accent)
{
    btn.setColour(juce::TextButton::buttonOnColourId, accent.withAlpha(0.85f));
    btn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff1e222a));
    btn.setColour(juce::TextButton::textColourOnId, juce::Colour(0xff101114));
    btn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff6b7280));
    addAndMakeVisible(btn);
}

void MergeAudioProcessorEditor::updatePowerPillVisuals()
{
    auto& vts = processor.getApvts();
    const bool m01On = vts.getRawParameterValue("m01_bypass")->load() < 0.5f;
    const bool m02On = vts.getRawParameterValue("m02_bypass")->load() < 0.5f;
    const bool m03On = vts.getRawParameterValue("m03_bypass")->load() < 0.5f;

    pwrM01.setToggleState(m01On, juce::dontSendNotification);
    pwrM01.setButtonText(m01On ? "ON" : "BYP");
    pwrM02.setToggleState(m02On, juce::dontSendNotification);
    pwrM02.setButtonText(m02On ? "ON" : "BYP");
    pwrM03.setToggleState(m03On, juce::dontSendNotification);
    pwrM03.setButtonText(m03On ? "ON" : "BYP");
}

void MergeAudioProcessorEditor::updateContourVisuals(int contourIdx)
{
    const juce::Colour amber(0xffffb300);
    for (int i = 0; i < 4; ++i)
    {
        const bool sel = (i == contourIdx);
        auto& btn = m02ContourBtns[static_cast<size_t>(i)];
        btn.setToggleState(sel, juce::dontSendNotification);
        btn.setColour(juce::TextButton::buttonOnColourId, amber.withAlpha(0.28f));
        btn.setColour(juce::TextButton::textColourOnId, amber.brighter(0.2f));
    }
}

void MergeAudioProcessorEditor::selectTab(int tabIndex)
{
    activeTab = std::clamp(tabIndex, 0, 2);

    const bool s0 = (activeTab == 0);
    const bool s1 = (activeTab == 1);
    const bool s2 = (activeTab == 2);

    const juce::Colour cyan(0xff00e5ff), amber(0xffffb300), magenta(0xffff3b9a);
    auto styleTab = [](juce::TextButton& btn, bool active, juce::Colour accent)
    {
        btn.setToggleState(active, juce::dontSendNotification);
        btn.setColour(juce::TextButton::buttonOnColourId, accent.withAlpha(0.18f));
        btn.setColour(juce::TextButton::textColourOnId, accent.brighter(0.25f));
        btn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff14171c));
        btn.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff8b95a5));
    };
    styleTab(tabM01, s0, cyan);
    styleTab(tabM02, s1, amber);
    styleTab(tabM03, s2, magenta);

    for (auto* c : { static_cast<juce::Component*>(&m01Sens),    static_cast<juce::Component*>(&lblM01Sens),
                     static_cast<juce::Component*>(&m01Mix),     static_cast<juce::Component*>(&lblM01Mix),
                     static_cast<juce::Component*>(&m01Thresh),  static_cast<juce::Component*>(&lblM01Thresh),
                     static_cast<juce::Component*>(&m01DeClick), static_cast<juce::Component*>(&lblM01DeClick),
                     static_cast<juce::Component*>(&m01GridBox), static_cast<juce::Component*>(&m01TrigBox),
                     static_cast<juce::Component*>(&m01PatternBox), static_cast<juce::Component*>(&m01HqBtn) })
        c->setVisible(s0);

    for (auto* c : { static_cast<juce::Component*>(&m02Sens),   static_cast<juce::Component*>(&lblM02Sens),
                     static_cast<juce::Component*>(&m02Mix),    static_cast<juce::Component*>(&lblM02Mix),
                     static_cast<juce::Component*>(&m02Glide),  static_cast<juce::Component*>(&lblM02Glide),
                     static_cast<juce::Component*>(&m02KeyBox), static_cast<juce::Component*>(&m02ScaleBox),
                     static_cast<juce::Component*>(&m02MidiFollowBtn), static_cast<juce::Component*>(&m02PolyBtn) })
        c->setVisible(s1);
    for (auto& b : m02ContourBtns)
        b.setVisible(s1);

    for (auto* c : { static_cast<juce::Component*>(&m03Sens),         static_cast<juce::Component*>(&lblM03Sens),
                     static_cast<juce::Component*>(&m03Mix),          static_cast<juce::Component*>(&lblM03Mix),
                     static_cast<juce::Component*>(&m03SubDuck),      static_cast<juce::Component*>(&lblM03SubDuck),
                     static_cast<juce::Component*>(&m03TopDuck),      static_cast<juce::Component*>(&lblM03TopDuck),
                     static_cast<juce::Component*>(&m03Smooth),       static_cast<juce::Component*>(&lblM03Smooth),
                     static_cast<juce::Component*>(&m03RateBox),      static_cast<juce::Component*>(&m03CrossoverBox),
                     static_cast<juce::Component*>(&m03ExtScBtn) })
        c->setVisible(s2);

    if (s0) scope.setActiveEditModule(1);
    else if (s2) scope.setActiveEditModule(3);

    repaint();
}

void MergeAudioProcessorEditor::rebuildChassisCache()
{
    const int w = std::max(1, getWidth());
    const int h = std::max(1, getHeight());
    chassisCache = juce::Image(juce::Image::RGB, w, h, true);
    juce::Graphics g(chassisCache);

    juce::ColourGradient aluGrad(juce::Colour(0xffd5d1c8), 0.0f, 0.0f,
                                 juce::Colour(0xffb4afa4), 0.0f, static_cast<float>(h), false);
    g.setGradientFill(aluGrad);
    g.fillAll();

    juce::Random rng(42);
    for (int y = 0; y < h; y += 2)
    {
        g.setColour(juce::Colours::white.withAlpha(rng.nextFloat() * 0.045f));
        g.drawHorizontalLine(y, 0.0f, static_cast<float>(w));
    }

    g.setColour(juce::Colour(0xff101114));
    g.fillRoundedRectangle(10.0f, 58.0f, static_cast<float>(w - 20), static_cast<float>(h - 92), 6.0f);

    g.setColour(juce::Colour(0xff1a1d22));
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    g.drawText("MERGE", 18, 8, 120, 26, juce::Justification::left);
    g.setFont(juce::Font(juce::FontOptions(10.0f, juce::Font::plain)));
    g.drawText(juce::String::fromUTF8("3-MODULE HYBRID FX (TIME \xe2\x80\xa2 PITCH \xe2\x80\xa2 PUMP)"), 18, 33, 280, 16, juce::Justification::left);
}

void MergeAudioProcessorEditor::drawStereoLedMeter(juce::Graphics& g,
                                                   juce::Rectangle<float> bounds) const
{
    if (bounds.isEmpty())
        return;

    constexpr int numSegments = 12;
    constexpr float minDb = -60.0f;
    constexpr float maxDb = 0.0f;

    const float normLevel = std::clamp((outputPeakDb - minDb) / (maxDb - minDb), 0.0f, 1.0f);
    const int litSegments = static_cast<int>(std::ceil(normLevel * static_cast<float>(numSegments)));

    // Dark recessed meter housing
    g.setColour(juce::Colour(0xff101114));
    g.fillRoundedRectangle(bounds, 4.0f);
    g.setColour(juce::Colour(0xff2e3440));
    g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);

    const auto inner = bounds.reduced(3.0f, 4.0f);
    const float gap = 2.0f;
    const float segHeight = std::max(2.0f, (inner.getHeight() - gap * (numSegments - 1)) / numSegments);
    const float halfGap = 2.0f;
    const float channelWidth = std::max(4.0f, (inner.getWidth() - halfGap) * 0.5f);

    for (int ch = 0; ch < 2; ++ch)
    {
        const float chX = inner.getX() + static_cast<float>(ch) * (channelWidth + halfGap);

        for (int s = 0; s < numSegments; ++s)
        {
            // Bottom segment is index 0; top segment is numSegments - 1
            const float segY = inner.getBottom() - static_cast<float>(s + 1) * segHeight - static_cast<float>(s) * gap;
            const juce::Rectangle<float> segRect(chX, segY, channelWidth, segHeight);

            juce::Colour activeCol;
            if (s >= 10)
                activeCol = juce::Colour(0xffff3b5c); // Top zone: peak / clipping warning
            else if (s >= 7)
                activeCol = juce::Colour(0xfff5c842); // Upper-mid zone: warm gold/amber
            else
                activeCol = juce::Colour(0xff22c55e); // Lower/nominal zone: clean headroom

            const bool isLit = (s < litSegments);
            g.setColour(isLit ? activeCol : juce::Colour(0xff1b1f26));
            g.fillRoundedRectangle(segRect, 1.5f);
        }
    }
}

void MergeAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (chassisCache.isValid())
        g.drawImageAt(chassisCache, 0, 0);

    // Recessed active workspace deck with module accent top border
    if (!workspaceDeckBounds.isEmpty())
    {
        const auto deckF = workspaceDeckBounds.toFloat();
        const juce::Colour accent = (activeTab == 0) ? juce::Colour(0xff00e5ff)
                                  : (activeTab == 1) ? juce::Colour(0xffffb300)
                                                     : juce::Colour(0xffff3b9a);
        g.setColour(juce::Colour(0xff14171d));
        g.fillRoundedRectangle(deckF, 5.0f);
        g.setColour(juce::Colour(0xff262c36));
        g.drawRoundedRectangle(deckF.reduced(0.5f), 5.0f, 1.0f);

        g.setColour(accent.withAlpha(0.70f));
        g.fillRoundedRectangle(deckF.getX() + 1.0f, deckF.getY(), deckF.getWidth() - 2.0f, 2.0f, 1.0f);
    }

    drawStereoLedMeter(g, ledMeterBounds.toFloat());

    // Subtle dB scale markings beside LED meter
    if (!ledMeterBounds.isEmpty())
    {
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 8.5f, juce::Font::plain)));
        g.setColour(juce::Colour(0xff6b7280));
        constexpr std::array<const char*, 5> kMeterTicks { "0", "-6", "-12", "-24", "-48" };
        const float topY = static_cast<float>(ledMeterBounds.getY()) + 4.0f;
        const float spanH = static_cast<float>(ledMeterBounds.getHeight()) - 14.0f;
        for (int i = 0; i < 5; ++i)
        {
            const float ty = topY + spanH * (static_cast<float>(i) / 4.0f);
            g.drawText(kMeterTicks[static_cast<size_t>(i)],
                       ledMeterBounds.getX() - 22, static_cast<int>(ty) - 5, 20, 10,
                       juce::Justification::right, false);
        }
    }

    const int fy = getHeight() - 26;
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.0f, juce::Font::bold)));

    g.setColour(midiActiveLed ? juce::Colour(0xff22c55e) : juce::Colour(0xff4b5563));
    g.fillEllipse(18.0f, static_cast<float>(fy + 4), 8.0f, 8.0f);
    g.setColour(juce::Colour(0xff1a1d22));
    g.drawText("MIDI IN", 30, fy, 70, 16, juce::Justification::left);

    g.setColour(extScActiveLed ? juce::Colour(0xff00e5ff) : juce::Colour(0xff4b5563));
    g.fillEllipse(106.0f, static_cast<float>(fy + 4), 8.0f, 8.0f);
    g.setColour(juce::Colour(0xff1a1d22));
    g.drawText("EXT SC", 118, fy, 70, 16, juce::Justification::left);

    g.drawText("PDC: 24 ms", 200, fy, 110, 16, juce::Justification::left);
    g.drawText(juce::String::formatted("OUT: %.1f dB", outputPeakDb),
               getWidth() - 280, fy, 120, 16, juce::Justification::right);
}

void MergeAudioProcessorEditor::resized()
{
    rebuildChassisCache();

    const int w = getWidth();
    const int h = getHeight();

    // Header Bar (responsive so it never overlaps the MERGE title at 880 px width)
    const int chainW = std::min(320, std::max(246, w - 650));
    const int chainX = w - chainW - 14;
    const int abX    = chainX - 52;
    const int redoX  = abX - 52;
    const int undoX  = redoX - 52;
    const int presetX = std::max(270, undoX - 208);
    const int presetW = std::max(140, undoX - presetX - 8);

    presetBox.setBounds(presetX, 14, presetW, 26);
    undoBtn.setBounds(undoX, 14, 48, 26);
    redoBtn.setBounds(redoX, 14, 48, 26);
    abBtn.setBounds(abX, 14, 46, 26);
    chainBar.setBounds(chainX, 12, chainW, 30);

    // Right Master Strip (164 px wide: Knobs + 12-Seg Stereo LED Meter)
    const int masterX = w - 172;
    const int knobW = 86;
    const int knobH = 82;

    lblTrim.setBounds(masterX + 6, 66, knobW, 14);
    inputTrimKnob.setBounds(masterX + 6, 80, knobW, knobH);

    lblMasterMix.setBounds(masterX + 6, 170, knobW, 14);
    masterMixKnob.setBounds(masterX + 6, 184, knobW, knobH);

    lblCeiling.setBounds(masterX + 6, 274, knobW, 14);
    ceilingKnob.setBounds(masterX + 6, 288, knobW, knobH);

    limiterBtn.setBounds(masterX + 6, 384, knobW, 28);
    ledMeterBounds = juce::Rectangle<int>(masterX + 114, 72, 38, h - 120);

    // Top Deck: Interactive Oscilloscope
    const int deckW = masterX - 28;
    const int scopeH = static_cast<int>((h - 114) * 0.54f);
    scope.setBounds(20, 68, deckW, scopeH);

    // Lower Deck: Contextual Tabs + Power Pills
    const int tabY = 68 + scopeH + 10;
    const int tabW = deckW / 3;
    const int pwrW = 40;

    tabM01.setBounds(20, tabY, tabW - pwrW - 8, 28);
    pwrM01.setBounds(20 + tabW - pwrW - 6, tabY, pwrW, 28);

    tabM02.setBounds(20 + tabW, tabY, tabW - pwrW - 8, 28);
    pwrM02.setBounds(20 + tabW * 2 - pwrW - 6, tabY, pwrW, 28);

    tabM03.setBounds(20 + tabW * 2, tabY, tabW - pwrW - 4, 28);
    pwrM03.setBounds(20 + tabW * 3 - pwrW - 2, tabY, pwrW, 28);

    const int ctrlY = tabY + 38;
    const int lblY  = ctrlY + 6;
    const int kY    = ctrlY + 20;
    workspaceDeckBounds = juce::Rectangle<int>(20, tabY + 34, deckW, std::max(108, h - tabY - 74));

    // M01 Layout
    lblM01Sens.setBounds(28, lblY, 86, 14);    m01Sens.setBounds(28, kY, 86, 86);
    lblM01Mix.setBounds(124, lblY, 86, 14);    m01Mix.setBounds(124, kY, 86, 86);
    lblM01Thresh.setBounds(220, lblY, 86, 14); m01Thresh.setBounds(220, kY, 86, 86);
    lblM01DeClick.setBounds(316, lblY, 86, 14);m01DeClick.setBounds(316, kY, 86, 86);

    m01GridBox.setBounds(424, ctrlY + 6, 128, 26);
    m01TrigBox.setBounds(562, ctrlY + 6, 138, 26);
    m01PatternBox.setBounds(424, ctrlY + 46, 168, 26);
    m01HqBtn.setBounds(602, ctrlY + 46, 98, 26);

    // M02 Layout
    lblM02Sens.setBounds(28, lblY, 86, 14);  m02Sens.setBounds(28, kY, 86, 86);
    lblM02Mix.setBounds(124, lblY, 86, 14);  m02Mix.setBounds(124, kY, 86, 86);
    lblM02Glide.setBounds(220, lblY, 86, 14);m02Glide.setBounds(220, kY, 86, 86);

    m02KeyBox.setBounds(328, ctrlY + 6, 76, 26);
    m02ScaleBox.setBounds(412, ctrlY + 6, 114, 26);
    m02MidiFollowBtn.setBounds(328, ctrlY + 46, 110, 26);
    m02PolyBtn.setBounds(442, ctrlY + 46, 108, 26);

    m02ContourBtns[0].setBounds(564, ctrlY + 6, 112, 30);
    m02ContourBtns[1].setBounds(684, ctrlY + 6, 112, 30);
    m02ContourBtns[2].setBounds(564, ctrlY + 44, 112, 30);
    m02ContourBtns[3].setBounds(684, ctrlY + 44, 112, 30);

    // M03 Layout
    lblM03Sens.setBounds(28, lblY, 84, 14);    m03Sens.setBounds(28, kY, 84, 86);
    lblM03Mix.setBounds(120, lblY, 84, 14);    m03Mix.setBounds(120, kY, 84, 86);
    lblM03SubDuck.setBounds(212, lblY, 84, 14);m03SubDuck.setBounds(212, kY, 84, 86);
    lblM03TopDuck.setBounds(304, lblY, 84, 14);m03TopDuck.setBounds(304, kY, 84, 86);
    lblM03Smooth.setBounds(396, lblY, 84, 14); m03Smooth.setBounds(396, kY, 84, 86);

    m03RateBox.setBounds(498, ctrlY + 6, 144, 26);
    m03CrossoverBox.setBounds(498, ctrlY + 46, 144, 26);
    m03ExtScBtn.setBounds(654, ctrlY + 26, 90, 28);

    // Footer UI Scale selector
    uiScaleBox.setBounds(w - 152, h - 29, 138, 22);
}
