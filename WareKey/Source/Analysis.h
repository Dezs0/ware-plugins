#pragma once

#include <juce_dsp/juce_dsp.h>

// Detección de tempo y tonalidad (sin estado: se llama desde el hilo de análisis).
namespace analysis
{
struct TempoResult
{
    bool valid = false;
    float bpm = 0.0f;          // redondeado si está muy cerca de un entero
    float precise = 0.0f;      // valor exacto medido
    float confidence = 0.0f;   // 0..1
};

// Tonalidad: 0..11 = mayor (Do..Si), 12..23 = menor (Do..Si).
struct KeyResult
{
    bool valid = false;
    int key = -1, second = -1;
    float confidence = 0.0f;
    std::array<float, 12> chroma {};   // fuerza de cada nota (0..1)
};

inline int keyRoot (int key)  { return key % 12; }
inline bool keyMinor (int key) { return key >= 12; }
inline int relativeKey (int key) { return keyMinor (key) ? (keyRoot (key) + 3) % 12 : 12 + (keyRoot (key) + 9) % 12; }

// Nombres como en Auto-Tune / MetaTune: letras con sostenidos (KEY) y Major / Minor (SCALE).
inline juce::String noteName (int pc)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[(pc % 12 + 12) % 12];
}

// Otra forma de escribir las teclas negras (algunas webs y DAWs usan bemoles).
inline juce::String flatName (int pc)
{
    static const char* names[] = { "", "Db", "", "Eb", "", "", "Gb", "", "Ab", "", "Bb", "" };
    return names[(pc % 12 + 12) % 12];
}

inline juce::String scaleName (int key) { return keyMinor (key) ? "Minor" : "Major"; }
inline juce::String keyName (int key)   { return noteName (keyRoot (key)) + " " + scaleName (key); }
inline juce::String keyShort (int key)  { return noteName (keyRoot (key)) + (keyMinor (key) ? "m" : ""); }

// Rueda Camelot (para mezclar en armonía): Do mayor = 8B, La menor = 8A.
inline juce::String camelot (int key)
{
    const int pc = keyRoot (key);
    int n = keyMinor (key) ? (7 * pc + 5) % 12 : (7 * pc + 8) % 12;
    if (n == 0) n = 12;
    return juce::String (n) + (keyMinor (key) ? "A" : "B");
}

// Notas de la escala (para resaltarlas en el gráfico).
inline bool inScale (int key, int pc)
{
    static const int majorSteps[] = { 0, 2, 4, 5, 7, 9, 11 };
    static const int minorSteps[] = { 0, 2, 3, 5, 7, 8, 10 };
    const int interval = ((pc - keyRoot (key)) % 12 + 12) % 12;
    for (int s : keyMinor (key) ? minorSteps : majorSteps)
        if (s == interval)
            return true;
    return false;
}

//==============================================================================
namespace detail
{
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        void lowPass (double freq, double sampleRate)
        {
            const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
            const double cosw = std::cos (w0), alpha = std::sin (w0) / juce::MathConstants<double>::sqrt2;
            const double a0 = 1.0 + alpha;
            b0 = b2 = (1.0 - cosw) * 0.5 / a0;
            b1 = (1.0 - cosw) / a0;
            a1 = -2.0 * cosw / a0;
            a2 = (1.0 - alpha) / a0;
        }

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    inline std::vector<float> hann (int size)
    {
        std::vector<float> w ((size_t) size);
        for (int i = 0; i < size; ++i)
            w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        return w;
    }

    // Fuerza de los ataques (flujo espectral con compresión logarítmica), ~172 valores por segundo.
    inline std::vector<float> onsetEnvelope (const float* x, int n, double sampleRate, double& frameRate)
    {
        constexpr int order = 10, size = 1 << order;
        const int hop = juce::jmax (1, juce::roundToInt (sampleRate / 172.0));
        frameRate = sampleRate / hop;

        juce::dsp::FFT fft (order);
        const auto window = hann (size);
        std::vector<float> buf ((size_t) size * 2), prev ((size_t) size / 2 + 1, 0.0f), env;
        env.reserve ((size_t) (n / hop + 1));

        for (int start = 0; start + size <= n; start += hop)
        {
            for (int i = 0; i < size; ++i)
                buf[(size_t) i] = x[start + i] * window[(size_t) i];
            std::fill (buf.begin() + size, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data());

            float flux = 0.0f;
            for (int k = 1; k <= size / 2; ++k)
            {
                const float l = std::log1p (100.0f * buf[(size_t) k]);
                flux += juce::jmax (0.0f, l - prev[(size_t) k]);
                prev[(size_t) k] = l;
            }
            env.push_back (flux);
        }

        // Resta la media local (0.4 s) y se queda con lo que sobresale: los golpes.
        const int m = (int) env.size();
        const int half = juce::jmax (1, juce::roundToInt (frameRate * 0.2));
        std::vector<double> prefix ((size_t) m + 1, 0.0);
        for (int i = 0; i < m; ++i)
            prefix[(size_t) i + 1] = prefix[(size_t) i] + env[(size_t) i];

        std::vector<float> out ((size_t) m);
        for (int i = 0; i < m; ++i)
        {
            const int a = juce::jmax (0, i - half), b = juce::jmin (m, i + half + 1);
            const double mean = (prefix[(size_t) b] - prefix[(size_t) a]) / (b - a);
            out[(size_t) i] = juce::jmax (0.0f, env[(size_t) i] - (float) mean);
        }
        return out;
    }
}

//==============================================================================
inline TempoResult estimateTempo (const float* x, int n, double sampleRate)
{
    double fr = 0.0;
    auto e = detail::onsetEnvelope (x, n, sampleRate, fr);
    const int frames = (int) e.size();
    if (frames < fr * 4.0)
        return {};

    double mean = 0.0;
    for (float v : e) mean += v;
    mean /= frames;
    for (auto& v : e) v -= (float) mean;

    // Autocorrelación hasta 16 tiempos a 60 BPM.
    const int maxLag = juce::jmin (frames - 2, (int) std::ceil (fr * 16.0));
    std::vector<double> ac ((size_t) maxLag + 2, 0.0);
    for (int lag = 1; lag <= maxLag; ++lag)
    {
        double s = 0.0;
        for (int t = 0; t + lag < frames; ++t)
            s += (double) e[(size_t) t] * e[(size_t) (t + lag)];
        ac[(size_t) lag] = s / (frames - lag);
    }

    auto acAt = [&] (double lag)
    {
        if (lag >= maxLag) return 0.0;
        const int i = (int) lag;
        const double f = lag - i;
        return ac[(size_t) i] * (1.0 - f) + ac[(size_t) i + 1] * f;
    };

    // Puntaje de un tempo: los golpes se repiten en todos los múltiplos de su período.
    auto score = [&] (double bpm, int maxMultiples)
    {
        const double lag = 60.0 * fr / bpm;
        double s = 0.0;
        int count = 0;
        for (int k = 1; k <= maxMultiples && k * lag < maxLag; ++k, ++count)
            s += acAt (k * lag);
        return count > 0 ? s / count : 0.0;
    };

    // Búsqueda gruesa (60-200 BPM) con preferencia suave por tempos cercanos a 120
    // (resuelve la duda entre la mitad y el doble).
    double best = 0.0, bestScore = -1.0e30, sum = 0.0, top = -1.0e30;
    int count = 0;
    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.25)
    {
        const double raw = score (bpm, 4);
        const double octaves = std::log2 (bpm / 120.0);
        const double weighted = raw * std::exp (-0.5 * octaves * octaves / (0.9 * 0.9));
        if (weighted > bestScore) { bestScore = weighted; best = bpm; }
        sum += raw;
        top = juce::jmax (top, raw);
        ++count;
    }
    if (top <= 0.0)
        return {};

    // Afinado fino con todos los múltiplos que entran (mucha precisión en temas largos).
    double fine = best, fineScore = -1.0e30;
    for (double bpm = best - 1.5; bpm <= best + 1.5; bpm += 0.01)
        if (const double s = score (bpm, 48); s > fineScore) { fineScore = s; fine = bpm; }

    TempoResult r;
    r.valid = true;
    r.precise = (float) fine;
    r.bpm = std::abs (fine - std::round (fine)) < 0.2 ? (float) std::round (fine) : (float) (std::round (fine * 10.0) / 10.0);
    const double ratio = score (best, 4) / juce::jmax (1.0e-12, sum / count);
    r.confidence = (float) juce::jlimit (0.0, 1.0, (ratio - 1.0) / 3.0);
    return r;
}

//==============================================================================
inline KeyResult estimateKey (const float* x, int n, double sampleRate)
{
    // Baja a ~11 kHz (filtro antialias + diezmado): más resolución en los graves.
    const int factor = juce::jmax (1, juce::roundToInt (sampleRate / 11025.0));
    const double sr = sampleRate / factor;
    detail::Biquad lp1, lp2;
    lp1.lowPass (sr * 0.4, sampleRate);
    lp2 = lp1;

    std::vector<float> y;
    y.reserve ((size_t) (n / factor + 1));
    for (int i = 0; i < n; ++i)
    {
        const double v = lp2.process (lp1.process (x[i]));
        if (i % factor == 0)
            y.push_back ((float) v);
    }

    constexpr int order = 13, size = 1 << order, hop = size / 2;
    if ((int) y.size() < size)
        y.resize ((size_t) size, 0.0f);

    juce::dsp::FFT fft (order);
    const auto window = detail::hann (size);
    const int k0 = (int) std::ceil (55.0 * size / sr), k1 = juce::jmin (size / 2 - 1, (int) (4200.0 * size / sr));
    if (k1 <= k0 + 2)
        return {};

    std::vector<double> midi ((size_t) k1 + 1);
    for (int k = k0; k <= k1; ++k)
        midi[(size_t) k] = 69.0 + 12.0 * std::log2 ((k * sr / size) / 440.0);

    const int frames = ((int) y.size() - size) / hop + 1;
    std::vector<float> spectra ((size_t) frames * (size_t) (k1 + 1));
    std::vector<float> buf ((size_t) size * 2);
    double tuneRe = 0.0, tuneIm = 0.0;

    // 1) Espectros y afinación global (temas que no están en La 440).
    for (int f = 0; f < frames; ++f)
    {
        for (int i = 0; i < size; ++i)
            buf[(size_t) i] = y[(size_t) (f * hop + i)] * window[(size_t) i];
        std::fill (buf.begin() + size, buf.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (buf.data());

        float* s = spectra.data() + (size_t) f * (size_t) (k1 + 1);
        float frameMax = 0.0f;
        for (int k = k0; k <= k1; ++k)
        {
            s[k] = buf[(size_t) k];
            frameMax = juce::jmax (frameMax, s[k]);
        }
        for (int k = k0 + 1; k < k1; ++k)
            if (s[k] > s[k - 1] && s[k] >= s[k + 1] && s[k] > frameMax * 0.05f)
            {
                const double phase = juce::MathConstants<double>::twoPi * (midi[(size_t) k] - std::round (midi[(size_t) k]));
                tuneRe += s[k] * std::cos (phase);
                tuneIm += s[k] * std::sin (phase);
            }
    }
    const double tuning = std::atan2 (tuneIm, tuneRe) / juce::MathConstants<double>::twoPi;

    // 2) Cromagrama: energía de cada una de las 12 notas, cada momento pesa igual.
    //    Solo cuentan los picos tonales (bien por encima del ruido de alrededor):
    //    hi-hats, redoblantes y golpes de kick no tapan las notas.
    std::array<double, 12> chroma {};
    constexpr int around = 12;   // ±16 Hz para estimar el ruido local
    std::vector<double> prefix ((size_t) k1 + 2);
    for (int f = 0; f < frames; ++f)
    {
        const float* s = spectra.data() + (size_t) f * (size_t) (k1 + 1);
        prefix[(size_t) k0] = 0.0;
        for (int k = k0; k <= k1; ++k)
            prefix[(size_t) k + 1] = prefix[(size_t) k] + s[k];

        std::array<double, 12> c {};
        for (int k = k0 + 1; k < k1; ++k)
        {
            if (s[k] <= s[k - 1] || s[k] < s[k + 1])
                continue;
            const int a = juce::jmax (k0, k - around), e = juce::jmin (k1, k + around);
            const double noise = (prefix[(size_t) e + 1] - prefix[(size_t) a]) / (e - a + 1);
            if (s[k] < 3.0 * noise)
                continue;

            const double m = midi[(size_t) k] - tuning;
            const double r = std::round (m);
            const double w = juce::jmax (0.0, 1.0 - 2.0 * std::abs (m - r));
            c[(size_t) (((int) r % 12 + 12) % 12)] += w * std::sqrt ((double) s[k] - noise);
        }
        const double cMax = *std::max_element (c.begin(), c.end());
        if (cMax > 1.0e-6)
            for (int i = 0; i < 12; ++i)
                chroma[(size_t) i] += c[(size_t) i] / cMax;
    }

    const double chromaMax = *std::max_element (chroma.begin(), chroma.end());
    if (chromaMax <= 0.0)
        return {};

    // 3) Comparación con perfiles de tonalidad (Krumhansl-Kessler y Temperley).
    static const double kkMajor[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double kkMinor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    static const double tpMajor[] = { 0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400 };
    static const double tpMinor[] = { 0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330 };

    auto correlate = [&chroma] (const double* profile, int root)
    {
        double ma = 0.0, mb = 0.0;
        for (int i = 0; i < 12; ++i) { ma += chroma[(size_t) i]; mb += profile[i]; }
        ma /= 12.0; mb /= 12.0;
        double num = 0.0, da = 0.0, db = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const double a = chroma[(size_t) i] - ma, b = profile[((i - root) % 12 + 12) % 12] - mb;
            num += a * b; da += a * a; db += b * b;
        }
        return num / std::sqrt (juce::jmax (1.0e-12, da * db));
    };

    std::array<double, 24> scores {};
    for (int key = 0; key < 24; ++key)
    {
        const bool minor = key >= 12;
        scores[(size_t) key] = 0.5 * (correlate (minor ? kkMinor : kkMajor, key % 12) + correlate (minor ? tpMinor : tpMajor, key % 12));
    }

    KeyResult r;
    r.valid = true;
    for (int key = 0; key < 24; ++key)
        if (r.key < 0 || scores[(size_t) key] > scores[(size_t) r.key])
            r.key = key;
    for (int key = 0; key < 24; ++key)
        if (key != r.key && (r.second < 0 || scores[(size_t) key] > scores[(size_t) r.second]))
            r.second = key;

    const double bestScore = scores[(size_t) r.key], margin = bestScore - scores[(size_t) r.second];
    r.confidence = (float) juce::jlimit (0.0, 1.0, 0.6 * bestScore + 4.0 * margin);
    for (int i = 0; i < 12; ++i)
        r.chroma[(size_t) i] = (float) (chroma[(size_t) i] / chromaMax);
    return r;
}
}
