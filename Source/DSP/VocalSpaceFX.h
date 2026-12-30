#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>

/**  Modulos 4 y 5: reverb de cabina/estudio y delay estereo sincronizable. */
class VocalReverb
{
public:
    void prepare (double sr, int maxBlock)
    {
        sampleRate = sr;
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 2 };
        using Type = juce::dsp::StateVariableTPTFilterType;

        for (auto* f : { &preHp, &preLp, &postHp, &postLp })
        {
            f->prepare (spec);
            f->reset();
        }
        preHp.setType (Type::highpass);  preHp.setCutoffFrequency (150.0f);
        postHp.setType (Type::highpass); postHp.setCutoffFrequency (150.0f);
        preLp.setType (Type::lowpass);   preLp.setCutoffFrequency (6000.0f);
        postLp.setType (Type::lowpass);  postLp.setCutoffFrequency (6000.0f);

        preDelay.setMaximumDelayInSamples ((int) (sr * 0.1) + 4);
        preDelay.prepare (spec);
        preDelay.reset();
        reverb.prepare (spec);
        reverb.reset();
        wet.setSize (2, maxBlock);
        mix.reset (sr, 0.05);
        preDelaySamples.reset (sr, 0.2);
    }

    void setTargets (float space, float decay, float mixAmount, bool studio)
    {
        juce::dsp::Reverb::Parameters p;
        p.roomSize   = studio ? 0.30f + 0.45f * decay + 0.15f * space
                              : 0.10f + 0.45f * decay + 0.10f * space;
        p.damping    = studio ? 0.45f : 0.70f;
        p.width      = 0.4f + 0.6f * space;
        p.wetLevel   = 0.33f;
        p.dryLevel   = 0.0f;
        p.freezeMode = 0.0f;
        reverb.setParameters (p);   // juce::Reverb suaviza estos valores internamente

        mix.setTargetValue (mixAmount);
        preDelaySamples.setTargetValue ((float) (sampleRate * ((studio ? 0.012 : 0.003) + 0.035 * space)));
    }

    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int n = (int) block.getNumSamples();
        const int channels = juce::jmin (2, (int) block.getNumChannels());

        for (int s = 0; s < n; ++s)
        {
            const float d = preDelaySamples.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
            {
                const float x = preLp.processSample (ch, preHp.processSample (ch, block.getSample (ch, s)));
                preDelay.pushSample (ch, x);
                wet.setSample (ch, s, preDelay.popSample (ch, d));
            }
        }

        auto wetBlock = juce::dsp::AudioBlock<float> (wet).getSubsetChannelBlock (0, (size_t) channels)
                                                          .getSubBlock (0, (size_t) n);
        reverb.process (juce::dsp::ProcessContextReplacing<float> (wetBlock));

        for (int s = 0; s < n; ++s)
        {
            const float m = mix.getNextValue();
            for (int ch = 0; ch < channels; ++ch)
            {
                const float w = postLp.processSample (ch, postHp.processSample (ch, wet.getSample (ch, s)));
                block.setSample (ch, s, block.getSample (ch, s) * (1.0f - 0.5f * m) + w * m);
            }
        }
    }

private:
    double sampleRate = 44100.0;
    juce::dsp::Reverb reverb;
    juce::dsp::StateVariableTPTFilter<float> preHp, preLp, postHp, postLp;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> preDelay;
    juce::SmoothedValue<float> mix, preDelaySamples;
    juce::AudioBuffer<float> wet;
};

class VocalDelay
{
public:
    static constexpr float maxSeconds = 3.0f;

    void prepare (double sr)
    {
        sampleRate = sr;
        const juce::dsp::ProcessSpec spec { sr, 512, 2 };
        line.setMaximumDelayInSamples ((int) (sr * maxSeconds) + 4);
        line.prepare (spec);
        line.reset();

        hp.prepare (spec); lp.prepare (spec);
        hp.setType (juce::dsp::StateVariableTPTFilterType::highpass);
        lp.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        hp.setCutoffFrequency (180.0f);
        lp.setCutoffFrequency (3500.0f);
        hp.reset(); lp.reset();

        time.reset (sr, 0.25);      // cambios de tiempo suaves, estilo cinta
        feedback.reset (sr, 0.05);
        mix.reset (sr, 0.05);
        snapNext = true;
    }

    void setTargets (float milliseconds, float feedbackAmount, float mixAmount)
    {
        const float samples = (float) (juce::jlimit (1.0f, maxSeconds * 1000.0f, milliseconds) * 0.001 * sampleRate);
        if (snapNext) time.setCurrentAndTargetValue (samples); else time.setTargetValue (samples);
        snapNext = false;
        feedback.setTargetValue (feedbackAmount);
        mix.setTargetValue (mixAmount);
    }

    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int channels = juce::jmin (2, (int) block.getNumChannels());

        for (size_t s = 0; s < block.getNumSamples(); ++s)
        {
            const float d = time.getNextValue(), fb = feedback.getNextValue(), m = mix.getNextValue();

            for (int ch = 0; ch < channels; ++ch)
            {
                const float dry = block.getSample (ch, (int) s);
                const float echo = line.popSample (ch, d);
                const float taped = std::tanh (lp.processSample (ch, hp.processSample (ch, echo)));
                line.pushSample (ch, dry + taped * fb);

                // Mix 0..1: hasta 50 % la voz seca se mantiene a nivel completo.
                block.setSample (ch, (int) s, dry * juce::jmin (1.0f, 2.0f * (1.0f - m))
                                              + echo * juce::jmin (1.0f, 2.0f * m));
            }
        }
    }

private:
    double sampleRate = 44100.0;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> line;
    juce::dsp::StateVariableTPTFilter<float> hp, lp;
    juce::SmoothedValue<float> time, feedback, mix;
    bool snapNext = true;
};
