#include "PluginEditor.h"

namespace
{
    constexpr int panelW = 1150, panelH = 540;

    struct Module { const char* title; int x, w; };
    const Module modules[]
    {
        { "AUTO-EQ & WAVE ANALYZER", 17, 326 }, { "AUTO DE-ESSER", 349, 106 }, { "COMPRESSOR", 461, 190 },
        { "REVERB", 657, 102 }, { "DELAY", 765, 102 }, { "FINAL CLIPPER", 873, 260 }
    };
}

//==============================================================================
void AnalyzerDisplay::tick()
{
    const int start = proc.spectrumPos.load();
    data.fill (0.0f);
    for (int i = 0; i < 2048; ++i)
        data[(size_t) i] = proc.spectrumFifo[(size_t) ((start + i) % 2048)].load (std::memory_order_relaxed);
    window.multiplyWithWindowingTable (data.data(), 2048);
    fft.performFrequencyOnlyForwardTransform (data.data(), true);

    for (size_t i = 0; i < smooth.size(); ++i)
        smooth[i] += 0.25f * (data[i] / 512.0f - smooth[i]);
    repaint();
}

void AnalyzerDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (juce::Colour (0xff050608));
    g.fillRoundedRectangle (area, 8.0f);

    const auto plot = area.reduced (8.0f, 8.0f).withTrimmedBottom (12.0f);
    const double sr = proc.currentSampleRate.load();
    const auto xFor = [&plot] (double hz) { return plot.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * plot.getWidth(); };
    const auto yFor = [&plot] (float db) { return plot.getCentreY() - juce::jlimit (-15.0f, 15.0f, db) / 15.0f * plot.getHeight() * 0.5f; };

    g.setFont (CustomLookAndFeel::font (10.0f, false));
    for (auto [hz, text] : { std::pair<double, const char*> { 20, "20" }, { 100, "100" }, { 1000, "1k" }, { 10000, "10k" }, { 20000, "20k" } })
    {
        const float x = xFor (hz);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (juce::Colours::white.withAlpha (0.45f));
        g.drawText (text, juce::Rectangle<float> (x - 18, plot.getBottom() + 1, 36, 12)
                              .constrainedWithin (area), juce::Justification::centred);
    }
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    for (float db : { -12.f, -6.f, 0.f, 6.f, 12.f })
        g.drawHorizontalLine ((int) yFor (db), plot.getX(), plot.getRight());

    // Espectro en vivo
    juce::Path spectrum;
    spectrum.startNewSubPath (plot.getX(), plot.getBottom());
    for (float px = 0; px <= plot.getWidth(); px += 2.0f)
    {
        const double hz = 20.0 * std::pow (1000.0, px / plot.getWidth());
        const int bin = juce::jlimit (0, 1024, juce::roundToInt (hz * 2048.0 / sr));
        const float db = juce::Decibels::gainToDecibels (smooth[(size_t) bin], -90.0f);
        spectrum.lineTo (plot.getX() + px, juce::jmap (juce::jlimit (-90.0f, 0.0f, db), -90.0f, 0.0f, plot.getBottom(), plot.getY()));
    }
    spectrum.lineTo (plot.getRight(), plot.getBottom());
    spectrum.closeSubPath();
    g.setColour (lnf.theme.warm.withAlpha (0.16f));
    g.fillPath (spectrum);

    // Forma de onda
    const int head = proc.scopePos.load();
    const int n = VoiceMasterProAudioProcessor::scopeSize;
    g.setColour (juce::Colours::white.withAlpha (0.38f));
    for (int i = 0; i < n; ++i)
    {
        const float v = juce::jmin (1.0f, proc.scope[(size_t) ((head + i) % n)].load());
        const float h = std::sqrt (v) * plot.getHeight() * 0.36f;
        g.fillRect (plot.getX() + (float) i * plot.getWidth() / (float) n, plot.getCentreY() - h, 1.0f, 2.0f * h + 1.0f);
    }

    // Curva de respuesta del EQ (misma formula que el DSP)
    const auto settings = proc.getEqSettings();
    std::array<juce::dsp::IIR::Coefficients<float>::Ptr, AutoEQAnalyzer::numFilters> stages;
    for (int i = 0; i < AutoEQAnalyzer::numFilters; ++i)
    {
        const auto c = AutoEQAnalyzer::makeStage (i, settings, sr);
        stages[(size_t) i] = new juce::dsp::IIR::Coefficients<float> (c[0], c[1], c[2], c[3], c[4], c[5]);
    }

    juce::Path curve;
    for (float px = 0; px <= plot.getWidth(); px += 2.0f)
    {
        const double hz = juce::jmin (20.0 * std::pow (1000.0, px / plot.getWidth()), sr * 0.49);
        double mag = 1.0;
        for (auto& s : stages) mag *= s->getMagnitudeForFrequency (hz, sr);
        const float y = yFor ((float) juce::Decibels::gainToDecibels (mag, -60.0));
        if (px <= 0) curve.startNewSubPath (plot.getX(), y); else curve.lineTo (plot.getX() + px, y);
    }
    g.setColour (lnf.theme.primary.withAlpha (0.25f));
    g.strokePath (curve, juce::PathStrokeType (6.0f));
    g.setColour (lnf.theme.primary);
    g.strokePath (curve, juce::PathStrokeType (2.0f));

    using Status = AutoEQAnalyzer::Status;
    const auto status = proc.analyzer.getStatus();
    g.setFont (CustomLookAndFeel::font (11.0f));
    if (status == Status::listening)
    {
        g.setColour (lnf.theme.warm);
        g.drawText ("ESCUCHANDO... hable con normalidad", plot.withHeight (14), juce::Justification::centred);
        g.fillRect (plot.getX(), plot.getY() + 16, plot.getWidth() * proc.analyzer.getProgress(), 3.0f);
    }
    else if (status == Status::notEnoughVoice)
    {
        g.setColour (lnf.theme.warm);
        g.drawText ("No se detecto voz suficiente. Repita.", plot.withHeight (14), juce::Justification::centred);
    }

    g.setColour (lnf.theme.primary.withAlpha (0.4f));
    g.drawRoundedRectangle (area, 8.0f, 1.0f);
}

//==============================================================================
void Meter::push (float left, float right)
{
    const float fall = kind == Kind::output ? 1.0f : 0.5f;
    if (kind == Kind::output)
    {
        left  = juce::Decibels::gainToDecibels (left, -60.0f);
        right = juce::Decibels::gainToDecibels (right, -60.0f);
        if (a == 0.0f && b == 0.0f) a = b = -60.0f;
        a = juce::jmax (left, a - fall);
        b = juce::jmax (right, b - fall);
    }
    else
    {
        a = juce::jmax (left, a - fall);
    }
    repaint();
}

void Meter::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const auto colour = kind == Kind::needle ? lnf.theme.primary : (kind == Kind::sibilance ? lnf.theme.warm : lnf.theme.hot);
    g.setColour (juce::Colour (0xff08090b));
    g.fillRoundedRectangle (r, 5.0f);
    g.setFont (CustomLookAndFeel::font (9.5f));

    if (kind == Kind::needle)
    {
        const juce::Point<float> pivot (r.getCentreX(), r.getBottom() - 8.0f);
        const float len = juce::jmin (r.getHeight() - 30.0f, r.getWidth() * 0.5f - 34.0f);
        const auto angleFor = [] (float db) { return juce::jmap (juce::jlimit (0.0f, 20.0f, db), 0.0f, 20.0f, 0.9f, -0.9f); };

        for (int db = 0; db <= 20; db += 2)
        {
            const float ang = angleFor ((float) db);
            g.setColour (colour.withAlpha (0.8f));
            g.drawLine ({ pivot.getPointOnCircumference (len, ang), pivot.getPointOnCircumference (len + 5, ang) }, 1.2f);
            if (db % 4 == 0)
            {
                const auto p = pivot.getPointOnCircumference (len + 13, ang);
                g.drawText (juce::String (db == 0 ? 0 : -db), juce::Rectangle<float> (24, 12).withCentre (p), juce::Justification::centred);
            }
        }
        g.setColour (juce::Colours::white);
        g.drawLine ({ pivot, pivot.getPointOnCircumference (len + 2, angleFor (a)) }, 1.8f);
        g.setColour (colour);
        g.fillEllipse (juce::Rectangle<float> (10, 10).withCentre (pivot));
        g.drawText ("GR " + juce::String (a, 1) + " dB", r.reduced (8.0f, 5.0f).removeFromBottom (12.0f), juce::Justification::left);
    }
    else if (kind == Kind::sibilance)
    {
        const int segments = 18;
        for (int i = 0; i < segments; ++i)
        {
            const float db = 12.0f * (float) i / (float) segments;
            CustomLookAndFeel::drawLed (g, { 8.0f, 6.0f + (float) i * (r.getHeight() - 12.0f) / (float) segments, 14.0f, 4.0f }, colour, a > db + 0.2f);
        }
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        for (int db = 0; db <= 12; db += 3)
            g.drawText (juce::String (-db), juce::Rectangle<float> (25, 2.0f + (float) db / 12.0f * (r.getHeight() - 14.0f), 22, 11), juce::Justification::left);
    }
    else if (kind == Kind::clip)
    {
        const int segments = 32;
        for (int i = 0; i < segments; ++i)
        {
            const float db = 9.0f * (float) i / (float) segments;
            const float x = 7.0f + (float) i * (r.getWidth() - 14.0f) / (float) segments;
            CustomLookAndFeel::drawLed (g, { x, 7.0f, 4.5f, r.getHeight() - 14.0f }, colour, a > db + 0.05f);
        }
    }
    else
    {
        const float top = 5.0f, height = r.getHeight() - 10.0f;
        const auto yFor = [=] (float db) { return top + juce::jlimit (0.0f, 1.0f, -db / 48.0f) * height; };
        const int segments = 40;
        for (int i = 0; i < segments; ++i)
        {
            const float db = -48.0f * (float) i / (float) segments;
            const float y = top + (float) i * height / (float) segments;
            const auto c = db > -3.0f ? juce::Colours::red : (db > -12.0f ? lnf.theme.warm : lnf.theme.primary);
            CustomLookAndFeel::drawLed (g, { 5.0f, y, 9.0f, height / segments - 1.5f }, c, a >= db);
            CustomLookAndFeel::drawLed (g, { 17.0f, y, 9.0f, height / segments - 1.5f }, c, b >= db);
        }
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        for (int db = 0; db >= -48; db -= 6)
            g.drawText (juce::String (db), juce::Rectangle<float> (29, yFor ((float) db) - 5, 22, 10), juce::Justification::left);
    }
}

//==============================================================================
MainPanel::Knob& MainPanel::addKnob (const juce::String& id, const juce::String& name, juce::Rectangle<int> bounds, bool warm)
{
    auto* k = knobs.add (new Knob());
    k->name = name;
    k->warm = warm;
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k->slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    k->slider.setPopupDisplayEnabled (true, true, this);
    k->slider.setBounds (bounds);
    k->slider.setName (name);
    addAndMakeVisible (k->slider);
    k->attachment = std::make_unique<SliderAtt> (proc.apvts, id, k->slider);
    if (auto* p = proc.apvts.getParameter (id))
        k->slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
    return *k;
}

void MainPanel::addToggle (juce::TextButton& b, const juce::String& id, juce::Rectangle<int> bounds)
{
    b.setClickingTogglesState (true);
    b.setBounds (bounds);
    addAndMakeVisible (b);
    buttonAttachments.push_back (std::make_unique<ButtonAtt> (proc.apvts, id, b));
}

void MainPanel::attachDelayTime()
{
    delaySynced = proc.apvts.getRawParameterValue ("delaySync")->load() > 0.5f;
    const juce::String id = delaySynced ? "delayDivision" : "delayTime";
    delayTime->attachment.reset();
    delayTime->attachment = std::make_unique<SliderAtt> (proc.apvts, id, delayTime->slider);
    if (auto* p = proc.apvts.getParameter (id))
        delayTime->slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void MainPanel::applyTheme()
{
    lnf.setTheme ((bool) proc.apvts.state.getProperty ("cyanTheme", false) ? Theme::cyan() : Theme::red());
    for (auto* k : knobs)
        k->slider.setColour (juce::Slider::rotarySliderFillColourId,
                             k->name == "DRIVE / POWER" ? lnf.theme.hot : (k->warm ? lnf.theme.warm : lnf.theme.primary));
    sendLookAndFeelChange();
    repaint();
}

MainPanel::MainPanel (VoiceMasterProAudioProcessor& p)
    : proc (p), display (p, lnf),
      needle (Meter::Kind::needle, lnf), sibilance (Meter::Kind::sibilance, lnf),
      clipBar (Meter::Kind::clip, lnf), outputMeter (Meter::Kind::output, lnf)
{
    setLookAndFeel (&lnf);
    setSize (panelW, panelH);

    // --- Barra superior --------------------------------------------------------
    presets.addItemList (VoiceMasterProAudioProcessor::getPresetNames(), 1);
    presets.setSelectedId (proc.getPresetIndex() + 1, juce::dontSendNotification);
    presets.onChange = [this] { proc.applyPreset (presets.getSelectedId() - 1); };
    presets.setBounds (352, 24, 260, 30);
    addAndMakeVisible (presets);

    const auto button = [this] (juce::TextButton& b, juce::Rectangle<int> r, std::function<void()> action)
    {
        b.setBounds (r);
        b.onClick = std::move (action);
        addAndMakeVisible (b);
    };
    button (abButton,    { 650, 24, 50, 30 }, [this] { proc.toggleAB(); });
    button (undoButton,  { 710, 24, 60, 30 }, [this] { proc.undo(); });
    button (redoButton,  { 772, 24, 60, 30 }, [this] { proc.redo(); });
    button (themeButton, { 842, 24, 60, 30 }, [this]
    {
        proc.apvts.state.setProperty ("cyanTheme", ! (bool) proc.apvts.state.getProperty ("cyanTheme", false), nullptr);
        applyTheme();
    });
    addToggle (bypassButton, "bypass", { 912, 24, 80, 30 });

    oversampling.addItemList ({ "OVERSAMPLING 2X", "OVERSAMPLING 4X" }, 1);
    oversampling.setBounds (1002, 24, 130, 30);
    addAndMakeVisible (oversampling);
    oversamplingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "oversampling", oversampling);

    // --- 1. Auto-EQ -------------------------------------------------------------
    display.setBounds (30, 120, 300, 208);
    addAndMakeVisible (display);
    button (analyzeButton, { 82, 340, 140, 30 }, [this] { proc.analyzer.requestAnalysis(); });
    button (resetEqButton, { 228, 340, 74, 30 }, [this]
    {
        for (int i = 0; i < AutoEQAnalyzer::numBands; ++i)
            if (auto* param = proc.apvts.getParameter ("eq" + juce::String (i)))
                param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
    });
    addKnob ("body",    "BODY / WARMTH", { 36, 398, 84, 84 }, true);
    addKnob ("clarity", "CLARITY",       { 138, 398, 84, 84 });
    addKnob ("air",     "AIR",           { 240, 398, 84, 84 });

    // --- 2. De-Esser ------------------------------------------------------------
    sibilance.setBounds (377, 124, 50, 200);
    addAndMakeVisible (sibilance);
    addKnob ("deess", "DE-ESS", { 364, 356, 76, 76 }, true);
    addToggle (autoButton, "deessOn", { 362, 458, 80, 26 });
    addToggle (splitButton, "deessSplit", { 362, 490, 80, 26 });

    // --- 3. Compresor ------------------------------------------------------------
    needle.setBounds (474, 120, 164, 120);
    addAndMakeVisible (needle);
    addKnob ("threshold", "THRESHOLD", { 475, 278, 76, 76 });
    addKnob ("ratio",     "RATIO",     { 561, 278, 76, 76 });
    addKnob ("punch",     "PUNCH",     { 475, 398, 76, 76 });
    addKnob ("makeup",    "MAKEUP",    { 561, 398, 76, 76 });

    // --- 4. Reverb ---------------------------------------------------------------
    addKnob ("space",     "SPACE", { 671, 122, 74, 74 });
    addKnob ("reverbMix", "MIX",   { 671, 230, 74, 74 });
    addKnob ("decay",     "DECAY", { 671, 338, 74, 74 });
    addToggle (roomButton, "reverbStudio", { 668, 458, 80, 26 });
    roomButton.setClickingTogglesState (true);

    // --- 5. Delay -----------------------------------------------------------------
    delayTime = &addKnob ("delayTime", "TIME", { 779, 122, 74, 74 });
    addKnob ("feedback", "FEEDBACK", { 779, 230, 74, 74 });
    addKnob ("delayMix", "MIX",      { 779, 338, 74, 74 });
    addToggle (syncButton, "delaySync", { 776, 458, 80, 26 });
    attachDelayTime();

    // --- 6. Clipper ---------------------------------------------------------------
    clipBar.setBounds (886, 120, 234, 32);
    addAndMakeVisible (clipBar);
    addKnob ("drive",   "DRIVE / POWER", { 896, 180, 146, 146 }, true);
    addKnob ("shape",   "SOFT / HARD",   { 935, 348, 68, 68 }, true);
    addKnob ("ceiling", "CEILING",       { 890, 436, 70, 70 }, true);
    addKnob ("output",  "OUTPUT",        { 978, 436, 70, 70 });
    outputMeter.setBounds (1066, 180, 54, 316);
    addAndMakeVisible (outputMeter);

    applyTheme();
    startTimerHz (60);
}

MainPanel::~MainPanel()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void MainPanel::timerCallback()
{
    needle.push (proc.compressorGr.exchange (0.0f));
    sibilance.push (proc.sibilanceGr.exchange (0.0f));
    clipBar.push (proc.clipDb.exchange (0.0f));
    outputMeter.push (proc.peakL.exchange (0.0f), proc.peakR.exchange (0.0f));
    display.tick();

    if (delaySynced != (proc.apvts.getRawParameterValue ("delaySync")->load() > 0.5f))
        attachDelayTime();

    abButton.setButtonText (proc.getABSlot() == 0 ? "A | b" : "a | B");
    undoButton.setEnabled (proc.canUndo());
    redoButton.setEnabled (proc.canRedo());
    roomButton.setButtonText (roomButton.getToggleState() ? "STUDIO" : "ROOM");
    analyzeButton.setToggleState (proc.analyzer.getStatus() == AutoEQAnalyzer::Status::listening, juce::dontSendNotification);
    presets.setSelectedId (proc.getPresetIndex() + 1, juce::dontSendNotification);
}

void MainPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0e0f12));
    g.setGradientFill ({ juce::Colour (0xff2a2c31), 0, 0, juce::Colour (0xff151619), 0, (float) panelH, false });
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (3.0f), 10.0f);

    g.setColour (juce::Colours::white.withAlpha (0.018f));      // metal cepillado
    for (int y = 6; y < panelH - 6; y += 3)
        g.drawHorizontalLine (y, 6.0f, (float) panelW - 6.0f);

    for (auto x : { 11.0f, (float) panelW - 11.0f })
        for (auto y : { 14.0f, (float) panelH - 14.0f })
            CustomLookAndFeel::drawScrew (g, x, y);

    // Logo: microfono vectorial + nombre
    g.setColour (lnf.theme.primary);
    g.drawRoundedRectangle (34, 18, 16, 28, 8, 2.5f);
    juce::Path cradle;
    cradle.addCentredArc (42, 36, 14, 14, 0, juce::MathConstants<float>::halfPi, juce::MathConstants<float>::pi * 1.5f, true);
    g.strokePath (cradle, juce::PathStrokeType (2.5f));
    g.drawLine (42, 50, 42, 58, 2.5f);
    g.drawLine (33, 59, 51, 59, 2.5f);

    g.setFont (CustomLookAndFeel::font (27.0f));
    g.setColour (juce::Colour (0xffe8e9ec));
    g.drawText ("VOICE MASTER", 64, 20, 210, 36, juce::Justification::left);
    g.setColour (lnf.theme.primary);
    g.drawText ("PRO", 266, 20, 70, 36, juce::Justification::left);

    for (const auto& m : modules)
    {
        const juce::Rectangle<float> r ((float) m.x, 78.0f, (float) m.w, 448.0f);
        g.setColour (juce::Colour (0xff141518).withAlpha (0.92f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);
        g.setColour (juce::Colour (0xffd6d8dc));
        g.setFont (CustomLookAndFeel::font (m.w < 110 ? 11.5f : 13.5f));
        g.drawText (m.title, m.x, 88, m.w, 20, juce::Justification::centred);
    }

    g.setFont (CustomLookAndFeel::font (10.5f));
    g.setColour (juce::Colour (0xffb9bcc2));
    for (auto* k : knobs)
    {
        const auto b = k->slider.getBounds();
        g.drawText (k->name, b.getCentreX() - 55, b.getBottom() - 1, 110, 14, juce::Justification::centred);
    }
    g.drawText ("S-GR", 349, 328, 106, 14, juce::Justification::centred);
    g.drawText ("CLIPPING", 873, 155, 260, 14, juce::Justification::centred);
    g.drawText ("dBFS", 1062, 500, 54, 14, juce::Justification::centred);
}

//==============================================================================
VoiceMasterProAudioProcessorEditor::VoiceMasterProAudioProcessorEditor (VoiceMasterProAudioProcessor& p)
    : AudioProcessorEditor (p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (panelW * 7 / 10, panelH * 7 / 10, panelW * 2, panelH * 2);
    getConstrainer()->setFixedAspectRatio ((double) panelW / panelH);
    setSize (panelW, panelH);
}

void VoiceMasterProAudioProcessorEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) panelW));
}
