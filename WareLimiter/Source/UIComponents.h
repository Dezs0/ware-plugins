#pragma once

#include "PluginProcessor.h"

// Componentes visuales de Ware Limiter. Todos se animan con VBlankAttachment
// (sincronizado con el refresco de la pantalla).
namespace wl
{
namespace colours
{
    inline const juce::Colour bg0       { 0xff090b10 };
    inline const juce::Colour bg1       { 0xff11141c };
    inline const juce::Colour panel     { 0xff141822 };
    inline const juce::Colour panelHi   { 0xff1a1f2c };
    inline const juce::Colour edge      { 0xff242b3b };
    inline const juce::Colour text      { 0xffe9edf5 };
    inline const juce::Colour textDim   { 0xff7c869a };
    inline const juce::Colour cyan      { 0xff38d6ff };
    inline const juce::Colour violet    { 0xff8a7dff };
    inline const juce::Colour inputBlue { 0xff3a4f80 };
    inline const juce::Colour red       { 0xffff4d6d };
    inline const juce::Colour amber     { 0xffffb547 };
    inline const juce::Colour orange    { 0xffff7b3d };
    inline const juce::Colour green     { 0xff45f0a6 };
}

// Acerca un valor animado a su objetivo; devuelve true si todavía se está moviendo.
inline bool approach (float& value, float target, float speed, float epsilon = 0.001f)
{
    if (std::abs (target - value) < epsilon)
    {
        const bool changed = ! juce::exactlyEqual (value, target);
        value = target;
        return changed;
    }

    value += (target - value) * speed;
    return true;
}

// Controla el refresco de las vistas pesadas (visualizador, medidores).
// Normal: cada refresco de pantalla. Modo PERFORMANCE: máximo ~30 fps.
// Devuelve cuántos "frames de 60 Hz" pasaron (para que las caídas de los medidores
// vayan a la misma velocidad sea cual sea el refresco), o 0 si todavía no toca.
class RefreshThrottle
{
public:
    float ready (bool performanceMode)
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const double elapsed = last > 0.0 ? now - last : 1000.0 / 60.0;

        if (performanceMode && elapsed < 1000.0 / 30.0 - 2.0)
            return 0.0f;

        last = now;
        return (float) juce::jlimit (0.25, 6.0, elapsed / (1000.0 / 60.0));
    }

private:
    double last = 0.0;
};

inline juce::Font font (float height, bool bold = false)
{
    return juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain);
}

//==============================================================================
class Knob : public juce::Slider
{
public:
    using Formatter = std::function<juce::String (double)>;

    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramId,
          juce::String title, juce::Colour accentColour, Formatter formatter)
        : name (std::move (title)), accent (accentColour), format (std::move (formatter)),
          attachment (state, paramId, *this)
    {
        setSliderStyle (RotaryHorizontalVerticalDrag);
        setTextBoxStyle (NoTextBox, false, 0, 0);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setPopupMenuEnabled (false);

        if (auto* p = state.getParameter (paramId))
            setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));

        shownPos = (float) valueToProportionOfLength (getValue());
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        auto nameArea  = b.removeFromTop (15.0f);
        auto valueArea = b.removeFromBottom (17.0f);

        const float size   = juce::jmin (b.getWidth(), b.getHeight()) - 8.0f;
        const auto  centre = b.getCentre();
        const float radius = size * 0.5f;
        const auto  rotary = getRotaryParameters();
        const float angle  = rotary.startAngleRadians + shownPos * (rotary.endAngleRadians - rotary.startAngleRadians);

        auto polar = [&] (float r, float a)
        {
            return centre + juce::Point<float> (r * std::sin (a), -r * std::cos (a));
        };

        // Pista de fondo
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                             rotary.startAngleRadians, rotary.endAngleRadians, true);
        g.setColour (juce::Colour (0xff222837));
        g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Arco de valor con brillo
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, rotary.startAngleRadians, angle, true);
        const juce::PathStrokeType::EndCapStyle cap = juce::PathStrokeType::rounded;
        g.setColour (accent.withAlpha (0.07f + 0.13f * hover));
        g.strokePath (arc, juce::PathStrokeType (11.0f + 4.0f * hover, juce::PathStrokeType::curved, cap));
        g.setColour (accent.withAlpha (0.22f + 0.15f * hover));
        g.strokePath (arc, juce::PathStrokeType (6.5f, juce::PathStrokeType::curved, cap));
        g.setColour (accent);
        g.strokePath (arc, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, cap));

        // Cuerpo
        const float inner = radius - 7.0f;
        auto body = juce::Rectangle<float> (inner * 2.0f, inner * 2.0f).withCentre (centre);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (body.translated (0.0f, 2.5f).expanded (1.0f));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b3243), centre.x, body.getY(),
                                                 juce::Colour (0xff141821), centre.x, body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (juce::Colours::white.withAlpha (0.07f + 0.08f * hover));
        g.drawEllipse (body.reduced (0.5f), 1.0f);

        // Indicador
        g.setColour (accent.withAlpha (0.3f * (0.5f + hover)));
        g.drawLine ({ polar (inner * 0.3f, angle), polar (inner * 0.82f, angle) }, 5.0f);
        g.setColour (juce::Colours::white.interpolatedWith (accent, 0.3f));
        g.drawLine ({ polar (inner * 0.3f, angle), polar (inner * 0.82f, angle) }, 2.2f);

        // Textos
        g.setFont (font (10.5f, true));
        g.setColour (colours::textDim.interpolatedWith (colours::text, hover));
        g.drawText (name, nameArea, juce::Justification::centred);

        g.setFont (font (11.5f));
        g.setColour (colours::text.interpolatedWith (accent, hover * 0.6f));
        g.drawText (format (getValue()), valueArea, juce::Justification::centred);
    }

private:
    void tick()
    {
        const float pos = (float) valueToProportionOfLength (getValue());
        const bool a = approach (hover, isMouseOverOrDragging() ? 1.0f : 0.0f, 0.2f);
        const bool b = approach (shownPos, pos, 0.3f, 0.0005f);
        if (a || b)
            repaint();
    }

    juce::String name;
    juce::Colour accent;
    Formatter format;
    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    float hover = 0.0f, shownPos = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Interruptor deslizante de encendido.
class PowerSwitch : public juce::ToggleButton
{
public:
    explicit PowerSwitch (juce::Colour accentColour) : accent (accentColour)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool, bool) override
    {
        auto b = getLocalBounds().toFloat().reduced (2.0f);
        const float h = b.getHeight();

        g.setColour (juce::Colour (0xff262c3b).interpolatedWith (accent.withMultipliedBrightness (0.8f), pos));
        g.fillRoundedRectangle (b, h * 0.5f);

        if (pos > 0.0f)
        {
            g.setColour (accent.withAlpha (0.35f * pos));
            g.drawRoundedRectangle (b.expanded (1.5f), h * 0.5f + 1.5f, 1.5f);
        }

        const float d = h - 4.0f;
        auto thumb = juce::Rectangle<float> (d, d).withPosition (b.getX() + 2.0f + pos * (b.getWidth() - d - 4.0f),
                                                                 b.getY() + 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillEllipse (thumb.translated (0.0f, 1.0f));
        g.setColour (juce::Colours::white.withAlpha (0.75f + 0.25f * pos));
        g.fillEllipse (thumb);
    }

private:
    void tick()
    {
        if (approach (pos, getToggleState() ? 1.0f : 0.0f, 0.22f))
            repaint();
    }

    juce::Colour accent;
    float pos = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Botón tipo "píldora" con texto y LED.
class PillButton : public juce::ToggleButton
{
public:
    PillButton (const juce::String& text, juce::Colour accentColour) : accent (accentColour)
    {
        setButtonText (text);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paintButton (juce::Graphics& g, bool, bool) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const float r = b.getHeight() * 0.5f;

        g.setColour (juce::Colour (0xff171b26));
        g.fillRoundedRectangle (b, r);
        g.setColour (accent.withAlpha (0.16f * pos + 0.05f * hover));
        g.fillRoundedRectangle (b, r);
        g.setColour (colours::edge.interpolatedWith (accent, 0.25f * hover + 0.6f * pos));
        g.drawRoundedRectangle (b, r, 1.0f);

        auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ b.getX() + r + 2.0f, b.getCentreY() });
        if (pos > 0.0f)
        {
            g.setColour (accent.withAlpha (0.3f * pos));
            g.fillEllipse (led.expanded (3.0f));
        }
        g.setColour (juce::Colour (0xff394052).interpolatedWith (accent, pos));
        g.fillEllipse (led);

        g.setFont (font (10.5f, true));
        g.setColour (colours::textDim.interpolatedWith (colours::text, juce::jmax (pos, hover * 0.6f)));
        g.drawText (getButtonText(), b.withTrimmedLeft (r + 8.0f).withTrimmedRight (r * 0.5f),
                    juce::Justification::centred);
    }

private:
    void tick()
    {
        const bool a = approach (pos, getToggleState() ? 1.0f : 0.0f, 0.22f);
        const bool b = approach (hover, isMouseOver() ? 1.0f : 0.0f, 0.2f);
        if (a || b)
            repaint();
    }

    juce::Colour accent;
    float pos = 0.0f, hover = 0.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Selector segmentado para un parámetro de tipo "choice", con resaltado deslizante.
class SegmentedControl : public juce::Component
{
public:
    SegmentedControl (juce::RangedAudioParameter& param, juce::StringArray optionNames, juce::Colour accentColour)
        : options (std::move (optionNames)), accent (accentColour),
          attachment (param, [this] (float v) { selected = juce::roundToInt (v); })
    {
        attachment.sendInitialUpdate();
        shown = (float) selected;
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int index = juce::jlimit (0, options.size() - 1, (int) ((float) e.x / segmentWidth()));
        attachment.setValueAsCompleteGesture ((float) index);
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (0xff0e1118));
        g.fillRoundedRectangle (b, 6.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b, 6.0f, 1.0f);

        const float w = segmentWidth();
        auto highlight = juce::Rectangle<float> (b.getX() + shown * w, b.getY(), w, b.getHeight()).reduced (2.0f);
        g.setColour (accent.withAlpha (0.2f));
        g.fillRoundedRectangle (highlight, 5.0f);
        g.setColour (accent.withAlpha (0.8f));
        g.drawRoundedRectangle (highlight, 5.0f, 1.0f);

        g.setFont (font (10.5f, true));
        for (int i = 0; i < options.size(); ++i)
        {
            const float closeness = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (shown - (float) i));
            g.setColour (colours::textDim.interpolatedWith (colours::text, closeness));
            g.drawText (options[i].toUpperCase(), juce::Rectangle<float> (b.getX() + (float) i * w, b.getY(), w, b.getHeight()),
                        juce::Justification::centred);
        }
    }

private:
    float segmentWidth() const { return (float) getWidth() / (float) juce::jmax (1, options.size()); }

    void tick()
    {
        if (approach (shown, (float) selected, 0.25f))
            repaint();
    }

    juce::StringArray options;
    juce::Colour accent;
    int selected = 0;
    float shown = 0.0f;
    juce::ParameterAttachment attachment;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Panel de módulo con título y atenuado animado cuando el módulo está apagado.
class ModulePanel : public juce::Component
{
public:
    static constexpr float headerHeight = 36.0f;

    ModulePanel (juce::String panelTitle, juce::Colour accentColour, juce::Button* power)
        : title (std::move (panelTitle)), accent (accentColour), powerButton (power)
    {
        setInterceptsMouseClicks (false, true);
        onAmount = isOn() ? 1.0f : 0.0f;
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setGradientFill (juce::ColourGradient (colours::panelHi, 0.0f, b.getY(), colours::panel, 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b, 10.0f, 1.0f);

        // Barra de acento con brillo
        auto bar = juce::Rectangle<float> (14.0f, headerHeight - 4.0f, 28.0f, 2.0f);
        g.setColour (accent.withAlpha (0.15f * onAmount));
        g.fillRoundedRectangle (bar.expanded (3.0f, 2.0f), 3.0f);
        g.setColour (accent.withAlpha (0.25f + 0.75f * onAmount));
        g.fillRoundedRectangle (bar, 1.0f);

        g.setFont (font (12.0f, true));
        g.setColour (colours::textDim.interpolatedWith (colours::text, onAmount));
        g.drawText (title, juce::Rectangle<float> (14.0f, 0.0f, b.getWidth() - 80.0f, headerHeight - 4.0f),
                    juce::Justification::centredLeft);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (onAmount < 0.999f)
        {
            g.setColour (colours::panel.withAlpha (0.62f * (1.0f - onAmount)));
            g.fillRoundedRectangle (getLocalBounds().toFloat().withTrimmedTop (headerHeight).reduced (1.0f), 10.0f);
        }
    }

private:
    bool isOn() const { return powerButton == nullptr || powerButton->getToggleState(); }

    void tick()
    {
        if (approach (onAmount, isOn() ? 1.0f : 0.0f, 0.15f))
            repaint();
    }

    juce::String title;
    juce::Colour accent;
    juce::Button* powerButton;
    float onAmount = 1.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Curva de transferencia del compresor con el nivel actual animado.
class TransferCurve : public juce::Component
{
public:
    explicit TransferCurve (WareLimiterProcessor& p) : processor (p)
    {
        setInterceptsMouseClicks (false, false);
        setOpaque (true);
        threshold = p.apvts.getRawParameterValue ("threshold");
        ratio     = p.apvts.getRawParameterValue ("ratio");
        knee      = p.apvts.getRawParameterValue ("knee");
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::panelHi.interpolatedWith (colours::panel, 0.4f));
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (colours::bg0.withAlpha (0.8f));
        g.fillRoundedRectangle (b, 8.0f);
        g.setColour (colours::edge);
        g.drawRoundedRectangle (b, 8.0f, 1.0f);

        auto plot = b.reduced (8.0f);
        auto toX = [&] (float db) { return juce::jmap (db, minDb, 0.0f, plot.getX(), plot.getRight()); };
        auto toY = [&] (float db) { return juce::jmap (juce::jmax (db, minDb), minDb, 0.0f, plot.getBottom(), plot.getY()); };

        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (float db = -12.0f; db > minDb; db -= 12.0f)
        {
            g.drawVerticalLine ((int) toX (db), plot.getY(), plot.getBottom());
            g.drawHorizontalLine ((int) toY (db), plot.getX(), plot.getRight());
        }
        g.setColour (juce::Colours::white.withAlpha (0.1f));
        g.drawLine ({ plot.getBottomLeft(), plot.getTopRight() }, 1.0f);

        const float thr = threshold->load(), rat = ratio->load(), kn = knee->load();
        auto outFor = [&] (float in) { return in - WareLimiterProcessor::compGainReductionDb (in, thr, rat, kn); };

        juce::Path curve;
        curve.startNewSubPath (toX (minDb), toY (outFor (minDb)));
        for (float in = minDb + 0.5f; in <= 0.0f; in += 0.5f)
            curve.lineTo (toX (in), toY (outFor (in)));

        g.setColour (colours::amber.withAlpha (0.18f));
        g.strokePath (curve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colours::amber);
        g.strokePath (curve, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (levelDb > minDb + 0.5f)
        {
            const juce::Point<float> dot (toX (juce::jmin (levelDb, 0.0f)), toY (outFor (juce::jmin (levelDb, 0.0f))));
            g.setColour (colours::amber.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (dot));
            g.setColour (juce::Colours::white);
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (dot));
        }

        g.setFont (font (10.0f, true));
        g.setColour (colours::textDim);
        g.drawText (juce::String (rat, 1) + ":1", plot.removeFromBottom (12.0f), juce::Justification::bottomRight);
    }

private:
    static constexpr float minDb = -48.0f;

    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const float det = juce::Decibels::gainToDecibels (processor.compDetector.exchange (0.0f), -100.0f);
        levelDb = det > levelDb ? det : levelDb - 0.6f * frames;
        repaint();
    }

    RefreshThrottle throttle;

    WareLimiterProcessor& processor;
    std::atomic<float>* threshold = nullptr;
    std::atomic<float>* ratio = nullptr;
    std::atomic<float>* knee = nullptr;
    float levelDb = -100.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Visualizador con historia desplazable (entrada, salida y reducción de ganancia).
class Visualizer : public juce::Component
{
public:
    explicit Visualizer (WareLimiterProcessor& p) : processor (p)
    {
        setInterceptsMouseClicks (false, false);
        setOpaque (true);
        history.resize (1024);
        incoming.resize (8192);
        ceiling   = p.apvts.getRawParameterValue ("ceiling");
        threshold = p.apvts.getRawParameterValue ("threshold");
        compOn    = p.apvts.getRawParameterValue ("compOn");
    }

    void paint (juce::Graphics& g) override
    {
        using namespace colours;
        auto b = getLocalBounds().toFloat();

        g.fillAll (juce::Colour (0xff0e1118));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e1119), 0.0f, b.getY(),
                                                 juce::Colour (0xff07090d), 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);

        auto plot = b.reduced (12.0f).withTrimmedLeft (24.0f);
        const float pxPerDb = plot.getHeight() / -minDb;
        auto yFor = [&] (float db) { return juce::jmap (juce::jlimit (minDb, 0.0f, db), minDb, 0.0f, plot.getBottom(), plot.getY()); };
        auto toDb = [] (float gain) { return juce::Decibels::gainToDecibels (gain, -100.0f); };
        // Señal por debajo de la escala o sin reducción: se dibuja fuera del área (queda recortada).
        auto ySignal = [&] (float gain) { const float db = toDb (gain); return db <= minDb ? plot.getBottom() + 3.0f : yFor (db); };
        auto yGr = [&] (float gr) { return gr < 0.01f ? plot.getY() - 3.0f : plot.getY() + juce::jmin (gr, -minDb) * pxPerDb; };

        // Rejilla
        g.setFont (font (9.5f));
        for (int db = 0; db >= (int) minDb; db -= 6)
        {
            const float y = yFor ((float) db);
            g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.12f : 0.045f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
            g.setColour (textDim.withAlpha (0.7f));
            g.drawText (juce::String (db), juce::Rectangle<float> (b.getX() + 2.0f, y - 7.0f, 28.0f, 14.0f),
                        juce::Justification::centredRight);
        }

        // Trazos. En modo PERFORMANCE se agrupan frames (un punto cada ~2 px) conservando los picos.
        const int total = (int) history.size();
        const int group = processor.performanceMode.load()
                              ? juce::jmax (1, (int) std::ceil ((float) total / (plot.getWidth() * 0.5f)))
                              : 1;
        const int n = total / group;
        const float dx = plot.getWidth() / (float) (n - 1);
        juce::Path inFill, outFill, outLine, limFill, limLine, compLine;
        inFill.startNewSubPath (plot.getBottomLeft());
        outFill.startNewSubPath (plot.getBottomLeft());
        limFill.startNewSubPath (plot.getTopLeft());

        for (int i = 0; i < n; ++i)
        {
            MeterFrame f;
            for (int j = 0; j < group; ++j)
            {
                const auto& h = history[(size_t) ((writePos + i * group + j) % total)];
                f.in = juce::jmax (f.in, h.in);
                f.out = juce::jmax (f.out, h.out);
                f.compGr = juce::jmax (f.compGr, h.compGr);
                f.limGr = juce::jmax (f.limGr, h.limGr);
            }

            const float x  = plot.getX() + (float) i * dx;
            const float yo = ySignal (f.out);
            const float yl = yGr (f.limGr);
            const float yc = yGr (f.compGr);

            inFill.lineTo (x, ySignal (f.in));
            outFill.lineTo (x, yo);
            limFill.lineTo (x, yl);

            if (i == 0)
            {
                outLine.startNewSubPath (x, yo);
                limLine.startNewSubPath (x, yl);
                compLine.startNewSubPath (x, yc);
            }
            else
            {
                outLine.lineTo (x, yo);
                limLine.lineTo (x, yl);
                compLine.lineTo (x, yc);
            }
        }

        inFill.lineTo (plot.getBottomRight());
        inFill.closeSubPath();
        outFill.lineTo (plot.getBottomRight());
        outFill.closeSubPath();
        limFill.lineTo (plot.getTopRight());
        limFill.closeSubPath();

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());

        g.setGradientFill (juce::ColourGradient (inputBlue.withAlpha (0.95f), 0.0f, plot.getY(),
                                                 inputBlue.withAlpha (0.3f), 0.0f, plot.getBottom(), false));
        g.fillPath (inFill);

        g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.55f), 0.0f, plot.getY(),
                                                 cyan.withAlpha (0.04f), 0.0f, plot.getBottom(), false));
        g.fillPath (outFill);
        g.setColour (cyan.withAlpha (0.9f));
        g.strokePath (outLine, juce::PathStrokeType (1.2f));

        g.setGradientFill (juce::ColourGradient (red.withAlpha (0.5f), 0.0f, plot.getY(),
                                                 red.withAlpha (0.08f), 0.0f, plot.getY() + 12.0f * pxPerDb, false));
        g.fillPath (limFill);
        g.setColour (red.withAlpha (0.25f));
        g.strokePath (limLine, juce::PathStrokeType (4.0f));
        g.setColour (red);
        g.strokePath (limLine, juce::PathStrokeType (1.5f));

        const bool showComp = compOn->load() > 0.5f;
        if (showComp)
        {
            g.setColour (amber.withAlpha (0.2f));
            g.strokePath (compLine, juce::PathStrokeType (4.0f));
            g.setColour (amber);
            g.strokePath (compLine, juce::PathStrokeType (1.5f));
        }

        g.restoreState();

        // Líneas de referencia
        const float dash[] = { 5.0f, 4.0f };
        auto refLine = [&] (float db, juce::Colour c, const juce::String& label)
        {
            const float y = yFor (db);
            g.setColour (c.withAlpha (0.75f));
            g.drawDashedLine ({ plot.getX(), y, plot.getRight(), y }, dash, 2, 1.0f);
            g.setFont (font (9.5f, true));
            g.drawText (label, juce::Rectangle<float> (plot.getRight() - 150.0f, y - 14.0f, 146.0f, 12.0f),
                        juce::Justification::centredRight);
        };

        refLine (ceiling->load(), juce::Colours::white, "CEILING " + juce::String (ceiling->load(), 1) + " dB");
        if (showComp)
            refLine (threshold->load(), amber, "THRESHOLD " + juce::String (threshold->load(), 1) + " dB");

        // Desvanecido en el borde izquierdo
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0b0e15), plot.getX(), 0.0f,
                                                 juce::Colour (0x000b0e15), plot.getX() + 70.0f, 0.0f, false));
        g.fillRect (plot.withWidth (70.0f));

        // Leyenda
        auto legend = juce::Rectangle<float> (plot.getX() + 8.0f, plot.getBottom() - 20.0f, 360.0f, 14.0f);
        auto legendItem = [&] (juce::Colour c, const juce::String& itemName)
        {
            g.setColour (c);
            g.fillRoundedRectangle (legend.removeFromLeft (10.0f).withSizeKeepingCentre (10.0f, 4.0f), 2.0f);
            legend.removeFromLeft (5.0f);
            g.setColour (textDim);
            g.setFont (font (9.5f, true));
            g.drawText (itemName, legend.removeFromLeft (70.0f), juce::Justification::centredLeft);
        };
        legendItem (inputBlue.brighter (0.4f), "INPUT");
        legendItem (cyan, "OUTPUT");
        legendItem (red, "LIMITER GR");
        if (showComp)
            legendItem (amber, "COMP GR");

        // Lectura grande de reducción de ganancia
        g.setColour (red.withAlpha (0.12f + 0.25f * juce::jmin (1.0f, grReadout / 6.0f)));
        auto readout = juce::Rectangle<float> (plot.getRight() - 118.0f, plot.getY() + 22.0f, 112.0f, 40.0f);
        g.fillRoundedRectangle (readout, 8.0f);
        g.setColour (text);
        g.setFont (font (20.0f, true));
        g.drawText ((grReadout > 0.05f ? "-" : "") + juce::String (grReadout, 1), readout.withTrimmedBottom (12.0f),
                    juce::Justification::centred);
        g.setFont (font (8.5f, true));
        g.setColour (text.withAlpha (0.6f));
        g.drawText ("GAIN REDUCTION dB", readout.removeFromBottom (14.0f), juce::Justification::centred);

        g.setColour (edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);
    }

private:
    static constexpr float minDb = -36.0f;

    void tick()
    {
        const int got = processor.popFrames (incoming.data(), (int) incoming.size());
        float latestGr = 0.0f;

        for (int i = 0; i < got; ++i)
        {
            history[(size_t) writePos] = incoming[(size_t) i];
            writePos = (writePos + 1) % (int) history.size();
            latestGr = juce::jmax (latestGr, incoming[(size_t) i].limGr + incoming[(size_t) i].compGr);
        }

        if (got > 0)
            pendingGr = juce::jmax (pendingGr, latestGr);

        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const float keep = std::pow (0.92f, frames);
        grReadout = pendingGr > grReadout ? pendingGr : grReadout * keep + pendingGr * (1.0f - keep);
        pendingGr = 0.0f;
        repaint();
    }

    RefreshThrottle throttle;
    float pendingGr = 0.0f;

    WareLimiterProcessor& processor;
    std::vector<MeterFrame> history, incoming;
    int writePos = 0;
    float grReadout = 0.0f;
    std::atomic<float>* ceiling = nullptr;
    std::atomic<float>* threshold = nullptr;
    std::atomic<float>* compOn = nullptr;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Medidores de entrada/salida con indicador de pico, reducción de ganancia y LUFS.
class MeterPanel : public juce::Component
{
public:
    explicit MeterPanel (WareLimiterProcessor& p) : processor (p) { setOpaque (true); }

    void mouseDown (const juce::MouseEvent&) override
    {
        for (auto& m : meters)
            m.hold = -100.0f;
        grHold = 0.0f;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace colours;
        auto b = getLocalBounds().toFloat();
        g.fillAll (juce::Colour (0xff0e1118));
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e1119), 0.0f, b.getY(),
                                                 juce::Colour (0xff07090d), 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

        auto area = b.reduced (12.0f);
        auto lufsArea = area.removeFromBottom (84.0f);
        auto labels   = area.removeFromTop (16.0f);
        auto numbers  = area.removeFromBottom (18.0f);
        area.removeFromBottom (4.0f);

        const float barW = 13.0f, pairGap = 3.0f, pairW = barW * 2.0f + pairGap, grW = 16.0f;
        const float scaleW = 24.0f;
        const float spacing = (area.getWidth() - pairW * 2.0f - grW - scaleW) / 2.0f;

        const float inX    = area.getX();
        const float scaleX = inX + pairW;
        const float outX   = scaleX + scaleW;
        const float grX    = outX + pairW + spacing * 2.0f;

        auto levelY = [&] (float db) { return juce::jmap (juce::jlimit (-48.0f, 0.0f, db), -48.0f, 0.0f, area.getBottom(), area.getY()); };

        // Escala
        g.setFont (font (8.5f));
        for (int db : { 0, -6, -12, -18, -24, -36, -48 })
        {
            g.setColour (textDim.withAlpha (0.65f));
            g.drawText (juce::String (db), juce::Rectangle<float> (scaleX, levelY ((float) db) - 6.0f, scaleW, 12.0f),
                        juce::Justification::centred);
        }

        auto drawBar = [&] (float x, const Meter& m, juce::Colour top, juce::Colour bottom)
        {
            auto bar = juce::Rectangle<float> (x, area.getY(), barW, area.getHeight());
            g.setColour (juce::Colour (0xff0b0d13));
            g.fillRoundedRectangle (bar, 2.5f);

            const float y = levelY (m.shown);
            if (y < bar.getBottom())
            {
                juce::ColourGradient grad (top, 0.0f, bar.getY(), bottom, 0.0f, bar.getBottom(), false);
                grad.addColour (0.08, top.interpolatedWith (red, 0.0f));
                g.setGradientFill (grad);
                g.fillRoundedRectangle (bar.withTop (y), 2.5f);
            }

            if (m.hold > -48.0f)
            {
                g.setColour (m.hold > -0.1f ? red : juce::Colours::white.withAlpha (0.85f));
                g.fillRect (bar.withY (levelY (m.hold) - 1.0f).withHeight (2.0f));
            }
        };

        drawBar (inX,                  meters[0], inputBlue.brighter (0.8f), inputBlue.withAlpha (0.6f));
        drawBar (inX + barW + pairGap, meters[1], inputBlue.brighter (0.8f), inputBlue.withAlpha (0.6f));
        drawBar (outX,                  meters[2], cyan, cyan.withAlpha (0.25f));
        drawBar (outX + barW + pairGap, meters[3], cyan, cyan.withAlpha (0.25f));

        // Reducción de ganancia (crece hacia abajo, 0..24 dB)
        auto grBar = juce::Rectangle<float> (grX, area.getY(), grW, area.getHeight());
        g.setColour (juce::Colour (0xff0b0d13));
        g.fillRoundedRectangle (grBar, 2.5f);
        const float grH = juce::jlimit (0.0f, 1.0f, grShown / 24.0f) * grBar.getHeight();
        g.setGradientFill (juce::ColourGradient (red, 0.0f, grBar.getY(), red.withAlpha (0.4f), 0.0f, grBar.getBottom(), false));
        g.fillRoundedRectangle (grBar.withHeight (grH), 2.5f);
        if (grHold > 0.05f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.fillRect (grBar.withY (grBar.getY() + juce::jmin (1.0f, grHold / 24.0f) * grBar.getHeight() - 1.0f).withHeight (2.0f));
        }

        // Etiquetas y números
        auto label = [&] (const juce::String& str, float x, float w, juce::Rectangle<float> row, juce::Colour c, float size)
        {
            g.setColour (c);
            g.setFont (font (size, true));
            g.drawText (str, juce::Rectangle<float> (x - 6.0f, row.getY(), w + 12.0f, row.getHeight()), juce::Justification::centred);
        };
        auto holdText = [] (float db) { return db <= -99.0f ? juce::String ("-inf") : juce::String (db, 1); };

        label ("IN",  inX,  pairW, labels, textDim, 10.0f);
        label ("OUT", outX, pairW, labels, textDim, 10.0f);
        label ("GR",  grX,  grW,   labels, textDim, 10.0f);
        label (holdText (juce::jmax (meters[0].hold, meters[1].hold)), inX, pairW, numbers, text, 10.0f);
        label (holdText (juce::jmax (meters[2].hold, meters[3].hold)), outX, pairW, numbers,
               juce::jmax (meters[2].hold, meters[3].hold) > -0.1f ? red : text, 10.0f);
        label (juce::String (grHold, 1), grX, grW, numbers, red.brighter (0.3f), 10.0f);

        // LUFS
        g.setColour (edge);
        g.drawHorizontalLine (juce::roundToInt (lufsArea.getY() + 2.0f), lufsArea.getX(), lufsArea.getRight());
        lufsArea.removeFromTop (10.0f);

        auto lufsText = [] (float v) { return v <= -70.0f ? juce::String ("--.-") : juce::String (v, 1); };

        g.setFont (font (9.0f, true));
        g.setColour (textDim);
        g.drawText ("SHORT-TERM", lufsArea.removeFromTop (12.0f), juce::Justification::centredLeft);

        auto big = lufsArea.removeFromTop (34.0f);
        g.setColour (green);
        g.setFont (font (28.0f, true));
        g.drawText (lufsText (lufsS), big, juce::Justification::centredLeft);
        g.setColour (green.withAlpha (0.6f));
        g.setFont (font (11.0f, true));
        g.drawText ("LUFS", big, juce::Justification::bottomRight);

        auto row = lufsArea.removeFromTop (16.0f);
        g.setFont (font (9.0f, true));
        g.setColour (textDim);
        g.drawText ("MOMENTARY", row, juce::Justification::centredLeft);
        g.setColour (text);
        g.setFont (font (11.0f, true));
        g.drawText (lufsText (lufsM) + " LUFS", row, juce::Justification::centredRight);
    }

private:
    struct Meter
    {
        float shown = -100.0f, hold = -100.0f, holdFrames = 0.0f;

        void update (float db, float frames)
        {
            shown = db > shown ? db : juce::jmax (-100.0f, shown - 0.6f * frames);   // ~36 dB/s de caída
            if (db >= hold) { hold = db; holdFrames = 90.0f; }
            else if ((holdFrames -= frames) < 0.0f) hold = juce::jmax (-100.0f, hold - 0.4f * frames);
        }
    };

    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        auto read = [] (std::atomic<float>& a) { return juce::Decibels::gainToDecibels (a.exchange (0.0f), -100.0f); };

        meters[0].update (read (processor.inPeak[0]), frames);
        meters[1].update (read (processor.inPeak[1]), frames);
        meters[2].update (read (processor.outPeak[0]), frames);
        meters[3].update (read (processor.outPeak[1]), frames);

        const float gr = processor.compGrDb.exchange (0.0f) + processor.limGrDb.exchange (0.0f);
        grShown = gr > grShown ? gr : juce::jmax (0.0f, grShown - 0.5f * frames);
        if (gr >= grHold) { grHold = gr; grHoldFrames = 90.0f; }
        else if ((grHoldFrames -= frames) < 0.0f) grHold = juce::jmax (0.0f, grHold - 0.3f * frames);

        const float lufsSpeed = 1.0f - std::pow (0.8f, frames);
        approach (lufsM, processor.lufsMomentary.load(), lufsSpeed);
        approach (lufsS, processor.lufsShortTerm.load(), lufsSpeed);
        repaint();
    }

    RefreshThrottle throttle;

    WareLimiterProcessor& processor;
    std::array<Meter, 4> meters;
    float grShown = 0.0f, grHold = 0.0f, grHoldFrames = 0.0f;
    float lufsM = -100.0f, lufsS = -100.0f;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
class WareLookAndFeel : public juce::LookAndFeel_V4
{
public:
    WareLookAndFeel()
    {
        setColour (juce::ComboBox::textColourId, colours::text);
        setColour (juce::ComboBox::backgroundColourId, colours::panel);
        setColour (juce::ComboBox::outlineColourId, colours::edge);
        setColour (juce::ComboBox::arrowColourId, colours::cyan);
        setColour (juce::PopupMenu::backgroundColourId, colours::panelHi);
        setColour (juce::PopupMenu::textColourId, colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::cyan.withAlpha (0.2f));
        setColour (juce::PopupMenu::highlightedTextColourId, colours::text);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto b = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
        g.setColour (juce::Colour (0xff10131b));
        g.fillRoundedRectangle (b, 7.0f);
        g.setColour (box.isMouseOver (true) ? colours::cyan.withAlpha (0.6f) : colours::edge);
        g.drawRoundedRectangle (b, 7.0f, 1.0f);

        juce::Path arrow;
        const float cx = b.getRight() - 16.0f, cy = b.getCentreY();
        arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
        arrow.lineTo (cx, cy + 2.5f);
        arrow.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (colours::cyan);
        g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (12.5f, true); }
    juce::Font getPopupMenuFont() override { return font (13.0f); }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (8, 1, box.getWidth() - 34, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }
};
}
