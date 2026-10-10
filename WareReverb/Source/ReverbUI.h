#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

namespace wr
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
// Señal en tiempo real (voz y reverb) de los últimos segundos,
// y debajo la forma de la cola: cuándo arranca (predelay), cuánto dura y qué tan oscura es.
class ReverbScope : public juce::Component
{
public:
    explicit ReverbScope (WareReverbProcessor& p) : processor (p)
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

        constexpr double windowSeconds = 6.0;

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("REVERB EN TIEMPO REAL  |  ULTIMOS 6 SEGUNDOS", b.reduced (14.0f, 8.0f).removeFromTop (14.0f), juce::Justification::centredLeft);

        auto plot = b.reduced (14.0f).withTrimmedTop (16.0f);
        auto tail = plot.removeFromBottom (76.0f);
        plot.removeFromBottom (8.0f);

        auto timeToX = [&] (double secondsAgo, juce::Rectangle<float> area)
        {
            return area.getRight() - (float) (secondsAgo / windowSeconds) * area.getWidth();
        };

        // Rejilla: un segundo por línea.
        for (int k = 0; k <= (int) windowSeconds; ++k)
        {
            g.setColour (juce::Colours::white.withAlpha (k % 2 == 0 ? 0.07f : 0.035f));
            g.drawVerticalLine (juce::roundToInt (timeToX (k, plot)), plot.getY(), plot.getBottom());
        }

        // Señal: la voz (blanca, tenue) arriba y la reverb (violeta) abajo, en espejo desde el centro.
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
                path.lineTo (timeToX (j * 0.01, plot), cy + sign * toH (pass == 0 ? pt.dry : pt.wet));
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
        g.drawText ("REVERB", juce::Rectangle<float> (plot.getX() + 6.0f, plot.getBottom() - 14.0f, 60.0f, 12.0f), juce::Justification::centredLeft);

        // Medidor de ducking (cuánto se aparta la reverb ahora mismo).
        auto duckArea = juce::Rectangle<float> (plot.getRight() - 170.0f, plot.getY() + 2.0f, 164.0f, 12.0f);
        g.setColour (colours::textDim);
        g.drawText ("REVERB APARTADA", duckArea.removeFromLeft (100.0f), juce::Justification::centredLeft);
        auto meter = duckArea.withSizeKeepingCentre (duckArea.getWidth(), 5.0f);
        g.setColour (juce::Colour (0xff222837));
        g.fillRoundedRectangle (meter, 2.5f);
        g.setColour (colours::amber);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * shownDuck), 2.5f);

        // Forma de la cola (predelay + caída de 60 dB en DURACION), escala de 0 a 8 s.
        g.setColour (juce::Colour (0xff0b0e14));
        g.fillRoundedRectangle (tail, 6.0f);
        auto label = tail.reduced (10.0f, 8.0f).removeFromLeft (110.0f);
        g.setFont (font (9.5f, true));
        g.setColour (colours::textDim);
        g.drawText ("COLA", label.removeFromTop (14.0f), juce::Justification::centredLeft);
        g.setFont (font (15.0f, true));
        g.setColour (colours::violet);
        g.drawText (juce::String (shownDecay, 1) + " s", label.removeFromTop (22.0f), juce::Justification::centredLeft);
        g.setFont (font (9.5f, true));
        g.setColour (colours::cyan);
        g.drawText ("PREDELAY " + juce::String (juce::roundToInt (shownPredelay)) + " ms", label, juce::Justification::centredLeft);

        auto tailPlot = tail.reduced (10.0f, 8.0f).withTrimmedLeft (120.0f);
        constexpr float maxTailSeconds = 8.0f;
        auto tailX = [&] (float seconds) { return tailPlot.getX() + seconds / maxTailSeconds * tailPlot.getWidth(); };
        for (int k = 0; k <= (int) maxTailSeconds; ++k)
        {
            g.setColour (juce::Colours::white.withAlpha (0.04f));
            g.drawVerticalLine (juce::roundToInt (tailX ((float) k)), tailPlot.getY(), tailPlot.getBottom());
        }

        const float start = shownPredelay * 0.001f;
        const float level = juce::jlimit (0.15f, 1.0f, 0.3f + shownMix * 1.4f);
        juce::Path shape;
        shape.startNewSubPath (tailX (start), tailPlot.getBottom());
        for (int k = 0; k <= 120; ++k)
        {
            const float t = shownDecay * 1.1f * (float) k / 120.0f;
            const float db = -60.0f * t / shownDecay;
            const float h = tailPlot.getHeight() * level * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
            const float attack = juce::jmin (1.0f, t / 0.02f);   // la difusión tarda un poco en "llenarse"
            shape.lineTo (tailX (start + t), tailPlot.getBottom() - h * attack);
        }
        shape.lineTo (tailX (start + shownDecay * 1.1f), tailPlot.getBottom());
        shape.closeSubPath();

        // Más OSCURIDAD = cola más naranja.
        const auto tint = colours::violet.interpolatedWith (colours::orange, shownDark * 0.8f);
        g.saveState();
        g.reduceClipRegion (tailPlot.toNearestInt());
        g.setGradientFill (juce::ColourGradient (tint.withAlpha (0.55f), tailPlot.getX(), tailPlot.getY(),
                                                 tint.withAlpha (0.05f), tailX (start + shownDecay), tailPlot.getY(), false));
        g.fillPath (shape);
        g.setColour (tint);
        g.strokePath (shape, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.restoreState();

        // La voz original, como referencia, en el instante 0.
        auto voice = juce::Rectangle<float> (tailX (0.0f) - 2.0f, tailPlot.getY(), 4.0f, tailPlot.getHeight());
        g.setColour (colours::text.withAlpha (0.25f));
        g.fillRoundedRectangle (voice.expanded (2.0f, 0.0f), 3.0f);
        g.setColour (colours::text);
        g.fillRoundedRectangle (voice, 2.0f);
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

        auto param = [this] (const char* id) { return processor.apvts.getRawParameterValue (id)->load(); };
        bool moving = approach (shownMix, param ("mix") * 0.01f, 0.25f);
        moving = approach (shownDecay, param ("decay"), 0.25f) || moving;
        moving = approach (shownPredelay, param ("predelay"), 0.25f, 0.05f) || moving;
        moving = approach (shownDark, param ("dark") * 0.01f, 0.25f) || moving;
        moving = approach (shownDuck, processor.duckDepth.load(), 0.3f) || moving;

        if (throttle.ready (processor.performanceMode.load()) > 0.0f && (got > 0 || moving || ++idleFrames % 15 == 0))
            repaint();
    }

    WareReverbProcessor& processor;
    std::vector<LevelPoint> points, incoming;
    int writePos = 0, idleFrames = 0;
    float shownMix = 0.0f, shownDecay = 1.0f, shownPredelay = 0.0f, shownDark = 0.0f, shownDuck = 0.0f;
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
                              "y despues ajusta REVERB (cuanto se escucha) y DURACION (cuanto dura la cola).",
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
