#pragma once

#include "WareUI.h"
#include "PluginProcessor.h"

// Vistas propias de Ware Spacer.
namespace we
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
        const auto c = e != nullptr ? e->colour : colours::cyan;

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
// Botón que abre la guía de la sidechain.
class GuideButton : public juce::Button
{
public:
    GuideButton() : juce::Button ("guia")
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const float r = b.getHeight() * 0.5f;
        g.setColour (colours::amber.withAlpha (down ? 0.35f : over ? 0.25f : 0.15f));
        g.fillRoundedRectangle (b, r);
        g.setColour (colours::amber);
        g.drawRoundedRectangle (b, r, 1.2f);
        g.setFont (font (11.0f, true));
        g.drawText ("?  COMO CONECTO LA SIDECHAIN", b, juce::Justification::centred);
    }
};

//==============================================================================
// Semáforo de la sidechain + dibujito de cómo va conectado.
class SidechainStatus : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SidechainStatus (WareSpacerProcessor& p) : proc (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onClick;
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onClick)
            onClick();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        const auto c = state == SidechainState::receiving ? colours::green
                     : state == SidechainState::silent    ? colours::amber : colours::red;

        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, 0.0f, colours::panel, 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (c.withAlpha (0.06f + 0.05f * hover));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge.interpolatedWith (c, 0.35f + 0.3f * hover));
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

        // Luz
        auto light = juce::Rectangle<float> (26.0f, 26.0f).withCentre ({ 36.0f, b.getCentreY() });
        g.setColour (c.withAlpha (0.18f + 0.15f * pulse));
        g.fillEllipse (light.expanded (7.0f));
        g.setColour (c);
        g.fillEllipse (light);

        // Textos
        juce::String title, message;
        switch (state)
        {
            case SidechainState::receiving:
                title = "TODO BIEN: LA FUENTE ESTA LLEGANDO POR LA SIDECHAIN";
                message = "Cuando la fuente suena, el fondo le hace lugar solo en sus frecuencias. Ahora mismo baja hasta "
                        + juce::String (reduction, 1) + " dB.";
                break;
            case SidechainState::silent:
                title = "SIDECHAIN CONECTADA, PERO NO LLEGA SONIDO";
                message = "Dale play a una parte donde suene la fuente. Si sigue en amarillo, el envio no viene de la pista FUENTE: toca aca.";
                break;
            case SidechainState::notConnected:
            default:
                title = "SIDECHAIN SIN CONECTAR";
                message = "Tu DAW todavia no le manda la fuente al plugin, asi que no hace nada. Toca aca y te muestro como, paso a paso.";
                break;
        }

        auto textArea = juce::Rectangle<float> (62.0f, 10.0f, 500.0f, b.getHeight() - 20.0f);
        g.setFont (font (12.5f, true));
        g.setColour (c);
        g.drawText (title, textArea.removeFromTop (22.0f), juce::Justification::centredLeft);
        g.setFont (font (11.5f));
        g.setColour (colours::text.withAlpha (0.85f));
        g.drawFittedText (message, textArea.toNearestInt(), juce::Justification::topLeft, 2);

        // Dibujito: VOZ --sidechain--> BEAT (con Ware Spacer)
        auto diagram = juce::Rectangle<float> (b.getRight() - 300.0f, 14.0f, 284.0f, b.getHeight() - 28.0f);
        auto voiceBox = diagram.removeFromLeft (78.0f);
        auto beatBox = diagram.removeFromRight (118.0f);

        auto box = [&] (juce::Rectangle<float> r, juce::Colour col, const juce::String& top, const juce::String& bottom)
        {
            g.setColour (col.withAlpha (0.14f));
            g.fillRoundedRectangle (r, 7.0f);
            g.setColour (col.withAlpha (0.8f));
            g.drawRoundedRectangle (r, 7.0f, 1.0f);
            g.setFont (font (11.0f, true));
            g.setColour (colours::text);
            g.drawText (top, r.withTrimmedBottom (r.getHeight() * 0.45f), juce::Justification::centredBottom);
            g.setFont (font (9.0f, true));
            g.setColour (col);
            g.drawText (bottom, r.withTrimmedTop (r.getHeight() * 0.55f), juce::Justification::centredTop);
        };
        box (voiceBox, colours::amber, "FUENTE", "manda");
        box (beatBox, colours::cyan, "FONDO", "con Ware Spacer");

        // Medidor de la voz que llega, dentro de la caja de la VOZ.
        const float lvl = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -60.0f) + 60.0f) / 60.0f);
        auto meter = voiceBox.reduced (8.0f, 0.0f).removeFromBottom (5.0f).translated (0.0f, -4.0f);
        g.setColour (juce::Colour (0xff222837));
        g.fillRoundedRectangle (meter, 2.0f);
        g.setColour (colours::amber);
        g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * lvl), 2.0f);

        // Flecha
        const float y = diagram.getCentreY();
        const auto arrowColour = state == SidechainState::notConnected ? colours::textDim.withAlpha (0.5f) : c;
        juce::Path arrow;
        arrow.startNewSubPath (diagram.getX() + 6.0f, y);
        arrow.lineTo (diagram.getRight() - 8.0f, y);
        if (state == SidechainState::notConnected)
        {
            juce::Path dashed;
            const float dashes[] = { 4.0f, 4.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, arrow, dashes, 2);
            g.setColour (arrowColour);
            g.fillPath (dashed);
        }
        else
        {
            g.setColour (arrowColour);
            g.strokePath (arrow, juce::PathStrokeType (1.8f));
            // puntito que viaja por la flecha mientras llega la voz
            if (state == SidechainState::receiving)
                g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ diagram.getX() + 6.0f + travel * (diagram.getWidth() - 14.0f), y }));
        }
        juce::Path head;
        head.addTriangle (diagram.getRight() - 2.0f, y, diagram.getRight() - 10.0f, y - 5.0f, diagram.getRight() - 10.0f, y + 5.0f);
        g.setColour (arrowColour);
        g.fillPath (head);
        g.setFont (font (9.5f, true));
        g.drawText ("sidechain", diagram.withTrimmedBottom (diagram.getHeight() * 0.5f + 4.0f), juce::Justification::centredBottom);
    }

private:
    void tick()
    {
        const auto s = (SidechainState) proc.sidechainState.load();
        const float lvl = proc.sidechainLevel.load();
        const float red = proc.maxReduction.load();
        bool dirty = s != state || std::abs (lvl - level) > 0.002f || std::abs (red - reduction) > 0.05f;
        state = s;
        level = lvl;
        reduction = red;

        dirty |= approach (hover, isMouseOver (true) ? 1.0f : 0.0f, 0.2f);
        if (state != SidechainState::receiving)
        {
            pulsePhase += 0.05f;
            pulse = 0.5f + 0.5f * std::sin (pulsePhase);
            dirty = true;
        }
        else
        {
            travel += 0.02f;
            if (travel > 1.0f) travel -= 1.0f;
            pulse = 0.4f;
            dirty = true;
        }

        if (dirty)
            repaint();
    }

    WareSpacerProcessor& proc;
    SidechainState state = SidechainState::notConnected;
    float level = 0.0f, reduction = 0.0f, hover = 0.0f, pulse = 0.0f, pulsePhase = 0.0f, travel = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Espectro: beat (barras), voz (línea) y lo que baja el beat (rojo, desde arriba).
class SpectrumView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SpectrumView (WareSpacerProcessor& p) : proc (p)
    {
        beat.fill (-90.0f);
        voice.fill (-90.0f);
        red.fill (0.0f);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d1017), 0.0f, 0.0f, juce::Colour (0xff0a0c12), 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

        auto plot = b.reduced (14.0f, 0.0f).withTrimmedTop (28.0f).withTrimmedBottom (22.0f);
        const float minDb = -78.0f, maxDb = -6.0f;
        auto yFor = [&] (float db) { return plot.getBottom() - juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb)) * plot.getHeight(); };
        auto xFor = [&] (float hz)
        {
            return plot.getX() + std::log (hz / WareSpacerProcessor::lowestHz)
                                   / std::log (WareSpacerProcessor::highestHz / WareSpacerProcessor::lowestHz) * plot.getWidth();
        };

        // Rejilla de frecuencias
        g.setFont (font (9.0f, true));
        for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = xFor (hz);
            g.setColour (colours::edge.withAlpha (0.6f));
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.setColour (colours::textDim);
            g.drawText (hz >= 1000.0f ? juce::String (hz / 1000.0f, 0) + "k" : juce::String ((int) hz),
                        juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 4.0f, 40.0f, 14.0f), juce::Justification::centred);
        }

        // Zona donde actúa (DESDE / HASTA)
        const float xLow = xFor (juce::jmax (WareSpacerProcessor::lowestHz, lowHz)), xHigh = xFor (juce::jmin (WareSpacerProcessor::highestHz, highHz));
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float> (plot.getX(), plot.getY(), xLow - plot.getX(), plot.getHeight()));
        g.fillRect (juce::Rectangle<float> (xHigh, plot.getY(), plot.getRight() - xHigh, plot.getHeight()));

        const float bw = plot.getWidth() / (float) WareSpacerProcessor::numBands;

        // Beat
        for (int i = 0; i < WareSpacerProcessor::numBands; ++i)
        {
            auto bar = juce::Rectangle<float> (plot.getX() + (float) i * bw + 1.5f, yFor (beat[(size_t) i]), bw - 3.0f, 0.0f)
                           .withBottom (plot.getBottom());
            g.setGradientFill (juce::ColourGradient (colours::cyan.withAlpha (0.55f), 0.0f, bar.getY(),
                                                     colours::inputBlue.withAlpha (0.35f), 0.0f, plot.getBottom(), false));
            g.fillRoundedRectangle (bar, 2.0f);
        }

        // Lo que baja: rojo desde arriba (24 dB = media altura)
        for (int i = 0; i < WareSpacerProcessor::numBands; ++i)
        {
            const float h = juce::jlimit (0.0f, 1.0f, red[(size_t) i] / 24.0f) * plot.getHeight() * 0.5f;
            if (h < 0.5f) continue;
            auto bar = juce::Rectangle<float> (plot.getX() + (float) i * bw + 1.5f, plot.getY(), bw - 3.0f, h);
            g.setGradientFill (juce::ColourGradient (colours::red.withAlpha (0.85f), 0.0f, bar.getY(),
                                                     colours::red.withAlpha (0.25f), 0.0f, bar.getBottom(), false));
            g.fillRoundedRectangle (bar, 2.0f);
        }

        // Voz
        juce::Path voicePath;
        for (int i = 0; i < WareSpacerProcessor::numBands; ++i)
        {
            const juce::Point<float> pt (plot.getX() + ((float) i + 0.5f) * bw, yFor (voice[(size_t) i]));
            if (i == 0) voicePath.startNewSubPath (pt); else voicePath.lineTo (pt);
        }
        g.setColour (colours::amber.withAlpha (0.25f));
        g.strokePath (voicePath, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::amber);
        g.strokePath (voicePath, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Leyenda
        auto legend = juce::Rectangle<float> (b.getX() + 16.0f, b.getY() + 8.0f, b.getWidth() - 32.0f, 14.0f);
        auto item = [&] (juce::Colour c, const juce::String& t, bool line)
        {
            auto sw = legend.removeFromLeft (14.0f);
            g.setColour (c);
            if (line) g.fillRect (sw.withSizeKeepingCentre (12.0f, 2.5f));
            else      g.fillRoundedRectangle (sw.withSizeKeepingCentre (10.0f, 10.0f), 2.0f);
            g.setFont (font (9.5f, true));
            g.setColour (colours::textDim);
            const float w = juce::GlyphArrangement::getStringWidth (font (9.5f, true), t) + 22.0f;
            g.drawText (t, legend.removeFromLeft (w).withTrimmedLeft (4.0f), juce::Justification::centredLeft);
        };
        item (colours::cyan, "FONDO", false);
        item (colours::amber, "FUENTE (lo que llega por la sidechain)", true);
        item (colours::red, "CUANTO BAJA EL FONDO EN CADA FRECUENCIA", false);
    }

private:
    void tick()
    {
        bool dirty = false;
        for (int i = 0; i < WareSpacerProcessor::numBands; ++i)
        {
            const float bt = proc.beatDb[(size_t) i].load(), vt = proc.voiceDb[(size_t) i].load(), rt = proc.reductionDb[(size_t) i].load();
            dirty |= approach (beat[(size_t) i], bt, bt > beat[(size_t) i] ? 0.6f : 0.12f, 0.05f);
            dirty |= approach (voice[(size_t) i], vt, vt > voice[(size_t) i] ? 0.6f : 0.12f, 0.05f);
            dirty |= approach (red[(size_t) i], rt, 0.5f, 0.02f);
        }

        const float lo = proc.apvts.getRawParameterValue ("low")->load(), hi = proc.apvts.getRawParameterValue ("high")->load();
        if (! juce::exactlyEqual (lo, lowHz) || ! juce::exactlyEqual (hi, highHz))
        {
            lowHz = lo;
            highHz = hi;
            dirty = true;
        }

        if (dirty)
            repaint();
    }

    WareSpacerProcessor& proc;
    std::array<float, WareSpacerProcessor::numBands> beat, voice, red;
    float lowHz = 100.0f, highHz = 14000.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Guía paso a paso para conectar la sidechain en cada DAW.
class SidechainGuide : public juce::Component
{
public:
    struct Daw
    {
        const char* name;
        std::vector<const char*> steps;
    };

    SidechainGuide()
    {
        daws = {
            { "FL Studio", {
                "Pon Ware Spacer en la pista del Mixer del FONDO (el beat, el bajo, los pads...), no en la FUENTE.",
                "En el Mixer, selecciona la pista FUENTE (la voz, el kick, el lead...).",
                "Abajo de la pista del FONDO, clic derecho en la flechita de envio y elige \"Sidechain to this track\".",
                "Abre Ware Spacer, toca el engranaje (arriba a la izquierda de la ventana) y entra en la pestana \"Processing\".",
                "En \"Connections\", en la entrada \"Sidechain\" elige el numero de la pista FUENTE. Listo." } },
            { "Ableton Live", {
                "Arrastra Ware Spacer a la pista del FONDO.",
                "En el dispositivo, toca el triangulito de la barra de titulo para abrir \"Sidechain\".",
                "Enciende \"Sidechain\" y en \"Audio From\" elige la pista FUENTE.",
                "Deja \"Post FX\" para que siga el volumen final de la fuente. Listo." } },
            { "Logic Pro", {
                "En el canal del FONDO, en Audio FX, carga Audio Units > Benja > Ware Spacer.",
                "Arriba a la derecha de la ventana del plugin aparece el menu \"Side Chain\".",
                "En ese menu elige la pista FUENTE (o su bus). Listo." } },
            { "Studio One", {
                "Pon Ware Spacer en el canal del FONDO.",
                "En la ventana del plugin, enciende el boton \"Side-Chain\" (arriba).",
                "En el canal FUENTE agrega un Send y elige \"Ware Spacer\" de la lista. Listo." } },
            { "Cubase", {
                "Inserta Ware Spacer en el canal del FONDO.",
                "En la ventana del plugin enciende el boton de Side-Chain (arriba, icono de flechita).",
                "En el canal FUENTE, en Sends, elige \"Ware Spacer - Side-Chain\" y sube el envio a 0 dB. Listo." } },
            { "Reaper", {
                "Pon Ware Spacer en la pista del FONDO.",
                "Toca el boton \"2 in 2 out\" del plugin: las entradas 3 y 4 son la sidechain.",
                "En el boton ROUTE de la pista FUENTE agrega un envio a la pista del FONDO: Audio 1/2 a 3/4.",
                "Si te lo pide, deja la pista del FONDO con 4 canales. Listo." } },
        };
    }

    std::function<void()> onClose;

    void mouseDown (const juce::MouseEvent& e) override
    {
        const auto p = e.position;
        for (int i = 0; i < (int) daws.size(); ++i)
            if (tabRect (i).contains (p))
            {
                selected = i;
                repaint();
                return;
            }

        if (closeRect().contains (p) || ! panelRect().contains (p))
            if (onClose)
                onClose();
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const bool over = closeRect().contains (e.position);
        int tab = -1;
        for (int i = 0; i < (int) daws.size(); ++i)
            if (tabRect (i).contains (e.position))
                tab = i;
        setMouseCursor (over || tab >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.72f));

        auto panel = panelRect();
        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, panel.getY(), colours::bg1, 0.0f, panel.getBottom(), false));
        g.fillRoundedRectangle (panel, 14.0f);
        g.setColour (colours::amber.withAlpha (0.6f));
        g.drawRoundedRectangle (panel.reduced (0.5f), 14.0f, 1.2f);

        auto area = panel.reduced (26.0f, 20.0f);
        g.setFont (font (18.0f, true));
        g.setColour (colours::text);
        g.drawText ("COMO CONECTAR LA SIDECHAIN", area.removeFromTop (26.0f), juce::Justification::centredLeft);

        g.setFont (font (12.0f));
        g.setColour (colours::text.withAlpha (0.85f));
        g.drawFittedText ("La idea: Ware Spacer va en el FONDO y \"escucha\" la FUENTE por una entrada extra que se llama sidechain. "
                          "Cuando suena la fuente, el fondo baja solo esas frecuencias y le deja lugar. Sin sidechain no hace nada.",
                          area.removeFromTop (50.0f).toNearestInt(), juce::Justification::centredLeft, 3, 1.0f);
        area.removeFromTop (10.0f);

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("ELIGE TU DAW", area.removeFromTop (14.0f), juce::Justification::centredLeft);

        for (int i = 0; i < (int) daws.size(); ++i)
        {
            auto r = tabRect (i);
            const bool sel = i == selected;
            g.setColour (sel ? colours::amber.withAlpha (0.2f) : juce::Colour (0xff10131b));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (sel ? colours::amber : colours::edge);
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
            g.setFont (font (11.0f, true));
            g.setColour (sel ? colours::text : colours::textDim);
            g.drawText (daws[(size_t) i].name, r, juce::Justification::centred);
        }

        auto steps = juce::Rectangle<float> (area.getX(), tabRect (0).getBottom() + 18.0f, area.getWidth(), 0.0f)
                         .withBottom (closeRect().getY() - 10.0f);
        const auto& daw = daws[(size_t) selected];
        const float rowH = juce::jmin (40.0f, steps.getHeight() / (float) daw.steps.size());
        for (int i = 0; i < (int) daw.steps.size(); ++i)
        {
            auto row = steps.removeFromTop (rowH);
            auto num = juce::Rectangle<float> (24.0f, 24.0f).withCentre ({ row.getX() + 12.0f, row.getCentreY() });
            g.setColour (colours::amber.withAlpha (0.18f));
            g.fillEllipse (num);
            g.setColour (colours::amber);
            g.drawEllipse (num.reduced (0.5f), 1.0f);
            g.setFont (font (12.0f, true));
            g.drawText (juce::String (i + 1), num, juce::Justification::centred);

            g.setFont (font (12.5f));
            g.setColour (colours::text);
            g.drawFittedText (daw.steps[(size_t) i], row.withTrimmedLeft (38.0f).toNearestInt(), juce::Justification::centredLeft, 2);
        }

        g.setFont (font (10.5f));
        g.setColour (colours::textDim);
        g.drawText ("Cuando este bien conectado, el semaforo de arriba se pone verde mientras suena la fuente. (GarageBand no tiene sidechain para plugins.)",
                    juce::Rectangle<float> (area.getX(), closeRect().getY(), closeRect().getX() - area.getX() - 10.0f, closeRect().getHeight()),
                    juce::Justification::centredLeft);

        auto close = closeRect();
        g.setColour (colours::green.withAlpha (0.18f));
        g.fillRoundedRectangle (close, close.getHeight() * 0.5f);
        g.setColour (colours::green);
        g.drawRoundedRectangle (close, close.getHeight() * 0.5f, 1.2f);
        g.setFont (font (11.5f, true));
        g.drawText ("ENTENDIDO", close, juce::Justification::centred);
    }

private:
    juce::Rectangle<float> panelRect() const { return getLocalBounds().toFloat().reduced (60.0f, 40.0f); }

    juce::Rectangle<float> tabRect (int i) const
    {
        auto area = panelRect().reduced (26.0f, 20.0f);
        const float w = area.getWidth() / (float) daws.size();
        return juce::Rectangle<float> (area.getX() + (float) i * w, area.getY() + 26.0f + 50.0f + 10.0f + 18.0f, w - 8.0f, 30.0f);
    }

    juce::Rectangle<float> closeRect() const
    {
        auto p = panelRect();
        return { p.getRight() - 26.0f - 130.0f, p.getBottom() - 20.0f - 32.0f, 130.0f, 32.0f };
    }

    std::vector<Daw> daws;
    int selected = 0;
};
}
