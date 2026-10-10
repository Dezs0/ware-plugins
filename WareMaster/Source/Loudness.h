#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

// Medidor de sonoridad ITU-R BS.1770-4 / EBU R128.
// Momentáneo (400 ms), corto plazo (3 s), integrado con gating y LRA.
// Sin memoria dinámica: el integrado y el LRA usan histogramas de 0.1 LU, aptos para el hilo de audio.
class LoudnessMeter
{
public:
    float momentary = -100.0f, shortTerm = -100.0f, integrated = -100.0f, lra = 0.0f;

    void prepare (double sampleRate)
    {
        designKWeighting (sampleRate);
        binLength = juce::jmax (1, juce::roundToInt (sampleRate * 0.1));
        reset();
    }

    void reset()
    {
        for (auto& f : shelf) f.reset();
        for (auto& f : highPass) f.reset();
        bins.fill (0.0);
        binSum = 0.0;
        binCount = binIndex = binsFilled = 0;
        momEnergy.fill (0.0);
        momCount.fill (0);
        stEnergy.fill (0.0);
        stCount.fill (0);
        momentary = shortTerm = integrated = -100.0f;
        lra = 0.0f;
    }

    // Devuelve true cada vez que se completa un bloque de 100 ms (y se actualizan las lecturas).
    bool process (float left, float right, int numChannels)
    {
        double sum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const double k = highPass[(size_t) ch].process (shelf[(size_t) ch].process (ch == 0 ? left : right));
            sum += k * k;
        }

        binSum += sum;
        if (++binCount < binLength)
            return false;

        bins[(size_t) binIndex] = binSum / binCount;
        binIndex = (binIndex + 1) % numBins;
        binsFilled = juce::jmin (binsFilled + 1, numBins);
        binSum = 0.0;
        binCount = 0;

        const double momE = meanOfLast (4);
        const double stE  = meanOfLast (30);
        momentary = binsFilled >= 4 ? toLufs (momE) : -100.0f;
        shortTerm = toLufs (stE);

        if (binsFilled >= 4)
            addToHistogram (momE, momEnergy, momCount);
        if (binsFilled >= numBins)
            addToHistogram (stE, stEnergy, stCount);

        updateIntegrated();
        updateLra();
        return true;
    }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void reset() { z1 = z2 = 0; }
    };

    static constexpr int numBins = 30;      // 30 x 100 ms = 3 s
    static constexpr int histSize = 800;    // 0.1 LU, de -70 a +10 LUFS

    static float toLufs (double energy) { return energy > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (energy)) : -100.0f; }
    static float binLoudness (int i) { return -70.0f + ((float) i + 0.5f) * 0.1f; }

    double meanOfLast (int n) const
    {
        const int count = juce::jmin (n, binsFilled);
        if (count == 0)
            return 0.0;

        double sum = 0.0;
        for (int b = 1; b <= count; ++b)
            sum += bins[(size_t) ((binIndex - b + numBins) % numBins)];
        return sum / count;
    }

    static void addToHistogram (double energy, std::array<double, histSize>& e, std::array<int, histSize>& c)
    {
        const float l = toLufs (energy);
        if (l <= -70.0f)
            return;   // gate absoluto

        const int i = juce::jlimit (0, histSize - 1, (int) ((l + 70.0f) * 10.0f));
        e[(size_t) i] += energy;
        ++c[(size_t) i];
    }

    void updateIntegrated()
    {
        double sum = 0.0;
        long long count = 0;
        for (int i = 0; i < histSize; ++i) { sum += momEnergy[(size_t) i]; count += momCount[(size_t) i]; }
        if (count == 0)
            return;

        const float relativeGate = toLufs (sum / (double) count) - 10.0f;
        sum = 0.0;
        count = 0;
        for (int i = 0; i < histSize; ++i)
            if (binLoudness (i) > relativeGate)
            {
                sum += momEnergy[(size_t) i];
                count += momCount[(size_t) i];
            }

        if (count > 0)
            integrated = toLufs (sum / (double) count);
    }

    void updateLra()
    {
        double sum = 0.0;
        long long count = 0;
        for (int i = 0; i < histSize; ++i) { sum += stEnergy[(size_t) i]; count += stCount[(size_t) i]; }
        if (count == 0)
            return;

        const float relativeGate = toLufs (sum / (double) count) - 20.0f;
        long long gated = 0;
        for (int i = 0; i < histSize; ++i)
            if (binLoudness (i) > relativeGate)
                gated += stCount[(size_t) i];
        if (gated < 2)
            return;

        auto percentile = [&] (double p)
        {
            const auto wanted = (long long) std::ceil (p * (double) gated);
            long long seen = 0;
            for (int i = 0; i < histSize; ++i)
                if (binLoudness (i) > relativeGate && (seen += stCount[(size_t) i]) >= wanted)
                    return binLoudness (i);
            return binLoudness (histSize - 1);
        };

        lra = juce::jmax (0.0f, percentile (0.95) - percentile (0.10));
    }

    void designKWeighting (double fs)
    {
        {
            const double fc = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
            const double k  = std::tan (juce::MathConstants<double>::pi * fc / fs);
            const double vh = std::pow (10.0, gainDb / 20.0);
            const double vb = std::pow (vh, 0.4996667741545416);
            const double a0 = 1.0 + k / q + k * k;

            for (auto& f : shelf)
            {
                f.b0 = (vh + vb * k / q + k * k) / a0;
                f.b1 = 2.0 * (k * k - vh) / a0;
                f.b2 = (vh - vb * k / q + k * k) / a0;
                f.a1 = 2.0 * (k * k - 1.0) / a0;
                f.a2 = (1.0 - k / q + k * k) / a0;
            }
        }
        {
            const double fc = 38.13547087602444, q = 0.5003270373238773;
            const double k  = std::tan (juce::MathConstants<double>::pi * fc / fs);
            const double a0 = 1.0 + k / q + k * k;

            for (auto& f : highPass)
            {
                f.b0 = 1.0; f.b1 = -2.0; f.b2 = 1.0;
                f.a1 = 2.0 * (k * k - 1.0) / a0;
                f.a2 = (1.0 - k / q + k * k) / a0;
            }
        }
    }

    std::array<Biquad, 2> shelf, highPass;
    std::array<double, numBins> bins {};
    double binSum = 0.0;
    int binCount = 0, binLength = 4800, binIndex = 0, binsFilled = 0;

    std::array<double, histSize> momEnergy {}, stEnergy {};
    std::array<int, histSize> momCount {}, stCount {};
};

//==============================================================================
// Medidor de True Peak (BS.1770 anexo 2): interpolación 4x con FIR polifásico.
// Solo mide: el audio no pasa por aquí, así que no añade latencia.
class TruePeakMeter
{
public:
    void prepare (double sampleRate)
    {
        bypass = sampleRate >= 176400.0;   // a 4x de 44.1k ya no hace falta sobremuestrear

        constexpr int total = taps * phases;
        for (int n = 0; n < total; ++n)
        {
            const double t = ((double) n - (total - 1) * 0.5) / (double) phases;
            const double sinc = std::abs (t) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * t) / (juce::MathConstants<double>::pi * t);
            const double phi = juce::MathConstants<double>::twoPi * ((double) n + 0.5) / (double) total;
            const double window = 0.42 - 0.5 * std::cos (phi) + 0.08 * std::cos (2.0 * phi);   // Blackman
            coeffs[(size_t) (n % phases)][(size_t) (n / phases)] = (float) (sinc * window);
        }

        reset();
    }

    void reset()
    {
        for (auto& h : history) h.fill (0.0f);
        pos.fill (0);
    }

    float process (float x, int ch)
    {
        if (bypass)
            return std::abs (x);

        auto& h = history[(size_t) ch];
        int& p = pos[(size_t) ch];
        h[(size_t) p] = h[(size_t) (p + taps)] = x;   // búfer duplicado: lectura contigua sin módulo
        p = (p + 1) % taps;

        float peak = 0.0f;
        for (int phase = 0; phase < phases; ++phase)
        {
            float acc = 0.0f;
            const auto& c = coeffs[(size_t) phase];
            for (int j = 0; j < taps; ++j)
                acc += c[(size_t) j] * h[(size_t) (p + taps - 1 - j)];
            peak = juce::jmax (peak, std::abs (acc));
        }
        return peak;
    }

private:
    static constexpr int taps = 16, phases = 4;
    std::array<std::array<float, taps>, phases> coeffs {};
    std::array<std::array<float, taps * 2>, 2> history {};
    std::array<int, 2> pos {};
    bool bypass = false;
};
