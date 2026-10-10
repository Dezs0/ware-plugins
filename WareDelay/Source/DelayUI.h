#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

namespace wd
{
using namespace wl;

inline void fillPanel (juce::Graphics& g, juce::Rectangle<float> b, juce::Colour behind)
{
    g.fillAll (behind);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e1119), 0.0f, b.getY(),
                                             juce::Colour (0xff07090d), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::edge);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);
}

//==============================================================================
// Señal en tiempo real (voz y eco) de los últimos 2 compases, con una línea en cada repetición,
// y debajo el patrón de repeticiones: cuándo suena cada eco, de qué lado y con qué fuerza.
class EchoView : public juce::Component
{
public:
    explicit EchoView (WareDelayProcessor& p) : processor (p)
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
        points.resize (1500);
        incoming.resize (4096);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);

        const float bpm = processor.bpmInUse.load();
        const double beat = 60.0 / bpm;
        const double windowSeconds = juce::jmin (14.0, 8.0 * beat);   // 2 compases de 4/4
        const double echoSeconds = processor.delayMs.load() * 0.001;

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("ECO EN TIEMPO REAL  |  ULTIMOS 2 COMPASES", b.reduced (14.0f, 8.0f).removeFromTop (14.0f), juce::Justification::centredLeft);

        auto plot = b.reduced (14.0f).withTrimmedTop (16.0f);
        auto taps = plot.removeFromBottom (44.0f);
        plot.removeFromBottom (8.0f);

        auto timeToX = [&] (double secondsAgo, juce::Rectangle<float> area)
        {
            return area.getRight() - (float) (secondsAgo / windowSeconds) * area.getWidth();
        };

        // Rejilla: tiempos (tenue) y compases (marcado).
        for (int k = 0; k <= 8; ++k)
        {
            const float x = timeToX (k * beat, plot);
            g.setColour (juce::Colours::white.withAlpha (k % 4 == 0 ? 0.08f : 0.035f));
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
        }

        // Señal: la voz (blanca, tenue) y el eco (violeta) en espejo desde el centro.
        const int n = (int) points.size();
        const int shown = juce::jlimit (2, n, (int) (windowSeconds / 0.01));
        const float cy = plot.getCentreY(), halfH = plot.getHeight() * 0.5f - 2.0f;
        auto toH = [halfH] (float level)
        {
            const float db = juce::Decibels::gainToDecibels (level, -60.0f);
            return halfH * juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
        };

        juce::Path dryPath, wetPath;
        for (auto* path : { &dryPath, &wetPath })
            path->startNewSubPath (plot.getRight(), cy);

        for (int pass = 0; pass < 2; ++pass)
        {
            auto& path = pass == 0 ? dryPath : wetPath;
            const float sign = pass == 0 ? -1.0f : 1.0f;
            for (int j = 0; j < shown; ++j)
            {
                const auto& pt = points[(size_t) ((writePos - 1 - j + n) % n)];
                const float x = timeToX (j * 0.01, plot);
                path.lineTo (x, cy + sign * toH (pass == 0 ? pt.dry : pt.wet));
            }
            path.lineTo (plot.getX(), cy);
            path.closeSubPath();
        }

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.fillPath (dryPath);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.strokePath (dryPath, juce::PathStrokeType (1.0f));
        g.setGradientFill (juce::ColourGradient (colours::violet.withAlpha (0.55f), 0.0f, cy,
                                                 colours::violet.withAlpha (0.12f), 0.0f, plot.getBottom(), false));
        g.fillPath (wetPath);
        g.setColour (colours::violet.withAlpha (0.25f));
        g.strokePath (wetPath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::violet);
        g.strokePath (wetPath, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.restoreState();

        g.setColour (colours::edge);
        g.drawHorizontalLine (juce::roundToInt (cy), plot.getX(), plot.getRight());

        g.setFont (font (9.5f, true));
        g.setColour (colours::textDim);
        g.drawText ("VOZ", juce::Rectangle<float> (plot.getX() + 6.0f, plot.getY() + 2.0f, 60.0f, 12.0f), juce::Justification::centredLeft);
        g.setColour (colours::violet);
        g.drawText ("ECO", juce::Rectangle<float> (plot.getX() + 6.0f, plot.getBottom() - 14.0f, 60.0f, 12.0f), juce::Justification::centredLeft);

        // Medidor de ducking (cuánto se aparta el eco ahora mismo).
        auto duckArea = juce::Rectangle<float> (plot.getRight() - 150.0f, plot.getY() + 2.0f, 144.0f, 12.0f);
        g.setColour (colours::textDim);
        g.drawText ("ECO APARTADO", duckArea.removeFromLeft (80.0f), juce::Justification::centredLeft);
        auto meter = duckArea.withSizeKeepingCentre (duckArea.getWidth(), 5.0f);
        g.setColour (juce::Colour (0xff222837));
        g.fillRoundedRectangle (meter, 2.5f);
        g.setColour (colours::amber);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * shownDuck), 2.5f);

        // Patrón de repeticiones.
        g.setColour (juce::Colour (0xff0b0e14));
        g.fillRoundedRectangle (taps, 6.0f);
        auto tapPlot = taps.reduced (10.0f, 6.0f).withTrimmedLeft (60.0f);
        g.setFont (font (9.5f, true));
        g.setColour (colours::textDim);
        g.drawText ("PATRON", taps.reduced (10.0f, 0.0f).removeFromLeft (60.0f), juce::Justification::centredLeft);

        auto tapX = [&] (double seconds) { return tapPlot.getX() + (float) (seconds / windowSeconds) * tapPlot.getWidth(); };
        for (int k = 0; k <= 8; ++k)
        {
            g.setColour (juce::Colours::white.withAlpha (k % 4 == 0 ? 0.1f : 0.04f));
            g.drawVerticalLine (juce::roundToInt (tapX (k * beat)), tapPlot.getY(), tapPlot.getBottom());
        }

        auto drawTap = [&] (float x, float height01, juce::Colour c)
        {
            const float h = juce::jmax (2.0f, height01 * tapPlot.getHeight());
            auto bar = juce::Rectangle<float> (x - 3.0f, tapPlot.getBottom() - h, 6.0f, h);
            g.setColour (c.withAlpha (0.25f));
            g.fillRoundedRectangle (bar.expanded (3.0f, 1.0f), 4.0f);
            g.setColour (c);
            g.fillRoundedRectangle (bar, 3.0f);
        };

        drawTap (tapX (0.0), 1.0f, colours::text);   // la voz original

        const float fb = shownFeedback, w = shownWidth;
        float level = shownEcho;
        if (echoSeconds > 0.0)
            for (int k = 1; k <= 64 && k * echoSeconds <= windowSeconds && level > 0.01f; ++k)
            {
                // Con ANCHO al máximo los ecos alternan izquierda (violeta) / derecha (celeste).
                const float side = (k % 2 == 1 ? 1.0f : 0.0f);
                const auto c = colours::violet.interpolatedWith (colours::cyan, (1.0f - side) * w);
                drawTap (tapX (k * echoSeconds), juce::jlimit (0.0f, 1.0f, std::sqrt (level)), c);
                level *= fb;
            }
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

        auto param = [this] (const char* id) { return processor.apvts.getRawParameterValue (id)->load() * 0.01f; };
        bool moving = approach (shownEcho, param ("echo"), 0.25f);
        moving = approach (shownFeedback, param ("feedback"), 0.25f) || moving;
        moving = approach (shownWidth, param ("width"), 0.25f) || moving;
        moving = approach (shownDuck, processor.duckDepth.load(), 0.3f) || moving;

        if (throttle.ready (processor.performanceMode.load()) > 0.0f && (got > 0 || moving || ++idleFrames % 15 == 0))
            repaint();
    }

    WareDelayProcessor& processor;
    std::vector<LevelPoint> points, incoming;
    int writePos = 0, idleFrames = 0;
    float shownEcho = 0.0f, shownFeedback = 0.0f, shownWidth = 0.0f, shownDuck = 0.0f;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Barra de ayuda: explica el control que está bajo el mouse.
class HelpBar : public juce::Component
{
public:
    HelpBar()
    {
        setInterceptsMouseClicks (false, false);
    }

    void add (juce::Component& c, juce::String title, juce::String description, juce::Colour colour)
    {
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*> (&c))
            client->setTooltip (description);
        entries.push_back ({ &c, std::move (title), std::move (description), colour });
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, b.getY(), colours::panel, 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b, 10.0f, 1.0f);

        const Entry* e = current >= 0 ? &entries[(size_t) current] : nullptr;
        const auto c = e != nullptr ? e->colour : colours::violet;

        // Icono "?"
        auto icon = juce::Rectangle<float> (22.0f, 22.0f).withCentre ({ b.getX() + 24.0f, b.getCentreY() });
        g.setColour (c.withAlpha (0.18f));
        g.fillEllipse (icon);
        g.setColour (c);
        g.drawEllipse (icon.reduced (0.5f), 1.0f);
        g.setFont (font (13.0f, true));
        g.drawText ("?", icon, juce::Justification::centred);

        auto textArea = b.withTrimmedLeft (46.0f).reduced (8.0f, 0.0f);
        const float alpha = 0.35f + 0.65f * fade;
        if (e != nullptr)
        {
            g.setFont (font (11.5f, true));
            g.setColour (c.withAlpha (alpha));
            const float titleW = juce::GlyphArrangement::getStringWidth (font (11.5f, true), e->title) + 14.0f;
            g.drawText (e->title, textArea.removeFromLeft (titleW), juce::Justification::centredLeft);
            g.setFont (font (11.5f));
            g.setColour (colours::text.withAlpha (alpha * 0.9f));
            g.drawFittedText (e->description, textArea.toNearestInt(), juce::Justification::centredLeft, 2);
        }
        else
        {
            g.setFont (font (11.5f));
            g.setColour (colours::textDim);
            g.drawFittedText ("Pasa el mouse por cualquier control y aca te explica que hace. Para empezar: elige un ESTILO arriba, "
                              "y despues ajusta ECO (cuanto se escucha) y REPETICIONES (cuanto dura).",
                              textArea.toNearestInt(), juce::Justification::centredLeft, 2);
        }
    }

private:
    struct Entry
    {
        juce::Component* component;
        juce::String title, description;
        juce::Colour colour;
    };

    void tick()
    {
        int found = -1;
        if (auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
            for (int i = 0; i < (int) entries.size() && found < 0; ++i)
                if (under == entries[(size_t) i].component || entries[(size_t) i].component->isParentOf (under))
                    found = i;

        // Al salir de un control se mantiene su texto (más fácil de leer).
        if (found >= 0 && found != current)
        {
            current = found;
            fade = 0.0f;
            repaint();
        }

        if (approach (fade, 1.0f, 0.2f))
            repaint();
    }

    std::vector<Entry> entries;
    int current = -1;
    float fade = 1.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};
}
