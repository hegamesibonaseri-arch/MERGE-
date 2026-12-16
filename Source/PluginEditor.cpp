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

    // Interactive Scope + Footer Telemetry Hook
    addAndMakeVisible(scope);
    scope.onTelemetryUpdate = [this](const merge::dsp::ScopeTelemetryFrame& f)
    {
        midiActiveLed = f.midiInActive;
        extScActiveLed = f.extScActive;
        outputPeakDb = f.outputPeakDb;
        repaint(0, getHeight() - 30, getWidth(), 30);
    };

    // Contextual Tabs
    for (auto* b : { &tabM01, &tabM02, &tabM03 })
        addAndMakeVisible(b);
    tabM01.onClick = [this] { selectTab(0); };
    tabM02.onClick = [this] { selectTab(1); };
    tabM03.onClick = [this] { selectTab(2); };

    // Knobs (Double-click resets to default)
    const juce::Colour cyan(0xff00e5ff), amber(0xffffb300), magenta(0xffff3b9a), gold(0xffd4af37);
    configureKnob(m01Sens, cyan, 0.5);
    configureKnob(m01Mix,  cyan, 1.0);
    configureKnob(m02Sens, amber, 0.6);
    configureKnob(m02Mix,  amber, 0.5);
    addAndMakeVisible(m02PolyBtn);

    configureKnob(m03Sens,    magenta, 0.8);
    configureKnob(m03Mix,     magenta, 1.0);
    configureKnob(m03SubDuck, magenta, 0.25);
    configureKnob(m03TopDuck, magenta, 1.0);

    configureKnob(inputTrimKnob, gold, 0.0);
    configureKnob(masterMixKnob, cyan, 1.0);
    configureKnob(ceilingKnob,   amber, -0.3);
    addAndMakeVisible(limiterBtn);

    auto& vts = processor.getApvts();
    attTrim      = std::make_unique<SliderAtt>(vts, "input_trim",   inputTrimKnob);
    attMasterMix = std::make_unique<SliderAtt>(vts, "master_mix",   masterMixKnob);
    attCeiling   = std::make_unique<SliderAtt>(vts, "ceiling",      ceilingKnob);
    attLim       = std::make_unique<ButtonAtt>(vts, "limiter_on",   limiterBtn);

    attM01Sens   = std::make_unique<SliderAtt>(vts, "m01_sens",     m01Sens);
    attM01Mix    = std::make_unique<SliderAtt>(vts, "m01_mix",      m01Mix);
    attM02Sens   = std::make_unique<SliderAtt>(vts, "m02_sens",     m02Sens);
    attM02Mix    = std::make_unique<SliderAtt>(vts, "m02_mix",      m02Mix);
    attM02Poly   = std::make_unique<ButtonAtt>(vts, "m02_poly",     m02PolyBtn);

    attM03Sens   = std::make_unique<SliderAtt>(vts, "m03_sens",     m03Sens);
    attM03Mix    = std::make_unique<SliderAtt>(vts, "m03_mix",      m03Mix);
    attM03Sub    = std::make_unique<SliderAtt>(vts, "m03_sub_duck", m03SubDuck);
    attM03Top    = std::make_unique<SliderAtt>(vts, "m03_top_duck", m03TopDuck);

    selectTab(1);
}

MergeAudioProcessorEditor::~MergeAudioProcessorEditor()
{
    setLookAndFeel(nullptr);
}

void MergeAudioProcessorEditor::configureKnob(juce::Slider& s, juce::Colour accent, double defaultVal)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 18);
    s.setColour(juce::Slider::rotarySliderFillColourId, accent);
    s.setDoubleClickReturnValue(true, defaultVal);
    addChildComponent(s);
}

void MergeAudioProcessorEditor::selectTab(int tabIndex)
{
    activeTab = std::clamp(tabIndex, 0, 2);

    m01Sens.setVisible(activeTab == 0);
    m01Mix.setVisible(activeTab == 0);

    m02Sens.setVisible(activeTab == 1);
    m02Mix.setVisible(activeTab == 1);
    m02PolyBtn.setVisible(activeTab == 1);

    m03Sens.setVisible(activeTab == 2);
    m03Mix.setVisible(activeTab == 2);
    m03SubDuck.setVisible(activeTab == 2);
    m03TopDuck.setVisible(activeTab == 2);

    if (activeTab == 0) scope.setActiveEditModule(1);
    else if (activeTab == 2) scope.setActiveEditModule(3);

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
    g.fillRoundedRectangle(10.0f, 58.0f, static_cast<float>(w - 20), static_cast<float>(h - 90), 6.0f);

    g.setColour(juce::Colour(0xff1a1d22));
    g.setFont(juce::Font(juce::FontOptions(22.0f, juce::Font::bold)));
    g.drawText("MERGE", 18, 8, 120, 26, juce::Justification::left);
    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::plain)));
    g.drawText("3-MODULE HYBRID FX PROCESSOR (TIME • PITCH • PUMP)", 18, 32, 340, 16, juce::Justification::left);
}

void MergeAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (chassisCache.isValid())
        g.drawImageAt(chassisCache, 0, 0);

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
               getWidth() - 140, fy, 122, 16, juce::Justification::right);
}

void MergeAudioProcessorEditor::resized()
{
    rebuildChassisCache();

    const int w = getWidth();
    const int h = getHeight();

    // Header Bar
    presetBox.setBounds(w - 740, 14, 210, 26);
    undoBtn.setBounds(w - 520, 14, 50, 26);
    redoBtn.setBounds(w - 466, 14, 50, 26);
    abBtn.setBounds(w - 412, 14, 48, 26);
    chainBar.setBounds(w - 356, 12, 338, 30);

    // Right Master Strip
    const int masterX = w - 146;
    inputTrimKnob.setBounds(masterX + 20, 74, 96, 96);
    masterMixKnob.setBounds(masterX + 20, 184, 96, 96);
    ceilingKnob.setBounds(masterX + 20, 294, 96, 96);
    limiterBtn.setBounds(masterX + 22, 404, 92, 28);

    // Top Deck: Interactive Oscilloscope
    const int deckW = masterX - 28;
    const int scopeH = static_cast<int>((h - 110) * 0.56f);
    scope.setBounds(20, 68, deckW, scopeH);

    // Lower Deck: Contextual Tabs + Controls
    const int tabY = 68 + scopeH + 10;
    const int tabW = deckW / 3;
    tabM01.setBounds(20, tabY, tabW - 4, 28);
    tabM02.setBounds(20 + tabW, tabY, tabW - 4, 28);
    tabM03.setBounds(20 + tabW * 2, tabY, tabW, 28);

    const int ctrlY = tabY + 38;
    m01Sens.setBounds(40, ctrlY, 96, 96);
    m01Mix.setBounds(156, ctrlY, 96, 96);

    m02Sens.setBounds(40, ctrlY, 96, 96);
    m02Mix.setBounds(156, ctrlY, 96, 96);
    m02PolyBtn.setBounds(280, ctrlY + 30, 120, 32);

    m03Sens.setBounds(40, ctrlY, 96, 96);
    m03Mix.setBounds(150, ctrlY, 96, 96);
    m03SubDuck.setBounds(260, ctrlY, 96, 96);
    m03TopDuck.setBounds(370, ctrlY, 96, 96);
}
