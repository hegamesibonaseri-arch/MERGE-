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

    p.m01.bypassed    = pM01Bypass->load() >= 0.5f;
    p.m01.mix         = pM01Mix->load();
    p.m01.sensitivity = pM01Sens->load();

    p.m02.bypassed      = pM02Bypass->load() >= 0.5f;
    p.m02.harmonicMix   = pM02Mix->load();
    p.m02.sensitivity   = pM02Sens->load();
    p.m02.polyChordMode = pM02Poly->load() >= 0.5f;

    p.m03.bypassed       = pM03Bypass->load() >= 0.5f;
    p.m03.mix            = pM03Mix->load();
    p.m03.sensitivity    = pM03Sens->load();
    p.m03.subDuck        = pM03SubDuck->load();
    p.m03.topDuck        = pM03TopDuck->load();
    p.m03.crossoverIndex = static_cast<int>(pM03Crossover->load());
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

    // Routing permutations per factory preset specification:
    // 0: M1->M2->M3, 2: M2->M1->M3, 3: M2->M3->M1
    int routingIdx = 0;
    if (currentProgram == 1 || currentProgram == 3 || currentProgram == 4)
        routingIdx = 2; // M2 -> M1 -> M3
    else if (currentProgram == 5)
        routingIdx = 3; // M2 -> M3 -> M1

    if (auto* rParam = apvts.getParameter("routing"))
        rParam->setValueNotifyingHost(rParam->convertTo0to1(static_cast<float>(routingIdx)));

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
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back(std::make_unique<juce::AudioParameterBool>("master_bypass", "Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterInt>("routing", "Routing", 0, 5, 0));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("input_trim", "Input Trim", -24.0f, 24.0f, 0.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("master_mix", "Master Mix", 0.0f, 1.0f, 1.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("ceiling", "Ceiling", -12.0f, 0.0f, -0.3f));
    p.push_back(std::make_unique<juce::AudioParameterBool>("limiter_on", "Limiter", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>("m01_bypass", "M01 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_mix", "M01 Mix", 0.0f, 1.0f, 1.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m01_sens", "M01 Sensitivity", 0.0f, 1.0f, 0.5f));

    p.push_back(std::make_unique<juce::AudioParameterBool>("m02_bypass", "M02 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m02_mix", "M02 Harmonic Mix", 0.0f, 1.0f, 0.5f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m02_sens", "M02 Sensitivity", 0.0f, 1.0f, 0.6f));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m02_poly", "M02 Poly Chord", true));

    p.push_back(std::make_unique<juce::AudioParameterBool>("m03_bypass", "M03 Bypass", false));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_mix", "M03 Mix", 0.0f, 1.0f, 1.0f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_sens", "M03 Sensitivity", 0.0f, 1.0f, 0.8f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_sub_duck", "M03 Sub Duck", 0.0f, 1.0f, 0.25f));
    p.push_back(std::make_unique<juce::AudioParameterFloat>("m03_top_duck", "M03 Top Duck", 0.0f, 1.0f, 1.0f));
    p.push_back(std::make_unique<juce::AudioParameterInt>("m03_crossover", "M03 Crossover", 0, 3, 2));
    p.push_back(std::make_unique<juce::AudioParameterBool>("m03_ext_sc", "M03 Ext SC", false));
    return { p.begin(), p.end() };
}

void MergeAudioProcessor::cacheAtomicPointers()
{
    pMasterBypass = apvts.getRawParameterValue("master_bypass");
    pRouting      = apvts.getRawParameterValue("routing");
    pInputTrim    = apvts.getRawParameterValue("input_trim");
    pMasterMix    = apvts.getRawParameterValue("master_mix");
    pCeiling      = apvts.getRawParameterValue("ceiling");
    pLimiterOn    = apvts.getRawParameterValue("limiter_on");
    pM01Bypass    = apvts.getRawParameterValue("m01_bypass");
    pM01Mix       = apvts.getRawParameterValue("m01_mix");
    pM01Sens      = apvts.getRawParameterValue("m01_sens");
    pM02Bypass    = apvts.getRawParameterValue("m02_bypass");
    pM02Mix       = apvts.getRawParameterValue("m02_mix");
    pM02Sens      = apvts.getRawParameterValue("m02_sens");
    pM02Poly      = apvts.getRawParameterValue("m02_poly");
    pM03Bypass    = apvts.getRawParameterValue("m03_bypass");
    pM03Mix       = apvts.getRawParameterValue("m03_mix");
    pM03Sens      = apvts.getRawParameterValue("m03_sens");
    pM03SubDuck   = apvts.getRawParameterValue("m03_sub_duck");
    pM03TopDuck   = apvts.getRawParameterValue("m03_top_duck");
    pM03Crossover = apvts.getRawParameterValue("m03_crossover");
    pM03ExtSc     = apvts.getRawParameterValue("m03_ext_sc");
}

#if !JUCE_STANDALONE_APPLICATION
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MergeAudioProcessor();
}
#endif
