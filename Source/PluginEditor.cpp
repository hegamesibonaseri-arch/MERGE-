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
