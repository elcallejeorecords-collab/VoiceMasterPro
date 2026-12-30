#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    const juce::StringArray syncNames { "1/2", "1/4", "1/4 T", "1/8 D", "1/8", "1/8 T", "1/16" };
    constexpr double syncBeats[] { 2.0, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.25 };

    struct PresetValue { const char* id; float value[4]; };
    // Radio Announcer Body | Podcast Warmth | Promo Spot Punch | Commercial Voiceover
    const PresetValue presetTable[]
    {
        { "body",         {   4.5f,   3.5f,   3.0f,   2.0f } },
        { "clarity",      {   2.0f,   0.5f,   4.0f,   3.0f } },
        { "air",          {   2.0f,   1.0f,   3.0f,   4.0f } },
        { "deess",        {  50.0f,  40.0f,  65.0f,  55.0f } },
        { "threshold",    { -20.0f, -20.0f, -24.0f, -18.0f } },
        { "ratio",        {   4.0f,   2.5f,   6.0f,   3.0f } },
        { "punch",        {  50.0f,  35.0f,  75.0f,  55.0f } },
        { "makeup",       {   6.0f,   5.0f,   8.0f,   5.0f } },
        { "space",        {  20.0f,  25.0f,  30.0f,  35.0f } },
        { "decay",        {  20.0f,  25.0f,  35.0f,  35.0f } },
        { "reverbMix",    {   3.0f,   4.0f,   6.0f,   7.0f } },
        { "reverbStudio", {   0.0f,   0.0f,   1.0f,   1.0f } },
        { "delayTime",    { 120.0f, 120.0f, 250.0f, 180.0f } },
        { "feedback",     {  15.0f,  10.0f,  25.0f,  15.0f } },
        { "delayMix",     {   0.0f,   0.0f,   6.0f,   0.0f } },
        { "drive",        {   4.0f,   2.0f,   8.0f,   3.0f } },
        { "shape",        {  40.0f,  20.0f,  65.0f,  35.0f } },
        { "ceiling",      {  -1.0f,  -1.0f,  -0.3f,  -1.0f } },
        { "output",       {   0.0f,   0.0f,   0.0f,   0.0f } },
    };
}

juce::AudioProcessorValueTreeState::ParameterLayout VoiceMasterProAudioProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    const auto number = [&p] (const String& id, const String& name, NormalisableRange<float> range,
                              float def, const String& unit, int decimals = 1, bool automatable = true)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
            AudioParameterFloatAttributes()
                .withAutomatable (automatable)
                .withStringFromValueFunction ([unit, decimals] (float v, int) { return String (v, decimals) + unit; })
                .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); })));
    };
    const auto toggle = [&p] (const String& id, const String& name, bool def)
    {
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    number ("body",    "Body / Warmth", { 0.f, 8.f }, 4.5f, " dB");
    number ("clarity", "Clarity",       { -6.f, 6.f }, 2.f, " dB");
    number ("air",     "Air",           { -6.f, 9.f }, 2.f, " dB");

    for (int i = 0; i < AutoEQAnalyzer::numBands; ++i)
        number ("eq" + String (i), "Auto-EQ " + String (i + 1), { -6.f, 6.f }, 0.f, " dB", 1, false);
    number ("boxFreq",   "Auto-EQ Box Hz",   { 300.f, 600.f }, 420.f, " Hz", 0, false);
    number ("nasalFreq", "Auto-EQ Nasal Hz", { 700.f, 1400.f }, 950.f, " Hz", 0, false);

    number ("deess", "De-Ess", { 0.f, 100.f }, 50.f, " %", 0);
    toggle ("deessOn", "De-Ess Auto", true);
    toggle ("deessSplit", "De-Ess Split", true);

    number ("threshold", "Threshold", { -40.f, 0.f }, -20.f, " dB");
    number ("ratio",     "Ratio",     { 1.f, 10.f, 0.f, 0.6f }, 4.f, ":1");
    number ("punch",     "Punch",     { 0.f, 100.f }, 50.f, " %", 0);
    number ("makeup",    "Makeup",    { 0.f, 24.f }, 6.f, " dB");

    number ("space",     "Space",      { 0.f, 100.f }, 20.f, " %", 0);
    number ("decay",     "Decay",      { 0.f, 100.f }, 20.f, " %", 0);
    number ("reverbMix", "Reverb Mix", { 0.f, 50.f }, 3.f, " %", 0);
    toggle ("reverbStudio", "Reverb Studio", false);

    number ("delayTime", "Delay Time", { 20.f, 2000.f, 0.f, 0.4f }, 120.f, " ms", 0);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "delayDivision", 1 }, "Delay Division", syncNames, 3));
    toggle ("delaySync", "Delay Sync", false);
    number ("feedback", "Feedback",  { 0.f, 75.f }, 15.f, " %", 0);
    number ("delayMix", "Delay Mix", { 0.f, 100.f }, 0.f, " %", 0);

    number ("drive",   "Drive / Power", { 0.f, 18.f }, 4.f, " dB");
    number ("shape",   "Clip Soft-Hard", { 0.f, 100.f }, 40.f, " %", 0);
    number ("ceiling", "Ceiling",       { -6.f, -0.1f }, -1.f, " dB");
    number ("output",  "Output",        { -12.f, 0.f }, 0.f, " dB");

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "oversampling", 1 }, "Oversampling",
                                                         StringArray { "2X", "4X" }, 1));
    toggle ("bypass", "Bypass", false);

    return { p.begin(), p.end() };
}

VoiceMasterProAudioProcessor::VoiceMasterProAudioProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VOICEMASTERPRO", createLayout())
{
    committed = lastSeen = snapshot();
    startTimerHz (10);
}

bool VoiceMasterProAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == layouts.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

juce::AudioProcessorParameter* VoiceMasterProAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter ("bypass");
}

void VoiceMasterProAudioProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);

    analyzer.prepare (sampleRate);
    deEsser.prepare (sampleRate);
    compressor.prepare (sampleRate);
    reverb.prepare (sampleRate, chunkSize);
    delay.prepare (sampleRate);
    clipper.prepare (sampleRate, chunkSize);

    dryDelay.prepare ({ sampleRate, chunkSize, 2 });
    dryDelay.reset();
    dry.setSize (2, chunkSize);
    bypassMix.reset (sampleRate, 0.02);
    bypassMix.setCurrentAndTargetValue (get ("bypass") > 0.5f ? 1.0f : 0.0f);
    scopeCount = 0;
    scopeMax = 0.0f;

    updateTargets();
    setLatencySamples (clipper.getActiveLatency());
}

AutoEQAnalyzer::Settings VoiceMasterProAudioProcessor::getEqSettings() const
{
    static const char* ids[] { "eq0", "eq1", "eq2", "eq3", "eq4", "eq5", "eq6", "eq7" };
    AutoEQAnalyzer::Settings s;
    for (int i = 0; i < AutoEQAnalyzer::numBands; ++i)
        s.gainDb[(size_t) i] = get (ids[i]);
    s.boxFreq = get ("boxFreq");   s.nasalFreq = get ("nasalFreq");
    s.body = get ("body");         s.clarity = get ("clarity");     s.air = get ("air");
    return s;
}

void VoiceMasterProAudioProcessor::updateTargets()
{
    analyzer.setTargets (getEqSettings());
    deEsser.setTargets (get ("deess") * 0.01f, get ("deessOn") > 0.5f, get ("deessSplit") > 0.5f);
    compressor.setTargets (get ("threshold"), get ("ratio"), get ("punch") * 0.01f, get ("makeup"));
    reverb.setTargets (get ("space") * 0.01f, get ("decay") * 0.01f, get ("reverbMix") * 0.01f,
                       get ("reverbStudio") > 0.5f);

    float ms = get ("delayTime");
    if (get ("delaySync") > 0.5f)
    {
        const int division = juce::jlimit (0, 6, juce::roundToInt (get ("delayDivision")));
        ms = (float) (60000.0 / bpm * syncBeats[division]);
    }
    delay.setTargets (ms, get ("feedback") * 0.01f, get ("delayMix") * 0.01f);

    clipper.setTargets (get ("drive"), get ("ceiling"), get ("output"), get ("shape") * 0.01f,
                        juce::roundToInt (get ("oversampling")));
}

void VoiceMasterProAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    render (buffer, false);
}

void VoiceMasterProAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    render (buffer, true);
}

void VoiceMasterProAudioProcessor::render (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;

    const int channels = juce::jmin (2, buffer.getNumChannels());
    if (channels == 0)
        return;

    if (auto* head = getPlayHead())
        if (auto position = head->getPosition())
            if (auto tempo = position->getBpm())
                bpm = juce::jlimit (30.0, 300.0, *tempo);

    updateTargets();
    bypassMix.setTargetValue (forceBypass || get ("bypass") > 0.5f ? 1.0f : 0.0f);

    juce::dsp::AudioBlock<float> whole (buffer);

    // Bloques cortos: automatizacion y coeficientes suaves sea cual sea el buffer del host.
    for (int start = 0; start < buffer.getNumSamples(); start += chunkSize)
    {
        const int n = juce::jmin (chunkSize, buffer.getNumSamples() - start);
        auto block = whole.getSubsetChannelBlock (0, (size_t) channels).getSubBlock ((size_t) start, (size_t) n);

        // Copia seca retrasada igual que el oversampling (para BYPASS).
        dryDelay.setDelay ((float) clipper.getActiveLatency());
        for (int ch = 0; ch < channels; ++ch)
            for (int s = 0; s < n; ++s)
            {
                dryDelay.pushSample (ch, block.getSample (ch, s));
                dry.setSample (ch, s, dryDelay.popSample (ch));
            }

        analyzer.process (block);     // 1. Auto-EQ + tono

        for (int s = 0; s < n; ++s)   // osciloscopio y espectro (post-EQ)
        {
            const float x = block.getSample (0, s);
            const int pos = spectrumPos.load (std::memory_order_relaxed);
            spectrumFifo[(size_t) pos].store (x, std::memory_order_relaxed);
            spectrumPos.store ((pos + 1) % spectrumSize, std::memory_order_relaxed);

            scopeMax = juce::jmax (scopeMax, std::abs (x));
            if (++scopeCount >= 384)
            {
                const int p = scopePos.load (std::memory_order_relaxed);
                scope[(size_t) p].store (scopeMax, std::memory_order_relaxed);
                scopePos.store ((p + 1) % scopeSize, std::memory_order_relaxed);
                scopeCount = 0;
                scopeMax = 0.0f;
            }
        }

        deEsser.process (block);      // 2
        compressor.process (block);   // 3
        reverb.process (block);       // 4
        delay.process (block);        // 5
        clipper.process (block);      // 6

        for (int s = 0; s < n; ++s)
        {
            const float b = bypassMix.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
                block.setSample (ch, s, block.getSample (ch, s) * (1.0f - b) + dry.getSample (ch, s) * b);
        }
    }

    for (int ch = channels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    const auto raise = [] (std::atomic<float>& target, float v) { if (v > target.load()) target.store (v); };
    raise (sibilanceGr, deEsser.getReductionDb());
    raise (compressorGr, compressor.getGainReductionDb());
    raise (clipDb, clipper.getClippingDb());
    raise (peakL, buffer.getMagnitude (0, 0, buffer.getNumSamples()));
    raise (peakR, buffer.getMagnitude (channels - 1, 0, buffer.getNumSamples()));
}

//==============================================================================
void VoiceMasterProAudioProcessor::setParam (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

juce::StringArray VoiceMasterProAudioProcessor::getPresetNames()
{
    return { "Radio Announcer Body", "Podcast Warmth", "Promo Spot Punch", "Commercial Voiceover" };
}

void VoiceMasterProAudioProcessor::applyPreset (int index)
{
    index = juce::jlimit (0, 3, index);
    commitPendingEdit();
    for (const auto& entry : presetTable)
        setParam (entry.id, entry.value[index]);
    setParam ("deessOn", 1.0f);
    setParam ("delaySync", 0.0f);
    apvts.state.setProperty ("preset", index, nullptr);
    commitPendingEdit();
}

VoiceMasterProAudioProcessor::Snapshot VoiceMasterProAudioProcessor::snapshot() const
{
    Snapshot s;
    for (auto* p : getParameters())
        s.push_back (p->getValue());
    return s;
}

void VoiceMasterProAudioProcessor::restore (const Snapshot& s)
{
    const auto& params = getParameters();
    const auto* bypass = apvts.getParameter ("bypass");
    const auto* oversampling = apvts.getParameter ("oversampling");

    for (int i = 0; i < params.size() && i < (int) s.size(); ++i)
    {
        auto* p = params[i];
        if (p == bypass || p == oversampling || juce::approximatelyEqual (p->getValue(), s[(size_t) i]))
            continue;
        p->beginChangeGesture();
        p->setValueNotifyingHost (s[(size_t) i]);
        p->endChangeGesture();
    }
    committed = lastSeen = snapshot();
    stableTicks = 0;
}

void VoiceMasterProAudioProcessor::commitPendingEdit()
{
    auto now = snapshot();
    if (now == committed)
        return;
    undoStack.push_back (committed);
    if (undoStack.size() > 100)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
    committed = lastSeen = std::move (now);
    stableTicks = 0;
}

void VoiceMasterProAudioProcessor::undo()
{
    commitPendingEdit();
    if (undoStack.empty())
        return;
    redoStack.push_back (committed);
    const auto target = undoStack.back();
    undoStack.pop_back();
    restore (target);
}

void VoiceMasterProAudioProcessor::redo()
{
    commitPendingEdit();
    if (redoStack.empty())
        return;
    undoStack.push_back (committed);
    const auto target = redoStack.back();
    redoStack.pop_back();
    restore (target);
}

void VoiceMasterProAudioProcessor::toggleAB()
{
    commitPendingEdit();
    abStore[abSlot] = snapshot();
    abSlot = 1 - abSlot;
    if (! abStore[abSlot].empty())
    {
        restore (abStore[abSlot]);
        undoStack.clear();
        redoStack.clear();
    }
}

void VoiceMasterProAudioProcessor::serviceMessageThread()
{
    if (historyResetPending.exchange (false))
    {
        undoStack.clear();
        redoStack.clear();
        abStore[0].clear();
        abStore[1].clear();
        abSlot = 0;
        committed = lastSeen = snapshot();
    }

    AutoEQAnalyzer::Result result;
    if (analyzer.fetchResult (result))
    {
        commitPendingEdit();
        for (int i = 0; i < AutoEQAnalyzer::numBands; ++i)
            setParam ("eq" + juce::String (i), result.gainDb[(size_t) i]);
        setParam ("boxFreq", result.boxFreq);
        setParam ("nasalFreq", result.nasalFreq);
        commitPendingEdit();
    }

    const int latency = clipper.getLatencySamples (juce::roundToInt (get ("oversampling")));
    if (latency > 0 && latency != getLatencySamples())
        setLatencySamples (latency);

    // Un cambio se guarda en el historial cuando lleva 0,5 s sin moverse.
    auto now = snapshot();
    stableTicks = now == lastSeen ? stableTicks + 1 : 0;
    lastSeen = std::move (now);
    if (stableTicks >= 5)
        commitPendingEdit();
}

//==============================================================================
void VoiceMasterProAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VoiceMasterProAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            historyResetPending.store (true);
        }
}

juce::AudioProcessorEditor* VoiceMasterProAudioProcessor::createEditor()
{
    return new VoiceMasterProAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VoiceMasterProAudioProcessor();
}
