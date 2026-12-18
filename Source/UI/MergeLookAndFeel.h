#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>

class MergeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MergeLookAndFeel()
    {
        setColour(juce::ResizableWindow::backgroundColourId, juce::Colour(0xff101114));
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff181b20));
        setColour(juce::ComboBox::textColourId, juce::Colour(0xffe5e7eb));
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff2e3440));
        setColour(juce::ComboBox::arrowColourId, juce::Colour(0xffd4af37));
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff16191f));
        setColour(juce::PopupMenu::textColourId, juce::Colour(0xffe5e7eb));
        setColour(juce::PopupMenu::highlightedBackgroundColourId, juce::Colour(0xff262b34));
        setColour(juce::PopupMenu::highlightedTextColourId, juce::Colour(0xfff5c842));
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff181b20));
        setColour(juce::TextButton::textColourOffId, juce::Colour(0xffcbd5e1));
        setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff262b34));
        setColour(juce::TextButton::textColourOnId, juce::Colour(0xfff5c842));
        setColour(juce::ToggleButton::textColourId, juce::Colour(0xffcbd5e1));
        setColour(juce::ToggleButton::tickColourId, juce::Colour(0xfff5c842));
        setColour(juce::ToggleButton::tickDisabledColourId, juce::Colour(0xff4b5563));
        setColour(juce::Slider::textBoxTextColourId, juce::Colour(0xffe5e7eb));
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xff14171c));
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colour(0xff262b34));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, const float rotaryStartAngle,
                          const float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height)).reduced(4.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.44f;
        if (radius <= 2.0f)
            return;

        const auto centre = bounds.getCentre();
        const float toAngle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
        const float arcThickness = std::max(2.2f, radius * 0.13f);
        const float arcRadius = radius - arcThickness * 0.5f;

        const juce::Colour accent = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const bool isEnabled = slider.isEnabled();

        juce::Path bgArc;
        bgArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff252a34).withAlpha(isEnabled ? 1.0f : 0.45f));
        g.strokePath(bgArc, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));

        if (sliderPosProportional > 0.001f)
        {
            juce::Path valArc;
            valArc.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                                 rotaryStartAngle, toAngle, true);
            g.setColour(accent.withAlpha(isEnabled ? 0.95f : 0.35f));
            g.strokePath(valArc, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        }

        const float capRadius = std::max(2.0f, radius - arcThickness - 2.2f);
        // Subtle drop shadow under machined cap
        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(centre.x - capRadius, centre.y - capRadius + 1.5f, capRadius * 2.0f, capRadius * 2.0f);

        // Machined metallic aluminum cap gradient
        juce::ColourGradient capGrad(juce::Colour(0xffd2d6dc), centre.x - capRadius * 0.4f, centre.y - capRadius,
                                     juce::Colour(0xff525864), centre.x + capRadius * 0.4f, centre.y + capRadius, false);
        capGrad.addColour(0.48, juce::Colour(0xff9aa2ae));
        g.setGradientFill(capGrad);
        g.fillEllipse(centre.x - capRadius, centre.y - capRadius, capRadius * 2.0f, capRadius * 2.0f);

        // Inner turned face & bevel highlight ring
        const float innerCap = capRadius * 0.84f;
        juce::ColourGradient innerGrad(juce::Colour(0xff2c313b), centre.x, centre.y - innerCap,
                                       juce::Colour(0xff181b21), centre.x, centre.y + innerCap, false);
        g.setGradientFill(innerGrad);
        g.fillEllipse(centre.x - innerCap, centre.y - innerCap, innerCap * 2.0f, innerCap * 2.0f);

        g.setColour(juce::Colours::white.withAlpha(isEnabled ? 0.28f : 0.10f));
        g.drawEllipse(centre.x - capRadius, centre.y - capRadius, capRadius * 2.0f, capRadius * 2.0f, 1.0f);

        // Indicator notch
        const float innerTick = innerCap * 0.25f;
        const float outerTick = innerCap * 0.90f;
        const float sinA = std::sin(toAngle);
        const float cosA = std::cos(toAngle);
        g.setColour(isEnabled ? accent.brighter(0.30f) : juce::Colour(0xff6b7280));
        g.drawLine(centre.x + innerTick * sinA, centre.y - innerTick * cosA,
                   centre.x + outerTick * sinA, centre.y - outerTick * cosA, 2.2f);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                            const juce::Colour& backgroundColour,
                            bool shouldDrawButtonAsHighlighted,
                            bool shouldDrawButtonAsDown) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool isOn = button.getToggleState();

        juce::Colour base = isOn ? button.findColour(juce::TextButton::buttonOnColourId)
                                 : backgroundColour;
        if (shouldDrawButtonAsDown)
            base = base.brighter(0.14f);
        else if (shouldDrawButtonAsHighlighted)
            base = base.brighter(0.07f);

        g.setColour(base);
        g.fillRoundedRectangle(bounds, 4.0f);

        const juce::Colour borderCol = isOn
            ? button.findColour(juce::TextButton::textColourOnId).withAlpha(0.65f)
            : juce::Colour(0xff2e3440).withAlpha(shouldDrawButtonAsHighlighted ? 0.9f : 0.65f);
        g.setColour(borderCol);
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted,
                          bool shouldDrawButtonAsDown) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        const bool isOn = button.getToggleState();
        const juce::Colour tickCol = button.findColour(juce::ToggleButton::tickColourId);

        juce::Colour fill = isOn ? tickCol.withAlpha(0.18f) : juce::Colour(0xff181b20);
        if (shouldDrawButtonAsDown)
            fill = fill.brighter(0.12f);
        else if (shouldDrawButtonAsHighlighted)
            fill = fill.brighter(0.06f);

        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 4.0f);

        g.setColour(isOn ? tickCol.withAlpha(0.75f) : juce::Colour(0xff2e3440));
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        g.setColour(isOn ? tickCol.brighter(0.2f) : juce::Colour(0xff9ca3af));
        g.setFont(juce::Font(juce::FontOptions(10.5f, isOn ? juce::Font::bold : juce::Font::plain)));
        g.drawText(button.getButtonText(), bounds.reduced(4.0f, 0.0f), juce::Justification::centred, true);
    }

    void drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown,
                      int, int, int, int, juce::ComboBox& box) override
    {
        const auto bounds = juce::Rectangle<float>(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)).reduced(0.5f);
        juce::Colour bg = box.findColour(juce::ComboBox::backgroundColourId);
        if (isButtonDown)
            bg = bg.brighter(0.08f);

        g.setColour(bg);
        g.fillRoundedRectangle(bounds, 4.0f);

        g.setColour(box.findColour(juce::ComboBox::outlineColourId));
        g.drawRoundedRectangle(bounds, 4.0f, 1.0f);

        const float arrowX = bounds.getRight() - 14.0f;
        const float arrowY = bounds.getCentreY();
        juce::Path arrow;
        arrow.addTriangle(arrowX - 3.5f, arrowY - 1.8f,
                          arrowX + 3.5f, arrowY - 1.8f,
                          arrowX,        arrowY + 2.2f);
        g.setColour(box.findColour(juce::ComboBox::arrowColourId));
        g.fillPath(arrow);
    }
};
