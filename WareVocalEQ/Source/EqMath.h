#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <complex>

// Diseño de filtros del EQ (biquads RBJ y Butterworth). Lo usan el procesador
// (fase mínima y construcción del filtro de fase lineal) y la interfaz (curvas).
namespace eq
{
enum class Type { bell, lowShelf, highShelf, lowCut, highCut, notch, bandPass };
enum class Placement { stereo, mid, side };

inline const juce::StringArray typeNames { "Bell", "Low Shelf", "High Shelf", "Low Cut", "High Cut", "Notch", "Band Pass" };
inline const juce::StringArray slopeNames { "12 dB/oct", "24 dB/oct", "36 dB/oct", "48 dB/oct" };
inline const juce::StringArray placementNames { "Stereo", "Mid", "Side" };

struct Coeffs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;

    double magnitude (double w) const
    {
        const auto z1 = std::polar (1.0, -w);
        const auto z2 = z1 * z1;
        return std::abs ((b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2));
    }
};

struct Band
{
    bool on = false;
    Type type = Type::bell;
    float freq = 1000.0f, gain = 0.0f, q = 1.0f;
    int slope = 24;
    Placement place = Placement::stereo;
    bool dynamic = false;
    float threshold = -24.0f, range = -6.0f;

    bool hasGain() const { return type == Type::bell || type == Type::lowShelf || type == Type::highShelf; }
    bool isCut() const   { return type == Type::lowCut || type == Type::highCut; }
    bool isDynamic() const { return on && dynamic && hasGain(); }
    bool onMid() const   { return place != Placement::side; }
    bool onSide() const  { return place != Placement::mid; }

    bool operator== (const Band& o) const
    {
        return on == o.on && type == o.type && juce::exactlyEqual (freq, o.freq) && juce::exactlyEqual (gain, o.gain)
            && juce::exactlyEqual (q, o.q) && slope == o.slope && place == o.place && dynamic == o.dynamic
            && juce::exactlyEqual (threshold, o.threshold) && juce::exactlyEqual (range, o.range);
    }
    bool operator!= (const Band& o) const { return ! (*this == o); }
};

inline Coeffs rbj (Type type, double fs, double freq, double q, double gainDb)
{
    const double a     = std::pow (10.0, gainDb / 40.0);
    const double w0    = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, fs * 0.49, freq) / fs;
    const double c     = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * juce::jmax (0.025, q));
    const double sqA   = 2.0 * std::sqrt (a) * alpha;
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;

    switch (type)
    {
        case Type::bell:
            b0 = 1 + alpha * a; b1 = -2 * c; b2 = 1 - alpha * a;
            a0 = 1 + alpha / a; a1 = -2 * c; a2 = 1 - alpha / a;
            break;
        case Type::lowShelf:
            b0 = a * ((a + 1) - (a - 1) * c + sqA); b1 = 2 * a * ((a - 1) - (a + 1) * c); b2 = a * ((a + 1) - (a - 1) * c - sqA);
            a0 = (a + 1) + (a - 1) * c + sqA;       a1 = -2 * ((a - 1) + (a + 1) * c);    a2 = (a + 1) + (a - 1) * c - sqA;
            break;
        case Type::highShelf:
            b0 = a * ((a + 1) + (a - 1) * c + sqA); b1 = -2 * a * ((a - 1) + (a + 1) * c); b2 = a * ((a + 1) + (a - 1) * c - sqA);
            a0 = (a + 1) - (a - 1) * c + sqA;       a1 = 2 * ((a - 1) - (a + 1) * c);      a2 = (a + 1) - (a - 1) * c - sqA;
            break;
        case Type::lowCut:   // pasa-altos
            b0 = (1 + c) / 2; b1 = -(1 + c); b2 = (1 + c) / 2;
            a0 = 1 + alpha;   a1 = -2 * c;   a2 = 1 - alpha;
            break;
        case Type::highCut:  // pasa-bajos
            b0 = (1 - c) / 2; b1 = 1 - c;  b2 = (1 - c) / 2;
            a0 = 1 + alpha;   a1 = -2 * c; a2 = 1 - alpha;
            break;
        case Type::notch:
            b0 = 1;         b1 = -2 * c; b2 = 1;
            a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
            break;
        case Type::bandPass:
            b0 = alpha;     b1 = 0;      b2 = -alpha;
            a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
            break;
    }

    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

// Diseña una banda; devuelve cuántas secciones biquad usa (0 si está apagada).
inline int design (const Band& b, double fs, float gainDb, std::array<Coeffs, 4>& out)
{
    if (! b.on)
        return 0;

    if (b.isCut())
    {
        // Butterworth de orden 2/4/6/8 (12/24/36/48 dB/oct). En 12 dB/oct la Q da resonancia.
        static const double q24[] = { 0.54119610, 1.30656296 };
        static const double q36[] = { 0.51763809, 0.70710678, 1.93185165 };
        static const double q48[] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };

        const int sections = juce::jlimit (1, 4, b.slope / 12);
        for (int i = 0; i < sections; ++i)
        {
            const double q = sections == 1 ? (double) b.q
                           : sections == 2 ? q24[i]
                           : sections == 3 ? q36[i] : q48[i];
            out[(size_t) i] = rbj (b.type, fs, b.freq, q, 0.0);
        }
        return sections;
    }

    out[0] = rbj (b.type, fs, b.freq, b.q, gainDb);
    return 1;
}

// Respuesta en dB de una banda a la frecuencia f.
inline float responseDb (const Band& b, double fs, float gainDb, double f)
{
    std::array<Coeffs, 4> c;
    const int n = design (b, fs, gainDb, c);
    const double w = juce::MathConstants<double>::twoPi * f / fs;
    double mag = 1.0;
    for (int i = 0; i < n; ++i)
        mag *= c[(size_t) i].magnitude (w);
    return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, mag)));
}

// Biquad en forma directa II transpuesta (doble precisión para graves estables).
struct BiquadState
{
    double z1 = 0, z2 = 0;

    float process (const Coeffs& c, float xf)
    {
        const double x = xf;
        const double y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return (float) y;
    }

    void reset() { z1 = z2 = 0; }
};
}
