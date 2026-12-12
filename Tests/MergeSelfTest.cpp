// Headless self-tests for the MERGE processor (no editor, no audio device).
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>
#include <random>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                         \
    do {                                                                         \
        ++checks;                                                                \
        if (!(cond)) { ++failures; std::printf("  FAIL: %s  (%s:%d)\n", msg, __FILE__, __LINE__); } \
    } while (0)

namespace
{
    void setParam(MergeAudioProcessor& p, const char* id, float realValue)
    {
        auto* prm = p.apvts.getParameter(id);
        jassert(prm != nullptr);
        prm->setValueNotifyingHost(prm->convertTo0to1(realValue));
    }

    void prepare(MergeAudioProcessor& p, double sr, int block)
    {
        p.setRateAndBufferSizeDetails(sr, block);
        p.prepareToPlay(sr, block);
    }

    std::vector<float> makeNoise(int n, float amp, unsigned seed = 1234)
    {
        std::mt19937 rng(seed);
        std::uniform_real_distribution<float> d(-amp, amp);
        std::vector<float> v(static_cast<size_t>(n));
        for (auto& s : v) s = d(rng);
        return v;
    }

    // renders mono-in-both-channels signal through the processor; returns the left channel
    std::vector<float> render(MergeAudioProcessor& p, const std::vector<float>& in, int block, bool bypassedCall = false)
    {
        std::vector<float> out(in.size());
        juce::MidiBuffer midi;
        for (size_t pos = 0; pos < in.size(); pos += static_cast<size_t>(block))
        {
            const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), in.size() - pos));
            juce::AudioBuffer<float> buf(2, n);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < n; ++i)
                    buf.setSample(ch, i, in[pos + static_cast<size_t>(i)] * (ch == 0 ? 1.0f : 0.5f));
            midi.clear();
            if (bypassedCall) p.processBlockBypassed(buf, midi);
            else              p.processBlock(buf, midi);
            for (int i = 0; i < n; ++i)
                out[pos + static_cast<size_t>(i)] = buf.getSample(0, i);
        }
        return out;
    }

    float maxDelayedError(const std::vector<float>& in, const std::vector<float>& out, int latency, size_t from)
    {
        float err = 0.0f;
        for (size_t n = from; n < in.size(); ++n)
            err = std::max(err, std::abs(out[n] - in[n - static_cast<size_t>(latency)]));
        return err;
    }

    bool allFinite(const std::vector<float>& v, float limit = 1.0e6f)
    {
        for (float s : v)
            if (!std::isfinite(s) || std::abs(s) > limit) return false;
        return true;
    }
}

static void testUnprepared()
{
    std::printf("[unprepared processBlock]\n");
    MergeAudioProcessor p;
    juce::AudioBuffer<float> buf(2, 256);
    auto noise = makeNoise(256, 0.5f);
    for (int i = 0; i < 256; ++i) { buf.setSample(0, i, noise[static_cast<size_t>(i)]); buf.setSample(1, i, noise[static_cast<size_t>(i)]); }
    juce::MidiBuffer midi;
    p.processBlock(buf, midi);
    float err = 0.0f;
    for (int i = 0; i < 256; ++i) err = std::max(err, std::abs(buf.getSample(0, i) - noise[static_cast<size_t>(i)]));
    CHECK(err == 0.0f, "unprepared processBlock leaves audio untouched");
}

static void testLatencyConstant()
{
    std::printf("[constant latency]\n");
    MergeAudioProcessor p;
    prepare(p, 48000.0, 512);
    const int L = p.getLatencySamples();
    CHECK(L == 1152, "latency is 24 ms at 48 kHz");

    auto sig = makeNoise(4800, 0.3f);
    for (int k = 0; k < 4; ++k)
    {
        setParam(p, MergeParams::m2PolyModeId, (k % 2) ? 1.0f : 0.0f);
        render(p, sig, 512);
        CHECK(p.getLatencySamples() == L, "latency unchanged after poly toggle");
    }
}

static void testNulls()
{
    std::printf("[bit-exact null / bypass]\n");
    const int block = 480;
    const auto sig = makeNoise(24000, 0.3f);

    auto run = [&](const char* name, auto configure, bool bypassedCall = false)
    {
        MergeAudioProcessor p;
        setParam(p, MergeParams::limiterOnId, 0.0f);
        configure(p);
        prepare(p, 48000.0, block);
        const auto out = render(p, sig, block, bypassedCall);
        const float err = maxDelayedError(sig, out, p.getLatencySamples(), 12000);
        std::printf("  %-34s max error %.3g\n", name, static_cast<double>(err));
        CHECK(err < 1.0e-6f, name);
    };

    run("host_bypass parameter", [](MergeAudioProcessor& p) { setParam(p, MergeParams::hostBypassId, 1.0f); });
    run("processBlockBypassed()", [](MergeAudioProcessor&) {}, true);
    run("master_mix = 0", [](MergeAudioProcessor& p) { setParam(p, MergeParams::masterMixId, 0.0f); });
    run("all modules bypassed", [](MergeAudioProcessor& p)
    {
        setParam(p, MergeParams::m1BypassId, 1.0f);
        setParam(p, MergeParams::m2BypassId, 1.0f);
        setParam(p, MergeParams::m3BypassId, 1.0f);
    });
    run("M01 bypassed, M02/M03 mix=0", [](MergeAudioProcessor& p)
    {
        setParam(p, MergeParams::m1BypassId, 1.0f);
        setParam(p, MergeParams::m2MixId, 0.0f);
        setParam(p, MergeParams::m3MixId, 0.0f);
        setParam(p, MergeParams::m3SubSafeId, 0.0f);
    });
    run("M02 bypassed, M01/M03 mix=0", [](MergeAudioProcessor& p)
    {
        setParam(p, MergeParams::m2BypassId, 1.0f);
        setParam(p, MergeParams::m1MixId, 0.0f);
        setParam(p, MergeParams::m3MixId, 0.0f);
        setParam(p, MergeParams::m3SubSafeId, 0.0f);
    });
    run("M03 bypassed, M01/M02 mix=0", [](MergeAudioProcessor& p)
    {
        setParam(p, MergeParams::m3BypassId, 1.0f);
        setParam(p, MergeParams::m3SubSafeId, 2.0f);
        setParam(p, MergeParams::m1MixId, 0.0f);
        setParam(p, MergeParams::m2MixId, 0.0f);
    });
}

static void testCeiling()
{
    std::printf("[output ceiling]\n");
    MergeAudioProcessor p;
    setParam(p, MergeParams::limiterOnId, 1.0f);
    setParam(p, MergeParams::ceilingId, -3.0f);
    prepare(p, 48000.0, 512);

    std::vector<float> sig(48000);
    for (size_t i = 0; i < sig.size(); ++i)
        sig[i] = 8.0f * std::sin(0.05f * static_cast<float>(i)); // +18 dBFS
    const auto out = render(p, sig, 512);

    float peak = 0.0f;
    for (float s : out) peak = std::max(peak, std::abs(s));
    const float ceilingLin = juce::Decibels::decibelsToGain(-3.0f);
    std::printf("  peak %.5f, ceiling %.5f\n", static_cast<double>(peak), static_cast<double>(ceilingLin));
    CHECK(peak <= ceilingLin + 1.0e-5f, "output never exceeds the ceiling");
}

static void testStateRoundTrip()
{
    std::printf("[state round trip incl. custom curves]\n");
    auto customNodes = []
    {
        return std::vector<ScopeSplineNode>{ { 0.10f, 0.90f, 0 }, { 0.60f, 0.20f, 0 }, { 0.90f, 0.55f, 0 },
                                             { 0.05f, 0.10f, 2 }, { 0.50f, 0.95f, 2 } };
    };

    MergeAudioProcessor a;
    a.commitSplineEdit(customNodes(), 0);
    a.commitSplineEdit(customNodes(), 2);
    setParam(a, MergeParams::m3MixId, 1.0f);
    setParam(a, MergeParams::m3SensId, 1.0f);
    setParam(a, MergeParams::m1TrigModeId, 0.0f);
    setParam(a, MergeParams::limiterOnId, 0.0f);

    juce::MemoryBlock state;
    a.getStateInformation(state);

    MergeAudioProcessor b;
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(b.customCurveLut.isCustomEnabled(0), "M01 custom flag restored");
    CHECK(b.customCurveLut.isCustomEnabled(2), "M03 custom flag restored");
    CHECK(b.getSplineNodes().size() == customNodes().size(), "nodes restored");

    MergeAudioProcessor c; // plain defaults
    setParam(c, MergeParams::m3MixId, 1.0f);
    setParam(c, MergeParams::m3SensId, 1.0f);
    setParam(c, MergeParams::m1TrigModeId, 0.0f);
    setParam(c, MergeParams::limiterOnId, 0.0f);

    prepare(a, 48000.0, 512);
    prepare(b, 48000.0, 512);
    prepare(c, 48000.0, 512);
    const auto sig = makeNoise(60000, 0.3f);
    const auto outA = render(a, sig, 512);
    const auto outB = render(b, sig, 512);
    const auto outC = render(c, sig, 512);

    float diffAB = 0.0f, diffAC = 0.0f;
    for (size_t i = 0; i < sig.size(); ++i)
    {
        diffAB = std::max(diffAB, std::abs(outA[i] - outB[i]));
        diffAC = std::max(diffAC, std::abs(outA[i] - outC[i]));
    }
    std::printf("  A vs restored B: %.3g, A vs default C: %.3g\n", static_cast<double>(diffAB), static_cast<double>(diffAC));
    CHECK(diffAB == 0.0f, "restored state renders bit-identically");
    CHECK(diffAC > 1.0e-4f, "custom curves actually change the audio");

    // a state without curve data (v1 style) must clear stale custom curves
    MergeAudioProcessor d;
    juce::MemoryBlock v1;
    {
        std::unique_ptr<juce::XmlElement> xml(d.apvts.copyState().createXml());
        juce::AudioProcessor::copyXmlToBinary(*xml, v1);
    }
    b.setStateInformation(v1.getData(), static_cast<int>(v1.getSize()));
    CHECK(!b.customCurveLut.isCustomEnabled(0) && !b.customCurveLut.isCustomEnabled(2), "v1 state clears custom curves");
}

static void testNanRecovery()
{
    std::printf("[NaN / Inf recovery]\n");
    MergeAudioProcessor p;
    prepare(p, 48000.0, 512);

    juce::AudioBuffer<float> bad(2, 512);
    for (int i = 0; i < 512; ++i)
    {
        const float v = (i % 4 == 0) ? std::numeric_limits<float>::quiet_NaN()
                      : (i % 4 == 1) ? std::numeric_limits<float>::infinity()
                      : (i % 4 == 2) ? 1.0e30f : 0.2f;
        bad.setSample(0, i, v); bad.setSample(1, i, v);
    }
    juce::MidiBuffer midi;
    p.processBlock(bad, midi);

    std::vector<float> sine(24000);
    for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.5f * std::sin(0.05f * static_cast<float>(i));
    const auto out = render(p, sine, 512);
    CHECK(allFinite(out), "output finite after poisoned input");
    double energy = 0.0;
    for (size_t i = out.size() - 4800; i < out.size(); ++i) energy += static_cast<double>(out[i]) * static_cast<double>(out[i]);
    CHECK(energy > 1.0, "audio resumes after poisoned input");
}

static void testSweep()
{
    std::printf("[sample-rate / block-size sweep]\n");
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        for (int block : { 1, 17, 64, 512, 2048, 4096 })
        {
            MergeAudioProcessor p;
            prepare(p, sr, 256); // processing larger blocks exercises the chunk splitting
            const int total = std::max(8192, block * 2);
            const auto sig = makeNoise(total, 0.3f, static_cast<unsigned>(block));

            std::vector<float> out(sig.size());
            juce::MidiBuffer midi;
            for (int pos = 0; pos < total; pos += block)
            {
                const int n = std::min(block, total - pos);
                juce::AudioBuffer<float> buf(2, n);
                for (int i = 0; i < n; ++i) { buf.setSample(0, i, sig[static_cast<size_t>(pos + i)]); buf.setSample(1, i, sig[static_cast<size_t>(pos + i)]); }
                midi.clear();
                if (pos == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
                p.processBlock(buf, midi);
                for (int i = 0; i < n; ++i) out[static_cast<size_t>(pos + i)] = buf.getSample(0, i);
            }
            char msg[96];
            std::snprintf(msg, sizeof(msg), "finite output at %.0f Hz, block %d", sr, block);
            CHECK(allFinite(out, 64.0f), msg);
            CHECK(p.getLatencySamples() == static_cast<int>(std::round(0.024 * sr)), "latency matches rate");
        }
    }
}

static void testEngines()
{
    std::printf("[engine triggers]\n");
    {
        TimeGateEngine tg;
        tg.prepare(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        float phase = 0, off = 0; bool fired = false;

        juce::MidiBuffer none;
        buf.clear();
        tg.process(buf, nullptr, none, 0, 120.0, 4.0, 0.0, false, false, 0.5f, 1.0f, -18.0f, 1, 4.0f, 2, 0, false, phase, off, fired);
        CHECK(!fired, "MIDI Trig: no trigger without notes");

        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 100);
        buf.clear();
        tg.process(buf, nullptr, midi, 0, 120.0, 4.0, 0.0, false, false, 0.5f, 1.0f, -18.0f, 1, 4.0f, 2, 0, false, phase, off, fired);
        CHECK(fired, "MIDI Trig: note-on triggers");

        int triggers = 0;
        for (int k = 0; k < 4; ++k)
        {
            buf.clear();
            tg.process(buf, nullptr, none, 0, 120.0, 4.0, 0.0, false, false, 0.5f, 1.0f, -18.0f, 1, 4.0f, 3, 0, true, phase, off, fired);
            if (fired) ++triggers;
        }
        CHECK(triggers == 1, "Sustain Link triggers once per rising edge");
    }
    {
        ChordSwayEngine cs;
        cs.prepare(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        auto noise = makeNoise(512, 0.3f);
        float a, b; int c, d; bool e, midiActive = false;

        auto run = [&](const juce::MidiBuffer& m)
        {
            for (int i = 0; i < 512; ++i) { buf.setSample(0, i, noise[static_cast<size_t>(i)]); buf.setSample(1, i, noise[static_cast<size_t>(i)]); }
            cs.process(buf, m, 0, true, false, 0.7f, 1.0f, 0, 1, true, 0, 240.0f, true, a, b, c, d, e, midiActive);
        };

        juce::MidiBuffer on;
        on.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 0);
        on.addEvent(juce::MidiMessage::noteOn(1, 64, 0.8f), 0);
        run(on);
        CHECK(midiActive, "notes held after note-on");

        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        run(off);
        CHECK(!midiActive, "All Notes Off clears held notes");

        // steady tone must become a sustained note (the onset detector must not retrigger forever)
        bool sustained = false;
        juce::MidiBuffer none;
        for (int blockIdx = 0; blockIdx < 400 && !sustained; ++blockIdx)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float v = 0.5f * std::sin(0.06f * static_cast<float>(blockIdx * 512 + i));
                buf.setSample(0, i, v); buf.setSample(1, i, v);
            }
            cs.process(buf, none, 0, true, false, 1.0f, 1.0f, 0, 1, false, 0, 240.0f, true, a, b, c, d, e, midiActive);
            sustained = e;
        }
        CHECK(sustained, "steady tone reaches sustain");
    }
}

static void testAll6PermutationsPdc()
{
    std::printf("[all 6 chain permutations: exact 24 ms impulse PDC]\n");
    for (int order = 0; order < 6; ++order)
    {
        MergeAudioProcessor p;
        setParam(p, MergeParams::chainOrderId, static_cast<float>(order));
        setParam(p, MergeParams::limiterOnId, 0.0f);
        setParam(p, MergeParams::m1BypassId, 1.0f);
        setParam(p, MergeParams::m2BypassId, 1.0f);
        setParam(p, MergeParams::m3BypassId, 1.0f);
        prepare(p, 48000.0, 256);

        std::vector<float> impulse(4096, 0.0f);
        impulse[512] = 0.8f;
        const auto out = render(p, impulse, 256);

        int peakIdx = -1;
        float peakVal = 0.0f;
        for (int i = 0; i < static_cast<int>(out.size()); ++i)
        {
            if (std::abs(out[static_cast<size_t>(i)]) > peakVal)
            {
                peakVal = std::abs(out[static_cast<size_t>(i)]);
                peakIdx = i;
            }
        }
        const int expected = 512 + p.getLatencySamples();
        CHECK(peakIdx == expected && std::abs(peakVal - 0.8f) < 1.0e-5f, "exact 24 ms impulse alignment");
    }
}

static void testEditorSmoke()
{
    std::printf("[editor create/resize/destroy smoke test]\n");
    MergeAudioProcessor p;
    prepare(p, 48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    CHECK(ed != nullptr, "createEditor() returns valid editor");
    if (ed != nullptr)
    {
        ed->setSize(1280, 760);
        ed->resized();
        CHECK(ed->getWidth() == 1280 && ed->getHeight() == 760, "editor resized cleanly");
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    testUnprepared();
    testLatencyConstant();
    testNulls();
    testCeiling();
    testStateRoundTrip();
    testNanRecovery();
    testEngines();
    testAll6PermutationsPdc();
    testEditorSmoke();
    testSweep();

    std::printf("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
