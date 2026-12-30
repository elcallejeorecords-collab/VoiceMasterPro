// Pruebas de humo del procesador completo. cmake -DVMP_BUILD_TESTS=ON
#include "../Source/PluginProcessor.h"
#include <cstdio>

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("%s  %-58s %.3f\n", ok ? "OK  " : "FAIL", what, value);
    if (! ok) ++failures;
}

static void set (VoiceMasterProAudioProcessor& p, const char* id, float v)
{
    auto* q = p.apvts.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

static juce::AudioBuffer<float> run (VoiceMasterProAudioProcessor& p, juce::AudioBuffer<float> in, int block = 512)
{
    juce::MidiBuffer midi;
    for (int s = 0; s < in.getNumSamples(); s += block)
    {
        juce::AudioBuffer<float> view (in.getArrayOfWritePointers(), 2, s, juce::jmin (block, in.getNumSamples() - s));
        p.processBlock (view, midi);
    }
    return in;
}

static juce::AudioBuffer<float> tone (double sr, double seconds, float hz, float amp)
{
    juce::AudioBuffer<float> b (2, (int) (sr * seconds));
    for (int i = 0; i < b.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c)
            b.setSample (c, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr));
    return b;
}

static double rmsDb (const juce::AudioBuffer<float>& b)
{
    const int half = b.getNumSamples() / 2;
    return juce::Decibels::gainToDecibels ((double) b.getRMSLevel (0, half, half), -120.0);
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::Random random (1);

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        VoiceMasterProAudioProcessor p;
        p.prepareToPlay (sr, 512);
        for (int i = 0; i < 4; ++i)
        {
            p.applyPreset (i);
            juce::AudioBuffer<float> noise (2, 24000);
            for (int c = 0; c < 2; ++c)
                for (int s = 0; s < noise.getNumSamples(); ++s)
                    noise.setSample (c, s, random.nextFloat() * 4.0f - 2.0f);
            const auto out = run (p, noise, 1 + random.nextInt (700));
            bool finite = true;
            for (int s = 0; s < out.getNumSamples(); ++s) finite = finite && std::isfinite (out.getSample (0, s));
            const float ceiling = juce::Decibels::decibelsToGain (p.apvts.getRawParameterValue ("ceiling")->load());
            check (finite && out.getMagnitude (12000, 12000) <= ceiling + 1.0e-4f, "sin NaN y pico <= CEILING", out.getMagnitude (12000, 12000));
        }
    }

    const double sr = 48000.0;

    // De-esser: atenua un tono sibilante y no toca uno grave.
    for (bool split : { false, true })
        for (float hz : { 7000.0f, 300.0f })
        {
            double level[2];
            for (int on = 0; on < 2; ++on)
            {
                AutoDeEsser d;
                d.prepare (sr);
                d.setTargets (0.8f, on == 1, split);
                auto b = tone (sr, 1.0, hz, 0.3f);
                juce::dsp::AudioBlock<float> block (b);
                d.process (block);
                level[on] = rmsDb (b);
            }
            const double change = level[1] - level[0];
            check (hz > 5000 ? change < -6.0 : std::abs (change) < 0.2,
                   hz > 5000 ? "de-esser reduce 7 kHz (dB)" : "de-esser no toca 300 Hz (dB)", change);
        }

    // Compresor: -6 dBFS con umbral -20 y ratio 4.
    {
        VocalCompressor c;
        c.prepare (sr);
        c.setTargets (-20.0f, 4.0f, 0.5f, 0.0f);
        auto b = tone (sr, 2.0, 500.0f, 0.5f);
        juce::dsp::AudioBlock<float> block (b);
        c.process (block);
        const double gr = c.getGainReductionDb();
        check (gr > 8.0 && gr < 13.0, "compresor GR (dB)", gr);
    }

    // Auto-EQ: detecta una resonancia nasal exagerada y la recorta.
    {
        VoiceMasterProAudioProcessor p;
        p.prepareToPlay (sr, 512);
        juce::AudioBuffer<float> voice (2, (int) sr * 6);
        juce::dsp::IIR::Filter<float> resonance;
        resonance.coefficients = juce::dsp::IIR::Coefficients<float>::makePeakFilter (sr, 1000.0, 3.0f, 8.0f);
        float low = 0.0f;
        for (int s = 0; s < voice.getNumSamples(); ++s)
        {
            low += 0.08f * ((random.nextFloat() * 2.0f - 1.0f) - low);   // ruido con caida tipo voz
            const float x = resonance.processSample (low * 0.3f);
            voice.setSample (0, s, x);
            voice.setSample (1, s, x);
        }
        p.analyzer.requestAnalysis();
        run (p, voice);
        p.serviceMessageThread();
        const float nasalGain = p.apvts.getRawParameterValue ("eq3")->load();
        const float nasalFreq = p.apvts.getRawParameterValue ("nasalFreq")->load();
        check (nasalGain < -3.0f, "auto-EQ recorta la banda nasal (dB)", nasalGain);
        check (nasalFreq > 850.0f && nasalFreq < 1150.0f, "auto-EQ localiza la resonancia (Hz)", nasalFreq);

        // Deshacer / rehacer el resultado del analisis
        p.undo();
        check (std::abs (p.apvts.getRawParameterValue ("eq3")->load()) < 0.01f, "undo deshace el analisis", p.apvts.getRawParameterValue ("eq3")->load());
        p.redo();
        check (std::abs (p.apvts.getRawParameterValue ("eq3")->load() - nasalGain) < 0.01f, "redo lo recupera", nasalGain);

        juce::MemoryBlock state;
        p.getStateInformation (state);
        VoiceMasterProAudioProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (q.apvts.getRawParameterValue ("eq3")->load() - nasalGain) < 0.01f, "el estado del proyecto guarda el auto-EQ", nasalGain);
    }

    // Bypass: entrada retrasada exactamente la latencia informada.
    for (int os = 0; os < 2; ++os)
    {
        VoiceMasterProAudioProcessor p;
        set (p, "oversampling", (float) os);
        set (p, "bypass", 1.0f);
        p.prepareToPlay (sr, 512);
        const auto in = tone (sr, 0.5, 1000.0f, 0.4f);
        const auto out = run (p, in);
        const int latency = p.getLatencySamples();
        float error = 0.0f;
        for (int s = 2000; s < in.getNumSamples(); ++s)
            error = juce::jmax (error, std::abs (out.getSample (0, s) - in.getSample (0, s - latency)));
        check (error < 1.0e-5f, "bypass alineado, latencia en muestras:", latency);

        // Con la cadena activa, la latencia informada coincide con la real.
        set (p, "bypass", 0.0f);
        p.prepareToPlay (sr, 512);
        juce::AudioBuffer<float> impulse (2, 4096);
        impulse.clear();
        impulse.setSample (0, 1000, 0.01f);
        impulse.setSample (1, 1000, 0.01f);
        for (auto* id : { "reverbMix", "delayMix", "drive", "body", "clarity", "air", "makeup", "deess" })
            set (p, id, 0.0f);
        set (p, "ratio", 1.0f);
        p.prepareToPlay (sr, 512);
        const auto y = run (p, impulse);
        int peak = 0;
        for (int s = 0; s < y.getNumSamples(); ++s)
            if (std::abs (y.getSample (0, s)) > std::abs (y.getSample (0, peak))) peak = s;
        check (std::abs (peak - 1000 - p.getLatencySamples()) <= 6, "retardo medido del impulso (muestras)", peak - 1000);
    }

    // Rendimiento: fraccion de tiempo real usada.
    {
        VoiceMasterProAudioProcessor p;
        p.prepareToPlay (sr, 256);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        run (p, tone (sr, 20.0, 220.0f, 0.5f), 256);
        const double load = (juce::Time::getMillisecondCounterHiRes() - start) / 20000.0 * 100.0;
        check (load < 50.0, "carga de CPU (% de tiempo real)", load);
    }

    std::printf ("\n%d fallos\n", failures);
    return failures == 0 ? 0 : 1;
}
