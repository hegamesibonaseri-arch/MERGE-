#include "PluginProcessor.h"
#include "PluginEditor.h"

MergeAudioProcessor::MergeAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts(*this, nullptr, "MERGE_PARAMS", createParameterLayout())
{
    initDefaultSplines();
    cacheAtomicPointers();
    getStateInformation(abSlotState[0]);
    getStateInformation(abSlotState[1]);
    pushUndoSnapshot();
}

void MergeAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    setLatencySamples(engine.getTotalLatencySamples()); // Constant 24.0 ms PDC
}

bool MergeAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut)
        return false;
    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto scIn = layouts.getChannelSet(true, 1);
        if (!scIn.isDisabled()
            && scIn != juce::AudioChannelSet::mono()
            && scIn != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

juce::AudioProcessorParameter* MergeAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter("master_bypass");
}

void MergeAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    auto mainBuf = getBusBuffer(buffer, true, 0);
    engine.processBlockBypassed(mainBuf);
}

void MergeAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainBuf = getBusBuffer(buffer, true, 0);

    if (pMasterBypass->load(std::memory_order_relaxed) >= 0.5f)
    {
        engine.processBlockBypassed(mainBuf);
        return;
    }

    const juce::AudioBuffer<float>* scPtr = nullptr;
    juce::AudioBuffer<float> scBuf;
    if (getBusCount(true) > 1 && getBus(true, 1)->isEnabled())
    {
        scBuf = getBusBuffer(buffer, true, 1);
        if (scBuf.getNumChannels() > 0 && scBuf.getNumSamples() == mainBuf.getNumSamples())
            scPtr = &scBuf;
    }

    double hostBpm = 120.0;
    double hostPpq = 0.0;
    bool isPlaying = false;
    if (auto* ph = getPlayHead())
    {
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm(); bpm.hasValue() && *bpm >= 20.0 && *bpm <= 999.0)
                hostBpm = *bpm;
            if (auto ppq = pos->getPpqPosition(); ppq.hasValue())
                hostPpq = *ppq;
            isPlaying = pos->getIsPlaying();
        }
    }

    merge::dsp::MergeEngine::MasterParams p;
    p.routing        = static_cast<merge::dsp::MergeEngine::RoutingOrder>(static_cast<int>(pRouting->load()));
    p.inputTrimDb    = pInputTrim->load();
    p.masterMix      = pMasterMix->load();
    p.ceilingDbTP    = pCeiling->load();
    p.limiterEnabled = pLimiterOn->load() >= 0.5f;

    constexpr std::array<float, 4> kGridBars { 0.5f, 1.0f, 2.0f, 4.0f };
    constexpr std::array<float, 4> kRateBeats { 2.0f, 1.0f, 0.5f, 0.25f };

    p.m01.bypassed    = pM01Bypass->load() >= 0.5f;
    p.m01.mix         = pM01Mix->load();
    p.m01.sensitivity = pM01Sens->load();
    p.m01.thresholdDb = pM01Thresh->load();
    p.m01.deClickMs   = pM01DeClick->load();
    p.m01.gridBars    = kGridBars[static_cast<size_t>(std::clamp(static_cast<int>(pM01Grid->load()), 0, 3))];
    p.m01.triggerMode = static_cast<merge::dsp::TimeGateM01::TriggerMode>(std::clamp(static_cast<int>(pM01TrigMode->load()), 0, 3));
    p.m01.pattern     = static_cast<merge::dsp::TimeGateM01::Pattern>(std::clamp(static_cast<int>(pM01Pattern->load()), 0, 4));
    p.m01.hqResampler = pM01Hq->load() >= 0.5f;

    p.m02.bypassed      = pM02Bypass->load() >= 0.5f;
    p.m02.harmonicMix   = pM02Mix->load();
    p.m02.sensitivity   = pM02Sens->load();
    p.m02.glideSpeedMs  = pM02Glide->load();
    p.m02.rootKey       = std::clamp(static_cast<int>(pM02Key->load()), 0, 11);
    p.m02.scale         = static_cast<merge::dsp::ChordSwayPitchM02::ScaleType>(std::clamp(static_cast<int>(pM02Scale->load()), 0, 3));
    p.m02.midiFollow    = pM02MidiFollow->load() >= 0.5f;
    p.m02.polyChordMode = pM02Poly->load() >= 0.5f;
    p.m02.contour       = static_cast<merge::dsp::ChordSwayPitchM02::Contour>(std::clamp(static_cast<int>(pM02Contour->load()), 0, 3));

    p.m03.bypassed       = pM03Bypass->load() >= 0.5f;
    p.m03.mix            = pM03Mix->load();
    p.m03.sensitivity    = pM03Sens->load();
    p.m03.subDuck        = pM03SubDuck->load();
    p.m03.topDuck        = pM03TopDuck->load();
    p.m03.smoothingMs    = pM03Smooth->load();
    p.m03.rateBeats      = kRateBeats[static_cast<size_t>(std::clamp(static_cast<int>(pM03Rate->load()), 0, 3))];
    p.m03.crossoverIndex = std::clamp(static_cast<int>(pM03Crossover->load()), 0, 3);
    p.m03.useExternalSc  = (scPtr != nullptr) && (pM03ExtSc->load() >= 0.5f);

    engine.processBlock(mainBuf, scPtr, midiMessages, p, hostBpm, hostPpq, isPlaying);
}

void MergeAudioProcessor::setM01SplineNodes(const std::vector<SplineNode>& nodes, bool recordUndo)
{
    if (nodes.size() < 2) return;
    m01Nodes = nodes;
    engine.updateM01SplineFromUI(rasterizeSpline(m01Nodes));
    if (recordUndo) pushUndoSnapshot();
}

void MergeAudioProcessor::setM03SplineNodes(const std::vector<SplineNode>& nodes, bool recordUndo)
{
    if (nodes.size() < 2) return;
    m03Nodes = nodes;
    engine.updateM03SplineFromUI(rasterizeSpline(m03Nodes));
    if (recordUndo) pushUndoSnapshot();
}

void MergeAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    xml->setAttribute("stateVersion", kCurrentStateVersion);

    writeSplineToXml(*xml, "M01Spline", m01Nodes);
    writeSplineToXml(*xml, "M03Spline", m03Nodes);

    copyXmlToBinary(*xml, destData);
}

void MergeAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
        return;

    const int version = xml->getIntAttribute("stateVersion", 2);
    apvts.replaceState(juce::ValueTree::fromXml(*xml));

    if (version >= 2)
    {
        readSplineFromXml(*xml, "M01Spline", m01Nodes);
        readSplineFromXml(*xml, "M03Spline", m03Nodes);
        engine.updateM01SplineFromUI(rasterizeSpline(m01Nodes));
        engine.updateM03SplineFromUI(rasterizeSpline(m03Nodes));
    }
}

void MergeAudioProcessor::toggleAB()
{
    const int curIdx = slotBActive ? 1 : 0;
    const int nextIdx = 1 - curIdx;
    getStateInformation(abSlotState[curIdx]);
    slotBActive = !slotBActive;
    if (abSlotState[nextIdx].getSize() > 0)
        setStateInformation(abSlotState[nextIdx].getData(), static_cast<int>(abSlotState[nextIdx].getSize()));
}

void MergeAudioProcessor::pushUndoSnapshot()
{
    juce::MemoryBlock mb;
    getStateInformation(mb);
    if (undoIndex + 1 < static_cast<int>(undoStack.size()))
        undoStack.erase(undoStack.begin() + undoIndex + 1, undoStack.end());
    undoStack.push_back(std::move(mb));
    if (undoStack.size() > kMaxUndoSteps)
        undoStack.pop_front();
    undoIndex = static_cast<int>(undoStack.size()) - 1;
}

void MergeAudioProcessor::undoUI()
{
    if (undoIndex > 0)
    {
        --undoIndex;
        const auto& mb = undoStack[static_cast<size_t>(undoIndex)];
        setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    }
}

void MergeAudioProcessor::redoUI()
{
    if (undoIndex + 1 < static_cast<int>(undoStack.size()))
    {
        ++undoIndex;
        const auto& mb = undoStack[static_cast<size_t>(undoIndex)];
        setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
    }
}

const juce::String MergeAudioProcessor::getProgramName(int index)
{
    static const std::array<const char*, 12> kNames {{
        "[Hybrid] Harmonic Drift & Pump",
        "[Hybrid] Sustain Stutter Bloom",
        "[Hybrid] Velvet Tape & Sidechain",
        "[Pitch] Neo-Soul Chord Glide",
        "[Pitch] Pedal Steel Anticipation",
        "[Pitch] Octave Shimmer Swell",
        "[Time] 1/16 Transient Stutter",
        "[Time] End-of-Bar Tape-Stop",
        "[Time] Half-Speed Trap Flip",
        "[Pump] Sub-Safe House Duck",
        "[Pump] Heavy Festival Pump",
        "[Pump] UK Garage 2-Step Bounce"
    }};
    if (index >= 0 && index < 12)
        return kNames[static_cast<size_t>(index)];
    return {};
}

void MergeAudioProcessor::setCurrentProgram(int index)
{
    currentProgram = std::clamp(index, 0, 11);

    auto setParam = [this](const juce::String& id, float plainVal)
    {
        if (auto* param = apvts.getParameter(id))
            param->setValueNotifyingHost(param->convertTo0to1(plainVal));
    };

    // Reset baseline defaults
    setParam("input_trim", 0.0f);
    setParam("master_mix", 1.0f);
    setParam("ceiling", -0.3f);
    setParam("limiter_on", 1.0f);

    setParam("m01_bypass", 0.0f); setParam("m01_mix", 1.0f); setParam("m01_sens", 0.5f);
    setParam("m01_thresh", -24.0f); setParam("m01_declick", 4.0f);
    setParam("m01_grid", 1.0f); setParam("m01_trig_mode", 0.0f); setParam("m01_pattern", 0.0f); setParam("m01_hq", 1.0f);

    setParam("m02_bypass", 0.0f); setParam("m02_mix", 0.5f); setParam("m02_sens", 0.6f);
    setParam("m02_glide", 250.0f); setParam("m02_key", 0.0f); setParam("m02_scale", 1.0f);
    setParam("m02_midi_follow", 1.0f); setParam("m02_poly", 1.0f); setParam("m02_contour", 0.0f);

    setParam("m03_bypass", 0.0f); setParam("m03_mix", 1.0f); setParam("m03_sens", 0.8f);
    setParam("m03_sub_duck", 0.25f); setParam("m03_top_duck", 1.0f); setParam("m03_smooth", 2.0f);
    setParam("m03_rate", 1.0f); setParam("m03_crossover", 2.0f); setParam("m03_ext_sc", 0.0f);

    int routingIdx = 0;
    switch (currentProgram)
    {
        case 0: // [Hybrid] Harmonic Drift & Pump (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m01_mix", 0.45f); setParam("m01_pattern", 0.0f);
            setParam("m02_mix", 0.55f); setParam("m02_contour", 0.0f);
            setParam("m03_sens", 0.70f); setParam("m03_rate", 1.0f);
            break;
        case 1: // [Hybrid] Sustain Stutter Bloom (M2 -> M1 -> M3)
            routingIdx = 2;
            setParam("m01_pattern", 1.0f); setParam("m01_trig_mode", 3.0f); setParam("m01_mix", 0.75f);
            setParam("m02_mix", 0.65f); setParam("m02_glide", 320.0f); setParam("m02_contour", 0.0f);
            setParam("m03_sens", 0.55f); setParam("m03_rate", 1.0f);
            break;
        case 2: // [Hybrid] Velvet Tape & Sidechain (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m01_pattern", 2.0f); setParam("m01_grid", 2.0f); setParam("m01_mix", 0.60f);
            setParam("m02_mix", 0.40f); setParam("m02_contour", 3.0f);
            setParam("m03_sens", 0.75f); setParam("m03_sub_duck", 0.20f);
            break;
        case 3: // [Pitch] Neo-Soul Chord Glide (M2 -> M1 -> M3)
            routingIdx = 2;
            setParam("m01_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m02_mix", 0.65f); setParam("m02_sens", 0.72f); setParam("m02_glide", 380.0f);
            setParam("m02_scale", 2.0f); setParam("m02_contour", 0.0f); setParam("m02_poly", 1.0f);
            break;
        case 4: // [Pitch] Pedal Steel Anticipation (M2 -> M1 -> M3)
            routingIdx = 2;
            setParam("m01_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m02_mix", 0.70f); setParam("m02_sens", 0.80f); setParam("m02_glide", 220.0f);
            setParam("m02_scale", 0.0f); setParam("m02_contour", 1.0f); setParam("m02_poly", 0.0f);
            break;
        case 5: // [Pitch] Octave Shimmer Swell (M2 -> M3 -> M1)
            routingIdx = 3;
            setParam("m01_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m02_mix", 0.55f); setParam("m02_sens", 0.85f); setParam("m02_glide", 520.0f);
            setParam("m02_scale", 3.0f); setParam("m02_contour", 2.0f);
            break;
        case 6: // [Time] 1/16 Transient Stutter (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m02_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m01_pattern", 1.0f); setParam("m01_trig_mode", 1.0f); setParam("m01_sens", 0.75f);
            setParam("m01_grid", 1.0f); setParam("m01_mix", 1.0f);
            break;
        case 7: // [Time] End-of-Bar Tape-Stop (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m02_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m01_pattern", 2.0f); setParam("m01_trig_mode", 0.0f);
            setParam("m01_grid", 1.0f); setParam("m01_mix", 1.0f);
            break;
        case 8: // [Time] Half-Speed Trap Flip (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m02_bypass", 1.0f); setParam("m03_bypass", 1.0f);
            setParam("m01_pattern", 0.0f); setParam("m01_trig_mode", 0.0f);
            setParam("m01_grid", 2.0f); setParam("m01_mix", 0.85f);
            break;
        case 9: // [Pump] Sub-Safe House Duck (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m01_bypass", 1.0f); setParam("m02_bypass", 1.0f);
            setParam("m03_sens", 0.82f); setParam("m03_rate", 1.0f); setParam("m03_crossover", 2.0f);
            setParam("m03_sub_duck", 0.15f); setParam("m03_top_duck", 1.0f);
            break;
        case 10: // [Pump] Heavy Festival Pump (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m01_bypass", 1.0f); setParam("m02_bypass", 1.0f);
            setParam("m03_sens", 0.98f); setParam("m03_rate", 1.0f); setParam("m03_crossover", 0.0f);
            setParam("m03_sub_duck", 1.0f); setParam("m03_top_duck", 1.0f);
            break;
        case 11: // [Pump] UK Garage 2-Step Bounce (M1 -> M2 -> M3)
            routingIdx = 0;
            setParam("m01_bypass", 1.0f); setParam("m02_bypass", 1.0f);
            setParam("m03_sens", 0.78f); setParam("m03_rate", 2.0f); setParam("m03_crossover", 1.0f);
            setParam("m03_sub_duck", 0.30f); setParam("m03_top_duck", 0.90f);
            break;
    }

    setParam("routing", static_cast<float>(routingIdx));
    pushUndoSnapshot();
}

juce::AudioProcessorEditor* MergeAudioProcessor::createEditor()
{
    return new MergeAudioProcessorEditor(*this);
}

std::array<float, 512> MergeAudioProcessor::rasterizeSpline(const std::vector<SplineNode>& nodes) noexcept
{
    std::array<float, 512> lut {};
    if (nodes.size() < 2) return lut;

    size_t seg = 0;
    for (size_t i = 0; i < 512; ++i)
    {
        const float x = static_cast<float>(i) / 511.0f;
        while (seg + 2 < nodes.size() && x > nodes[seg + 1].x)
            ++seg;

        const auto& a = nodes[seg];
        const auto& b = nodes[seg + 1];
        const float span = std::max(1e-5f, b.x - a.x);
        const float u = std::clamp((x - a.x) / span, 0.0f, 1.0f);
        const float gamma = std::pow(2.0f, std::clamp(a.tension, -2.0f, 2.0f));
        lut[i] = std::clamp(a.y + (b.y - a.y) * std::pow(u, gamma), 0.0f, 1.0f);
    }
    return lut;
}

void MergeAudioProcessor::writeSplineToXml(juce::XmlElement& parent, const juce::String& tag,
                                           const std::vector<SplineNode>& nodes)
{
    auto* el = parent.createNewChildElement(tag);
    for (const auto& n : nodes)
    {
        auto* pt = el->createNewChildElement("Node");
        pt->setAttribute("x", n.x);
        pt->setAttribute("y", n.y);
        pt->setAttribute("t", n.tension);
    }
}

void MergeAudioProcessor::readSplineFromXml(const juce::XmlElement& parent, const juce::String& tag,
                                            std::vector<SplineNode>& nodes)
{
    if (auto* el = parent.getChildByName(tag))
    {
        std::vector<SplineNode> loaded;
        for (auto* pt : el->getChildIterator())
            loaded.push_back({ static_cast<float>(pt->getDoubleAttribute("x", 0.0)),
                               static_cast<float>(pt->getDoubleAttribute("y", 0.0)),
                               static_cast<float>(pt->getDoubleAttribute("t", 0.0)) });
        if (loaded.size() >= 2)
            nodes = std::move(loaded);
    }
}

void MergeAudioProcessor::initDefaultSplines()
{
    m01Nodes = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.5f, 0.0f } };
    m03Nodes = { { 0.0f, 1.0f, 1.1f }, { 1.0f, 0.0f, 0.0f } };
    engine.updateM01SplineFromUI(rasterizeSpline(m01Nodes));
    engine.updateM03SplineFromUI(rasterizeSpline(m03Nodes));
}

juce::AudioProcessorValueTreeState::ParameterLayout MergeAudioProcessor::createParameterLayout()
{
    auto pctAttrs = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::lround(v * 100.0f))) + "%"; });
    auto dbAttrs = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return juce::String(v, 1) + " dB"; });
    auto msAttrs = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return juce::String(v, 1) + " ms"; });
    auto msIntAttrs = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float v, int) { return juce::String(static_cast<int>(std::lround(v))) + " ms"; });

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterBool>("master_bypass", "Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterInt>("routing", "Routing", 0, 5, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("input_trim", "Input Trim", juce::NormalisableRange<float>(-24.0f, 24.0f, 0.1f), 0.0f, dbAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("master_mix", "Master Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("ceiling", "Ceiling", juce::NormalisableRange<float>(-12.0f, 0.0f, 0.1f), -0.3f, dbAttrs));
    p.push_back(std::make_unique<juce::AudioParameterBool>("limiter_on", "Limiter", true));

    // Module 01: Time & Gate
    p.push_back(std::make_unique<juce::AudioParameterBool>("m01_bypass", "M01 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_mix", "M01 Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_sens", "M01 Sensitivity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_thresh", "M01 Threshold", juce::NormalisableRange<float>(-48.0f, 0.0f, 0.5f), -24.0f, dbAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_declick", "M01 De-Click", juce::NormalisableRange<float>(0.0f, 10.0f, 0.1f), 4.0f, msAttrs));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m01_grid", "M01 Grid", juce::StringArray { "1/2 Bar", "1 Bar", "2 Bars", "4 Bars" }, 1));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m01_trig_mode", "M01 Trigger", juce::StringArray { "Host Sync", "Transient", "MIDI Trig", "M02 Sustain" }, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m01_pattern", "M01 Pattern", juce::StringArray { "Half-Speed", "Stutter 1/16", "Tape-Stop", "Reverse", "Custom Spline" }, 0));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m01_hq", "M01 HQ Resampler", true));

    // Module 02: Chord-Sway Pitch
    p.push_back(std::make_unique<juce::AudioParameterBool>("m02_bypass", "M02 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m02_mix", "M02 Harmonic Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.5f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m02_sens", "M02 Sensitivity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.6f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m02_glide", "M02 Glide Speed", juce::NormalisableRange<float>(50.0f, 800.0f, 1.0f), 250.0f, msIntAttrs));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m02_key", "M02 Key", juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m02_scale", "M02 Scale", juce::StringArray { "Major", "Minor", "Dorian", "Pentatonic" }, 1));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m02_midi_follow", "M02 MIDI Follow", true));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m02_poly", "M02 Poly Chord", true));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m02_contour", "M02 Contour", juce::StringArray { "Sway & Bloom", "Anticipate", "Gravity Pull", "Fretless" }, 0));

    // Module 03: Sidechain Pump
    p.push_back(std::make_unique<juce::AudioParameterBool>("m03_bypass", "M03 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_mix", "M03 Mix", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_sens", "M03 Sensitivity", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.8f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_sub_duck", "M03 Sub Duck", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.25f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_top_duck", "M03 Top Duck", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 1.0f, pctAttrs));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_smooth", "M03 Smoothing", juce::NormalisableRange<float>(0.0f, 5.0f, 0.1f), 2.0f, msAttrs));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m03_rate", "M03 Rate", juce::StringArray { "1/2 Beat", "1/4 Beat", "1/8 Beat", "1/16 Beat" }, 1));
    p.push_back(std::make_unique<juce::AudioParameterChoice>("m03_crossover", "M03 Crossover", juce::StringArray { "Sub-Safe: OFF", "Sub-Safe: 80 Hz", "Sub-Safe: 120 Hz", "Sub-Safe: 160 Hz" }, 2));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m03_ext_sc", "M03 Ext SC", false));
    return { p.begin(), p.end() };
}

void MergeAudioProcessor::cacheAtomicPointers()
{
    pMasterBypass   = apvts.getRawParameterValue("master_bypass");
    pRouting        = apvts.getRawParameterValue("routing");
    pInputTrim      = apvts.getRawParameterValue("input_trim");
    pMasterMix      = apvts.getRawParameterValue("master_mix");
    pCeiling        = apvts.getRawParameterValue("ceiling");
    pLimiterOn      = apvts.getRawParameterValue("limiter_on");

    pM01Bypass      = apvts.getRawParameterValue("m01_bypass");
    pM01Mix         = apvts.getRawParameterValue("m01_mix");
    pM01Sens        = apvts.getRawParameterValue("m01_sens");
    pM01Thresh      = apvts.getRawParameterValue("m01_thresh");
    pM01DeClick     = apvts.getRawParameterValue("m01_declick");
    pM01Grid        = apvts.getRawParameterValue("m01_grid");
    pM01TrigMode    = apvts.getRawParameterValue("m01_trig_mode");
    pM01Pattern     = apvts.getRawParameterValue("m01_pattern");
    pM01Hq          = apvts.getRawParameterValue("m01_hq");

    pM02Bypass      = apvts.getRawParameterValue("m02_bypass");
    pM02Mix         = apvts.getRawParameterValue("m02_mix");
    pM02Sens        = apvts.getRawParameterValue("m02_sens");
    pM02Glide       = apvts.getRawParameterValue("m02_glide");
    pM02Key         = apvts.getRawParameterValue("m02_key");
    pM02Scale       = apvts.getRawParameterValue("m02_scale");
    pM02MidiFollow  = apvts.getRawParameterValue("m02_midi_follow");
    pM02Poly        = apvts.getRawParameterValue("m02_poly");
    pM02Contour     = apvts.getRawParameterValue("m02_contour");

    pM03Bypass      = apvts.getRawParameterValue("m03_bypass");
    pM03Mix         = apvts.getRawParameterValue("m03_mix");
    pM03Sens        = apvts.getRawParameterValue("m03_sens");
    pM03SubDuck     = apvts.getRawParameterValue("m03_sub_duck");
    pM03TopDuck     = apvts.getRawParameterValue("m03_top_duck");
    pM03Smooth      = apvts.getRawParameterValue("m03_smooth");
    pM03Rate        = apvts.getRawParameterValue("m03_rate");
    pM03Crossover   = apvts.getRawParameterValue("m03_crossover");
    pM03ExtSc       = apvts.getRawParameterValue("m03_ext_sc");
}

#if !MERGE_UNIT_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MergeAudioProcessor();
}
#endif
