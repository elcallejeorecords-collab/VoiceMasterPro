#pragma once
#include "PluginProcessor.h"
#include "CustomLookAndFeel.h"

/** Pantalla "OLED": espectro en vivo, forma de onda y curva del Auto-EQ. */
class AnalyzerDisplay final : public juce::Component
{
public:
    AnalyzerDisplay (VoiceMasterProAudioProcessor& p, CustomLookAndFeel& l) : proc (p), lnf (l) {}
    void paint (juce::Graphics&) override;
    void tick();

private:
    VoiceMasterProAudioProcessor& proc;
    CustomLookAndFeel& lnf;
    juce::dsp::FFT fft { 11 };
    juce::dsp::WindowingFunction<float> window { 2048, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, 4096> data {};
    std::array<float, 1025> smooth {};
};

/** Medidores: aguja de GR, barras LED. */
class Meter final : public juce::Component
{
public:
    enum class Kind { needle, sibilance, clip, output };
    Meter (Kind k, CustomLookAndFeel& l) : kind (k), lnf (l) {}
    void push (float left, float right = 0.0f);
    void paint (juce::Graphics&) override;

private:
    Kind kind;
    CustomLookAndFeel& lnf;
    float a = 0.0f, b = 0.0f;
};

/** Contenido a tamano fijo 1150 x 540; el editor lo escala. */
class MainPanel final : public juce::Component, private juce::Timer
{
public:
    explicit MainPanel (VoiceMasterProAudioProcessor&);
    ~MainPanel() override;
    void paint (juce::Graphics&) override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    struct Knob
    {
        juce::Slider slider;
        juce::String name;
        bool warm = false;
        std::unique_ptr<SliderAtt> attachment;
    };

    void timerCallback() override;
    Knob& addKnob (const juce::String& id, const juce::String& name, juce::Rectangle<int>, bool warm = false);
    void addToggle (juce::TextButton&, const juce::String& id, juce::Rectangle<int>);
    void applyTheme();
    void attachDelayTime();

    VoiceMasterProAudioProcessor& proc;
    CustomLookAndFeel lnf;
    juce::OwnedArray<Knob> knobs;
    std::vector<std::unique_ptr<ButtonAtt>> buttonAttachments;
    Knob* delayTime = nullptr;
    bool delaySynced = false;

    AnalyzerDisplay display;
    Meter needle, sibilance, clipBar, outputMeter;
    juce::ComboBox presets, oversampling;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> oversamplingAttachment;
    juce::TextButton abButton { "A" }, undoButton { "UNDO" }, redoButton { "REDO" }, themeButton { "TEMA" },
                     bypassButton { "BYPASS" }, analyzeButton { "ANALYZE & FLATTEN" }, resetEqButton { "RESET EQ" },
                     autoButton { "AUTO" }, splitButton { "SPLIT" }, roomButton { "ROOM" }, syncButton { "SYNC" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainPanel)
};

class VoiceMasterProAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit VoiceMasterProAudioProcessorEditor (VoiceMasterProAudioProcessor&);
    void resized() override;

private:
    MainPanel panel;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoiceMasterProAudioProcessorEditor)
};
