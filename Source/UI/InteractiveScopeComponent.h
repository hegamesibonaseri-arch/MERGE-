#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include <array>
#include <functional>

class InteractiveScopeComponent : public juce::Component
{
public:
    static constexpr size_t kHistorySize = 256;

    explicit InteractiveScopeComponent(MergeAudioProcessor& proc)
        : processor(proc),
          vblankAttachment(this, [this] { onVBlank(); })
    {
        setOpaque(true);
    }

    void setActiveEditModule(int modId) noexcept
    {
        activeEditModule = (modId == 1 || modId == 3) ? modId : 3;
        repaint();
    }

    std::function<void(const merge::dsp::ScopeTelemetryFrame&)> onTelemetryUpdate;

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        const auto plot = bounds.reduced(8.0f, 8.0f).withTrimmedBottom(24.0f);

        g.fillAll(juce::Colour(0xff101114));
        g.setColour(juce::Colour(0xff232730));
        g.drawRect(bounds, 1.0f);

        for (int i = 1; i < 16; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / 16.0f);
            g.setColour(juce::Colours::white.withAlpha((i % 4 == 0) ? 0.11f : 0.05f));
            g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
        }

        const float midY = plot.getCentreY();
        const float halfH = plot.getHeight() * 0.44f;
        juce::Path wavePath, scPath;
        for (size_t i = 0; i < kHistorySize; ++i)
        {
            const size_t idx = (writeIdx + i) % kHistorySize;
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / static_cast<float>(kHistorySize - 1));
            const float amp = std::clamp(audioHist[idx], 0.0f, 1.0f) * halfH;
            const float scAmp = std::clamp(scHist[idx], 0.0f, 1.0f) * halfH;

            if (i == 0)
            {
                wavePath.startNewSubPath(x, midY - amp);
                scPath.startNewSubPath(x, midY - scAmp);
            }
            else
            {
                wavePath.lineTo(x, midY - amp);
                scPath.lineTo(x, midY - scAmp);
            }
        }
        g.setColour(juce::Colours::white.withAlpha(0.20f));
        g.strokePath(wavePath, juce::PathStrokeType(1.4f));

        if (latestFrame.extScActive)
        {
            g.setColour(juce::Colour(0xffff3b9a).withAlpha(0.28f));
            g.strokePath(scPath, juce::PathStrokeType(1.4f));
        }

        drawSpline(g, plot, processor.getM03SplineNodes(), juce::Colour(0xffff3b9a), activeEditModule == 3);
        drawSpline(g, plot, processor.getM01SplineNodes(), juce::Colour(0xff00e5ff), activeEditModule == 1);

        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 11.5f, juce::Font::bold)));
        const int pillY = static_cast<int>(bounds.getBottom()) - 22;

        g.setColour(juce::Colour(0xff00e5ff));
        g.drawText(juce::String::formatted("[M01 TIME] OFFSET: %.1f ms | %s",
                                           latestFrame.m01OffsetMs,
                                           latestFrame.m01GridLocked ? "GRID LOCKED" : "FREE"),
                   12, pillY, 270, 18, juce::Justification::left);

        g.setColour(juce::Colour(0xffffb300));
        g.drawText(juce::String::formatted("[M02 PITCH] %+.1f st", latestFrame.m02Semitones),
                   static_cast<int>(bounds.getCentreX()) - 95, pillY, 190, 18, juce::Justification::centred);

        g.setColour(juce::Colour(0xffff3b9a));
        g.drawText(juce::String::formatted("[M03 PUMP] PEAK GR: %.1f dB | %.1f dBTP",
                                           latestFrame.m03PeakGrDb, latestFrame.outputTruePeakDbTP),
                   static_cast<int>(bounds.getWidth()) - 290, pillY, 278, 18, juce::Justification::right);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isRightButtonDown())
            return;

        const auto plot = getPlotRect();
        auto nodes = getActiveNodes();
        const int hit = findNodeHit(plot, nodes, e.position);

        if (hit >= 0)
        {
            draggedNodeIdx = hit;
            preDragNodes = nodes;
            isDragging = true;
            repaint();
        }
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!isDragging || draggedNodeIdx < 0)
            return;

        if (e.mods.isRightButtonDown())
        {
            setActiveNodes(preDragNodes, false);
            isDragging = false;
            draggedNodeIdx = -1;
            repaint();
            return;
        }

        const auto plot = getPlotRect();
        auto nodes = getActiveNodes();
        if (draggedNodeIdx >= static_cast<int>(nodes.size()))
            return;

        float nx = std::clamp((e.position.x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
        const float ny = std::clamp(1.0f - (e.position.y - plot.getY()) / std::max(1.0f, plot.getHeight()), 0.0f, 1.0f);

        if (!e.mods.isShiftDown() && !e.mods.isAltDown())
            nx = std::round(nx * 16.0f) / 16.0f;

        if (draggedNodeIdx == 0)
            nx = 0.0f;
        else if (draggedNodeIdx == static_cast<int>(nodes.size()) - 1)
            nx = 1.0f;
        else
            nx = std::clamp(nx, nodes[static_cast<size_t>(draggedNodeIdx - 1)].x + 0.01f,
                                nodes[static_cast<size_t>(draggedNodeIdx + 1)].x - 0.01f);

        nodes[static_cast<size_t>(draggedNodeIdx)].x = nx;
        nodes[static_cast<size_t>(draggedNodeIdx)].y = ny;

        setActiveNodes(nodes, false);
        repaint();
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (isDragging)
        {
            setActiveNodes(getActiveNodes(), true);
            isDragging = false;
            draggedNodeIdx = -1;
            repaint();
        }
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const auto plot = getPlotRect();
        auto nodes = getActiveNodes();
        const int hit = findNodeHit(plot, nodes, e.position);

        if (hit > 0 && hit < static_cast<int>(nodes.size()) - 1 && nodes.size() > 2)
        {
            nodes.erase(nodes.begin() + hit);
            setActiveNodes(nodes, true);
        }
        else if (hit < 0 && plot.contains(e.position))
        {
            float nx = std::clamp((e.position.x - plot.getX()) / plot.getWidth(), 0.02f, 0.98f);
            if (!e.mods.isShiftDown() && !e.mods.isAltDown())
                nx = std::clamp(std::round(nx * 16.0f) / 16.0f, 0.02f, 0.98f);
            const float ny = std::clamp(1.0f - (e.position.y - plot.getY()) / plot.getHeight(), 0.0f, 1.0f);

            nodes.push_back({ nx, ny, 0.0f });
            std::sort(nodes.begin(), nodes.end(), [](const SplineNode& a, const SplineNode& b) { return a.x < b.x; });
            setActiveNodes(nodes, true);
        }
        repaint();
    }

private:
    juce::Rectangle<float> getPlotRect() const noexcept
    {
        return getLocalBounds().toFloat().reduced(8.0f, 8.0f).withTrimmedBottom(24.0f);
    }

    std::vector<SplineNode> getActiveNodes() const
    {
        return (activeEditModule == 1) ? processor.getM01SplineNodes() : processor.getM03SplineNodes();
    }

    void setActiveNodes(const std::vector<SplineNode>& nodes, bool recordUndo)
    {
        if (activeEditModule == 1)
            processor.setM01SplineNodes(nodes, recordUndo);
        else
            processor.setM03SplineNodes(nodes, recordUndo);
    }

    static int findNodeHit(juce::Rectangle<float> plot, const std::vector<SplineNode>& nodes, juce::Point<float> pos) noexcept
    {
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const float px = plot.getX() + nodes[i].x * plot.getWidth();
            const float py = plot.getY() + (1.0f - nodes[i].y) * plot.getHeight();
            if (pos.getDistanceFrom({ px, py }) <= 10.0f)
                return static_cast<int>(i);
        }
        return -1;
    }

    void drawSpline(juce::Graphics& g, juce::Rectangle<float> plot,
                    const std::vector<SplineNode>& nodes, juce::Colour col, bool isActive) const
    {
        if (nodes.size() < 2) return;

        juce::Path p;
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            const float px = plot.getX() + nodes[i].x * plot.getWidth();
            const float py = plot.getY() + (1.0f - nodes[i].y) * plot.getHeight();
            if (i == 0) p.startNewSubPath(px, py);
            else        p.lineTo(px, py);
        }

        g.setColour(col.withAlpha(isActive ? 0.95f : 0.40f));
        g.strokePath(p, juce::PathStrokeType(isActive ? 2.2f : 1.4f));

        if (isActive)
        {
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                const float px = plot.getX() + nodes[i].x * plot.getWidth();
                const float py = plot.getY() + (1.0f - nodes[i].y) * plot.getHeight();
                const bool selected = (static_cast<int>(i) == draggedNodeIdx);

                g.setColour(juce::Colour(0xff101114));
                g.fillEllipse(px - 5.0f, py - 5.0f, 10.0f, 10.0f);
                g.setColour(selected ? juce::Colours::white : col);
                g.drawEllipse(px - 5.0f, py - 5.0f, 10.0f, 10.0f, selected ? 2.2f : 1.6f);
            }
        }
    }

    void onVBlank()
    {
        bool gotData = false;
        merge::dsp::ScopeTelemetryFrame frame;
        while (processor.getEngine().popTelemetry(frame))
        {
            audioHist[writeIdx] = frame.audioPeak;
            scHist[writeIdx] = frame.extScPeak;
            writeIdx = (writeIdx + 1) % kHistorySize;
            latestFrame = frame;
            gotData = true;
        }

        if (gotData)
        {
            if (onTelemetryUpdate)
                onTelemetryUpdate(latestFrame);
            repaint();
        }
    }

    MergeAudioProcessor& processor;
    juce::VBlankAttachment vblankAttachment;

    std::array<float, kHistorySize> audioHist {};
    std::array<float, kHistorySize> scHist {};
    size_t writeIdx = 0;
    merge::dsp::ScopeTelemetryFrame latestFrame {};

    int activeEditModule = 3;
    int draggedNodeIdx = -1;
    bool isDragging = false;
    std::vector<SplineNode> preDragNodes;
};
