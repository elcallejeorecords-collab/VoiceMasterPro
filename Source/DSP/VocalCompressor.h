#pragma once
#include <juce_dsp/juce_dsp.h>
#include <atomic>

/**  Modulo 3: compresor vocal con deteccion hibrida RMS/Peak, rodilla suave,
     estereo enlazado y release dependiente del programa.
     PUNCH: mas alto = ataque mas lento (pasan los transitorios) y release mas agil. */
class VocalCompressor
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        for (auto* s : { &threshold, &ratio, &punch, &makeup })
            s->reset (sr, 0.05);
        rmsState = fastGr = slowGr = 0.0f;
        peakState = 0.0f;
        meter.store (0.0f);
        snapNext = true;
    }

    void setTargets (float thresholdDb, float ratioValue, float punch01, float makeupDb)
    {
        const auto set = [this] (juce::SmoothedValue<float>& s, float v)
        {
            if (snapNext) s.setCurrentAndTargetValue (v); else s.setTargetValue (v);
        };
        set (threshold, thresholdDb); set (ratio, ratioValue); set (punch, punch01); set (makeup, makeupDb);
        snapNext = false;
    }

    float getGainReductionDb() noexcept { return meter.exchange (0.0f); }

    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int n = (int) block.getNumSamples();
        const int channels = juce::jmin (2, (int) block.getNumChannels());

        const float p = punch.skip (n);
        const float attack      = coefficient (0.002 + 0.028 * p);
        const float fastRelease = coefficient (0.150 - 0.090 * p);
        const float slowAttack  = coefficient (0.200);
        const float slowRelease = coefficient (0.600 - 0.250 * p);
        const float rmsCoeff    = coefficient (0.010);
        const float peakDecay   = 1.0f - coefficient (0.020);

        float maxReduction = 0.0f;

        for (int s = 0; s < n; ++s)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                peak = juce::jmax (peak, std::abs (block.getSample (ch, s)));

            rmsState += rmsCoeff * (peak * peak - rmsState);
            peakState = juce::jmax (peak, peakState * peakDecay);

            const float level = 0.7f * std::sqrt (rmsState) * 1.414f + 0.3f * peakState;
            const float over = juce::Decibels::gainToDecibels (level, -100.0f) - threshold.getNextValue();
            const float slope = 1.0f - 1.0f / ratio.getNextValue();

            float wanted = 0.0f;
            if (over >= knee * 0.5f)       wanted = slope * over;
            else if (over > -knee * 0.5f)  wanted = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

            // Dos envolventes: la rapida sigue las silabas, la lenta las frases.
            fastGr += (wanted > fastGr ? attack : fastRelease) * (wanted - fastGr);
            slowGr += (wanted > slowGr ? slowAttack : slowRelease) * (wanted - slowGr);
            const float reduction = juce::jmax (fastGr, slowGr);
            maxReduction = juce::jmax (maxReduction, reduction);

            const float gain = juce::Decibels::decibelsToGain (makeup.getNextValue() - reduction);
            for (int ch = 0; ch < channels; ++ch)
                block.setSample (ch, s, block.getSample (ch, s) * gain);
        }

        if (maxReduction > meter.load())
            meter.store (maxReduction);
    }

private:
    static constexpr float knee = 8.0f;
    float coefficient (double seconds) const { return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate))); }

    double sampleRate = 44100.0;
    juce::SmoothedValue<float> threshold, ratio, punch, makeup;
    float rmsState = 0.0f, peakState = 0.0f, fastGr = 0.0f, slowGr = 0.0f;
    bool snapNext = true;
    std::atomic<float> meter { 0.0f };
};
