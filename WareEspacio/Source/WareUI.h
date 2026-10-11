#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Componentes visuales compartidos de la línea Ware. Todos se animan con VBlankAttachment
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
