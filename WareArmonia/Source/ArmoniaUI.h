#pragma once

#include "WareUI.h"
#include "PluginProcessor.h"

// Vistas propias de Ware Armonia.
namespace wa
{
using namespace wl;

//==============================================================================
// Barra de ayuda: muestra qué hace el control que está bajo el mouse.
class HelpBar : public juce::Component
{
public:
    explicit HelpBar (juce::String idleText) : idle (std::move (idleText))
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
            g.drawFittedText (idle, textArea.toNearestInt(), juce::Justification::centredLeft, 2);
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

        if (found >= 0 && found != current)
        {
            current = found;
            fade = 0.0f;
            repaint();
        }

        if (approach (fade, 1.0f, 0.2f))
            repaint();
    }

    juce::String idle;
    std::vector<Entry> entries;
    int current = -1;
    float fade = 1.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Nota que cantas, notas de cada voz y un teclado con la escala elegida.
class NoteView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit NoteView (WareArmoniaProcessor& p) : proc (p) {}

    static constexpr int lowNote = 48, highNote = 84;   // Do3 .. Do6

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, 0.0f, colours::panel, 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

        // --- Lecturas a la izquierda ---
        auto left = b.removeFromLeft (230.0f).reduced (18.0f, 14.0f);
        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("TU VOZ", left.removeFromTop (14.0f), juce::Justification::centredLeft);

        g.setFont (font (44.0f, true));
        g.setColour (sung >= 0 ? colours::text : colours::textDim.withAlpha (0.5f));
        g.drawText (sung >= 0 ? WareArmoniaProcessor::noteName (sung) : "--", left.removeFromTop (52.0f), juce::Justification::centredLeft);

        // Afinación: cuánto se aleja de la nota (vibrato, desafinado).
        auto tune = left.removeFromTop (12.0f).withWidth (150.0f);
        g.setColour (juce::Colour (0xff222837));
        g.fillRoundedRectangle (tune.withSizeKeepingCentre (tune.getWidth(), 4.0f), 2.0f);
        if (sung >= 0)
        {
            const float x = tune.getCentreX() + juce::jlimit (-0.5f, 0.5f, cents) * tune.getWidth();
            g.setColour (std::abs (cents) < 0.15f ? colours::green : colours::amber);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ x, tune.getCentreY() }));
        }
        left.removeFromTop (12.0f);

        auto voiceLine = [&] (const juce::String& label, int note, juce::Colour c)
        {
            auto row = left.removeFromTop (24.0f);
            g.setFont (font (11.0f, true));
            g.setColour (c);
            g.drawText (label, row.removeFromLeft (60.0f), juce::Justification::centredLeft);
            g.setFont (font (18.0f, true));
            g.setColour (note >= 0 ? colours::text : colours::textDim.withAlpha (0.5f));
            g.drawText (note >= 0 ? WareArmoniaProcessor::noteName (note) : "--", row, juce::Justification::centredLeft);
        };
        voiceLine ("VOZ 1", voices[0], colours::violet);
        voiceLine ("VOZ 2", voices[1], colours::cyan);

        // --- Teclado ---
        auto kb = b.reduced (16.0f, 18.0f);
        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("ESCALA DE " + juce::String (WareArmoniaProcessor::noteNames[(size_t) key]).toUpperCase()
                        + (scale == 0 ? " MAYOR" : scale == 1 ? " MENOR" : "  (LIBRE: SIN ESCALA)"),
                    kb.removeFromTop (14.0f), juce::Justification::centredLeft);
        kb.removeFromTop (8.0f);
        drawKeyboard (g, kb);
    }

private:
    static bool isBlack (int note)
    {
        const int pc = note % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }

    bool inScale (int note) const
    {
        if (scale == 2)
            return false;
        static constexpr int majorScale[7] { 0, 2, 4, 5, 7, 9, 11 };
        static constexpr int minorScale[7] { 0, 2, 3, 5, 7, 8, 10 };
        const int* sc = scale == 0 ? majorScale : minorScale;
        const int pc = ((note - key) % 12 + 12) % 12;
        for (int i = 0; i < 7; ++i)
            if (sc[i] == pc)
                return true;
        return false;
    }

    juce::Colour noteColour (int note) const
    {
        if (note == sung)      return colours::text;
        if (note == voices[0]) return colours::violet;
        if (note == voices[1]) return colours::cyan;
        return juce::Colours::transparentBlack;
    }

    void drawKeyboard (juce::Graphics& g, juce::Rectangle<float> area)
    {
        int whiteCount = 0;
        for (int n = lowNote; n <= highNote; ++n)
            if (! isBlack (n)) ++whiteCount;

        const float ww = area.getWidth() / (float) whiteCount;
        const float bh = area.getHeight() * 0.6f;

        std::array<float, 128> xs {};
        int wi = 0;
        for (int n = lowNote; n <= highNote; ++n)
        {
            if (isBlack (n)) { xs[(size_t) n] = area.getX() + (float) wi * ww - ww * 0.3f; continue; }
            xs[(size_t) n] = area.getX() + (float) wi * ww;
            ++wi;
        }

        auto drawKey = [&] (int n, juce::Rectangle<float> r, bool black)
        {
            g.setColour (black ? juce::Colour (0xff0d1016) : juce::Colour (0xff1f2533));
            g.fillRoundedRectangle (r, 3.0f);
            if (inScale (n))
            {
                const bool root = ((n - key) % 12 + 12) % 12 == 0;
                g.setColour ((root ? colours::amber : colours::violet).withAlpha (black ? 0.4f : 0.3f));
                g.fillRoundedRectangle (r, 3.0f);
            }
            const auto c = noteColour (n);
            if (! c.isTransparent())
            {
                g.setColour (c.withAlpha (0.85f));
                g.fillRoundedRectangle (r.reduced (1.5f), 3.0f);
                g.setColour (c.withAlpha (0.3f));
                g.drawRoundedRectangle (r.expanded (2.0f), 4.0f, 2.0f);
            }
            g.setColour (colours::edge);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
        };

        for (int n = lowNote; n <= highNote; ++n)
            if (! isBlack (n))
            {
                auto r = juce::Rectangle<float> (xs[(size_t) n] + 1.0f, area.getY(), ww - 2.0f, area.getHeight());
                drawKey (n, r, false);
                if (n % 12 == 0)
                {
                    g.setFont (font (9.0f, true));
                    g.setColour (colours::textDim);
                    g.drawText (WareArmoniaProcessor::noteName (n), r.removeFromBottom (14.0f), juce::Justification::centred);
                }
            }

        for (int n = lowNote; n <= highNote; ++n)
            if (isBlack (n))
                drawKey (n, juce::Rectangle<float> (xs[(size_t) n], area.getY(), ww * 0.6f, bh), true);
    }

    void tick()
    {
        const int sungNow = proc.sungNote.load();
        const int v0 = proc.voiceNote[0].load(), v1 = proc.voiceNote[1].load();
        const int keyNow = proc.getKey(), scaleNow = proc.getScale();
        const float pitch = proc.sungPitch.load();
        const float centsNow = sungNow >= 0 && pitch > 0.0f ? pitch - (float) sungNow : 0.0f;

        if (sungNow != sung || v0 != voices[0] || v1 != voices[1] || keyNow != key || scaleNow != scale
            || std::abs (centsNow - cents) > 0.02f)
        {
            sung = sungNow;
            voices = { v0, v1 };
            key = keyNow;
            scale = scaleNow;
            cents = centsNow;
            repaint();
        }
    }

    WareArmoniaProcessor& proc;
    int sung = -1, key = 0, scale = 0;
    std::array<int, 2> voices { -1, -1 };
    float cents = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};
}
