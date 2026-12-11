#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "../DSP/Parameters.h"
#include <array>
#include <cmath>
#include <functional>

namespace MergeColors
{
    inline const juce::Colour chassisDark      { 0xff191b1f };
    inline const juce::Colour workspaceBg      { 0xff22252b };
    inline const juce::Colour panelCharcoal    { 0xff25282e };
    inline const juce::Colour aluminumLight    { 0xffdcd8ce };
    inline const juce::Colour aluminumDark     { 0xffb8b3a6 };
    inline const juce::Colour scopeGlassBg     { 0xff0d1117 };
    inline const juce::Colour textLight        { 0xffe6edf3 };
    inline const juce::Colour textMuted        { 0xff8b949e };

    inline const juce::Colour cyanM01          { 0xff38bdf8 };
    inline const juce::Colour amberM02         { 0xffffb830 };
    inline const juce::Colour magentaM03       { 0xfff43f5e };
    inline const juce::Colour ledGreen         { 0xff2ee59d };

    inline juce::Colour getChordColour(int rootIndex) noexcept
    {
        static constexpr uint32_t palette[12] = {
            0xffffb830, 0xfffb7185, 0xff34d399, 0xff2ee59d,
            0xff60a5fa, 0xffffb830, 0xffc084fc, 0xffff5e3a,
            0xffa78bfa, 0xfffacc15, 0xffff5e3a, 0xfff97316
        };
        return juce::Colour(palette[juce::jlimit(0, 11, rootIndex)]);
    }
}

class MergeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MergeLookAndFeel()
    {
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff14171c));
        setColour(juce::ComboBox::textColourId, MergeColors::textLight);
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff3a3f4b));
        setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff181b20));
        setColour(juce::PopupMenu::textColourId, MergeColors::textLight);
        setColour(juce::PopupMenu::highlightedBackgroundColourId, MergeColors::cyanM01.withAlpha(0.25f));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                          juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(6.0f);
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
        const auto accentColour = slider.findColour(juce::Slider::rotarySliderFillColourId);
        const bool isPrimaryHero = (radius >= 44.0f);

        // Radial tick marks
        const int numTicks = isPrimaryHero ? 21 : 13;
        for (int t = 0; t < numTicks; ++t)
        {
            const float norm = static_cast<float>(t) / static_cast<float>(numTicks - 1);
            const float tickAngle = rotaryStartAngle + norm * (rotaryEndAngle - rotaryStartAngle);
            const bool isLit = (norm <= sliderPos + 0.001f);
            const float innerR = radius + 1.5f;
            const float outerR = radius + ((t % 5 == 0) ? 5.5f : 3.2f);

            const float sinA = std::sin(tickAngle);
            const float cosA = -std::cos(tickAngle);
            g.setColour(isLit ? accentColour.withAlpha(0.92f) : juce::Colour(0xff4a5160));
            g.drawLine(centre.x + sinA * innerR, centre.y + cosA * innerR,
                       centre.x + sinA * outerR, centre.y + cosA * outerR,
                       (t % 5 == 0) ? 1.5f : 1.0f);
        }

        // Recessed track trough
        const float trackRadius = radius - 3.0f;
        juce::Path backgroundArc;
        backgroundArc.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                    0.0f, rotaryStartAngle, rotaryEndAngle, true);
        g.setColour(juce::Colour(0xff0b0d11));
        g.strokePath(backgroundArc, juce::PathStrokeType(isPrimaryHero ? 4.4f : 3.4f,
                                                         juce::PathStrokeType::curved,
                                                         juce::PathStrokeType::rounded));

        // Dual-layer neon value arc
        if (sliderPos > 0.001f)
        {
            juce::Path valueArc;
            valueArc.addCentredArc(centre.x, centre.y, trackRadius, trackRadius,
                                   0.0f, rotaryStartAngle, angle, true);
            g.setColour(accentColour.withAlpha(0.20f));
            g.strokePath(valueArc, juce::PathStrokeType(isPrimaryHero ? 10.0f : 7.0f,
                                                        juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
            g.setColour(accentColour.withAlpha(0.45f));
            g.strokePath(valueArc, juce::PathStrokeType(isPrimaryHero ? 6.0f : 4.2f,
                                                        juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
            g.setColour(accentColour.brighter(0.15f));
            g.strokePath(valueArc, juce::PathStrokeType(isPrimaryHero ? 3.2f : 2.4f,
                                                        juce::PathStrokeType::curved,
                                                        juce::PathStrokeType::rounded));
        }

        // 3D machined knob skirt + cast shadow
        const float skirtRadius = radius * 0.78f;
        const auto skirtBounds = juce::Rectangle<float>(skirtRadius * 2.0f, skirtRadius * 2.0f).withCentre(centre);

        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(skirtBounds.translated(1.5f, 4.5f).expanded(1.0f));
        g.setColour(juce::Colours::black.withAlpha(0.32f));
        g.fillEllipse(skirtBounds.translated(2.5f, 6.5f).expanded(2.5f));

        juce::ColourGradient skirtGrad(juce::Colour(0xff4a4f59), centre.x - skirtRadius * 0.6f, centre.y - skirtRadius * 0.7f,
                                       juce::Colour(0xff14171c), centre.x + skirtRadius * 0.7f, centre.y + skirtRadius * 0.7f, false);
        g.setGradientFill(skirtGrad);
        g.fillEllipse(skirtBounds);

        // Brushed aluminum bevelled top cap
        const float capRadius = radius * 0.68f;
        const auto capBounds = juce::Rectangle<float>(capRadius * 2.0f, capRadius * 2.0f).withCentre(centre);

        juce::ColourGradient metalGrad(juce::Colour(0xfff4f2ec), centre.x - capRadius * 0.65f, centre.y - capRadius * 0.65f,
                                       juce::Colour(0xff6b6860), centre.x + capRadius * 0.75f, centre.y + capRadius * 0.75f, false);
        metalGrad.addColour(0.45, juce::Colour(0xffd7d3c8));
        metalGrad.addColour(0.72, juce::Colour(0xff9a968b));
        g.setGradientFill(metalGrad);
        g.fillEllipse(capBounds);

        // Subtle lathe-turned concentric rings on top face
        g.setColour(juce::Colours::white.withAlpha(0.14f));
        g.drawEllipse(capBounds.reduced(capRadius * 0.22f), 0.75f);
        g.setColour(juce::Colours::black.withAlpha(0.12f));
        g.drawEllipse(capBounds.reduced(capRadius * 0.45f), 0.75f);

        // Top chamfer highlight rim
        juce::ColourGradient rimGrad(juce::Colours::white.withAlpha(0.78f), centre.x - capRadius * 0.7f, centre.y - capRadius * 0.7f,
                                     juce::Colours::black.withAlpha(0.35f), centre.x + capRadius * 0.7f, centre.y + capRadius * 0.7f, false);
        g.setGradientFill(rimGrad);
        g.drawEllipse(capBounds.reduced(0.6f), 1.25f);

        // Recessed machined indicator notch
        juce::Path pointer;
        const float pointerLen = capRadius * 0.62f;
        pointer.addRoundedRectangle(-1.6f, -capRadius + 2.5f, 3.2f, pointerLen, 1.4f);
        pointer.applyTransform(juce::AffineTransform::rotation(angle).translated(centre.x, centre.y));
        g.setColour(juce::Colour(0xff14161a));
        g.fillPath(pointer);
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.strokePath(pointer, juce::PathStrokeType(0.6f));
    }

    void drawToggleButton(juce::Graphics& g, juce::ToggleButton& button,
                          bool shouldDrawButtonAsHighlighted, bool /*shouldDrawButtonAsDown*/) override
    {
        const auto bounds = button.getLocalBounds().toFloat().reduced(1.0f);
        const bool isOn = button.getToggleState();
        const auto accent = button.findColour(juce::ToggleButton::tickColourId);

        g.setColour(isOn ? accent.withAlpha(0.22f) : juce::Colour(0xff14171c));
        g.fillRoundedRectangle(bounds, 4.0f);

        g.setColour(isOn ? accent : (shouldDrawButtonAsHighlighted ? juce::Colour(0xff525866) : juce::Colour(0xff333842)));
        g.drawRoundedRectangle(bounds, 4.0f, isOn ? 1.4f : 1.0f);

        g.setColour(isOn ? MergeColors::textLight : MergeColors::textMuted);
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, 1);
    }
};

class MergeRotarySlider : public juce::Slider
{
public:
    MergeRotarySlider(juce::Colour accentColour, std::function<juce::String(double)> formatter = nullptr)
        : accent(accentColour), customFormatter(std::move(formatter))
    {
        setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        setColour(juce::Slider::rotarySliderFillColourId, accent);
        setVelocityBasedMode(false);
        setMouseDragSensitivity(145);
    }

    void setAudioActivityLevel(float level01) noexcept
    {
        if (std::abs(activityLevel - level01) > 0.01f)
        {
            activityLevel = juce::jlimit(0.0f, 1.0f, level01);
            repaint();
        }
    }

    void paintOverChildren(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();

        if (activityLevel > 0.02f)
        {
            const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f - 2.0f;
            const auto centre = bounds.getCentre();
            g.setColour(accent.withAlpha(activityLevel * 0.35f));
            g.drawEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 2.5f);
        }

        if (isMouseOverOrDragging())
        {
            const auto pill = getLocalBounds().removeFromBottom(19).reduced(4, 0).toFloat();
            g.setColour(juce::Colour(0xff0d1117).withAlpha(0.94f));
            g.fillRoundedRectangle(pill, 4.0f);
            g.setColour(accent.withAlpha(0.85f));
            g.drawRoundedRectangle(pill, 4.0f, 1.0f);

            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            const juce::String text = customFormatter
                ? customFormatter(getValue())
                : juce::String(juce::roundToInt(getValue() * 100.0)) + "%";
            g.drawFittedText(text, pill.toNearestInt().reduced(4, 0), juce::Justification::centred, 1);
        }
    }

private:
    juce::Colour accent;
    std::function<juce::String(double)> customFormatter;
    float activityLevel = 0.0f;
};

class MergePowerToggle : public juce::Component
{
public:
    MergePowerToggle(juce::AudioProcessorValueTreeState& apvts, const juce::String& bypassParamId, juce::Colour accentCol)
        : accent(accentCol)
    {
        param = apvts.getParameter(bypassParamId);
        jassert(param != nullptr);
        if (param != nullptr)
            attachment = std::make_unique<juce::ParameterAttachment>(*param, [this](float) { repaint(); }, apvts.undoManager);

        setRepaintsOnMouseActivity(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    bool isModuleEnabled() const noexcept
    {
        return param != nullptr ? (param->getValue() < 0.5f) : true;
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && param != nullptr)
        {
            const float newBypassVal = isModuleEnabled() ? 1.0f : 0.0f;
            attachment->setValueAsCompleteGesture(newBypassVal);
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(2.0f);
        const bool enabled = isModuleEnabled();
        const float corner = bounds.getHeight() * 0.5f;

        if (enabled)
        {
            // Illuminated power pill matching 3D render
            g.setColour(accent.withAlpha(0.24f));
            g.fillRoundedRectangle(bounds.expanded(1.5f), corner + 1.0f);
            juce::ColourGradient pillGrad(accent.brighter(0.18f), bounds.getX(), bounds.getY(),
                                          accent.darker(0.15f), bounds.getX(), bounds.getBottom(), false);
            g.setGradientFill(pillGrad);
            g.fillRoundedRectangle(bounds, corner);
            g.setColour(juce::Colours::white.withAlpha(0.32f));
            g.drawRoundedRectangle(bounds.reduced(0.5f), corner, 0.9f);
        }
        else
        {
            g.setColour(juce::Colour(0xff12151a));
            g.fillRoundedRectangle(bounds, corner);
            g.setColour(juce::Colour(0xff383e4a));
            g.drawRoundedRectangle(bounds, corner, 1.2f);
        }

        const float dotR = 4.2f;
        const float dotX = enabled ? (bounds.getRight() - 10.5f) : (bounds.getX() + 10.5f);
        const float dotY = bounds.getCentreY();

        // Crisp power icon glyph inside pill
        juce::Path pwrArc;
        pwrArc.addCentredArc(dotX, dotY, dotR, dotR, 0.0f, 0.55f, juce::MathConstants<float>::twoPi - 0.55f, true);
        g.setColour(enabled ? juce::Colour(0xff14161a) : juce::Colour(0xff6b7280));
        g.strokePath(pwrArc, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.drawLine(dotX, dotY - dotR - 1.0f, dotX, dotY - 0.8f, 1.4f);
    }

private:
    juce::RangedAudioParameter* param = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::Colour accent;
};

class MergeWorkspaceTab : public juce::Component
{
public:
    MergeWorkspaceTab(juce::String titleText, juce::Colour accentCol, std::function<void()> onClickFn)
        : title(std::move(titleText)), accent(accentCol), onClick(std::move(onClickFn))
    {
        setRepaintsOnMouseActivity(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setActive(bool shouldBeActive) noexcept
    {
        if (isActive != shouldBeActive)
        {
            isActive = shouldBeActive;
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();

        if (isActive)
        {
            g.setColour(MergeColors::workspaceBg);
            g.fillRoundedRectangle(bounds.withTrimmedBottom(-6.0f), 6.0f);
            g.setColour(accent);
            g.fillRoundedRectangle(bounds.getX() + 1.0f, bounds.getY(), bounds.getWidth() - 2.0f, 3.0f, 1.5f);
            g.setColour(accent.withAlpha(0.65f));
            g.drawLine(bounds.getX(), bounds.getY() + 3.0f, bounds.getX(), bounds.getBottom(), 1.2f);
            g.drawLine(bounds.getRight(), bounds.getY() + 3.0f, bounds.getRight(), bounds.getBottom(), 1.2f);
        }
        else
        {
            g.setColour(isMouseOver() ? juce::Colour(0xff232730) : juce::Colour(0xff1a1d23));
            g.fillRoundedRectangle(bounds.reduced(0.0f, 2.0f), 5.0f);
            g.setColour(juce::Colour(0xff323742));
            g.drawRoundedRectangle(bounds.reduced(0.0f, 2.0f), 5.0f, 1.0f);
        }

        auto textArea = bounds.toNearestInt().reduced(10, 3).withTrimmedRight(48);
        g.setColour(isActive ? accent.brighter(0.2f) : MergeColors::textLight.withAlpha(0.85f));
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawFittedText(title, textArea.removeFromTop(17), juce::Justification::centredLeft, 1);

        g.setColour(MergeColors::textMuted);
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawFittedText(isActive ? "ACTIVE WORKSPACE" : "CLICK TO VIEW CONTROLS", textArea, juce::Justification::centredLeft, 1);
    }

private:
    juce::String title;
    juce::Colour accent;
    std::function<void()> onClick;
    bool isActive = false;
};

class MergeVectorCurveButton : public juce::Component
{
public:
    MergeVectorCurveButton(juce::String labelText, int shapeTypeIndex, juce::Colour accentCol, std::function<void()> onSelectFn)
        : label(std::move(labelText)), shapeType(shapeTypeIndex), accent(accentCol), onSelect(std::move(onSelectFn))
    {
        setRepaintsOnMouseActivity(true);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

    void setSelected(bool sel) noexcept
    {
        if (selected != sel)
        {
            selected = sel;
            repaint();
        }
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onSelect)
            onSelect();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced(1.5f);
        g.setColour(selected ? accent.withAlpha(0.18f) : juce::Colour(0xff14171c));
        g.fillRoundedRectangle(bounds, 5.0f);

        g.setColour(selected ? accent : (isMouseOver() ? juce::Colour(0xff525866) : juce::Colour(0xff303540)));
        g.drawRoundedRectangle(bounds, 5.0f, selected ? 1.5f : 1.0f);

        auto labelArea = bounds.toNearestInt().removeFromBottom(14);
        auto curveArea = bounds.reduced(8.0f, 4.0f).withTrimmedBottom(12.0f);

        juce::Path p;
        const float x0 = curveArea.getX(), x1 = curveArea.getRight();
        const float y0 = curveArea.getBottom(), y1 = curveArea.getY();
        const float xm = curveArea.getCentreX(), ym = curveArea.getCentreY();

        p.startNewSubPath(x0, y0);
        switch (shapeType % 4)
        {
            case 0: p.cubicTo(xm, y0, xm, y1 - 2.0f, x1, y1 + 1.0f); break;
            case 1: p.cubicTo(x0 + (x1 - x0) * 0.65f, y0, x1 - 4.0f, ym, x1, y1); break;
            case 2: p.cubicTo(x0 + 4.0f, y1, xm, y1, x1, y1); break;
            case 3: p.lineTo(xm, y0); p.lineTo(xm, y1); p.lineTo(x1, y0); break;
        }

        g.setColour(selected ? accent : MergeColors::textMuted);
        g.strokePath(p, juce::PathStrokeType(1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        g.setColour(selected ? MergeColors::textLight : MergeColors::textMuted);
        g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
        g.drawFittedText(label, labelArea, juce::Justification::centred, 1);
    }

private:
    juce::String label;
    int shapeType = 0;
    juce::Colour accent;
    std::function<void()> onSelect;
    bool selected = false;
};

class MergeChainPillBar : public juce::Component
{
public:
    explicit MergeChainPillBar(juce::AudioProcessorValueTreeState& apvts)
    {
        chainParam = apvts.getParameter(MergeParams::chainOrderId);
        jassert(chainParam != nullptr);
        if (chainParam != nullptr)
            attachment = std::make_unique<juce::ParameterAttachment>(*chainParam, [this](float) { repaint(); }, apvts.undoManager);

        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int slotW = getWidth() / 3;
        draggedSlot = juce::jlimit(0, 2, e.x / std::max(1, slotW));
        dragOffsetX = 0;
        if (chainParam != nullptr)
            chainParam->beginChangeGesture();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggedSlot < 0 || chainParam == nullptr)
            return;

        dragOffsetX = e.getDistanceFromDragStartX();
        const int slotW = getWidth() / 3;
        const int targetSlot = juce::jlimit(0, 2, (draggedSlot * slotW + slotW / 2 + dragOffsetX) / std::max(1, slotW));

        if (targetSlot != draggedSlot)
        {
            auto order = getCurrentOrder();
            std::swap(order[static_cast<size_t>(draggedSlot)], order[static_cast<size_t>(targetSlot)]);
            setOrder(order);
            draggedSlot = targetSlot;
            dragOffsetX = 0;
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (draggedSlot >= 0 && chainParam != nullptr)
            chainParam->endChangeGesture();
        draggedSlot = -1;
        dragOffsetX = 0;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto order = getCurrentOrder();
        const float slotW = static_cast<float>(getWidth()) / 3.0f;

        static const char* names[3] = { "[ M01: TIME ]", "[ M02: PITCH ]", "[ M03: PUMP ]" };
        const juce::Colour cols[3]  = { MergeColors::cyanM01, MergeColors::amberM02, MergeColors::magentaM03 };

        for (int s = 0; s < 3; ++s)
        {
            const int modIdx = order[static_cast<size_t>(s)];
            auto pill = juce::Rectangle<float>(static_cast<float>(s) * slotW + 2.0f, 3.0f, slotW - 16.0f, getHeight() - 6.0f);
            if (s == draggedSlot)
                pill.translate(static_cast<float>(dragOffsetX) * 0.25f, -1.5f);

            g.setColour(cols[modIdx].withAlpha(0.22f));
            g.fillRoundedRectangle(pill, 4.0f);
            g.setColour(cols[modIdx]);
            g.drawRoundedRectangle(pill, 4.0f, (s == draggedSlot) ? 1.8f : 1.2f);

            g.setColour(MergeColors::textLight);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawFittedText(names[modIdx], pill.toNearestInt(), juce::Justification::centred, 1);

            if (s < 2)
            {
                g.setColour(juce::Colour(0xff2c313a));
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
                g.drawText("->", static_cast<int>(pill.getRight()), 0, 14, getHeight(), juce::Justification::centred);
            }
        }
    }

private:
    std::array<int, 3> getCurrentOrder() const noexcept
    {
        static constexpr std::array<std::array<int, 3>, 6> perms = {{
            {{0, 1, 2}}, {{0, 2, 1}}, {{1, 0, 2}}, {{1, 2, 0}}, {{2, 0, 1}}, {{2, 1, 0}}
        }};
        const int idx = chainParam != nullptr ? juce::roundToInt(chainParam->getValue() * 5.0f) : 0;
        return perms[static_cast<size_t>(juce::jlimit(0, 5, idx))];
    }

    void setOrder(const std::array<int, 3>& target) noexcept
    {
        static constexpr std::array<std::array<int, 3>, 6> perms = {{
            {{0, 1, 2}}, {{0, 2, 1}}, {{1, 0, 2}}, {{1, 2, 0}}, {{2, 0, 1}}, {{2, 1, 0}}
        }};
        for (int i = 0; i < 6; ++i)
        {
            if (perms[static_cast<size_t>(i)] == target && chainParam != nullptr)
            {
                chainParam->setValueNotifyingHost(static_cast<float>(i) / 5.0f);
                break;
            }
        }
    }

    juce::RangedAudioParameter* chainParam = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    int draggedSlot = -1;
    int dragOffsetX = 0;
};

class MergeOutputMeter : public juce::Component
{
public:
    MergeOutputMeter() { setOpaque(true); }

    void setLevels(float peakL, float peakR) noexcept
    {
        const float nextL = (peakL > smoothedL) ? peakL : (smoothedL * 0.86f);
        const float nextR = (peakR > smoothedR) ? peakR : (smoothedR * 0.86f);
        const bool wasSilent = (smoothedL < 1.0e-5f && smoothedR < 1.0e-5f);
        const bool nowSilent = (nextL < 1.0e-5f && nextR < 1.0e-5f);

        smoothedL = nextL;
        smoothedR = nextR;

        if (!(wasSilent && nowSilent))
            repaint();
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(MergeColors::panelCharcoal);
        const auto bounds = getLocalBounds().toFloat().reduced(4.0f, 2.0f);

        static constexpr int numSegments = 14;
        static constexpr float thresholdsDb[numSegments] = {
            6.0f, 2.0f, 0.0f, -2.0f, -4.0f, -6.0f, -9.0f, -12.0f, -15.0f, -18.0f, -22.0f, -26.0f, -30.0f, -36.0f
        };

        const float dbL = juce::Decibels::gainToDecibels(std::max(1.0e-5f, smoothedL));
        const float dbR = juce::Decibels::gainToDecibels(std::max(1.0e-5f, smoothedR));

        const float rowH = bounds.getHeight() / static_cast<float>(numSegments);
        const float ledSize = std::min(7.5f, rowH - 2.5f);
        const float colL = bounds.getCentreX() - 12.0f;
        const float colR = bounds.getCentreX() + 4.0f;

        for (int i = 0; i < numSegments; ++i)
        {
            const float cy = bounds.getY() + (static_cast<float>(i) + 0.5f) * rowH;
            const juce::Colour litCol = (i < 2) ? MergeColors::magentaM03
                                      : (i < 6) ? MergeColors::amberM02
                                                : MergeColors::ledGreen;

            auto drawLed = [&](float lx, bool lit)
            {
                if (lit)
                {
                    g.setColour(litCol.withAlpha(0.28f));
                    g.fillEllipse(lx - 2.2f, cy - ledSize * 0.5f - 2.2f, ledSize + 4.4f, ledSize + 4.4f);
                    g.setColour(litCol);
                    g.fillEllipse(lx, cy - ledSize * 0.5f, ledSize, ledSize);
                    g.setColour(juce::Colours::white.withAlpha(0.55f));
                    g.fillEllipse(lx + ledSize * 0.22f, cy - ledSize * 0.28f, ledSize * 0.34f, ledSize * 0.34f);
                }
                else
                {
                    g.setColour(juce::Colour(0xff12151a));
                    g.fillEllipse(lx, cy - ledSize * 0.5f, ledSize, ledSize);
                    g.setColour(juce::Colour(0xff2c313b));
                    g.drawEllipse(lx, cy - ledSize * 0.5f, ledSize, ledSize, 0.7f);
                }
            };

            drawLed(colL, dbL >= thresholdsDb[i]);
            drawLed(colR, dbR >= thresholdsDb[i]);
        }
    }

private:
    float smoothedL = 0.0f;
    float smoothedR = 0.0f;
};
