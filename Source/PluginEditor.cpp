scope.onTelemetryUpdate = [this](const merge::dsp::ScopeTelemetryFrame& f)
{
    midiActiveLed = f.midiInActive;
    extScActiveLed = f.extScActive;

    constexpr float kDecayDbPerFrame = 1.6f; // ~96 dB/s smooth fall at 60 Hz
    if (f.outputPeakDb >= outputPeakDb)
        outputPeakDb = f.outputPeakDb;
    else
        outputPeakDb = std::max(-60.0f, outputPeakDb - kDecayDbPerFrame);

    repaint(0, getHeight() - 32, getWidth(), 32);
    repaint(ledMeterBounds);
};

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
figurePowerPill(juce::TextButton& btn, juce::Colour accent)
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
    g.setFont(juce::Font(juce::FontOptions(10.5f, juce::Font::plain)));
    g.drawText("3-MODULE HYBRID FX PROCESSOR (TIME • PITCH • PUMP)", 18, 32, 340, 16, juce::Justification::left);
}

void MergeAudioProcessorEditor::drawStereoLedMeter(juce::Graphics& g, juce::Rectangle<float> bounds) const
{
    g.setColour(juce::Colour(0xff14161a));
    g.fillRoundedRectangle(bounds, 4.0f);

    constexpr int kSegs = 12;
    const float pad = 4.0f;
    const float colW = (bounds.getWidth() - pad * 3.0f) * 0.5f;
    const float segH = (bounds.getHeight() - pad * 2.0f - static_cast<float>(kSegs - 1) * 2.0f) / static_cast<float>(kSegs);

    const float norm = std::clamp((outputPeakDb + 40.0f) / 40.0f, 0.0f, 1.0f);
    const int litSegs = static_cast<int>(std::round(norm * static_cast<float>(kSegs)));

    for (int i = 0; i < kSegs; ++i)
    {
        const int segFromBottom = kSegs - 1 - i;
        const bool isLit = (segFromBottom < litSegs);

        juce::Colour segCol(0xff22c55e); // Green
        if (segFromBottom >= 10)      segCol = juce::Colour(0xffef4444); // Red (0 to -3 dB)
        else if (segFromBottom >= 7)  segCol = juce::Colour(0xffffb300); // Amber

        g.setColour(isLit ? segCol : segCol.withAlpha(0.14f));
        const float y = bounds.getY() + pad + static_cast<float>(i) * (segH + 2.0f);
        g.fillRoundedRectangle(bounds.getX() + pad, y, colW, segH, 1.5f);
        g.fillRoundedRectangle(bounds.getX() + pad * 2.0f + colW, y, colW, segH, 1.5f);
    }
}

void MergeAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (chassisCache.isValid())
        g.drawImageAt(chassisCache, 0, 0);

    drawStereoLedMeter(g, ledMeterBounds.toFloat());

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

    // Header Bar
    presetBox.setBounds(w - 740, 14, 210, 26);
    undoBtn.setBounds(w - 520, 14, 50, 26);
    redoBtn.setBounds(w - 466, 14, 50, 26);
    abBtn.setBounds(w - 412, 14, 48, 26);
    chainBar.setBounds(w - 356, 12, 338, 30);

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
    ledMeterBounds = juce::Rectangle<int>(masterX + 104, 72, 46, h - 120);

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
    const int lblY  = ctrlY;
    const int kY    = ctrlY + 14;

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
