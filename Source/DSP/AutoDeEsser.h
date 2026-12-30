#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

/**  Modulo 2: de-esser adaptativo.

     Detector: energia 5-9.5 kHz comparada con la energia total (relacion en dB),
     por lo que actua igual si el locutor habla suave o fuerte.
     Atenuacion:
       SPLIT apagado -> EQ dinamico (campana en 7 kHz).
       SPLIT encendido -> split-band Linkwitz-Riley, solo se baja 5-10 kHz.     */
class AutoDeEsser
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        const juce::dsp::ProcessSpec spec { sr, 512, 2 };
        using SVF = juce::dsp::StateVariableTPTFilterType;
        using LR  = juce::dsp::LinkwitzRileyFilterType;
        const float nyq = (float) sr * 0.45f;

        const auto setup = [&spec] (auto& f, auto type, float hz)
        {
            f.prepare (spec);
            f.setType (type);
            f.setCutoffFrequency (hz);
            f.reset();
        };

        setup (detectHp, SVF::highpass, juce::jmin (5000.0f, nyq));
        setup (detectLp, SVF::lowpass,  juce::jmin (9500.0f, nyq));
        setup (bell,     SVF::bandpass, juce::jmin (7070.0f, nyq));
        bell.setResonance (bellQ);
        setup (crossLow,  LR::lowpass, juce::jmin (5000.0f, nyq * 0.9f));
        setup (crossHigh, LR::lowpass, juce::jmin (10000.0f, nyq));
        setup (lowAllpass, LR::allpass, juce::jmin (10000.0f, nyq));

        attack  = coefficient (0.0005);
        release = coefficient (0.040);
        amount.reset (sr, 0.05);
        splitMix.reset (sr, 0.03);
        bandEnv = fullEnv = reductionDb = 0.0f;
        meter.store (0.0f);
    }

    void setTargets (float amount01, bool enabled, bool split)
    {
        amount.setTargetValue (enabled ? amount01 : 0.0f);
        splitMix.setTargetValue (split ? 1.0f : 0.0f);
    }

    float getReductionDb() noexcept { return meter.exchange (0.0f); }

    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int channels = juce::jmin (2, (int) block.getNumChannels());
        float peakReduction = 0.0f;

        for (size_t s = 0; s < block.getNumSamples(); ++s)
        {
            float band = 0.0f, full = 0.0f;

            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = block.getSample (ch, (int) s);
                const float y = detectLp.processSample (ch, detectHp.processSample (ch, x));
                band = juce::jmax (band, y * y);
                full = juce::jmax (full, x * x);
            }

            bandEnv = follow (bandEnv, band);
            fullEnv = follow (fullEnv, full);

            const float a = amount.getNextValue();
            float wanted = 0.0f;

            if (fullEnv > 1.0e-6f)   // por debajo de -60 dB no se actua
            {
                const float ratioDb = 10.0f * std::log10 ((bandEnv + 1.0e-12f) / (fullEnv + 1.0e-12f));
                const float threshold = -7.0f - 7.0f * a;
                wanted = juce::jlimit (0.0f, 15.0f * a, (ratioDb - threshold) * 1.5f * juce::jmin (1.0f, a * 3.0f));
            }

            reductionDb += (wanted > reductionDb ? attack : release) * (wanted - reductionDb);
            peakReduction = juce::jmax (peakReduction, reductionDb);

            const float g = juce::Decibels::decibelsToGain (-reductionDb);
            const float mix = splitMix.getNextValue();

            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = block.getSample (ch, (int) s);

                // EQ dinamico: con g == 1 la salida es identica a la entrada.
                const float bp = bell.processSample (ch, x) / bellQ;
                const float dynamicEq = x + (g - 1.0f) * bp;

                // Split-band de suma plana.
                float low = 0.0f, high = 0.0f, mid = 0.0f, top = 0.0f;
                crossLow.processSample (ch, x, low, high);
                crossHigh.processSample (ch, high, mid, top);
                const float split = lowAllpass.processSample (ch, low) + g * mid + top;

                block.setSample (ch, (int) s, dynamicEq + mix * (split - dynamicEq));
            }
        }

        if (peakReduction > meter.load())
            meter.store (peakReduction);
    }

private:
    static constexpr float bellQ = 1.4f;

    float coefficient (double seconds) const { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }
    float follow (float env, float in) const { return env + (in > env ? attack : release) * (in - env); }

    double sampleRate = 44100.0;
    juce::dsp::StateVariableTPTFilter<float> detectHp, detectLp, bell;
    juce::dsp::LinkwitzRileyFilter<float> crossLow, crossHigh, lowAllpass;
    juce::SmoothedValue<float> amount, splitMix;
    float attack = 0.0f, release = 0.0f, bandEnv = 0.0f, fullEnv = 0.0f, reductionDb = 0.0f;
    std::atomic<float> meter { 0.0f };
};
