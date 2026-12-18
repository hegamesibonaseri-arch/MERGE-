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
        const auto plot = getPlotRect();

        g.fillAll(juce::Colour(0xff0d0f13));
        g.setColour(juce::Colour(0xff232730));
        g.drawRect(bounds, 1.0f);

        // Horizontal gridlines & dB / semitone axis labels
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 9.5f, juce::Font::plain)));
        constexpr std::array<const char*, 5> kDbLabels { "0 dB", "-12", "-24", "-36", "-48" };
        constexpr std::array<const char*, 5> kStLabels { "+12 st", "+6", "0 st", "-6", "-12 st" };
        for (int row = 0; row < 5; ++row)
        {
            const float y = plot.getY() + plot.getHeight() * (static_cast<float>(row) / 4.0f);
            g.setColour(juce::Colours::white.withAlpha((row == 2) ? 0.12f : 0.05f));
            g.drawHorizontalLine(static_cast<int>(y), plot.getX(), plot.getRight());

            g.setColour(juce::Colour(0xff6b7280));
            g.drawText(kDbLabels[static_cast<size_t>(row)],
                       static_cast<int>(bounds.getX()) + 4, static_cast<int>(y) - 6, 32, 12,
                       juce::Justification::left, false);
            g.drawText(kStLabels[static_cast<size_t>(row)],
                       static_cast<int>(bounds.getRight()) - 44, static_cast<int>(y) - 6, 40, 12,
                       juce::Justification::right, false);
        }

        // 1/16 vertical gridlines
        for (int i = 1; i < 16; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / 16.0f);
            g.setColour(juce::Colours::white.withAlpha((i % 4 == 0) ? 0.11f : 0.045f));
            g.drawVerticalLine(static_cast<int>(x), plot.getY(), plot.getBottom());
        }

        // Mirrored oscilloscope waveform silhouette
        const float midY = plot.getCentreY();
        const float halfH = plot.getHeight() * 0.44f;
        juce::Path waveFill, waveTop, scPath, pitchPath;
        for (size_t i = 0; i < kHistorySize; ++i)
        {
            const size_t idx = (writeIdx + i) % kHistorySize;
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / static_cast<float>(kHistorySize - 1));
            const float amp = std::clamp(audioHist[idx], 0.0f, 1.0f) * halfH;
            const float scAmp = std::clamp(scHist[idx], 0.0f, 1.0f) * halfH;
            const float pitchNorm = std::clamp(pitchHist[idx] / 12.0f, -1.0f, 1.0f);
            const float py = midY - pitchNorm * halfH;

            if (i == 0)
            {
                waveFill.startNewSubPath(x, midY - amp);
                waveTop.startNewSubPath(x, midY - amp);
                scPath.startNewSubPath(x, midY - scAmp);
                pitchPath.startNewSubPath(x, py);
            }
            else
            {
                waveFill.lineTo(x, midY - amp);
                waveTop.lineTo(x, midY - amp);
                scPath.lineTo(x, midY - scAmp);
                pitchPath.lineTo(x, py);
            }
        }
        for (size_t i = kHistorySize; i-- > 0;)
        {
            const size_t idx = (writeIdx + i) % kHistorySize;
            const float x = plot.getX() + plot.getWidth() * (static_cast<float>(i) / static_cast<float>(kHistorySize - 1));
            const float amp = std::clamp(audioHist[idx], 0.0f, 1.0f) * halfH;
            waveFill.lineTo(x, midY + amp);
        }
        waveFill.closeSubPath();

        g.setColour(juce::Colours::white.withAlpha(0.11f));
        g.fillPath(waveFill);
        g.setColour(juce::Colours::white.withAlpha(0.28f));
        g.strokePath(waveTop, juce::PathStrokeType(1.2f));

        if (latestFrame.extScActive)
        {
            g.setColour(juce::Colour(0xffff3b9a).withAlpha(0.30f));
            g.strokePath(scPath, juce::PathStrokeType(1.4f));
        }

        // Amber M02 live pitch-sway trace
        const bool m02Bypassed = processor.getApvts().getRawParameterValue("m02_bypass")->load() >= 0.5f;
        if (!m02Bypassed)
        {
            g.setColour(juce::Colour(0xffffb300).withAlpha(0.75f));
            g.strokePath(pitchPath, juce::PathStrokeType(1.8f));
        }

        const bool m01Bypassed = processor.getApvts().getRawParameterValue("m01_bypass")->load() >= 0.5f;
        const bool m03Bypassed = processor.getApvts().getRawParameterValue("m03_bypass")->load() >= 0.5f;
        const int m01Pattern = static_cast<int>(processor.getApvts().getRawParameterValue("m01_pattern")->load());

        drawSpline(g, plot, processor.getM03SplineNodes(), juce::Colour(0xffff3b9a),
                   activeEditModule == 3, m03Bypassed);

        if (m01Pattern == 4)
            drawSpline(g, plot, processor.getM01SplineNodes(), juce::Colour(0xff00e5ff),
                       activeEditModule == 1, m01Bypassed);
        else
            drawBuiltInM01Pattern(g, plot, m01Pattern, juce::Colour(0xff00e5ff),
                                  activeEditModule == 1, m01Bypassed);

        // Live phase playhead indicator for active edit module
        const float activePhase = (activeEditModule == 1) ? latestFrame.m01Phase : latestFrame.m03Phase;
        const bool activeModBypassed = (activeEditModule == 1) ? m01Bypassed : m03Bypassed;
        if (!activeModBypassed)
        {
            const float px = plot.getX() + std::clamp(activePhase, 0.0f, 1.0f) * plot.getWidth();
            const juce::Colour phCol = (activeEditModule == 1) ? juce::Colour(0xff00e5ff) : juce::Colour(0xffff3b9a);
            g.setColour(phCol.withAlpha(0.45f));
            g.drawVerticalLine(static_cast<int>(px), plot.getY(), plot.getBottom());
        }

        // Bottom telemetry readout pills (safe string concatenation, never passes narrow %s to wchar_t formatted)
        g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.5f, juce::Font::bold)));
        const float pillY = bounds.getBottom() - 24.0f;
        const float pillH = 18.0f;
        const float gap = 8.0f;
        const float thirdW = (bounds.getWidth() - 16.0f - gap * 2.0f) / 3.0f;

        auto drawPill = [&g, pillY, pillH](float x, float w, juce::Colour col, const juce::String& text, bool dimmed)
        {
            const juce::Rectangle<float> r(x, pillY, w, pillH);
            g.setColour(col.withAlpha(dimmed ? 0.05f : 0.13f));
            g.fillRoundedRectangle(r, 3.0f);
            g.setColour(col.withAlpha(dimmed ? 0.25f : 0.55f));
            g.drawRoundedRectangle(r, 3.0f, 1.0f);
            g.setColour(dimmed ? juce::Colour(0xff6b7280) : col.brighter(0.15f));
            g.drawText(text, r.reduced(6.0f, 0.0f), juce::Justification::centred, true);
        };

        const juce::String m01Text = m01Bypassed
            ? juce::String("[M01 TIME] BYPASSED")
            : (juce::String("[M01 TIME] ") + juce::String(latestFrame.m01OffsetMs, 1) + " ms | "
               + (latestFrame.m01GridLocked ? "GRID LOCKED" : "FREE"));

        const juce::String m02Text = m02Bypassed
            ? juce::String("[M02 PITCH] BYPASSED")
            : (juce::String("[M02 PITCH] ") + (latestFrame.m02Semitones >= 0.0f ? "+" : "")
               + juce::String(latestFrame.m02Semitones, 1) + " st");

        const juce::String m03Text = m03Bypassed
            ? juce::String("[M03 PUMP] BYPASSED")
            : (juce::String("[M03 PUMP] GR: ") + juce::String(latestFrame.m03PeakGrDb, 1)
               + " dB | TP: " + juce::String(latestFrame.outputTruePeakDbTP, 1) + " dBTP");

        drawPill(8.0f, thirdW, juce::Colour(0xff00e5ff), m01Text, m01Bypassed);
        drawPill(8.0f + thirdW + gap, thirdW, juce::Colour(0xffffb300), m02Text, m02Bypassed);
        drawPill(8.0f + (thirdW + gap) * 2.0f, thirdW, juce::Colour(0xffff3b9a), m03Text, m03Bypassed);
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
        return getLocalBounds().toFloat().reduced(8.0f, 8.0f)
            .withTrimmedLeft(38.0f).withTrimmedRight(46.0f).withTrimmedBottom(26.0f);
    }

    std::vector<SplineNode> getActiveNodes() const
    {
        return (activeEditModule == 1) ? processor.getM01SplineNodes() : processor.getM03SplineNodes();
    }

    void setActiveNodes(const std::vector<SplineNode>& nodes, bool recordUndo)
    {
        if (activeEditModule == 1)
        {
            if (auto* patParam = processor.getApvts().getParameter("m01_pattern"))
                patParam->setValueNotifyingHost(patParam->convertTo0to1(4.0f)); // Switch to Custom Spline
            processor.setM01SplineNodes(nodes, recordUndo);
        }
        else
        {
            processor.setM03SplineNodes(nodes, recordUndo);
        }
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

    static void drawBuiltInM01Pattern(juce::Graphics& g, juce::Rectangle<float> plot, int patternIdx,
                                      juce::Colour col, bool isActive, bool isBypassed)
    {
        constexpr int kSteps = 128;
        juce::Path p;
        for (int i = 0; i <= kSteps; ++i)
        {
            const double phase = static_cast<double>(i) / static_cast<double>(kSteps);
            double yNorm = 0.0;
            switch (patternIdx)
            {
                case 0: yNorm = 0.5 * phase; break;                 // Half-Speed
                case 1: yNorm = std::fmod(phase, 0.0625) * 12.0; break; // Stutter 1/16 (scaled for visibility)
                case 2: yNorm = 0.5 * phase * phase; break;         // Tape-Stop
                case 3: yNorm = std::min(1.0, 2.0 * phase); break;  // Reverse
                default: yNorm = 0.0; break;
            }
            const float px = plot.getX() + static_cast<float>(phase) * plot.getWidth();
            const float py = plot.getY() + (1.0f - std::clamp(static_cast<float>(yNorm), 0.0f, 1.0f)) * plot.getHeight();
            if (i == 0) p.startNewSubPath(px, py);
            else        p.lineTo(px, py);
        }

        const float alpha = isBypassed ? 0.16f : (isActive ? 0.90f : 0.42f);
        g.setColour(col.withAlpha(alpha));
        g.strokePath(p, juce::PathStrokeType(isActive ? 2.1f : 1.3f));
    }

    void drawSpline(juce::Graphics& g, juce::Rectangle<float> plot,
                    const std::vector<SplineNode>& nodes, juce::Colour col,
                    bool isActive, bool isBypassed) const
    {
        if (nodes.size() < 2) return;

        // Sample the tension-warped spline identically to MergeAudioProcessor::rasterizeSpline
        constexpr int kSamples = 128;
        juce::Path p;
        size_t seg = 0;
        for (int i = 0; i <= kSamples; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(kSamples);
            while (seg + 2 < nodes.size() && x > nodes[seg + 1].x)
                ++seg;

            const auto& a = nodes[seg];
            const auto& b = nodes[seg + 1];
            const float span = std::max(1e-5f, b.x - a.x);
            const float u = std::clamp((x - a.x) / span, 0.0f, 1.0f);
            const float gamma = std::pow(2.0f, std::clamp(a.tension, -2.0f, 2.0f));
            const float y = std::clamp(a.y + (b.y - a.y) * std::pow(u, gamma), 0.0f, 1.0f);

            const float px = plot.getX() + x * plot.getWidth();
            const float py = plot.getY() + (1.0f - y) * plot.getHeight();
            if (i == 0) p.startNewSubPath(px, py);
            else        p.lineTo(px, py);
        }

        const float alpha = isBypassed ? 0.18f : (isActive ? 0.95f : 0.42f);
        g.setColour(col.withAlpha(alpha));
        g.strokePath(p, juce::PathStrokeType(isActive ? 2.2f : 1.4f));

        if (isActive && !isBypassed)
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
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        if (nowMs - lastRepaintMs < 33.0) // Cap UI redraws to ~30 Hz for low idle CPU
            return;

        bool gotData = false;
        merge::dsp::ScopeTelemetryFrame frame;
        while (processor.getEngine().popTelemetry(frame))
        {
            audioHist[writeIdx] = frame.audioPeak;
            scHist[writeIdx] = frame.extScPeak;
            pitchHist[writeIdx] = frame.m02Semitones;
            writeIdx = (writeIdx + 1) % kHistorySize;
            latestFrame = frame;
            gotData = true;
        }

        if (gotData)
        {
            lastRepaintMs = nowMs;
            if (onTelemetryUpdate)
                onTelemetryUpdate(latestFrame);
            repaint();
        }
    }

    MergeAudioProcessor& processor;
    juce::VBlankAttachment vblankAttachment;
    double lastRepaintMs = 0.0;

    std::array<float, kHistorySize> audioHist {};
    std::array<float, kHistorySize> scHist {};
    std::array<float, kHistorySize> pitchHist {};
    size_t writeIdx = 0;
    merge::dsp::ScopeTelemetryFrame latestFrame {};

    int activeEditModule = 3;
    int draggedNodeIdx = -1;
    bool isDragging = false;
    std::vector<SplineNode> preDragNodes;
};
