#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <algorithm>
#include <vector>

// Editable curve node (owned by the processor so it is saved with the project).
struct ScopeSplineNode
{
    float normX = 0.5f;
    float normY = 0.5f;
    int moduleOwner = 0; // 0 = M01 time curve, 2 = M03 pump curve
};

inline std::vector<ScopeSplineNode> defaultSplineNodes()
{
    return {
        { 0.125f, 0.72f, 0 }, { 0.375f, 0.30f, 0 },
        { 0.250f, 0.22f, 2 }, { 0.550f, 0.68f, 2 }
    };
}

struct TelemetryFrame
{
    float waveformPeak = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float cpuLoadPercent = 0.0f;

    float m1CursorPhase = 0.0f;
    float m1OffsetMs = 0.0f;
    bool  m1TransientFired = false;

    float m2SwayProgress = 0.0f;
    float m2CurrentSemitones = 0.0f;
    int   m2SourceChordRoot = 0;
    int   m2TargetChordRoot = 0;
    bool  m2SustainActive = false;

    float m3GainReductionDb = 0.0f;
    float m3Phase = 0.0f;

    bool  midiNotesActive = false;
    bool  extSidechainActive = false;
};

class LockFreeTelemetryBuffer
{
public:
    static constexpr int capacity = 256;

    void push(const TelemetryFrame& frame) noexcept
    {
        int start1, size1, start2, size2;
        fifo.prepareToWrite(1, start1, size1, start2, size2);
        if (size1 > 0)
        {
            buffer[static_cast<size_t>(start1)] = frame;
            fifo.finishedWrite(1);
        }
    }

    bool popLatest(TelemetryFrame& outFrame) noexcept
    {
        const int numReady = fifo.getNumReady();
        if (numReady <= 0)
            return false;

        int start1, size1, start2, size2;
        fifo.prepareToRead(numReady, start1, size1, start2, size2);
        if (size2 > 0)
            outFrame = buffer[static_cast<size_t>(start2 + size2 - 1)];
        else if (size1 > 0)
            outFrame = buffer[static_cast<size_t>(start1 + size1 - 1)];

        fifo.finishedRead(numReady);
        return true;
    }

private:
    juce::AbstractFifo fifo{ capacity };
    std::array<TelemetryFrame, capacity> buffer{};
};

// Turns a set of editable nodes into a baked LUT. Returns false when the module has < 2 nodes.
inline bool bakeSplineNodesToLut(const std::vector<ScopeSplineNode>& nodes, int moduleIndex,
                                 std::array<float, 256>& baked)
{
    std::vector<ScopeSplineNode> modNodes;
    for (const auto& n : nodes)
        if (n.moduleOwner == moduleIndex)
            modNodes.push_back(n);

    if (modNodes.size() < 2)
        return false;

    std::sort(modNodes.begin(), modNodes.end(),
              [](const ScopeSplineNode& a, const ScopeSplineNode& b) { return a.normX < b.normX; });

    const int lutSize = static_cast<int>(baked.size());
    for (int i = 0; i < lutSize; ++i)
    {
        const float x = static_cast<float>(i) / static_cast<float>(lutSize - 1);
        if (x <= modNodes.front().normX)
        {
            baked[static_cast<size_t>(i)] = modNodes.front().normY;
        }
        else if (x >= modNodes.back().normX)
        {
            baked[static_cast<size_t>(i)] = modNodes.back().normY;
        }
        else
        {
            for (size_t k = 0; k + 1 < modNodes.size(); ++k)
            {
                if (x >= modNodes[k].normX && x <= modNodes[k + 1].normX)
                {
                    const float span = std::max(1.0e-4f, modNodes[k + 1].normX - modNodes[k].normX);
                    const float t = (x - modNodes[k].normX) / span;
                    const float smooth = t * t * (3.0f - 2.0f * t);
                    baked[static_cast<size_t>(i)] = modNodes[k].normY * (1.0f - smooth) + modNodes[k + 1].normY * smooth;
                    break;
                }
            }
        }
    }
    return true;
}

// Wait-free (for the audio thread) triple buffer per module.
//  * Writer side (message thread / state loading): updateModuleCurve / setCustomEnabled,
//    serialised by a SpinLock that the audio thread never touches.
//  * Audio thread: call acquireAudioSnapshot() once per block, then use the *Audio accessors.
//  * GUI thread: isCustomEnabled() / sample() read the writer-side mirror under the same SpinLock.
class DoubleBufferedCurveLut
{
public:
    static constexpr int lutSize = 256;

    DoubleBufferedCurveLut()
    {
        for (int m = 0; m < 3; ++m)
        {
            const float fill = (m == 2) ? 1.0f : 0.0f;
            guiTable[static_cast<size_t>(m)].fill(fill);
            for (int b = 0; b < 3; ++b)
            {
                tables[static_cast<size_t>(m)][static_cast<size_t>(b)].fill(fill);
                bankEnabled[static_cast<size_t>(m)][static_cast<size_t>(b)] = false;
            }
            audioBank[static_cast<size_t>(m)] = 0;
            writeBank[static_cast<size_t>(m)] = 2;
            shared[static_cast<size_t>(m)].store(1, std::memory_order_relaxed);
        }
    }

    // ----- writer / message-thread side -----
    void updateModuleCurve(int moduleIndex, const std::array<float, lutSize>& newValues, bool enableCustom) noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        const juce::SpinLock::ScopedLockType sl(writerLock);
        guiTable[m] = newValues;
        guiEnabled[m] = enableCustom;
        publishLocked(m);
    }

    void setCustomEnabled(int moduleIndex, bool enableCustom) noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        const juce::SpinLock::ScopedLockType sl(writerLock);
        guiEnabled[m] = enableCustom;
        publishLocked(m);
    }

    bool isCustomEnabled(int moduleIndex) const noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        const juce::SpinLock::ScopedLockType sl(writerLock);
        return guiEnabled[m];
    }

    float sample(int moduleIndex, double phase01) const noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        const juce::SpinLock::ScopedLockType sl(writerLock);
        return interpolate(guiTable[m], phase01);
    }

    // ----- audio-thread side -----
    void acquireAudioSnapshot() noexcept
    {
        for (size_t m = 0; m < 3; ++m)
        {
            if ((shared[m].load(std::memory_order_acquire) & kDirtyBit) != 0)
            {
                const int prev = shared[m].exchange(audioBank[m], std::memory_order_acq_rel);
                audioBank[m] = prev & kBankMask;
            }
        }
    }

    bool isCustomEnabledAudio(int moduleIndex) const noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        return bankEnabled[m][static_cast<size_t>(audioBank[m])];
    }

    float sampleAudio(int moduleIndex, double phase01) const noexcept
    {
        const auto m = static_cast<size_t>(juce::jlimit(0, 2, moduleIndex));
        return interpolate(tables[m][static_cast<size_t>(audioBank[m])], phase01);
    }

private:
    static constexpr int kBankMask = 0x03;
    static constexpr int kDirtyBit = 0x04;

    static float interpolate(const std::array<float, lutSize>& lut, double phase01) noexcept
    {
        const double clamped = std::clamp(phase01, 0.0, 1.0);
        const double scaled = clamped * static_cast<double>(lutSize - 1);
        const int i0 = static_cast<int>(scaled);
        const int i1 = std::min(lutSize - 1, i0 + 1);
        const float frac = static_cast<float>(scaled - static_cast<double>(i0));
        return lut[static_cast<size_t>(i0)] * (1.0f - frac) + lut[static_cast<size_t>(i1)] * frac;
    }

    void publishLocked(size_t m) noexcept
    {
        const auto wb = static_cast<size_t>(writeBank[m]);
        tables[m][wb] = guiTable[m];
        bankEnabled[m][wb] = guiEnabled[m];
        const int prev = shared[m].exchange(writeBank[m] | kDirtyBit, std::memory_order_acq_rel);
        writeBank[m] = prev & kBankMask;
    }

    std::array<std::array<std::array<float, lutSize>, 3>, 3> tables{};
    std::array<std::array<bool, 3>, 3> bankEnabled{};
    std::array<int, 3> audioBank{};
    std::array<int, 3> writeBank{};
    std::array<std::atomic<int>, 3> shared{};

    mutable juce::SpinLock writerLock;
    std::array<std::array<float, lutSize>, 3> guiTable{};
    std::array<bool, 3> guiEnabled{ false, false, false };
};
