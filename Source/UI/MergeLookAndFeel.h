#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class MergeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MergeLookAndFeel()
    {
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff181a1f));
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff353942));
        setColour(juce::ComboBox::textColourId, juce::Colour(0xffe6e8ec));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(4.0f);
        const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

        const auto accent = slider.findColour(juce::Slider::rotarySliderFillColourId);

        juce::Path bgArc, valArc;
        bgArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f,
                            0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff23262d));
        g.strokePath(bgArc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        valArc.addCentredArc(centre.x, centre.y, radius - 2.0f, radius - 2.0f,
                             0.0f, rotaryStartAngle, angle, true);
        g.setColour(accent);
        g.strokePath(valArc, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        const float capR = radius * 0.74f;
        juce::ColourGradient capGrad(juce::Colour(0xff4a4f5a), centre.x - capR * 0.5f, centre.y - capR * 0.6f,
                                     juce::Colour(0xff181a1f), centre.x + capR * 0.6f, centre.y + capR * 0.7f, false);
        g.setGradientFill(capGrad);
        g.fillEllipse(centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f);

        g.setColour(juce::Colour(0xff6b7280).withAlpha(0.55f));
        g.drawEllipse(centre.x - capR, centre.y - capR, capR * 2.0f, capR * 2.0f, 1.2f);

        juce::Path pointer;
        pointer.addRoundedRectangle(-1.6f, -capR + 3.0f, 3.2f, capR * 0.42f, 1.2f);
        pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
        g.setColour(accent.brighter(0.25f));
        g.fillPath(pointer);
    }
};
