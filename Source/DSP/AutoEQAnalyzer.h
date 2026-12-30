#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

/**  Modulo 1: analizador FFT + Auto-EQ correctivo + controles de tono.

     El analisis NO busca un espectro literalmente plano (eso dejaria la voz
     chillona): compara la densidad espectral media de la voz con una curva
     objetivo de locucion y corrige la DESVIACION respecto a esa curva.
     Todo corre en el hilo de audio sin reservar memoria.                      */
class AutoEQAnalyzer
{
public:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder, hop = fftSize / 2;
    static constexpr int numBands = 8;
    static constexpr float analysisSeconds = 4.0f, maxSeconds = 12.0f;

    static constexpr std::array<float, numBands> defaultFreqs { 110.f, 220.f, 420.f, 950.f, 1800.f, 3500.f, 7000.f, 12000.f };
    static constexpr std::array<float, numBands> bandQ        { 0.9f,  1.1f,  1.4f,  1.4f,  1.1f,   1.0f,   1.0f,   0.8f };

    struct Settings
    {
        std::array<float, numBands> gainDb {};
        float boxFreq = 420.f, nasalFreq = 950.f, body = 0.f, clarity = 0.f, air = 0.f;
    };

    struct Result { std::array<float, numBands> gainDb {}; float boxFreq = 420.f, nasalFreq = 950.f; };

    enum class Status { idle, listening, done, notEnoughVoice };

    using Coeffs  = juce::dsp::IIR::Coefficients<float>;
    using Array   = juce::dsp::IIR::ArrayCoefficients<float>;

    // Indices del banco: HPF, 8 bandas correctivas, Body, Clarity, Air.
    static constexpr int numFilters = 1 + numBands + 3;

    /** Coeficientes de una etapa; la GUI usa la misma funcion para dibujar la curva. */
    static std::array<float, 6> makeStage (int index, const Settings& s, double sr)
    {
        const auto limit = [sr] (float f) { return juce::jmin (f, (float) sr * 0.45f); };
        const auto gain  = [] (float db) { return juce::Decibels::decibelsToGain (db); };

        if (index == 0)
            return Array::makeHighPass (sr, 70.0f, 0.707f);

        if (index <= numBands)
        {
            const int b = index - 1;
            const float f = b == 2 ? s.boxFreq : (b == 3 ? s.nasalFreq : defaultFreqs[(size_t) b]);
            return Array::makePeakFilter (sr, limit (f), bandQ[(size_t) b], gain (s.gainDb[(size_t) b]));
        }

        if (index == numBands + 1) return Array::makePeakFilter (sr, 140.0f, 0.8f, gain (s.body));
        if (index == numBands + 2) return Array::makePeakFilter (sr, limit (3100.0f), 0.9f, gain (s.clarity));
        return Array::makeHighShelf (sr, limit (10000.0f), 0.6f, gain (s.air));
    }

    void prepare (double newSampleRate)
    {
        sampleRate = newSampleRate;

        for (int i = 0; i < numFilters; ++i)
        {
            coeffs[(size_t) i] = new Coeffs (1.f, 0.f, 0.f, 1.f, 0.f, 0.f);
            *coeffs[(size_t) i] = makeStage (i, current, sampleRate);

            for (auto& channel : filters)
            {
                channel[(size_t) i].coefficients = coeffs[(size_t) i];
                channel[(size_t) i].reset();
            }
        }

        for (auto& s : smoothed)
            s.reset (sampleRate, 0.08);

        harmonicLp.reset();
        harmonicLp.prepare ({ sampleRate, 512, 2 });
        harmonicLp.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        harmonicLp.setCutoffFrequency (220.0f);
        dcState = { 0.f, 0.f };
        listening = false;
        status.store (Status::idle);
        snapNext = true;
    }

    void setTargets (const Settings& s)
    {
        std::array<float, numValues> v {};
        for (int i = 0; i < numBands; ++i) v[(size_t) i] = s.gainDb[(size_t) i];
        v[8] = s.boxFreq; v[9] = s.nasalFreq; v[10] = s.body; v[11] = s.clarity; v[12] = s.air;

        for (size_t i = 0; i < v.size(); ++i)
        {
            if (snapNext) smoothed[i].setCurrentAndTargetValue (v[i]);
            else          smoothed[i].setTargetValue (v[i]);
        }
        snapNext = false;
    }

    // --- Control del analisis (seguro desde cualquier hilo) --------------------
    void requestAnalysis() noexcept      { startRequest.store (true); }
    Status getStatus() const noexcept    { return status.load(); }
    float getProgress() const noexcept   { return progress.load(); }

    /** Devuelve true una sola vez cuando hay un resultado nuevo. */
    bool fetchResult (Result& out) noexcept
    {
        if (! resultReady.load (std::memory_order_acquire))
            return false;
        out = result;
        resultReady.store (false, std::memory_order_release);
        return true;
    }

    /** El bloque debe ser corto (<= 32 muestras): los coeficientes se actualizan una vez por bloque. */
    void process (juce::dsp::AudioBlock<float>& block)
    {
        const int n = (int) block.getNumSamples();
        const int channels = juce::jmin (2, (int) block.getNumChannels());

        capture (block, n, channels);

        std::array<float, numValues> v {};
        for (size_t i = 0; i < v.size(); ++i)
            v[i] = smoothed[i].skip (n);

        for (int i = 0; i < numBands; ++i) current.gainDb[(size_t) i] = v[(size_t) i];
        current.boxFreq = v[8]; current.nasalFreq = v[9];
        current.body = v[10]; current.clarity = v[11]; current.air = v[12];

        for (int i = 0; i < numFilters; ++i)
            *coeffs[(size_t) i] = makeStage (i, current, sampleRate);

        const float harmonics = current.body / 8.0f * 0.18f;

        for (int ch = 0; ch < channels; ++ch)
        {
            auto* data = block.getChannelPointer ((size_t) ch);

            for (int s = 0; s < n; ++s)
            {
                float x = data[s];
                for (auto& f : filters[(size_t) ch])
                    x = f.processSample (x);

                // Realce armonico: saturacion asimetrica solo de los graves.
                const float low = harmonicLp.processSample (ch, x);
                const float sat = std::tanh (2.0f * low + 0.3f) - std::tanh (0.3f);
                const float extra = sat * 0.5f - low;
                dcState[(size_t) ch] += 0.002f * (extra - dcState[(size_t) ch]);
                data[s] = x + harmonics * (extra - dcState[(size_t) ch]);
            }

            for (auto& f : filters[(size_t) ch])
                f.snapToZero();
        }
    }

private:
    static constexpr int numValues = 13;

    void capture (const juce::dsp::AudioBlock<float>& block, int n, int channels)
    {
        if (startRequest.exchange (false))
        {
            listening = true;
            fill = 0; voicedFrames = 0; totalSamples = 0;
            power.fill (0.0);
            progress.store (0.0f);
            status.store (Status::listening);
        }

        if (! listening)
            return;

        const int neededFrames = (int) (analysisSeconds * sampleRate / hop);

        for (int s = 0; s < n && listening; ++s)
        {
            float mono = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                mono += block.getSample (ch, s);
            frame[(size_t) fill++] = mono / (float) channels;
            ++totalSamples;

            if (fill == fftSize)
            {
                analyseFrame();
                std::copy (frame.begin() + hop, frame.end(), frame.begin());
                fill = fftSize - hop;
                progress.store (juce::jmin (1.0f, (float) voicedFrames / (float) neededFrames));
            }

            if (voicedFrames >= neededFrames || totalSamples >= (int) (maxSeconds * sampleRate))
                finish (neededFrames);
        }
    }

    void analyseFrame()
    {
        double energy = 0.0;
        for (auto x : frame) energy += (double) x * x;

        if (std::sqrt (energy / fftSize) < 0.004)   // puerta a -48 dBFS: ignora silencios
            return;

        std::fill (fftData.begin(), fftData.end(), 0.0f);
        std::copy (frame.begin(), frame.end(), fftData.begin());
        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data(), true);

        for (size_t i = 0; i < power.size(); ++i)
            power[i] += (double) fftData[i] * fftData[i];

        ++voicedFrames;
    }

    double densityDb (float lowHz, float highHz) const
    {
        const int lo = juce::jlimit (1, fftSize / 2, (int) std::floor (lowHz * fftSize / sampleRate));
        const int hi = juce::jlimit (lo, fftSize / 2, (int) std::ceil (highHz * fftSize / sampleRate));
        double sum = 0.0;
        for (int i = lo; i <= hi; ++i) sum += power[(size_t) i];
        return 10.0 * std::log10 (sum / ((hi - lo + 1) * juce::jmax (1, voicedFrames)) + 1.0e-20);
    }

    /** Curva objetivo (densidad espectral relativa, dB) de una voz de locucion. */
    static float targetDb (float hz)
    {
        static constexpr float f[] { 110.f, 220.f, 420.f, 950.f, 1800.f, 3500.f, 7000.f, 12000.f };
        static constexpr float d[] {  40.f,  43.f,  41.f,  32.f,   27.f,   21.f,   14.f,     7.f };
        if (hz <= f[0]) return d[0];
        for (int i = 1; i < 8; ++i)
            if (hz <= f[i])
                return juce::jmap (std::log (hz / f[i - 1]) / std::log (f[i] / f[i - 1]), d[i - 1], d[i]);
        return d[7];
    }

    /** Busca la resonancia mas sobresaliente dentro de un rango. */
    float findResonance (float lowHz, float highHz, float fallback) const
    {
        float best = fallback;
        double bestExcess = -1.0e9;
        for (float f = lowHz; f <= highHz; f *= 1.06f)
        {
            const double excess = densityDb (f / 1.19f, f * 1.19f) - targetDb (f);
            if (excess > bestExcess) { bestExcess = excess; best = f; }
        }
        return best;
    }

    void finish (int neededFrames)
    {
        listening = false;
        progress.store (1.0f);

        if (voicedFrames < neededFrames / 3 || resultReady.load())
        {
            status.store (Status::notEnoughVoice);
            return;
        }

        Result r;
        r.boxFreq   = findResonance (300.0f, 600.0f, 420.0f);
        r.nasalFreq = findResonance (700.0f, 1400.0f, 950.0f);

        std::array<double, numBands> deviation {};
        double mean = 0.0;

        for (int b = 0; b < numBands; ++b)
        {
            const float f = b == 2 ? r.boxFreq : (b == 3 ? r.nasalFreq : defaultFreqs[(size_t) b]);
            deviation[(size_t) b] = densityDb (f / 1.41f, f * 1.41f) - targetDb (f);
            mean += deviation[(size_t) b] / numBands;
        }

        for (int b = 0; b < numBands; ++b)
        {
            const float limit = (b == 0 || b == numBands - 1) ? 3.0f : 6.0f;
            r.gainDb[(size_t) b] = juce::jlimit (-limit, limit * 0.67f,
                                                 (float) (-0.65 * (deviation[(size_t) b] - mean)));
        }

        result = r;
        resultReady.store (true, std::memory_order_release);
        status.store (Status::done);
    }

    double sampleRate = 44100.0;
    Settings current;
    std::array<Coeffs::Ptr, numFilters> coeffs;
    std::array<std::array<juce::dsp::IIR::Filter<float>, numFilters>, 2> filters;
    std::array<juce::SmoothedValue<float>, numValues> smoothed;
    juce::dsp::StateVariableTPTFilter<float> harmonicLp;
    std::array<float, 2> dcState {};
    bool snapNext = true;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, fftSize> frame {};
    std::array<float, fftSize * 2> fftData {};
    std::array<double, fftSize / 2 + 1> power {};
    int fill = 0, voicedFrames = 0, totalSamples = 0;
    bool listening = false;

    Result result;
    std::atomic<bool> startRequest { false }, resultReady { false };
    std::atomic<Status> status { Status::idle };
    std::atomic<float> progress { 0.0f };
};
