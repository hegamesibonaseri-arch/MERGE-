#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include <array>

class ChainPillBar : public juce::Component
{
public:
    explicit ChainPillBar(MergeAudioProcessor& proc) : processor(proc)
    {
        syncFromProcessor();
    }

    void syncFromProcessor()
    {
        const int r = static_cast<int>(processor.getApvts().getRawParameterValue("routing")->load());
        order = kPermutations[static_cast<size_t>(std::clamp(r, 0, 5))];
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const float pillW = (bounds.getWidth() - 36.0f) / 3.0f;
        const float pillH = bounds.getHeight() - 4.0f;

        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::bold)));

        for (int slot = 0; slot < 3; ++slot)
        {
            const float x = static_cast<float>(slot) * (pillW + 18.0f);
            auto r = juce::Rectangle<float>(x, 2.0f, pillW, pillH);

            if (slot == draggingSlot)
                r = r.translated(dragOffsetX, 0.0f);

            const int modId = order[static_cast<size_t>(slot)];
            const auto col = getModuleColour(modId);

            g.setColour(juce::Colour(0xff14161a));
            g.fillRoundedRectangle(r, 4.0f);
            g.setColour(col.withAlpha(slot == draggingSlot ? 1.0f : 0.78f));
            g.drawRoundedRectangle(r, 4.0f, slot == draggingSlot ? 2.0f : 1.3f);

            g.setColour(col.brighter(0.15f));
            g.drawText(getModuleLabel(modId), r, juce::Justification::centred);

            if (slot < 2)
            {
                g.setColour(juce::Colour(0xff6b7280));
                g.drawText("->", juce::Rectangle<float>(x + pillW, 2.0f, 18.0f, pillH), juce::Justification::centred);
            }
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const float slotW = static_cast<float>(getWidth()) / 3.0f;
        draggingSlot = std::clamp(static_cast<int>(e.position.x / slotW), 0, 2);
        dragStartX = e.position.x;
        dragOffsetX = 0.0f;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggingSlot < 0) return;

        dragOffsetX = e.position.x - dragStartX;
        const float slotW = static_cast<float>(getWidth()) / 3.0f;
        const int targetSlot = std::clamp(static_cast<int>(e.position.x / slotW), 0, 2);

        if (targetSlot != draggingSlot)
        {
            std::swap(order[static_cast<size_t>(draggingSlot)], order[static_cast<size_t>(targetSlot)]);
            draggingSlot = targetSlot;
            dragStartX = e.position.x;
            dragOffsetX = 0.0f;
            commitOrderToProcessor();
        }
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        draggingSlot = -1;
        dragOffsetX = 0.0f;
        repaint();
    }

private:
    static constexpr std::array<std::array<int, 3>, 6> kPermutations {{
        { 1, 2, 3 }, { 1, 3, 2 }, { 2, 1, 3 },
        { 2, 3, 1 }, { 3, 1, 2 }, { 3, 2, 1 }
    }};

    void commitOrderToProcessor()
    {
        for (int i = 0; i < 6; ++i)
        {
            if (kPermutations[static_cast<size_t>(i)] == order)
            {
                if (auto* param = processor.getApvts().getParameter("routing"))
                    param->setValueNotifyingHost(param->convertTo0to1(static_cast<float>(i)));
                break;
            }
        }
    }

    static juce::Colour getModuleColour(int modId) noexcept
    {
        if (modId == 1) return juce::Colour(0xff00e5ff);
        if (modId == 2) return juce::Colour(0xffffb300);
        return juce::Colour(0xffff3b9a);
    }

    static juce::String getModuleLabel(int modId)
    {
        if (modId == 1) return "[M01: TIME]";
        if (modId == 2) return "[M02: PITCH]";
        return "[M03: PUMP]";
    }

    MergeAudioProcessor& processor;
    std::array<int, 3> order { 1, 2, 3 };
    int draggingSlot = -1;
    float dragStartX = 0.0f;
    float dragOffsetX = 0.0f;
};
