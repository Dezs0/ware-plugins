#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

namespace wk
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

inline void drawConfidence (juce::Graphics& g, juce::Rectangle<float> area, float value, juce::Colour c)
{
    g.setFont (font (9.5f, true));
    g.setColour (colours::textDim);
    g.drawText ("SEGURIDAD", area.removeFromLeft (70.0f), juce::Justification::centredLeft);
    g.drawText (juce::String (juce::roundToInt (value * 100.0f)) + "%", area.removeFromRight (36.0f), juce::Justification::centredRight);
    auto bar = area.reduced (4.0f, 0.0f).withSizeKeepingCentre (area.getWidth() - 8.0f, 5.0f);
    g.setColour (juce::Colour (0xff222837));
    g.fillRoundedRectangle (bar, 2.5f);
    g.setColour (c);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, value)), 2.5f);
}

inline juce::String bpmText (float bpm)
{
    return juce::exactlyEqual (bpm, std::round (bpm)) ? juce::String (juce::roundToInt (bpm)) : juce::String (bpm, 1);
}

inline juce::String formatTime (float seconds)
{
    const int s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

//==============================================================================
// Botón de acción grande (mismo estilo que AUTO MASTER / AUTO LIMPIEZA).
class ActionButton : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    ActionButton (juce::String titleText, juce::String subText, juce::Colour accentColour)
        : title (std::move (titleText)), sub (std::move (subText)), accent (accentColour)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onClick;

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()) && onClick)
            onClick();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.26f + 0.12f * hover), b.getX(), b.getY(),
                                                 colours::green.withAlpha (0.2f + 0.1f * hover), b.getRight(), b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (accent.withAlpha (0.5f + 0.4f * hover));
        g.drawRoundedRectangle (b, 10.0f, 1.5f);

        g.setColour (colours::text);
        g.setFont (font (12.5f, true));
        g.drawText (title, b.withTrimmedBottom (b.getHeight() * 0.38f), juce::Justification::centredBottom);
        g.setFont (font (9.5f, true));
        g.setColour (colours::text.withAlpha (0.65f));
        g.drawText (sub, b.withTrimmedTop (b.getHeight() * 0.62f), juce::Justification::centredTop);
    }

private:
    void tick()
    {
        if (approach (hover, isMouseOver() ? 1.0f : 0.0f, 0.2f))
            repaint();
    }

    juce::String title, sub;
    juce::Colour accent;
    float hover = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// PLAY / PAUSA del archivo cargado (se escucha a través de FL).
class PlayButton : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    explicit PlayButton (WareKeyProcessor& p) : processor (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()))
            processor.togglePlay();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const float r = b.getHeight() * 0.5f;
        const auto accent = colours::amber;
        const float on = ready ? 1.0f : 0.35f;

        g.setColour (juce::Colour (0xff171b26));
        g.fillRoundedRectangle (b, r);
        g.setColour (accent.withAlpha ((0.08f + 0.12f * playing + 0.06f * hover) * on));
        g.fillRoundedRectangle (b, r);
        g.setColour (colours::edge.interpolatedWith (accent, (0.3f + 0.4f * juce::jmax (hover, playing)) * on));
        g.drawRoundedRectangle (b, r, 1.0f);

        const auto c = colours::text.withAlpha (on);
        auto icon = juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ b.getX() + r + 6.0f, b.getCentreY() });
        juce::Path p;
        if (playing > 0.5f)
        {
            p.addRoundedRectangle (icon.getX() + 1.0f, icon.getY(), 3.5f, icon.getHeight(), 1.0f);
            p.addRoundedRectangle (icon.getRight() - 4.5f, icon.getY(), 3.5f, icon.getHeight(), 1.0f);
        }
        else
        {
            p.addTriangle (icon.getX() + 1.0f, icon.getY(), icon.getX() + 1.0f, icon.getBottom(), icon.getRight(), icon.getCentreY());
        }
        g.setColour (playing > 0.5f ? accent.withAlpha (on) : c);
        g.fillPath (p);

        g.setFont (font (10.5f, true));
        g.setColour (c);
        g.drawText (playing > 0.5f ? "PAUSA" : "PLAY", b.withTrimmedLeft (r + 14.0f), juce::Justification::centred);
    }

private:
    void tick()
    {
        const bool r = processor.fileState.load() == WareKeyProcessor::FileState::ready;
        const bool changed = r != ready;
        ready = r;
        const bool a = approach (hover, isMouseOver() && ready ? 1.0f : 0.0f, 0.2f);
        const bool b = approach (playing, processor.isPlaying() ? 1.0f : 0.0f, 0.5f);
        if (a || b || changed)
            repaint();
    }

    WareKeyProcessor& processor;
    bool ready = false;
    float hover = 0.0f, playing = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Fuente de audio: la forma de onda del archivo (clic = saltar a ese punto)
// o, en vivo, la señal que llega desde FL.
class SourcePanel : public juce::Component
{
public:
    explicit SourcePanel (WareKeyProcessor& p) : processor (p)
    {
        setOpaque (true);
        levels.resize (220, 0.0f);
    }

    void setDragHighlight (bool on)
    {
        dragOver = on;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override { seekTo (e); }
    void mouseDrag (const juce::MouseEvent& e) override { seekTo (e); }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);
        const auto content = contentArea();

        if (processor.getSource() == WareKeyProcessor::sourceLive)
            paintLive (g, content);
        else
            paintFile (g, content);

        if (dragOver)
        {
            g.setColour (colours::amber.withAlpha (0.12f));
            g.fillRoundedRectangle (b.reduced (2.0f), 9.0f);
            g.setColour (colours::amber);
            g.drawRoundedRectangle (b.reduced (2.0f), 9.0f, 2.0f);
            g.setFont (font (16.0f, true));
            g.drawText ("SUELTA EL TEMA PARA ANALIZARLO", b, juce::Justification::centred);
        }
    }

private:
    juce::Rectangle<float> contentArea() const { return getLocalBounds().toFloat().reduced (16.0f, 12.0f).withRight (660.0f); }

    juce::Rectangle<float> waveArea() const { return contentArea().withTrimmedTop (28.0f); }

    void seekTo (const juce::MouseEvent& e)
    {
        if (processor.getSource() != WareKeyProcessor::sourceFile || processor.fileState.load() != WareKeyProcessor::FileState::ready)
            return;
        const auto w = waveArea();
        if (w.contains (e.position) || e.mouseWasDraggedSinceMouseDown())
            processor.seek ((e.position.x - w.getX()) / w.getWidth());
    }

    void paintFile (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto state = processor.fileState.load();
        using State = WareKeyProcessor::FileState;

        if (state == State::empty)
        {
            const float dash[] = { 6.0f, 5.0f };
            juce::Path outline;
            outline.addRoundedRectangle (area, 10.0f);
            juce::Path dashed;
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, outline, dash, 2);
            g.setColour (colours::amber.withAlpha (0.45f));
            g.fillPath (dashed);

            auto c = area.getCentre();
            juce::Path arrow;
            arrow.startNewSubPath (c.x, c.y - 30.0f);
            arrow.lineTo (c.x, c.y - 6.0f);
            arrow.startNewSubPath (c.x - 9.0f, c.y - 21.0f);
            arrow.lineTo (c.x, c.y - 30.0f);
            arrow.lineTo (c.x + 9.0f, c.y - 21.0f);
            g.setColour (colours::amber);
            g.strokePath (arrow, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setFont (font (14.0f, true));
            g.setColour (colours::text);
            g.drawText ("ARRASTRA UN TEMA ACA", area.withTop (c.y + 2.0f).withHeight (20.0f), juce::Justification::centred);
            g.setFont (font (10.0f, true));
            g.setColour (colours::textDim);
            g.drawText ("o pulsa SUBIR ARCHIVO  |  WAV, MP3, AIFF, FLAC, OGG, M4A", area.withTop (c.y + 24.0f).withHeight (16.0f),
                        juce::Justification::centred);
            return;
        }

        // Cabecera: nombre y duración.
        auto header = area.removeFromTop (20.0f);
        g.setFont (font (12.5f, true));
        g.setColour (state == State::error ? colours::red : colours::text);
        const auto length = processor.getFileLengthSeconds();
        g.drawText (length > 0.0f ? formatTime (length) : juce::String(), header.removeFromRight (60.0f), juce::Justification::centredRight);
        g.drawText (processor.getFileName(), header, juce::Justification::centredLeft, true);
        area.removeFromTop (8.0f);

        if (state == State::error)
        {
            g.setFont (font (11.5f));
            g.setColour (colours::textDim);
            g.drawFittedText (processor.getFileError() + "  Prueba con otro archivo.", area.toNearestInt(), juce::Justification::centred, 2);
            return;
        }

        if (state == State::loading)
        {
            auto bar = area.withSizeKeepingCentre (area.getWidth() * 0.7f, 6.0f);
            g.setColour (juce::Colour (0xff222837));
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (colours::amber);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * shownProgress), 3.0f);
            g.setFont (font (11.0f, true));
            g.setColour (colours::textDim);
            g.drawText ("CARGANDO Y ANALIZANDO  " + juce::String (juce::roundToInt (shownProgress * 100.0f)) + "%",
                        bar.translated (0.0f, -22.0f).withHeight (16.0f).expanded (100.0f, 0.0f), juce::Justification::centred);
            return;
        }

        // Forma de onda (la parte ya escuchada más brillante) y cursor.
        if (overview.empty())
            overview = processor.getOverview();

        const int n = (int) overview.size();
        const float cy = area.getCentreY(), half = area.getHeight() * 0.5f;
        const float played = processor.getPlayPosition();
        const float columnW = area.getWidth() / (float) juce::jmax (1, n);
        for (int i = 0; i < n; ++i)
        {
            const float x = area.getX() + (float) i * columnW;
            const float h = juce::jmax (1.0f, half * std::sqrt (juce::jlimit (0.0f, 1.0f, overview[(size_t) i])));
            const bool before = (float) i / (float) n <= played;
            g.setColour (before ? colours::amber : colours::amber.withAlpha (0.32f));
            g.fillRect (x, cy - h, juce::jmax (1.0f, columnW - 0.4f), 2.0f * h);
        }

        const float px = area.getX() + played * area.getWidth();
        g.setColour (colours::text.withAlpha (0.25f));
        g.fillRect (px - 2.0f, area.getY(), 4.0f, area.getHeight());
        g.setColour (colours::text);
        g.fillRect (px - 0.75f, area.getY(), 1.5f, area.getHeight());
    }

    void paintLive (juce::Graphics& g, juce::Rectangle<float> area)
    {
        auto header = area.removeFromTop (20.0f);
        const bool hearing = levels[(size_t) ((levelPos - 1 + (int) levels.size()) % (int) levels.size())] > 0.0001f;

        auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ header.getX() + 4.0f, header.getCentreY() });
        g.setColour ((hearing ? colours::green : colours::textDim).withAlpha (hearing ? 0.6f + 0.4f * std::sin (phase) : 0.6f));
        g.fillEllipse (dot);
        header.removeFromLeft (16.0f);

        g.setFont (font (12.5f, true));
        g.setColour (colours::text);
        g.drawText (hearing ? "ESCUCHANDO LO QUE SUENA EN FL" : "ESPERANDO AUDIO DE FL...", header, juce::Justification::centredLeft);

        const float host = processor.hostBpm.load();
        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText (host > 0.0f ? "PROYECTO DE FL: " + bpmText (std::round (host * 10.0f) / 10.0f) + " BPM" : juce::String ("FL NO INFORMA EL TEMPO"),
                    header, juce::Justification::centredRight);
        area.removeFromTop (8.0f);

        auto info = area.removeFromBottom (18.0f);
        const float secs = processor.liveSeconds.load();
        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("MUSICA ACUMULADA: " + juce::String (juce::roundToInt (secs)) + " / " + juce::String ((int) WareKeyProcessor::liveWindowSeconds) + " s",
                    info, juce::Justification::centredLeft);
        g.drawText ("Pon el plugin en el master de FL y dale play", info, juce::Justification::centredRight);

        auto fill = info.withY (info.getY() - 6.0f).withHeight (3.0f);
        g.setColour (juce::Colour (0xff222837));
        g.fillRoundedRectangle (fill, 1.5f);
        g.setColour (colours::green);
        g.fillRoundedRectangle (fill.withWidth (fill.getWidth() * juce::jmin (1.0f, secs / WareKeyProcessor::liveWindowSeconds)), 1.5f);

        // Señal entrante (barras desplazándose).
        area.removeFromBottom (12.0f);
        const int n = (int) levels.size();
        const float cy = area.getCentreY(), half = area.getHeight() * 0.5f, w = area.getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            const float level = levels[(size_t) ((levelPos + i) % n)];
            const float db = juce::Decibels::gainToDecibels (level, -60.0f);
            const float h = juce::jmax (1.0f, half * juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f));
            g.setColour (colours::green.withAlpha (0.25f + 0.6f * (float) i / (float) n));
            g.fillRoundedRectangle (area.getX() + (float) i * w, cy - h, juce::jmax (1.0f, w - 1.0f), 2.0f * h, 1.0f);
        }
    }

    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        phase += 0.12f * frames;
        const bool live = processor.getSource() == WareKeyProcessor::sourceLive;
        const auto state = processor.fileState.load();
        if (state != lastState)
        {
            overview.clear();
            lastState = state;
        }

        if (live)
        {
            levels[(size_t) levelPos] = processor.liveLevel.exchange (0.0f);
            levelPos = (levelPos + 1) % (int) levels.size();
        }
        approach (shownProgress, processor.fileProgress.load(), 0.2f);

        if (live || state == WareKeyProcessor::FileState::loading || processor.isPlaying() || live != wasLive || ++idleFrames % 10 == 0)
            repaint();
        wasLive = live;
    }

    WareKeyProcessor& processor;
    std::vector<float> overview, levels;
    int levelPos = 0, idleFrames = 0;
    float shownProgress = 0.0f, phase = 0.0f;
    bool dragOver = false, wasLive = false;
    WareKeyProcessor::FileState lastState = WareKeyProcessor::FileState::empty;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Base de las tarjetas de resultado: lee el resultado de la fuente elegida.
class ResultCard : public juce::Component
{
public:
    explicit ResultCard (WareKeyProcessor& p) : processor (p)
    {
        setOpaque (true);
    }

protected:
    virtual bool animates() const { return false; }

    WareKeyProcessor& processor;
    DetectionResult result;
    float reveal = 0.0f, frames = 1.0f;   // aparición suave de cada resultado nuevo

private:
    void tick()
    {
        frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const auto r = processor.getResult (processor.getSource());
        const bool changed = r.tempo.valid != result.tempo.valid || r.key.valid != result.key.valid
                          || ! juce::exactlyEqual (r.tempo.bpm, result.tempo.bpm) || r.key.key != result.key.key;
        const bool updated = ! juce::exactlyEqual (r.seconds, result.seconds) || ! juce::exactlyEqual (r.key.confidence, result.key.confidence);
        result = r;
        if (changed)
            reveal = 0.0f;

        if (approach (reveal, 1.0f, 0.12f * frames) || changed || updated || animates())
            repaint();
    }

    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
class BpmCard : public ResultCard
{
public:
    using ResultCard::ResultCard;

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);
        auto area = b.reduced (16.0f, 12.0f);
        const auto& t = result.tempo;
        const auto accent = colours::amber;

        auto header = area.removeFromTop (16.0f);
        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("BPM  |  TEMPO", header, juce::Justification::centredLeft);

        // Pulso al ritmo detectado.
        if (t.valid)
        {
            const float pulse = std::pow (1.0f - beatPhase, 4.0f);
            auto dot = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ header.getRight() - 6.0f, header.getCentreY() });
            g.setColour (accent.withAlpha (0.25f * pulse));
            g.fillEllipse (dot.expanded (6.0f * pulse));
            g.setColour (accent.withAlpha (0.3f + 0.7f * pulse));
            g.fillEllipse (dot);
        }

        auto big = area.removeFromTop (92.0f);
        const juce::String number = t.valid ? bpmText (t.bpm) : juce::String ("--");
        g.setFont (font (72.0f, true));
        g.setColour (accent.withAlpha (0.12f * reveal));
        g.drawText (number, big.translated (0.0f, 2.0f).expanded (2.0f), juce::Justification::centred);
        g.setColour ((t.valid ? colours::text.interpolatedWith (accent, 0.35f) : colours::textDim).withAlpha (0.3f + 0.7f * reveal));
        g.drawText (number, big, juce::Justification::centred);

        g.setFont (font (10.5f, true));
        g.setColour (colours::textDim);
        if (t.valid)
        {
            juce::StringArray alt;
            if (t.bpm / 2.0f >= 50.0f) alt.add ("MITAD " + bpmText (t.bpm / 2.0f));
            if (t.bpm * 2.0f <= 250.0f) alt.add ("DOBLE " + bpmText (t.bpm * 2.0f));
            g.drawText ("EXACTO " + juce::String (t.precise, 2) + (alt.isEmpty() ? juce::String() : "   |   " + alt.joinIntoString ("  |  ")),
                        area.removeFromTop (18.0f), juce::Justification::centred);
        }
        else
        {
            g.drawText ("SIN RESULTADO TODAVIA", area.removeFromTop (18.0f), juce::Justification::centred);
        }

        // Comparación con el proyecto de FL (en vivo).
        area.removeFromTop (6.0f);
        auto compare = area.removeFromTop (22.0f);
        const float host = processor.hostBpm.load();
        if (t.valid && host > 0.0f)
        {
            const bool match = std::abs (t.bpm - host) < 1.0f || std::abs (t.bpm * 2.0f - host) < 1.0f || std::abs (t.bpm - host * 2.0f) < 1.0f;
            const auto c = match ? colours::green : colours::orange;
            auto pill = compare.withSizeKeepingCentre (juce::jmin (compare.getWidth(), 230.0f), 20.0f);
            g.setColour (c.withAlpha (0.15f));
            g.fillRoundedRectangle (pill, 10.0f);
            g.setColour (c);
            g.setFont (font (10.0f, true));
            g.drawText (juce::String ("FL ESTA A ") + juce::String (juce::roundToInt (host)) + (match ? "  |  COINCIDE" : "  |  DISTINTO"),
                        pill, juce::Justification::centred);
        }

        drawConfidence (g, area.removeFromBottom (16.0f), t.valid ? t.confidence * reveal : 0.0f, accent);
    }

private:
    bool animates() const override { return result.tempo.valid; }

    void paintOverChildren (juce::Graphics&) override
    {
        // Avanza la fase del pulso con el tiempo real transcurrido.
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (lastTime > 0.0 && result.tempo.valid)
            beatPhase = (float) std::fmod (beatPhase + (now - lastTime) * 0.001 * result.tempo.bpm / 60.0, 1.0);
        lastTime = now;
    }

    float beatPhase = 0.0f;
    double lastTime = 0.0;
};

//==============================================================================
class KeyCard : public ResultCard
{
public:
    using ResultCard::ResultCard;

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);
        auto area = b.reduced (16.0f, 12.0f);
        const auto& k = result.key;
        const auto accent = colours::green;

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("TONALIDAD  |  KEY", area.removeFromTop (16.0f), juce::Justification::centredLeft);

        auto big = area.removeFromTop (60.0f).withTrimmedTop (8.0f);
        const juce::String name = k.valid ? analysis::keyName (k.key) : juce::String ("--");
        g.setFont (font (36.0f, true));
        g.setColour (accent.withAlpha (0.12f * reveal));
        g.drawText (name, big.translated (0.0f, 2.0f).expanded (2.0f), juce::Justification::centred);
        g.setColour ((k.valid ? colours::text.interpolatedWith (accent, 0.35f) : colours::textDim).withAlpha (0.3f + 0.7f * reveal));
        g.drawText (name, big, juce::Justification::centred);

        if (k.valid)
        {
            // Etiquetas: lo que se pone en el autotune (KEY y SCALE).
            auto tags = area.removeFromTop (26.0f).withSizeKeepingCentre (240.0f, 22.0f);
            auto tag = [&] (juce::Rectangle<float> r, const juce::String& s, juce::Colour c)
            {
                g.setColour (c.withAlpha (0.15f));
                g.fillRoundedRectangle (r.reduced (4.0f, 0.0f), 11.0f);
                g.setColour (c);
                g.setFont (font (12.0f, true));
                g.drawText (s, r, juce::Justification::centred);
            };
            tag (tags.removeFromLeft (100.0f), "KEY  " + analysis::noteName (analysis::keyRoot (k.key)), accent);
            tag (tags, "SCALE  " + analysis::scaleName (k.key).toUpperCase(), accent);

            area.removeFromTop (8.0f);
            const int rel = analysis::relativeKey (k.key);
            g.setFont (font (10.5f, true));
            g.setColour (colours::textDim);
            g.drawText ("CAMELOT " + analysis::camelot (k.key) + "   |   RELATIVA: " + analysis::keyName (rel).toUpperCase(),
                        area.removeFromTop (16.0f), juce::Justification::centred);
            g.drawText ("2DA OPCION: " + analysis::keyName (k.second).toUpperCase(), area.removeFromTop (16.0f), juce::Justification::centred);
            if (const auto flat = analysis::flatName (analysis::keyRoot (k.key)); flat.isNotEmpty())
                g.drawText ("TAMBIEN SE ESCRIBE: " + flat + " " + analysis::scaleName (k.key).toUpperCase(),
                            area.removeFromTop (16.0f), juce::Justification::centred);
        }

        drawConfidence (g, area.removeFromBottom (16.0f), k.valid ? k.confidence * reveal : 0.0f, accent);
    }
};

//==============================================================================
// Fuerza de cada nota en el tema; resaltadas las notas de la escala detectada.
class ChromaView : public ResultCard
{
public:
    using ResultCard::ResultCard;

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        fillPanel (g, b, colours::bg1);
        auto area = b.reduced (16.0f, 12.0f);
        const auto& k = result.key;

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText ("NOTAS DEL TEMA", area.removeFromTop (16.0f), juce::Justification::centredLeft);
        area.removeFromTop (10.0f);

        auto legend = area.removeFromBottom (14.0f);
        auto labels = area.removeFromBottom (18.0f);
        area.removeFromBottom (4.0f);

        const float w = area.getWidth() / 12.0f;
        for (int i = 0; i < 12; ++i)
        {
            // Orden empezando por la tónica (así se lee la escala de izquierda a derecha).
            const int pc = k.valid ? (analysis::keyRoot (k.key) + i) % 12 : i;
            const float v = k.valid ? k.chroma[(size_t) pc] * reveal : 0.0f;
            const bool scale = k.valid && analysis::inScale (k.key, pc);
            const bool tonic = k.valid && pc == analysis::keyRoot (k.key);
            const auto c = tonic ? colours::green : scale ? colours::green.withAlpha (0.6f) : colours::textDim.withAlpha (0.35f);

            auto column = juce::Rectangle<float> (area.getX() + (float) i * w, area.getY(), w, area.getHeight()).reduced (3.0f, 0.0f);
            g.setColour (juce::Colour (0xff141822));
            g.fillRoundedRectangle (column, 3.0f);
            auto bar = column.withTrimmedTop (column.getHeight() * (1.0f - juce::jlimit (0.02f, 1.0f, v)));
            if (tonic)
            {
                g.setColour (c.withAlpha (0.25f));
                g.fillRoundedRectangle (bar.expanded (2.0f), 4.0f);
            }
            g.setColour (c);
            g.fillRoundedRectangle (bar, 3.0f);

            g.setFont (font (9.5f, tonic));
            g.setColour (scale ? colours::text : colours::textDim);
            g.drawText (analysis::noteName (pc), juce::Rectangle<float> (column.getX() - 4.0f, labels.getY(), column.getWidth() + 8.0f, labels.getHeight()),
                        juce::Justification::centred);
        }

        g.setFont (font (9.5f, true));
        g.setColour (colours::green);
        g.drawText ("VERDE = NOTAS DE LA ESCALA", legend, juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.drawText ("GRIS = FUERA", legend, juce::Justification::centredRight);
    }
};

//==============================================================================
// Línea de estado: qué está pasando y qué hacer ahora.
class StatusBar : public juce::Component
{
public:
    explicit StatusBar (WareKeyProcessor& p) : processor (p)
    {
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, b.getY(), colours::panel, 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b, 10.0f, 1.0f);

        g.setColour (colour);
        g.fillRoundedRectangle (b.withWidth (4.0f).reduced (0.0f, 10.0f).translated (12.0f, 0.0f), 2.0f);
        g.setFont (font (12.0f, true));
        g.setColour (colours::text);
        g.drawText (message, b.withTrimmedLeft (28.0f).reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    }

private:
    void tick()
    {
        juce::String m;
        juce::Colour c = colours::amber;
        using State = WareKeyProcessor::FileState;

        if (processor.getSource() == WareKeyProcessor::sourceLive)
        {
            const float secs = processor.liveSeconds.load();
            const auto r = processor.getResult (WareKeyProcessor::sourceLive);
            c = colours::green;
            if (! r.tempo.valid && ! r.key.valid)
                m = secs < WareKeyProcessor::liveMinSeconds
                      ? "ESCUCHANDO... dale play en FL (faltan ~" + juce::String (juce::roundToInt (WareKeyProcessor::liveMinSeconds - secs)) + " s para el primer resultado)"
                      : juce::String ("ANALIZANDO LO QUE SUENA EN FL...");
            else
                m = "EN VIVO: " + bpmText (r.tempo.bpm) + " BPM  |  " + analysis::keyName (r.key.key).toUpperCase()
                  + "  -  se actualiza cada 2 s con los ultimos " + juce::String ((int) WareKeyProcessor::liveWindowSeconds) + " s";
        }
        else
        {
            switch (processor.fileState.load())
            {
                case State::empty:   m = "Sube un tema (boton SUBIR ARCHIVO o arrastrandolo) para detectar su BPM y su tonalidad."; break;
                case State::loading: m = "ANALIZANDO EL TEMA...  " + juce::String (juce::roundToInt (processor.fileProgress.load() * 100.0f)) + "%"; break;
                case State::error:   m = "NO SE PUDO ANALIZAR: " + processor.getFileError(); c = colours::red; break;
                case State::ready:
                {
                    const auto r = processor.getResult (WareKeyProcessor::sourceFile);
                    m = "LISTO: " + (r.tempo.valid ? bpmText (r.tempo.bpm) + " BPM" : juce::String ("BPM ?"))
                      + "  |  " + (r.key.valid ? analysis::keyName (r.key.key).toUpperCase() + " (" + analysis::camelot (r.key.key) + ")" : juce::String ("TONALIDAD ?"))
                      + "  -  dale PLAY para escucharlo desde FL";
                    c = colours::green;
                    break;
                }
            }
        }

        if (m != message || c != colour)
        {
            message = m;
            colour = c;
            repaint();
        }
    }

    WareKeyProcessor& processor;
    juce::String message;
    juce::Colour colour;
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
        const auto c = e != nullptr ? e->colour : colours::amber;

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
            g.drawFittedText ("Pasa el mouse por cualquier parte y aca te explica que hace. Elige arriba la fuente: ARCHIVO (subes un tema) "
                              "o EN VIVO (detecta lo que suena en FL).",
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
