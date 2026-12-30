#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

/**  Modulo 6: clipper hibrido soft/hard con oversampling 2x o 4x.
     La salida nunca supera CEILING (pico de muestra); OUTPUT solo atenua.      */
class OversampledClipper
{
public:
    void prepare (double sr, int maxBlock)
    {
        using OS = juce::dsp::Oversampling<float>;
        for (size_t i = 0; i < oversamplers.size(); ++i)
        {
            oversamplers[i] = std::make_unique<OS> ((size_t) 2, i + 1, OS::filterHalfBandFIREquiripple, true, true);
            oversamplers[i]->initProcessing ((size_t) maxBlock);
        }
        for (auto* s : { &drive, &ceiling, &output, &shape })
            s->reset (sr, 0.05);
        fade.reset (sr, 0.008);
        fade.setCurrentAndTargetValue (1.0f);
        scratch.setSize (2, maxBlock);
        clipMeter.store (0.0f);
        snapNext = true;
    }

    /** factorIndex: 0 = 2x, 1 = 4x. */
    void setTargets (float driveDb, float ceilingDb, float outputDb, float hardness01, int factorIndex)
    {
        const auto set = [this] (juce::SmoothedValue<float>& s, float v)
        {
            if (snapNext) s.setCurrentAndTargetValue (v); else s.setTargetValue (v);
        };
        set (drive, juce::Decibels::decibelsToGain (driveDb));
        set (ceiling, juce::Decibels::decibelsToGain (ceilingDb));
        set (output, juce::Decibels::decibelsToGain (outputDb));
        set (shape, hardness01);
        requested = juce::jlimit (0, 1, factorIndex);
        if (snapNext) active = requested;
        snapNext = false;
    }

    int getLatencySamples (int factorIndex) const
    {
        auto& os = oversamplers[(size_t) juce::jlimit (0, 1, factorIndex)];
        return os != nullptr ? juce::roundToInt (os->getLatencyInSamples()) : 0;
    }

    int getActiveLatency() const     { return getLatencySamples (active); }
    float getClippingDb() noexcept   { return clipMeter.exchange (0.0f); }

    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int n = (int) block.getNumSamples();
        const int channels = juce::jmin (2, (int) block.getNumChannels());

        // Cambio de 2x/4x sin clic: fundido a cero, conmutar, fundido de vuelta.
        if (requested != active && fade.getCurrentValue() <= 0.0f)
        {
            active = requested;
            oversamplers[(size_t) active]->reset();
        }
        fade.setTargetValue (requested != active ? 0.0f : 1.0f);

        for (int s = 0; s < n; ++s)
        {
            const float g = drive.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
                scratch.setSample (ch, s, block.getSample (juce::jmin (ch, channels - 1), s) * g);
        }

        auto input = juce::dsp::AudioBlock<float> (scratch).getSubBlock (0, (size_t) n);
        auto& os = *oversamplers[(size_t) active];
        auto up = os.processSamplesUp (input);

        const float ceil = ceiling.skip (n);
        const float knee = 0.35f + 0.63f * shape.skip (n);   // 0 = suave, 1 = casi duro
        float maxOver = 1.0f;

        for (size_t ch = 0; ch < up.getNumChannels(); ++ch)
        {
            auto* data = up.getChannelPointer (ch);
            for (size_t s = 0; s < up.getNumSamples(); ++s)
            {
                const float x = data[s] / ceil;
                const float a = std::abs (x);
                if (a > knee)
                {
                    const float y = knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee));
                    maxOver = juce::jmax (maxOver, a / y);
                    data[s] = std::copysign (y * ceil, x);
                }
            }
        }

        os.processSamplesDown (input);

        for (int s = 0; s < n; ++s)
        {
            const float out = output.getNextValue() * fade.getNextValue();
            for (int ch = 0; ch < channels; ++ch)   // red de seguridad tras el filtro de bajada
                block.setSample (ch, s, juce::jlimit (-ceil, ceil, scratch.getSample (ch, s)) * out);
        }

        const float clipDb = juce::Decibels::gainToDecibels (maxOver);
        if (clipDb > clipMeter.load())
            clipMeter.store (clipDb);
    }

private:
    std::array<std::unique_ptr<juce::dsp::Oversampling<float>>, 2> oversamplers;
    juce::SmoothedValue<float> drive, ceiling, output, shape, fade;
    juce::AudioBuffer<float> scratch;
    int active = 1, requested = 1;
    bool snapNext = true;
    std::atomic<float> clipMeter { 0.0f };
};
