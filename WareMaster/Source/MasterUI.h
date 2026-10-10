#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

namespace wm
{
using namespace wl;

//==============================================================================
// Evaluación del volumen respecto al objetivo: lo que decide colores y mensajes.
struct Assessment
{
    enum class Level { measuring, perfect, close, far, autoMastering };
    enum class Icon { none, check, up, down, warning, spinner };

    Level level = Level::measuring;
    Icon icon = Icon::none;
    juce::Colour colour;
    juce::String title, detail;
    float diff = 0.0f;           // integrado - objetivo (LU)
    bool peaksOk = true;
};

inline juce::Colour colourForDiff (float diff)
{
    const float d = std::abs (diff);
    return d <= WareMasterProcessor::greenTolerance ? colours::green
         : d <= WareMasterProcessor::yellowTolerance ? colours::amber
                                                      : colours::red;
}

inline Assessment assess (WareMasterProcessor& p)
{
    Assessment a;
    const float target = p.getTargetLufs();
    const float tpMax  = p.getTargetTruePeak();
    const float integrated = p.integrated.load();
    const float tp = p.truePeakMax.load();
    a.peaksOk = tp <= tpMax + 0.05f;

    if (p.autoMasterActive.load())
    {
        a.level = Assessment::Level::autoMastering;
        a.icon = Assessment::Icon::spinner;
        a.colour = colours::cyan;
        a.title = "AJUSTANDO AUTOMATICAMENTE...  " + juce::String (juce::roundToInt (p.autoMasterProgress.load() * 100.0f)) + "%";
        a.detail = "Deja sonar el tema (idealmente la parte mas fuerte, como el coro).";
        return a;
    }

    if (integrated <= -70.0f)
    {
        a.icon = Assessment::Icon::none;
        a.colour = colours::textDim;
        a.title = "REPRODUCE EL TEMA PARA MEDIR";
        a.detail = "Pulsa AUTO MASTER o sube LOUDNESS hasta que la linea entre en la zona verde.";
        return a;
    }

    a.diff = integrated - target;
    a.colour = colourForDiff (a.diff);
    const juce::String amount = juce::String (std::abs (a.diff), 1) + " dB";

    if (! a.peaksOk)
    {
        a.level = Assessment::Level::far;
        a.icon = Assessment::Icon::warning;
        a.colour = colours::red;
        a.title = "PICOS DEMASIADO ALTOS";
        a.detail = "True Peak " + juce::String (tp, 1) + " dBTP (maximo " + juce::String (tpMax, 1)
                 + "). Baja un poco LOUDNESS o pulsa RESET y vuelve a medir.";
        return a;
    }

    if (std::abs (a.diff) <= WareMasterProcessor::greenTolerance)
    {
        a.level = Assessment::Level::perfect;
        a.icon = Assessment::Icon::check;
        a.title = "VOLUMEN PERFECTO PARA " + p.getTargetName();
        a.detail = "Integrado " + juce::String (integrated, 1) + " LUFS  (objetivo " + juce::String (target, 0)
                 + " LUFS, +/-1 LU)  |  picos OK.";
        return a;
    }

    a.level = std::abs (a.diff) <= WareMasterProcessor::yellowTolerance ? Assessment::Level::close : Assessment::Level::far;
    if (a.diff < 0.0f)
    {
        a.icon = Assessment::Icon::up;
        a.title = (a.level == Assessment::Level::close ? "CASI: SUBE " : "MUY BAJO: SUBE ") + amount;
        a.detail = "Sube LOUDNESS unos " + amount + " o pulsa AUTO MASTER.";
    }
    else
    {
        a.icon = Assessment::Icon::down;
        a.title = (a.level == Assessment::Level::close ? "CASI: BAJA " : "MUY FUERTE: BAJA ") + amount;
        a.detail = "Baja LOUDNESS unos " + amount + ". Mas fuerte no suena mejor: las plataformas lo bajaran.";
    }
    return a;
}

inline void drawIcon (juce::Graphics& g, Assessment::Icon icon, juce::Rectangle<float> r, juce::Colour c, float phase)
{
    juce::Path p;
    const auto cx = r.getCentreX(), cy = r.getCentreY(), s = r.getWidth() * 0.5f;
    const juce::PathStrokeType stroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (c);

    switch (icon)
    {
        case Assessment::Icon::check:
            p.startNewSubPath (cx - s * 0.55f, cy + s * 0.02f);
            p.lineTo (cx - s * 0.12f, cy + s * 0.45f);
            p.lineTo (cx + s * 0.6f, cy - s * 0.45f);
            g.strokePath (p, stroke);
            break;
        case Assessment::Icon::up:
        case Assessment::Icon::down:
        {
            const float dir = icon == Assessment::Icon::up ? -1.0f : 1.0f;
            p.startNewSubPath (cx, cy - dir * s * 0.6f);
            p.lineTo (cx, cy + dir * s * 0.6f);
            p.startNewSubPath (cx - s * 0.45f, cy + dir * s * 0.15f);
            p.lineTo (cx, cy + dir * s * 0.6f);
            p.lineTo (cx + s * 0.45f, cy + dir * s * 0.15f);
            g.strokePath (p, stroke);
            break;
        }
        case Assessment::Icon::warning:
            p.addTriangle (cx, cy - s * 0.7f, cx - s * 0.7f, cy + s * 0.55f, cx + s * 0.7f, cy + s * 0.55f);
            g.strokePath (p, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.fillRect (juce::Rectangle<float> (2.6f, s * 0.55f).withCentre ({ cx, cy - s * 0.02f }));
            g.fillEllipse (juce::Rectangle<float> (3.2f, 3.2f).withCentre ({ cx, cy + s * 0.32f }));
            break;
        case Assessment::Icon::spinner:
            p.addCentredArc (cx, cy, s * 0.55f, s * 0.55f, phase, 0.0f, juce::MathConstants<float>::pi * 1.4f, true);
            g.strokePath (p, stroke);
            break;
        case Assessment::Icon::none:
            break;
    }
}

// Escala de LUFS centrada en el objetivo (la usan el gráfico y la barra vertical).
struct LoudnessRange
{
    float top, bottom;

    static LoudnessRange around (float target) { return { target + 8.0f, target - 16.0f }; }

    float toY (float lufs, juce::Rectangle<float> area) const
    {
        return juce::jmap (juce::jlimit (bottom, top, lufs), bottom, top, area.getBottom(), area.getY());
    }
};

inline void fillPanel (juce::Graphics& g, juce::Rectangle<float> b, juce::Colour behind)
{
    g.fillAll (behind);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e1119), 0.0f, b.getY(),
                                             juce::Colour (0xff07090d), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::edge);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);
}

inline void drawTargetZones (juce::Graphics& g, juce::Rectangle<float> area, const LoudnessRange& range, float target)
{
    auto band = [&] (float tolerance, juce::Colour c, float alpha)
    {
        const float y1 = range.toY (target + tolerance, area), y2 = range.toY (target - tolerance, area);
        g.setColour (c.withAlpha (alpha));
        g.fillRect (juce::Rectangle<float> (area.getX(), y1, area.getWidth(), y2 - y1));
    };

    band (WareMasterProcessor::yellowTolerance, colours::amber, 0.07f);
    band (WareMasterProcessor::greenTolerance, colours::green, 0.16f);

    g.setColour (colours::green.withAlpha (0.45f));
    for (float edge : { target - WareMasterProcessor::greenTolerance, target + WareMasterProcessor::greenTolerance })
        g.drawHorizontalLine (juce::roundToInt (range.toY (edge, area)), area.getX(), area.getRight());

    g.setColour (colours::green);
    g.fillRect (juce::Rectangle<float> (area.getX(), range.toY (target, area) - 1.0f, area.getWidth(), 2.0f));
}

//==============================================================================
// Historial de sonoridad: últimos 60 s, con la zona objetivo marcada.
class LoudnessHistory : public juce::Component
{
public:
    explicit LoudnessHistory (WareMasterProcessor& p) : processor (p)
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
        points.resize (600);
        incoming.resize (4096);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);

        const float target = processor.getTargetLufs();
        const auto range = LoudnessRange::around (target);
        auto plot = b.reduced (12.0f).withTrimmedLeft (30.0f).withTrimmedTop (18.0f);

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("SONORIDAD  |  ULTIMOS 60 s", b.reduced (14.0f, 8.0f).removeFromTop (14.0f), juce::Justification::centredLeft);

        // Rejilla (cada 3 LU)
        g.setFont (font (9.5f));
        for (float l = std::ceil (range.bottom); l <= range.top; l += 1.0f)
        {
            if (((int) l - (int) target) % 3 != 0)
                continue;
            const float y = range.toY (l, plot);
            g.setColour (juce::Colours::white.withAlpha (0.045f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
            g.setColour (colours::textDim.withAlpha (0.75f));
            g.drawText (juce::String ((int) l), juce::Rectangle<float> (b.getX() + 4.0f, y - 7.0f, 34.0f, 14.0f),
                        juce::Justification::centredRight);
        }

        drawTargetZones (g, plot, range, target);

        // Momentáneo (tenue) y corto plazo (principal)
        const int n = (int) points.size();
        const float dx = plot.getWidth() / (float) (n - 1);
        juce::Path momentaryPath, shortPath, shortFill;
        bool momStarted = false, shortStarted = false;

        for (int i = 0; i < n; ++i)
        {
            const auto& pt = points[(size_t) ((writePos + i) % n)];
            const float x = plot.getX() + (float) i * dx;

            if (pt.momentary > range.bottom - 10.0f)
            {
                const float y = range.toY (pt.momentary, plot);
                if (momStarted) momentaryPath.lineTo (x, y); else momentaryPath.startNewSubPath (x, y);
                momStarted = true;
            }
            else momStarted = false;

            if (pt.shortTerm > range.bottom - 10.0f)
            {
                const float y = range.toY (pt.shortTerm, plot);
                if (shortStarted) shortPath.lineTo (x, y); else shortPath.startNewSubPath (x, y);
                shortStarted = true;
            }
            else shortStarted = false;
        }

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        g.setColour (juce::Colours::white.withAlpha (0.22f));
        g.strokePath (momentaryPath, juce::PathStrokeType (1.0f));
        g.setColour (colours::cyan.withAlpha (0.25f));
        g.strokePath (shortPath, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::cyan);
        g.strokePath (shortPath, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.restoreState();

        // Integrado
        const float integrated = processor.integrated.load();
        if (integrated > -70.0f)
        {
            const float y = range.toY (integrated, plot);
            const float dash[] = { 6.0f, 4.0f };
            const auto c = colourForDiff (integrated - target);
            g.setColour (c);
            g.drawDashedLine ({ plot.getX(), y, plot.getRight(), y }, dash, 2, 1.5f);
            g.setFont (font (10.0f, true));
            g.drawText ("INTEGRADO " + juce::String (integrated, 1), juce::Rectangle<float> (plot.getX() + 6.0f, y - 15.0f, 160.0f, 13.0f),
                        juce::Justification::centredLeft);
        }

        // Etiqueta del objetivo
        const float ty = range.toY (target, plot);
        auto tag = juce::Rectangle<float> (plot.getRight() - 132.0f, ty - 10.0f, 128.0f, 20.0f);
        g.setColour (colours::green.withAlpha (0.18f));
        g.fillRoundedRectangle (tag, 10.0f);
        g.setColour (colours::green);
        g.setFont (font (10.5f, true));
        g.drawText ("OBJETIVO " + juce::String (target, 1) + " LUFS", tag, juce::Justification::centred);

        // Leyenda
        auto legend = juce::Rectangle<float> (plot.getX() + 6.0f, plot.getBottom() - 16.0f, 400.0f, 12.0f);
        auto item = [&] (juce::Colour c, const juce::String& label)
        {
            g.setColour (c);
            g.fillRoundedRectangle (legend.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 3.0f), 1.5f);
            legend.removeFromLeft (5.0f);
            g.setColour (colours::textDim);
            g.setFont (font (9.5f, true));
            g.drawText (label, legend.removeFromLeft (100.0f), juce::Justification::centredLeft);
        };
        item (colours::cyan, "CORTO PLAZO");
        item (juce::Colours::white.withAlpha (0.4f), "MOMENTANEO");
        item (colours::green, "ZONA OBJETIVO");
    }

private:
    void tick()
    {
        const int got = processor.popHistory (incoming.data(), (int) incoming.size());
        for (int i = 0; i < got; ++i)
        {
            points[(size_t) writePos] = incoming[(size_t) i];
            writePos = (writePos + 1) % (int) points.size();
        }

        if (throttle.ready (processor.performanceMode.load()) > 0.0f && (got > 0 || ++idleFrames % 15 == 0))
            repaint();
    }

    WareMasterProcessor& processor;
    std::vector<LoudnessPoint> points, incoming;
    int writePos = 0, idleFrames = 0;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Barra vertical tipo "termómetro" con la zona objetivo y una aguja animada.
class LoudnessScale : public juce::Component
{
public:
    explicit LoudnessScale (WareMasterProcessor& p) : processor (p)
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);

        const float target = processor.getTargetLufs();
        const auto range = LoudnessRange::around (target);
        auto area = b.reduced (10.0f).withTrimmedTop (24.0f).withTrimmedBottom (26.0f);
        auto bar = area.withSizeKeepingCentre (22.0f, area.getHeight()).withX (area.getX() + 6.0f);

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("LUFS", b.withHeight (30.0f), juce::Justification::centred);

        g.setColour (juce::Colour (0xff0b0d13));
        g.fillRoundedRectangle (bar, 4.0f);
        drawTargetZones (g, bar, range, target);

        // Relleno hasta el corto plazo
        if (shown > range.bottom)
        {
            const auto c = colourForDiff (shown - target);
            auto fill = bar.withTop (range.toY (shown, bar)).reduced (5.0f, 0.0f);
            g.setGradientFill (juce::ColourGradient (c, 0.0f, fill.getY(), c.withAlpha (0.15f), 0.0f, bar.getBottom(), false));
            g.fillRoundedRectangle (fill, 2.0f);

            // Aguja
            const float y = range.toY (shown, bar);
            juce::Path arrow;
            arrow.addTriangle (bar.getRight() + 3.0f, y, bar.getRight() + 11.0f, y - 6.0f, bar.getRight() + 11.0f, y + 6.0f);
            g.setColour (c.withAlpha (0.3f));
            g.fillEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre ({ bar.getRight() + 8.0f, y }));
            g.setColour (c);
            g.fillPath (arrow);
        }

        // Marca del integrado
        const float integrated = processor.integrated.load();
        if (integrated > -70.0f)
        {
            const float y = range.toY (integrated, bar);
            juce::Path diamond;
            diamond.addTriangle (bar.getX() - 9.0f, y, bar.getX() - 3.0f, y - 5.0f, bar.getX() - 3.0f, y + 5.0f);
            g.setColour (juce::Colours::white);
            g.fillPath (diamond);
        }

        // Números de la escala
        g.setFont (font (9.0f));
        for (float l : { range.top, target + 4.0f, target, target - 4.0f, target - 8.0f, target - 12.0f, range.bottom })
        {
            g.setColour (juce::exactlyEqual (l, target) ? colours::green : colours::textDim.withAlpha (0.8f));
            g.drawText (juce::String ((int) l), juce::Rectangle<float> (bar.getRight() + 14.0f, range.toY (l, bar) - 6.0f, 30.0f, 12.0f),
                        juce::Justification::centredLeft);
        }

        g.setFont (font (12.0f, true));
        g.setColour (shown > -70.0f ? colourForDiff (shown - target) : colours::textDim);
        g.drawText (shown > -70.0f ? juce::String (shown, 1) : juce::String ("--.-"),
                    b.removeFromBottom (30.0f), juce::Justification::centred);
    }

private:
    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const float s = processor.shortTerm.load();
        if (approach (shown, s < -70.0f ? -100.0f : s, 1.0f - std::pow (0.82f, frames), 0.01f) || ++idleFrames % 15 == 0)
            repaint();
    }

    WareMasterProcessor& processor;
    float shown = -100.0f;
    int idleFrames = 0;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Lecturas numéricas con colores según el objetivo.
class ReadoutPanel : public juce::Component
{
public:
    explicit ReadoutPanel (WareMasterProcessor& p) : processor (p)
    {
        setOpaque (true);
        resetButton.setButtonText ("RESET");
        resetButton.onClick = [this] { processor.resetMeters(); };
        resetButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff171b26));
        resetButton.setColour (juce::TextButton::textColourOffId, colours::textDim);
        resetButton.setTooltip ("Borra las mediciones y empieza de nuevo");
        addAndMakeVisible (resetButton);
    }

    void resized() override
    {
        resetButton.setBounds (getWidth() - 74, 10, 62, 22);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace colours;
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, bg1);
        auto area = b.reduced (14.0f, 12.0f);

        const float target = processor.getTargetLufs();
        const float tpTarget = processor.getTargetTruePeak();
        const float integrated = processor.integrated.load();
        const bool hasIntegrated = integrated > -70.0f;
        const auto mainColour = hasIntegrated ? colourForDiff (integrated - target) : textDim;

        g.setFont (font (10.0f, true));
        g.setColour (textDim);
        g.drawText ("INTEGRADO", area.removeFromTop (22.0f), juce::Justification::centredLeft);

        // Número grande con brillo cuando está perfecto
        auto big = area.removeFromTop (54.0f);
        if (hasIntegrated && std::abs (integrated - target) <= WareMasterProcessor::greenTolerance)
        {
            g.setColour (green.withAlpha (0.08f + 0.06f * pulse));
            g.fillRoundedRectangle (big.expanded (4.0f, 0.0f), 10.0f);
        }
        g.setColour (mainColour);
        g.setFont (font (40.0f, true));
        g.drawText (hasIntegrated ? juce::String (integrated, 1) : juce::String ("--.-"), big.withTrimmedLeft (4.0f),
                    juce::Justification::centredLeft);
        g.setFont (font (12.0f, true));
        g.setColour (mainColour.withAlpha (0.7f));
        g.drawText ("LUFS", big.withTrimmedRight (6.0f), juce::Justification::bottomRight);

        g.setFont (font (10.5f, true));
        g.setColour (hasIntegrated ? mainColour : textDim);
        const float diff = integrated - target;
        g.drawText (hasIntegrated ? ((diff > 0 ? "+" : "") + juce::String (diff, 1) + " LU del objetivo (" + juce::String (target, 0) + ")")
                                  : juce::String ("objetivo " + juce::String (target, 0) + " LUFS"),
                    area.removeFromTop (18.0f), juce::Justification::centredLeft);

        area.removeFromTop (8.0f);
        g.setColour (edge);
        g.drawHorizontalLine (juce::roundToInt (area.getY()), area.getX(), area.getRight());
        area.removeFromTop (6.0f);

        auto row = [&] (const juce::String& label, const juce::String& value, juce::Colour c, const juce::String& hint)
        {
            auto r = area.removeFromTop (30.0f);
            g.setFont (font (9.5f, true));
            g.setColour (textDim);
            g.drawText (label, r.removeFromTop (13.0f), juce::Justification::centredLeft);
            g.setFont (font (14.0f, true));
            g.setColour (c);
            g.drawText (value, r, juce::Justification::centredLeft);
            g.setFont (font (9.5f));
            g.setColour (textDim);
            g.drawText (hint, r, juce::Justification::centredRight);
        };

        auto lufsText = [] (float v) { return v > -70.0f ? juce::String (v, 1) + " LUFS" : juce::String ("--.-"); };
        const float s = processor.shortTerm.load(), m = processor.momentary.load();
        const float tp = processor.truePeakMax.load(), range = processor.lra.load();
        const bool tpOk = tp <= tpTarget + 0.05f;

        row ("CORTO PLAZO (3 s)", lufsText (s), s > -70.0f ? colourForDiff (s - target) : textDim, "");
        row ("MOMENTANEO (400 ms)", lufsText (m), text, "");
        row ("TRUE PEAK MAX", tp > -99.0f ? juce::String (tp, 1) + " dBTP" : juce::String ("--.-"),
             tp > -99.0f ? (tpOk ? green : red) : textDim, "max " + juce::String (tpTarget, 1));
        row ("RANGO DINAMICO (LRA)", range > 0.0f ? juce::String (range, 1) + " LU" : juce::String ("--.-"), text,
             range > 0.0f ? (range < 4.0f ? "muy comprimido" : range > 12.0f ? "muy dinamico" : "normal") : "");
        row ("REDUCCION (GLUE + LIMITADOR)", juce::String (grShown, 1) + " dB",
             grShown > 6.0f ? red : grShown > 3.0f ? amber : text, grShown > 6.0f ? "demasiado" : "");
    }

private:
    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const float gr = processor.gainReduction.exchange (0.0f);
        grShown = gr > grShown ? gr : juce::jmax (0.0f, grShown - 0.15f * frames);
        pulsePhase += 0.05f * frames;
        pulse = 0.5f + 0.5f * std::sin (pulsePhase);
        repaint();
    }

    WareMasterProcessor& processor;
    juce::TextButton resetButton;
    float grShown = 0.0f, pulse = 0.0f, pulsePhase = 0.0f;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Barra de estado grande: dice si el volumen está bien y qué hacer si no.
class StatusBar : public juce::Component
{
public:
    explicit StatusBar (WareMasterProcessor& p) : processor (p)
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.fillAll (colours::bg1);

        const auto a = assess (processor);
        const bool perfect = a.level == Assessment::Level::perfect;
        const float glow = perfect ? 0.5f + 0.5f * std::sin (phase * 0.8f) : 0.0f;

        g.setColour (a.colour.withAlpha (0.10f + 0.06f * glow));
        g.fillRoundedRectangle (b, 12.0f);
        g.setColour (a.colour.withAlpha (0.45f + 0.4f * glow));
        g.drawRoundedRectangle (b.reduced (0.75f), 12.0f, perfect ? 2.0f : 1.0f);

        auto area = b.reduced (16.0f, 8.0f);
        auto iconArea = area.removeFromLeft (40.0f).withSizeKeepingCentre (34.0f, 34.0f);
        if (a.icon != Assessment::Icon::none)
        {
            g.setColour (a.colour.withAlpha (0.18f + 0.1f * glow));
            g.fillEllipse (iconArea.expanded (2.0f));
            drawIcon (g, a.icon, iconArea.reduced (6.0f), a.colour, phase * 3.0f);
        }
        area.removeFromLeft (12.0f);

        g.setColour (a.colour);
        g.setFont (font (19.0f, true));
        g.drawText (a.title, area.removeFromTop (area.getHeight() * 0.55f), juce::Justification::bottomLeft);
        g.setColour (colours::text.withAlpha (0.75f));
        g.setFont (font (11.5f));
        g.drawText (a.detail, area, juce::Justification::topLeft);
    }

private:
    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        phase += 0.06f * frames;
        repaint();
    }

    WareMasterProcessor& processor;
    float phase = 0.0f;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Botón AUTO MASTER con barra de progreso animada.
class AutoMasterButton : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    explicit AutoMasterButton (WareMasterProcessor& p) : processor (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Reproduce el tema ~20 s y el plugin ajusta LOUDNESS para llegar al objetivo");
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;

        if (processor.autoMasterActive.load())
            processor.cancelAutoMaster();
        else
            processor.startAutoMaster();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const bool active = processor.autoMasterActive.load();
        const auto accent = colours::cyan;

        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.28f + 0.1f * hover), b.getX(), b.getY(),
                                                 colours::violet.withAlpha (0.28f + 0.1f * hover), b.getRight(), b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);

        if (active)
        {
            g.setColour (accent.withAlpha (0.35f));
            g.fillRoundedRectangle (b.withWidth (b.getWidth() * shownProgress), 10.0f);
        }

        g.setColour (accent.withAlpha (0.5f + 0.4f * (active ? 0.5f + 0.5f * std::sin (phase) : hover)));
        g.drawRoundedRectangle (b, 10.0f, 1.5f);

        g.setColour (colours::text);
        g.setFont (font (13.0f, true));
        g.drawText (active ? "AJUSTANDO " + juce::String (juce::roundToInt (shownProgress * 100.0f)) + "%" : juce::String ("AUTO MASTER"),
                    b.withTrimmedBottom (b.getHeight() * 0.35f), juce::Justification::centredBottom);
        g.setFont (font (9.5f, true));
        g.setColour (colours::text.withAlpha (0.65f));
        g.drawText (active ? "clic para cancelar" : "ajuste automatico", b.withTrimmedTop (b.getHeight() * 0.62f),
                    juce::Justification::centredTop);
    }

private:
    void tick()
    {
        const bool a = approach (hover, isMouseOver() ? 1.0f : 0.0f, 0.2f);
        const bool active = processor.autoMasterActive.load();
        const bool b = approach (shownProgress, active ? processor.autoMasterProgress.load() : 0.0f, 0.15f);
        if (active)
            phase += 0.1f;
        if (a || b || active)
            repaint();
    }

    WareMasterProcessor& processor;
    float hover = 0.0f, shownProgress = 0.0f, phase = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};
}
