#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../DSP/LockFreeTelemetry.h"
#include "../DSP/TimeGateEngine.h"
#include "../DSP/SidechainPumpEngine.h"
#include "MergeLookAndFeel.h"
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <functional>

class UnifiedScopeComponent : public juce::Component
{
public:
    explicit UnifiedScopeComponent(DoubleBufferedCurveLut& lutRef)
        : curveLut(lutRef)
    {
        setOpaque(true);
        waveformHistory.fill(0.0f);
        tabWeights = { 0.0f, 1.0f, 0.0f };
        initDefaultNodes();
    }

    void initDefaultNodes()
    {
        nodes = defaultSplineNodes();
    }

    void resetCustomCurves() noexcept
    {
        curveLut.setCustomEnabled(0, false);
        curveLut.setCustomEnabled(1, false);
        curveLut.setCustomEnabled(2, false);
        repaint();
    }

    std::vector<ScopeSplineNode> getSplineNodes() const { return nodes; }

    // display-only refresh from the processor-owned nodes (never publishes to the audio thread)
    void setNodesForDisplay(const std::vector<ScopeSplineNode>& newNodes)
    {
        if (newNodes.size() >= 2)
        {
            nodes = newNodes;
            hoveredNodeIdx = -1;
            draggedNodeIdx = -1;
            repaint();
        }
    }

    std::function<void(const std::vector<ScopeSplineNode>&, int)> onNodesEdited;

    bool isModuleCustom(int modIdx) const noexcept
    {
        return curveLut.isCustomEnabled(modIdx);
    }

    void setActiveModuleTab(int tabIndex) noexcept
    {
        activeTab = juce::jlimit(0, 2, tabIndex);
        repaint();
    }

    bool stepAnimations() noexcept
    {
        bool needsRepaint = false;

        auto advanceHalo = [&](float& phase, float speed) noexcept
        {
            if (phase > 0.0f)
            {
                phase += speed;
                if (phase >= 1.0f) phase = 0.0f;
                needsRepaint = true;
            }
        };
        advanceHalo(haloPhaseM1, 0.042f);
        advanceHalo(haloPhaseM2, 0.026f);
        advanceHalo(haloPhaseM3, 0.038f);

        for (int i = 0; i < 3; ++i)
        {
            const float target = (i == activeTab) ? 1.0f : 0.0f;
            const float diff = target - tabWeights[static_cast<size_t>(i)];
            if (std::abs(diff) > 0.005f)
            {
                tabWeights[static_cast<size_t>(i)] += diff * 0.22f;
                needsRepaint = true;
            }
            else
            {
                tabWeights[static_cast<size_t>(i)] = target;
            }
        }
        return needsRepaint;
    }

    void updateTelemetry(const TelemetryFrame& frame, int m1Pat, float m3Sens) noexcept
    {
        latestFrame = frame;
        m1Pattern = m1Pat;
        m3Sensitivity = m3Sens;

        waveformHistory[static_cast<size_t>(historyWriteIdx)] = frame.waveformPeak;
        historyWriteIdx = (historyWriteIdx + 1) % historySize;

        if (frame.m2SustainActive && !prevSustainActive)
            haloPhaseM2 = 0.01f;
        if (frame.m1TransientFired)
            haloPhaseM1 = 0.01f;
        if (frame.m3Phase < 0.08f && m3Sens > 0.1f && haloPhaseM3 <= 0.0f)
            haloPhaseM3 = 0.01f;

        prevSustainActive = frame.m2SustainActive;
    }

    void resized() override
    {
        rebuildCachedBackdrop();
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int prevHover = hoveredNodeIdx;
        hoveredNodeIdx = findNodeAt(e.position);
        if (hoveredNodeIdx != prevHover)
            repaint();
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        draggedNodeIdx = findNodeAt(e.position);
        if (draggedNodeIdx >= 0)
        {
            preDragNodeState = nodes[static_cast<size_t>(draggedNodeIdx)];
            setActiveModuleTab(preDragNodeState.moduleOwner);
        }
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (draggedNodeIdx < 0)
            return;

        if (e.mods.isRightButtonDown())
        {
            nodes[static_cast<size_t>(draggedNodeIdx)] = preDragNodeState;
            publishModuleLut(preDragNodeState.moduleOwner);
            repaint();
            return;
        }

        const auto plot = getPlotRect();
        float nx = juce::jlimit(0.02f, 0.98f, (e.position.x - plot.getX()) / std::max(1.0f, plot.getWidth()));
        float ny = juce::jlimit(0.04f, 0.96f, 1.0f - ((e.position.y - plot.getY()) / std::max(1.0f, plot.getHeight())));

        if (!e.mods.isShiftDown() && !e.mods.isAltDown())
            nx = std::round(nx * 16.0f) / 16.0f;

        auto& node = nodes[static_cast<size_t>(draggedNodeIdx)];
        node.normX = nx;
        node.normY = ny;
        publishModuleLut(node.moduleOwner);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (draggedNodeIdx >= 0 && e.mods.isRightButtonDown())
        {
            nodes[static_cast<size_t>(draggedNodeIdx)] = preDragNodeState;
            publishModuleLut(preDragNodeState.moduleOwner);
        }
        draggedNodeIdx = -1;
        repaint();
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int hit = findNodeAt(e.position);
        if (activeTab == 1)
            return; // M02 has no editable curve

        if (hit >= 0 && countNodesOwnedBy(nodes[static_cast<size_t>(hit)].moduleOwner) > 2)
        {
            const int owner = nodes[static_cast<size_t>(hit)].moduleOwner;
            nodes.erase(nodes.begin() + hit);
            hoveredNodeIdx = -1;
            publishModuleLut(owner);
        }
        else
        {
            const auto plot = getPlotRect();
            if (plot.contains(e.position))
            {
                const float nx = juce::jlimit(0.02f, 0.98f, (e.position.x - plot.getX()) / std::max(1.0f, plot.getWidth()));
                const float ny = juce::jlimit(0.04f, 0.96f, 1.0f - ((e.position.y - plot.getY()) / std::max(1.0f, plot.getHeight())));
                nodes.push_back({ nx, ny, activeTab });
                publishModuleLut(activeTab);
            }
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (cachedBackdrop.isValid())
            g.drawImageAt(cachedBackdrop, 0, 0);
        else
            g.fillAll(MergeColors::chassisDark);

        const auto bounds = getLocalBounds().toFloat();
        const float telemetryHeight = 28.0f;
        const auto telemetryArea = bounds.withTrimmedTop(bounds.getHeight() - telemetryHeight);
        const auto plotArea = getPlotRect();
        const float midY = plotArea.getCentreY();

        // Incoming Waveform Silhouette
        wavePath.clear();
        wavePath.startNewSubPath(plotArea.getX(), midY);
        for (int i = 0; i < historySize; ++i)
        {
            const int idx = (historyWriteIdx + i) % historySize;
            const float px = plotArea.getX() + (static_cast<float>(i) / (historySize - 1)) * plotArea.getWidth();
            const float amp = juce::jlimit(0.0f, 1.0f, waveformHistory[static_cast<size_t>(idx)]) * (plotArea.getHeight() * 0.44f);
            wavePath.lineTo(px, midY - amp);
        }
        for (int i = historySize - 1; i >= 0; --i)
        {
            const int idx = (historyWriteIdx + i) % historySize;
            const float px = plotArea.getX() + (static_cast<float>(i) / (historySize - 1)) * plotArea.getWidth();
            const float amp = juce::jlimit(0.0f, 1.0f, waveformHistory[static_cast<size_t>(idx)]) * (plotArea.getHeight() * 0.44f);
            wavePath.lineTo(px, midY + amp);
        }
        wavePath.closeSubPath();
        g.setColour(juce::Colour(0xff64748b).withAlpha(0.22f));
        g.fillPath(wavePath);

        // Module 03: Sidechain Pump Curve (Magenta)
        {
            const float w = tabWeights[2];
            const float alpha = 0.58f + 0.42f * w;
            pumpPath.clear();
            const bool customM3 = curveLut.isCustomEnabled(2);
            for (int s = 0; s <= 120; ++s)
            {
                const float xNorm = static_cast<float>(s) / 120.0f;
                const float env = customM3
                    ? curveLut.sample(2, xNorm)
                    : SidechainPumpEngine::evaluatePumpCurve(std::fmod(xNorm * 4.0f, 1.0f));
                const float ducked = 1.0f - (1.0f - env) * m3Sensitivity;
                const float px = plotArea.getX() + xNorm * plotArea.getWidth();
                const float py = midY + (1.0f - ducked) * (plotArea.getHeight() * 0.42f);
                if (s == 0) pumpPath.startNewSubPath(px, py);
                else        pumpPath.lineTo(px, py);
            }
            g.setColour(MergeColors::magentaM03.withAlpha(alpha * 0.22f));
            g.strokePath(pumpPath, juce::PathStrokeType(5.2f + 1.4f * w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(MergeColors::magentaM03.withAlpha(alpha));
            g.strokePath(pumpPath, juce::PathStrokeType(1.7f + 1.0f * w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            if (haloPhaseM3 > 0.0f)
            {
                const float ease = 1.0f - std::pow(1.0f - haloPhaseM3, 3.0f);
                const float fade = std::pow(1.0f - haloPhaseM3, 2.0f);
                const float hx = plotArea.getX() + latestFrame.m3Phase * plotArea.getWidth();
                const float hy = midY + (plotArea.getHeight() * 0.36f) * m3Sensitivity;
                const float r = 8.0f + ease * 32.0f;
                g.setColour(MergeColors::magentaM03.withAlpha(fade * 0.65f));
                g.drawEllipse(hx - r, hy - r, r * 2.0f, r * 2.0f, 2.0f);
            }
        }

        // Module 01: Time & Gate Spline + Cursor (Cyan)
        {
            const float w = tabWeights[0];
            const float alpha = 0.58f + 0.42f * w;
            timePath.clear();
            const bool customM1 = curveLut.isCustomEnabled(0);
            for (int s = 0; s <= 120; ++s)
            {
                const float xNorm = static_cast<float>(s) / 120.0f;
                const double offset = customM1
                    ? static_cast<double>(curveLut.sample(0, xNorm)) * 0.5
                    : TimeGateEngine::evaluateTimeOffset(xNorm, m1Pattern);
                const float px = plotArea.getX() + xNorm * plotArea.getWidth();
                const float py = midY - static_cast<float>(offset) * (plotArea.getHeight() * 0.72f);
                if (s == 0) timePath.startNewSubPath(px, py);
                else        timePath.lineTo(px, py);
            }
            g.setColour(MergeColors::cyanM01.withAlpha(alpha * 0.22f));
            g.strokePath(timePath, juce::PathStrokeType(5.2f + 1.5f * w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour(MergeColors::cyanM01.withAlpha(alpha));
            g.strokePath(timePath, juce::PathStrokeType(1.7f + 1.1f * w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const float cursorX = plotArea.getX() + latestFrame.m1CursorPhase * plotArea.getWidth();
            g.setColour(MergeColors::cyanM01.withAlpha(0.75f));
            g.drawVerticalLine(static_cast<int>(cursorX), plotArea.getY(), plotArea.getBottom());

            if (haloPhaseM1 > 0.0f)
            {
                const float ease = 1.0f - std::pow(1.0f - haloPhaseM1, 3.0f);
                const float fade = std::pow(1.0f - haloPhaseM1, 2.0f);
                const float r = 8.0f + ease * 38.0f;
                g.setColour(MergeColors::cyanM01.withAlpha(fade * 0.70f));
                g.drawEllipse(cursorX - r, midY - r, r * 2.0f, r * 2.0f, 2.2f);
            }
        }

        // Module 02: Chord-to-Chord Gradient Pitch Voices + Exponential Halo FX
        {
            const auto srcCol = MergeColors::getChordColour(latestFrame.m2SourceChordRoot);
            const auto dstCol = MergeColors::getChordColour(latestFrame.m2TargetChordRoot);

            struct VoiceVis { float baseOffset; float deltaSt; };
            const std::array<VoiceVis, 4> voices = {{
                {  38.0f, 0.0f },
                {  12.0f, latestFrame.m2CurrentSemitones },
                { -12.0f, 0.0f },
                { -38.0f, latestFrame.m2CurrentSemitones * 0.66f }
            }};

            const float startX = plotArea.getX() + plotArea.getWidth() * 0.22f;
            const float endX   = plotArea.getX() + plotArea.getWidth() * 0.78f;

            for (const auto& v : voices)
            {
                const bool isMoving = std::abs(v.deltaSt) > 0.05f;
                const float opacity = isMoving ? 1.0f : 0.34f;
                const float strokeW = isMoving ? (2.4f + 0.8f * tabWeights[1]) : 1.4f;

                const float y0 = midY + v.baseOffset;
                const float y1 = y0 - v.deltaSt * 6.8f;

                voicePath.clear();
                voicePath.startNewSubPath(startX, y0);
                voicePath.cubicTo(startX + (endX - startX) * 0.45f, y0,
                                  startX + (endX - startX) * 0.55f, y1,
                                  endX, y1);

                juce::ColourGradient grad(srcCol.withAlpha(opacity), startX, y0,
                                          dstCol.withAlpha(opacity), endX, y1, false);
                if (isMoving)
                {
                    g.setColour(dstCol.withAlpha(0.22f));
                    g.strokePath(voicePath, juce::PathStrokeType(strokeW + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                g.setGradientFill(grad);
                g.strokePath(voicePath, juce::PathStrokeType(strokeW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                g.setColour(dstCol.withAlpha(opacity));
                g.fillEllipse(endX - 4.0f, y1 - 4.0f, 8.0f, 8.0f);

                if (isMoving && (latestFrame.m2SustainActive || haloPhaseM2 > 0.0f))
                {
                    const float p = (haloPhaseM2 > 0.0f) ? haloPhaseM2 : (latestFrame.m2SwayProgress * 0.5f);
                    const float ease = 1.0f - std::pow(1.0f - p, 3.0f);
                    const float fade = std::pow(1.0f - p, 2.0f);

                    for (int ring = 1; ring <= 3; ++ring)
                    {
                        const float r = 7.0f + ring * 10.0f * ease;
                        g.setColour(dstCol.withAlpha(fade * 0.52f));
                        g.drawEllipse(endX - r, y1 - r, r * 2.0f, r * 2.0f, 1.6f);
                    }
                }
            }
        }

        // Interactive Draggable Spline Nodes
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
        {
            const auto& n = nodes[static_cast<size_t>(i)];
            const bool isHighlighted = (i == hoveredNodeIdx || i == draggedNodeIdx);
            if (n.moduleOwner != activeTab && !isHighlighted)
                continue;

            const juce::Colour col = (n.moduleOwner == 0) ? MergeColors::cyanM01
                                   : (n.moduleOwner == 1) ? MergeColors::amberM02
                                                          : MergeColors::magentaM03;
            const float nx = plotArea.getX() + n.normX * plotArea.getWidth();
            const float ny = plotArea.getY() + (1.0f - n.normY) * plotArea.getHeight();
            const float r  = isHighlighted ? 6.5f : 4.8f;

            if (isHighlighted)
            {
                g.setColour(col.withAlpha(0.28f));
                g.fillEllipse(nx - 12.0f, ny - 12.0f, 24.0f, 24.0f);
            }

            g.setColour(MergeColors::scopeGlassBg);
            g.fillEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f);
            g.setColour(col);
            g.drawEllipse(nx - r, ny - r, r * 2.0f, r * 2.0f, 2.0f);

            if (isHighlighted)
            {
                const float stVal = (n.normY - 0.5f) * 24.0f;
                const float dbVal = (n.normY - 1.0f) * 48.0f;
                const juce::String tip = (n.moduleOwner == 1)
                    ? ((stVal >= 0.0f ? "+" : "") + juce::String(stVal, 1) + " st")
                    : (juce::String(dbVal, 1) + " dB");

                auto tipBox = juce::Rectangle<float>(nx - 36.0f, ny - 30.0f, 72.0f, 18.0f);
                g.setColour(juce::Colour(0xff0d1117).withAlpha(0.94f));
                g.fillRoundedRectangle(tipBox, 4.0f);
                g.setColour(col);
                g.drawRoundedRectangle(tipBox, 4.0f, 1.0f);
                g.setColour(juce::Colours::white);
                g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::bold));
                g.drawText(tip, tipBox.toNearestInt(), juce::Justification::centred, false);
            }
        }

        // Live Telemetry Readout Pills Below Glass
        const float pillWidth = (telemetryArea.getWidth() - 16.0f) / 3.0f;
        auto drawPill = [&](int idx, juce::Colour col, const juce::String& text)
        {
            const auto pillRect = juce::Rectangle<float>(
                telemetryArea.getX() + static_cast<float>(idx) * (pillWidth + 8.0f),
                telemetryArea.getY(),
                pillWidth,
                telemetryArea.getHeight());

            g.setColour(col.withAlpha(0.10f));
            g.fillRoundedRectangle(pillRect, 4.0f);
            g.setColour(col.withAlpha(0.45f));
            g.drawRoundedRectangle(pillRect, 4.0f, 1.0f);

            g.setColour(col.brighter(0.25f));
            g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 10.0f, juce::Font::bold));
            g.drawFittedText(text, pillRect.toNearestInt().reduced(8, 0), juce::Justification::centredLeft, 1);
        };

        static const char* noteNames[12] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
        const juce::String m1CustomTag = curveLut.isCustomEnabled(0) ? " | CUSTOM" : "";
        const juce::String m3CustomTag = curveLut.isCustomEnabled(2) ? " | CUSTOM" : "";

        drawPill(0, MergeColors::cyanM01, "[M01 TIME] OFFSET: " + juce::String(latestFrame.m1OffsetMs, 0) + "ms | "
                                         + (latestFrame.m1TransientFired ? "TRANSIENT: TRIG" : "GRID LOCKED") + m1CustomTag);
        drawPill(1, MergeColors::getChordColour(latestFrame.m2TargetChordRoot),
                    "[M02 PITCH] " + juce::String(noteNames[latestFrame.m2SourceChordRoot]) + " -> "
                                   + juce::String(noteNames[latestFrame.m2TargetChordRoot])
                                   + " (" + juce::String(latestFrame.m2CurrentSemitones, 1) + " st)");
        drawPill(2, MergeColors::magentaM03, "[M03 PUMP] PEAK GR: " + juce::String(latestFrame.m3GainReductionDb, 1) + " dB" + m3CustomTag);
    }

private:
    void publishModuleLut(int moduleIndex)
    {
        if (onNodesEdited)
            onNodesEdited(nodes, moduleIndex);
    }

    int countNodesOwnedBy(int owner) const noexcept
    {
        int count = 0;
        for (const auto& n : nodes)
            if (n.moduleOwner == owner)
                ++count;
        return count;
    }

    void rebuildCachedBackdrop()
    {
        const int w = getWidth();
        const int h = getHeight();
        if (w <= 0 || h <= 0)
            return;

        cachedBackdrop = juce::Image(juce::Image::RGB, w, h, true);
        juce::Graphics g(cachedBackdrop);
        g.fillAll(MergeColors::chassisDark);

        const auto bounds = getLocalBounds().toFloat();
        const auto glassArea = bounds.withTrimmedBottom(34.0f);
        const auto plotArea = getPlotRect();

        g.setColour(MergeColors::scopeGlassBg);
        g.fillRoundedRectangle(glassArea, 6.0f);

        static const char* beatLabels[8]  = { "1.1", "1.2", "1.3", "1.4", "2.1", "2.2", "2.3", "2.4" };
        static const char* dbLabels[5]    = { "0 dB", "-12 dB", "-24 dB", "-36 dB", "-48 dB" };
        static const char* pitchLabels[5] = { "+12 st", "+6 st", "0 st", "-6 st", "-12 st" };

        g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
        for (int col = 0; col < 8; ++col)
        {
            const float gx = plotArea.getX() + (plotArea.getWidth() * static_cast<float>(col)) / 8.0f;
            g.setColour(juce::Colours::white.withAlpha(col % 4 == 0 ? 0.11f : 0.05f));
            g.drawVerticalLine(static_cast<int>(gx), plotArea.getY(), plotArea.getBottom());

            g.setColour(MergeColors::textMuted.withAlpha(0.85f));
            g.drawText(beatLabels[col], static_cast<int>(gx) + 3, static_cast<int>(plotArea.getBottom()) + 2,
                       32, 14, juce::Justification::centredLeft, false);
        }

        for (int row = 0; row < 5; ++row)
        {
            const float gy = plotArea.getY() + (plotArea.getHeight() * static_cast<float>(row)) / 4.0f;
            g.setColour(juce::Colours::white.withAlpha(row == 2 ? 0.14f : 0.05f));
            g.drawHorizontalLine(static_cast<int>(gy), plotArea.getX(), plotArea.getRight());

            g.setColour(MergeColors::textMuted.withAlpha(0.80f));
            g.drawText(dbLabels[row], static_cast<int>(glassArea.getX()) + 6, static_cast<int>(gy) - 7,
                       42, 14, juce::Justification::centredLeft, false);

            g.setColour(MergeColors::amberM02.withAlpha(0.75f));
            g.drawText(pitchLabels[row], static_cast<int>(plotArea.getRight()) + 4, static_cast<int>(gy) - 7,
                       42, 14, juce::Justification::centredLeft, false);
        }

        juce::ColourGradient topVignette(juce::Colours::black.withAlpha(0.55f), 0.0f, glassArea.getY(),
                                         juce::Colours::transparentBlack, 0.0f, glassArea.getY() + 20.0f, false);
        g.setGradientFill(topVignette);
        g.fillRoundedRectangle(glassArea, 6.0f);

        juce::ColourGradient bottomVignette(juce::Colours::transparentBlack, 0.0f, glassArea.getBottom() - 14.0f,
                                            juce::Colours::black.withAlpha(0.32f), 0.0f, glassArea.getBottom(), false);
        g.setGradientFill(bottomVignette);
        g.fillRoundedRectangle(glassArea, 6.0f);

        juce::Path sheen;
        sheen.startNewSubPath(glassArea.getX() + glassArea.getWidth() * 0.58f, glassArea.getY());
        sheen.lineTo(glassArea.getRight(), glassArea.getY());
        sheen.lineTo(glassArea.getRight(), glassArea.getY() + glassArea.getHeight() * 0.62f);
        sheen.closeSubPath();
        juce::ColourGradient sheenGrad(juce::Colours::white.withAlpha(0.055f), glassArea.getRight(), glassArea.getY(),
                                       juce::Colours::transparentWhite, glassArea.getX() + glassArea.getWidth() * 0.65f, glassArea.getCentreY(), false);
        g.setGradientFill(sheenGrad);
        g.fillPath(sheen);

        g.setColour(juce::Colour(0xff07090d));
        g.drawRoundedRectangle(glassArea.expanded(1.0f), 7.0f, 1.5f);
        g.setColour(juce::Colour(0xff383f4a));
        g.drawRoundedRectangle(glassArea, 6.0f, 1.4f);
    }

    juce::Rectangle<float> getPlotRect() const noexcept
    {
        return getLocalBounds().toFloat().withTrimmedBottom(34.0f).reduced(50.0f, 14.0f);
    }

    int findNodeAt(juce::Point<float> pos) const noexcept
    {
        const auto plot = getPlotRect();
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
        {
            const auto& n = nodes[static_cast<size_t>(i)];
            if (n.moduleOwner != activeTab)
                continue;
            const float nx = plot.getX() + n.normX * plot.getWidth();
            const float ny = plot.getY() + (1.0f - n.normY) * plot.getHeight();
            if (pos.getDistanceFrom({ nx, ny }) <= 12.0f)
                return i;
        }
        return -1;
    }

    DoubleBufferedCurveLut& curveLut;
    juce::Image cachedBackdrop;
    juce::Path wavePath, timePath, pumpPath, voicePath;

    static constexpr int historySize = 180;
    std::array<float, historySize> waveformHistory{};
    int historyWriteIdx = 0;

    std::vector<ScopeSplineNode> nodes;
    ScopeSplineNode preDragNodeState{};
    int hoveredNodeIdx = -1;
    int draggedNodeIdx = -1;

    TelemetryFrame latestFrame{};
    int activeTab = 1;
    std::array<float, 3> tabWeights{ 0.0f, 1.0f, 0.0f };
    int m1Pattern = 1;
    float m3Sensitivity = 0.80f;

    bool prevSustainActive = false;
    float haloPhaseM1 = 0.0f;
    float haloPhaseM2 = 0.0f;
    float haloPhaseM3 = 0.0f;
};
