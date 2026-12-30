#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "DSP/AutoEQAnalyzer.h"
#include "DSP/AutoDeEsser.h"
#include "DSP/VocalCompressor.h"
#include "DSP/VocalSpaceFX.h"
#include "DSP/OversampledClipper.h"

class VoiceMasterProAudioProcessor final : public juce::AudioProcessor,
                                           private juce::Timer
{
public:
    VoiceMasterProAudioProcessor();
    ~VoiceMasterProAudioProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                        { return true; }
    const juce::String getName() const override            { return "VOICE MASTER PRO"; }
    bool acceptsMidi() const override                      { return false; }
    bool producesMidi() const override                     { return false; }
    double getTailLengthSeconds() const override           { return 6.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override;
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override                  {}
    const juce::String getProgramName (int) override       { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // --- Presets, A/B y deshacer (solo hilo de mensajes) ------------------------
    static juce::StringArray getPresetNames();
    void applyPreset (int index);
    int getPresetIndex() const     { return (int) apvts.state.getProperty ("preset", 0); }
    void toggleAB();
    int getABSlot() const          { return abSlot; }
    void undo();
    void redo();
    bool canUndo() const           { return ! undoStack.empty() || snapshot() != committed; }
    bool canRedo() const           { return ! redoStack.empty(); }
    /** Aplica resultados del analisis, latencia e historial. Lo llama el Timer (y las pruebas). */
    void serviceMessageThread();

    juce::AudioProcessorValueTreeState apvts;
    AutoEQAnalyzer analyzer;

    // --- Datos para la interfaz (lock-free) ------------------------------------
    static constexpr int scopeSize = 256, spectrumSize = 2048;
    std::array<std::atomic<float>, scopeSize> scope {};
    std::array<std::atomic<float>, spectrumSize> spectrumFifo {};
    std::atomic<int> scopePos { 0 }, spectrumPos { 0 };
    std::atomic<float> sibilanceGr { 0 }, compressorGr { 0 }, clipDb { 0 }, peakL { 0 }, peakR { 0 };
    std::atomic<double> currentSampleRate { 44100.0 };

    AutoEQAnalyzer::Settings getEqSettings() const;

private:
    using Snapshot = std::vector<float>;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void timerCallback() override { serviceMessageThread(); }
    void updateTargets();
    void render (juce::AudioBuffer<float>&, bool forceBypass);
    void setParam (const juce::String& id, float value);
    float get (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    Snapshot snapshot() const;
    void restore (const Snapshot&);
    void commitPendingEdit();

    static constexpr int chunkSize = 32;

    AutoDeEsser deEsser;
    VocalCompressor compressor;
    VocalReverb reverb;
    VocalDelay delay;
    OversampledClipper clipper;

    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay { 8192 };
    juce::SmoothedValue<float> bypassMix;
    juce::AudioBuffer<float> dry;
    double bpm = 120.0;
    int scopeCount = 0;
    float scopeMax = 0.0f;

    std::vector<Snapshot> undoStack, redoStack;
    Snapshot committed, lastSeen, abStore[2];
    int stableTicks = 0, abSlot = 0;
    std::atomic<bool> historyResetPending { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceMasterProAudioProcessor)
};
