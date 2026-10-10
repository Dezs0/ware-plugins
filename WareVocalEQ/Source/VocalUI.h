#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

namespace wv
{
using namespace wl;

inline juce::String freqText (double f)
{
    return f >= 1000.0 ? juce::String (f / 1000.0, f >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
}

inline juce::String gainText (double g)
{
    return std::abs (g) < 0.05 ? juce::String ("0.0 dB") : (g > 0 ? "+" : "") + juce::String (g, 1) + " dB";
}

inline juce::Colour sourceColour (int s)
{
    static const juce::Colour user[] = { juce::Colour (0xff38d6ff), juce::Colour (0xff8a7dff), juce::Colour (0xff45f0a6), juce::Colour (0xffff6bb5),
                                         juce::Colour (0xffffd84a), juce::Colour (0xff5b8cff), juce::Colour (0xff2ee6d6), juce::Colour (0xffff8f6b) };
    if (s == sources::lowCut || s == sources::highCut) return juce::Colour (0xffc9d2e3);
    if (s == sources::mud)   return colours::amber;
    if (s == sources::harsh) return colours::orange;
    if (sources::isAuto (s)) return colours::red;
    return user[(s - sources::firstUser) % 8];
}

inline void setParamValue (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

inline void setParamGesture (juce::AudioProcessorValueTreeState& apvts, const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

//==============================================================================
// Gráfico del EQ: analizador antes/después, curvas y puntos arrastrables.
class EqGraph : public juce::Component
{
public:
    std::function<void (int)> onSelect;

    explicit EqGraph (WareVocalEQProcessor& p) : processor (p)
    {
        setOpaque (true);
        clean = p.apvts.getRawParameterValue ("clean");
    }

    void setAdvanced (bool shouldBeAdvanced) { advanced = shouldBeAdvanced; repaint(); }

    void setSelected (int s)
    {
        selected = s;
        repaint();
    }

    int getSelected() const { return selected; }

    //==============================================================================
    void paint (juce::Graphics& g) override
    {
        using namespace colours;
        auto b = getLocalBounds().toFloat();
        g.fillAll (bg1);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e1119), 0.0f, b.getY(), juce::Colour (0xff07090d), 0.0f, b.getBottom(), false));
        g.fillRoundedRectangle (b, 10.0f);

        plot = b.reduced (12.0f).withTrimmedLeft (26.0f).withTrimmedBottom (16.0f);
        const auto bands = processor.readBands();
        const double sr = processor.getSampleRateForDisplay();

        // Rejilla de frecuencia
        g.setFont (font (9.5f));
        for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
        {
            const float x = xFor (f);
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
            g.setColour (textDim.withAlpha (0.8f));
            g.drawText (f >= 1000.0 ? juce::String ((int) (f / 1000.0)) + "k" : juce::String ((int) f),
                        juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 2.0f, 40.0f, 12.0f), juce::Justification::centred);
        }
        for (int db = -24; db <= 24; db += 6)
        {
            const float y = yFor ((float) db);
            g.setColour (juce::Colours::white.withAlpha (db == 0 ? 0.13f : 0.04f));
            g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
            g.setColour (textDim.withAlpha (0.7f));
            g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (b.getX() + 2.0f, y - 7.0f, 30.0f, 14.0f),
                        juce::Justification::centredRight);
        }

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        paintAnalyser (g);

        // Curvas
        const int points = processor.performanceMode.load() ? 160 : 400;
        std::vector<float> totalMid ((size_t) points, 0.0f), totalSide ((size_t) points, 0.0f);
        bool sideDiffers = false;

        for (int s = 0; s < sources::count; ++s)
        {
            const auto& band = bands[(size_t) s];
            if (! band.on)
                continue;

            const float gain = effectiveGain (s, band);
            juce::Path area;
            area.startNewSubPath (plot.getX(), yFor (0.0f));
            for (int i = 0; i < points; ++i)
            {
                const double f = freqAt (i, points);
                const float db = eq::responseDb (band, sr, gain, f);
                if (band.onMid())  totalMid[(size_t) i] += db;
                if (band.onSide()) totalSide[(size_t) i] += db;
                area.lineTo (xFor (f), yFor (db));
            }
            sideDiffers = sideDiffers || band.place != eq::Placement::stereo;
            area.lineTo (plot.getRight(), yFor (0.0f));
            area.closeSubPath();

            const bool isSel = s == selected;
            if (advanced || isSel)
            {
                g.setColour (sourceColour (s).withAlpha (isSel ? 0.22f : 0.07f));
                g.fillPath (area);
            }
        }

        auto curvePath = [&] (const std::vector<float>& total)
        {
            juce::Path path;
            for (int i = 0; i < points; ++i)
            {
                const juce::Point<float> pt (xFor (freqAt (i, points)), yFor (total[(size_t) i]));
                if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
            }
            return path;
        };

        const auto mainCurve = curvePath (totalMid);
        g.setColour (juce::Colours::white.withAlpha (0.15f));
        g.strokePath (mainCurve, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (juce::Colours::white.withAlpha (0.95f));
        g.strokePath (mainCurve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (sideDiffers)
        {
            juce::Path dashed;
            const float dash[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.6f).createDashedStroke (dashed, curvePath (totalSide), dash, 2);
            g.setColour (violet.withAlpha (0.9f));
            g.fillPath (dashed);
        }
        g.restoreState();

        // Puntos
        for (int s = sources::count - 1; s >= 0; --s)
            if (isNodeVisible (s, bands[(size_t) s]))
                paintNode (g, s, bands[(size_t) s]);

        // Etiqueta de la banda activa
        const int labelSource = dragging >= 0 ? dragging : hovered >= 0 ? hovered : selected;
        if (labelSource >= 0 && isNodeVisible (labelSource, bands[(size_t) labelSource]))
        {
            const auto& band = bands[(size_t) labelSource];
            const auto pos = nodePosition (labelSource, band);
            juce::String text = WareVocalEQProcessor::sourceName (labelSource) + "   " + freqText (band.freq);
            if (band.hasGain()) text << "   " << gainText (effectiveGain (labelSource, band));
            if (! band.isCut() || band.slope == 12) text << "   Q " << juce::String (band.q, 2);
            else text << "   " << band.slope << " dB/oct";

            auto tag = juce::Rectangle<float> (0, 0, 70.0f + 6.5f * (float) text.length(), 22.0f)
                           .withCentre ({ pos.x, pos.y - 24.0f }).constrainedWithin (plot);
            g.setColour (juce::Colour (0xee10131b));
            g.fillRoundedRectangle (tag, 6.0f);
            g.setColour (sourceColour (labelSource));
            g.drawRoundedRectangle (tag, 6.0f, 1.0f);
            g.setFont (font (10.5f, true));
            g.drawText (text, tag, juce::Justification::centred);
        }

        if (advanced && selected < 0 && hovered < 0)
        {
            g.setColour (textDim.withAlpha (0.6f));
            g.setFont (font (10.5f));
            g.drawText ("Doble clic para crear una banda  |  Arrastra los puntos  |  Rueda = Q  |  Clic derecho = opciones",
                        plot.removeFromTop (20.0f), juce::Justification::centredRight);
        }

        g.setColour (edge);
        g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);
    }

    //==============================================================================
    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = nodeAt (e.position);
        if (h != hovered)
        {
            hovered = h;
            setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hovered = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int s = nodeAt (e.position);
        if (s >= 0 && onSelect)
            onSelect (s);

        if (e.mods.isPopupMenu())
        {
            if (s >= 0)
                showMenu (s);
            return;
        }

        if (s >= 0 && isDraggable (s))
        {
            dragging = s;
            for (const auto& id : { WareVocalEQProcessor::freqId (s), WareVocalEQProcessor::gainId (s) })
                if (auto* p = processor.apvts.getParameter (id))
                    p->beginChangeGesture();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0)
            return;

        const auto band = processor.readBands()[(size_t) dragging];
        setParamValue (processor.apvts, WareVocalEQProcessor::freqId (dragging), (float) freqForX (e.position.x));

        if (band.hasGain() && WareVocalEQProcessor::gainId (dragging).isNotEmpty())
        {
            float gain = gainForY (e.position.y);
            if (sources::isAuto (dragging))
                gain = juce::jlimit (-18.0f, 0.0f, gain / juce::jmax (0.01f, clean->load() * 0.01f));
            setParamValue (processor.apvts, WareVocalEQProcessor::gainId (dragging), gain);
        }
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging >= 0)
            for (const auto& id : { WareVocalEQProcessor::freqId (dragging), WareVocalEQProcessor::gainId (dragging) })
                if (auto* p = processor.apvts.getParameter (id))
                    p->endChangeGesture();
        dragging = -1;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (! advanced)
            return;

        const int s = nodeAt (e.position);
        auto& apvts = processor.apvts;

        if (s < 0)
        {
            // Crear una banda nueva en la primera ranura libre
            const auto bands = processor.readBands();
            for (int i = sources::firstUser; i < sources::count; ++i)
            {
                if (bands[(size_t) i].on)
                    continue;
                const juce::String b = "b" + juce::String (i - sources::firstUser);
                setParamGesture (apvts, b + "Type", 0.0f);
                setParamGesture (apvts, b + "Freq", (float) freqForX (e.position.x));
                setParamGesture (apvts, b + "Gain", gainForY (e.position.y));
                setParamGesture (apvts, b + "Q", 1.0f);
                setParamGesture (apvts, b + "Place", 0.0f);
                setParamGesture (apvts, b + "Dyn", 0.0f);
                setParamGesture (apvts, b + "On", 1.0f);
                if (onSelect) onSelect (i);
                break;
            }
            return;
        }

        // Doble clic sobre un punto: lo apaga (o enciende los cortes).
        if (const auto id = WareVocalEQProcessor::onId (s); id.isNotEmpty())
        {
            const bool isOn = processor.readBands()[(size_t) s].on;
            setParamGesture (apvts, id, isOn ? 0.0f : 1.0f);
            if (isOn && (sources::isUser (s) || sources::isAuto (s)) && onSelect)
                onSelect (-1);
        }
        else
        {
            setParamGesture (apvts, WareVocalEQProcessor::gainId (s), 0.0f);
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        const int s = nodeAt (e.position) >= 0 ? nodeAt (e.position) : selected;
        if (s < 0)
            return;

        if (s == sources::lowCut || s == sources::highCut)
        {
            const juce::String id = s == sources::lowCut ? "lowCutSlope" : "highCutSlope";
            if (auto* p = processor.apvts.getRawParameterValue (id))
                setParamGesture (processor.apvts, id, juce::jlimit (0.0f, 3.0f, p->load() + (wheel.deltaY > 0 ? 1.0f : -1.0f)));
            return;
        }

        const auto id = WareVocalEQProcessor::qId (s);
        if (auto* p = processor.apvts.getRawParameterValue (id))
            setParamGesture (processor.apvts, id, p->load() * std::pow (2.0f, wheel.deltaY * 1.5f));
    }

private:
    //==============================================================================
    float xFor (double f) const { return plot.getX() + plot.getWidth() * (float) (std::log (f / 20.0) / std::log (1000.0)); }
    double freqForX (float x) const { return juce::jlimit (20.0, 20000.0, 20.0 * std::pow (1000.0, (double) ((x - plot.getX()) / plot.getWidth()))); }
    float yFor (float db) const { return plot.getCentreY() - db / rangeDb * plot.getHeight() * 0.5f; }
    float gainForY (float y) const { return juce::jlimit (-30.0f, 30.0f, (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * rangeDb); }
    static double freqAt (int i, int n) { return 20.0 * std::pow (1000.0, (double) i / (double) (n - 1)); }

    float effectiveGain (int s, const eq::Band& b) const
    {
        if (sources::isUser (s) && b.isDynamic())
            return b.gain + processor.dynamicGainDb[(size_t) (s - sources::firstUser)].load();
        return b.gain;
    }

    bool isNodeVisible (int s, const eq::Band& b) const
    {
        if (s == sources::lowCut || s == sources::highCut || s == sources::mud || s == sources::harsh)
            return true;
        return b.on;
    }

    bool isDraggable (int s) const
    {
        return advanced || s == sources::lowCut || s == sources::highCut || s == sources::mud || s == sources::harsh;
    }

    juce::Point<float> nodePosition (int s, const eq::Band& b) const
    {
        const float y = b.hasGain() ? yFor (juce::jlimit (-rangeDb, rangeDb, effectiveGain (s, b))) : yFor (0.0f);
        return { xFor (b.freq), y };
    }

    int nodeAt (juce::Point<float> pos) const
    {
        const auto bands = processor.readBands();
        int best = -1;
        float bestDist = 12.0f;
        for (int s = 0; s < sources::count; ++s)
        {
            if (! isNodeVisible (s, bands[(size_t) s]) || (! advanced && ! isDraggable (s)))
                continue;
            const float d = nodePosition (s, bands[(size_t) s]).getDistanceFrom (pos);
            if (d < bestDist) { bestDist = d; best = s; }
        }
        return best;
    }

    void paintNode (juce::Graphics& g, int s, const eq::Band& b)
    {
        const auto pos = nodePosition (s, b);
        const auto c = sourceColour (s);
        const bool small = ! advanced && ! isDraggable (s);
        const bool active = b.on;
        const float r = small ? 4.0f : (s == selected || s == hovered || s == dragging) ? 8.5f : 7.0f;

        if (s == selected || s == dragging)
        {
            g.setColour (c.withAlpha (0.25f));
            g.fillEllipse (juce::Rectangle<float> (r * 3.2f, r * 3.2f).withCentre (pos));
        }

        // Rango dinámico: arco desde la ganancia estática hasta la actual
        if (sources::isUser (s) && b.isDynamic())
        {
            const float yStatic = yFor (b.gain), yRange = yFor (b.gain + b.range);
            g.setColour (c.withAlpha (0.35f));
            g.drawLine (pos.x, yStatic, pos.x, yRange, 2.0f);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ pos.x, yRange }));
        }

        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 2.0f, r * 2.0f + 2.0f).withCentre (pos.translated (0.0f, 1.0f)));
        g.setColour (active ? c : c.withAlpha (0.3f));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos));
        g.setColour (juce::Colours::white.withAlpha (active ? 0.9f : 0.3f));
        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos), 1.2f);

        if (! small && sources::isUser (s))
        {
            g.setColour (juce::Colours::black.withAlpha (0.8f));
            g.setFont (font (9.0f, true));
            g.drawText (juce::String (s - sources::firstUser + 1), juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (pos),
                        juce::Justification::centred);
        }
    }

    void showMenu (int s)
    {
        juce::PopupMenu menu;
        auto& apvts = processor.apvts;
        const auto band = processor.readBands()[(size_t) s];
        menu.addSectionHeader (WareVocalEQProcessor::sourceName (s));

        if (sources::isUser (s))
        {
            const juce::String b = "b" + juce::String (s - sources::firstUser);
            juce::PopupMenu types, slopes, places;
            for (int i = 0; i < eq::typeNames.size(); ++i)
                types.addItem (eq::typeNames[i], true, (int) band.type == i, [&apvts, b, i] { setParamGesture (apvts, b + "Type", (float) i); });
            for (int i = 0; i < eq::slopeNames.size(); ++i)
                slopes.addItem (eq::slopeNames[i], true, band.slope == 12 * (i + 1), [&apvts, b, i] { setParamGesture (apvts, b + "Slope", (float) i); });
            for (int i = 0; i < eq::placementNames.size(); ++i)
                places.addItem (eq::placementNames[i], true, (int) band.place == i, [&apvts, b, i] { setParamGesture (apvts, b + "Place", (float) i); });

            menu.addSubMenu ("Tipo", types);
            menu.addSubMenu ("Pendiente", slopes, band.isCut());
            menu.addSubMenu ("Canal", places);
            menu.addItem ("Dinamico", band.hasGain(), band.dynamic, [&apvts, b, band] { setParamGesture (apvts, b + "Dyn", band.dynamic ? 0.0f : 1.0f); });
            menu.addSeparator();
            menu.addItem ("Borrar banda", [this, &apvts, b] { setParamGesture (apvts, b + "On", 0.0f); if (onSelect) onSelect (-1); });
        }
        else if (const auto id = WareVocalEQProcessor::onId (s); id.isNotEmpty())
        {
            menu.addItem (band.on ? "Desactivar" : "Activar", [&apvts, id, band] { setParamGesture (apvts, id, band.on ? 0.0f : 1.0f); });
        }
        else
        {
            menu.addItem ("Poner en 0 dB", [&apvts, s] { setParamGesture (apvts, WareVocalEQProcessor::gainId (s), 0.0f); });
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
    }

    //==============================================================================
    struct Analyser
    {
        std::vector<float> ring, fft, shown;
        int pos = 0, size = 0;

        void setSize (int fftSize, int points)
        {
            if (fftSize == size && (int) shown.size() == points)
                return;
            size = fftSize;
            ring.assign ((size_t) fftSize, 0.0f);
            fft.assign ((size_t) fftSize * 2, 0.0f);
            shown.assign ((size_t) points, -120.0f);
            pos = 0;
        }

        void push (const float* data, int n)
        {
            for (int i = 0; i < n; ++i)
            {
                ring[(size_t) pos] = data[i];
                pos = (pos + 1) % size;
            }
        }
    };

    void updateAnalyser (Analyser& a, bool isPost, float frames)
    {
        const int got = processor.popAnalyser (isPost, scratch.data(), (int) scratch.size());
        a.push (scratch.data(), got);

        const int order = juce::roundToInt (std::log2 ((double) a.size));
        if (fft == nullptr || fft->getSize() != a.size)
            fft = std::make_unique<juce::dsp::FFT> (order);

        for (int i = 0; i < a.size; ++i)
        {
            const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) a.size);
            a.fft[(size_t) i] = a.ring[(size_t) ((a.pos + i) % a.size)] * w;
        }
        std::fill (a.fft.begin() + a.size, a.fft.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform (a.fft.data());

        const double sr = processor.getSampleRateForDisplay();
        const int points = (int) a.shown.size();
        const float fall = 1.2f * frames;
        for (int i = 0; i < points; ++i)
        {
            const double f = freqAt (i, points);
            const double f2 = freqAt (i + 1, points);
            const int k0 = juce::jlimit (1, a.size / 2, (int) (f * a.size / sr));
            const int k1 = juce::jlimit (k0, a.size / 2, (int) (f2 * a.size / sr));
            float mag = 0.0f;
            for (int k = k0; k <= k1; ++k)
                mag = juce::jmax (mag, a.fft[(size_t) k]);

            // Normalización + inclinación de 4.5 dB/oct (como los analizadores profesionales)
            float db = juce::Decibels::gainToDecibels (mag * 4.0f / (float) a.size, -120.0f)
                     + 4.5f * (float) std::log2 (f / 1000.0);
            a.shown[(size_t) i] = db > a.shown[(size_t) i] ? db : juce::jmax (-120.0f, a.shown[(size_t) i] - fall);
        }
    }

    void paintAnalyser (juce::Graphics& g)
    {
        auto drawSpectrum = [&] (const Analyser& a, juce::Colour c, bool fill)
        {
            if (a.shown.empty())
                return;
            const int n = (int) a.shown.size();
            juce::Path p;
            p.startNewSubPath (plot.getX(), plot.getBottom());
            for (int i = 0; i < n; ++i)
                p.lineTo (xFor (freqAt (i, n)), juce::jmap (juce::jlimit (-90.0f, 6.0f, a.shown[(size_t) i]), -90.0f, 6.0f, plot.getBottom(), plot.getY()));
            p.lineTo (plot.getRight(), plot.getBottom());
            p.closeSubPath();

            if (fill)
            {
                g.setGradientFill (juce::ColourGradient (c.withAlpha (0.28f), 0.0f, plot.getY(), c.withAlpha (0.03f), 0.0f, plot.getBottom(), false));
                g.fillPath (p);
            }
            g.setColour (c.withAlpha (fill ? 0.55f : 0.35f));
            g.strokePath (p, juce::PathStrokeType (1.0f));
        };

        if (! processor.performanceMode.load())
            drawSpectrum (pre, juce::Colour (0xff7c869a), false);
        drawSpectrum (post, colours::cyan, true);
    }

    void tick()
    {
        const float frames = throttle.ready (processor.performanceMode.load());
        if (frames <= 0.0f)
            return;

        const bool perf = processor.performanceMode.load();
        const int fftSize = perf ? 2048 : 4096, points = perf ? 140 : 320;
        pre.setSize (fftSize, points);
        post.setSize (fftSize, points);
        if (scratch.size() < (size_t) WareVocalEQProcessor::analyserFifoSize)
            scratch.resize ((size_t) WareVocalEQProcessor::analyserFifoSize);

        if (perf)
            processor.popAnalyser (false, scratch.data(), (int) scratch.size());   // descarta el "antes"
        else
            updateAnalyser (pre, false, frames);
        updateAnalyser (post, true, frames);
        repaint();
    }

    WareVocalEQProcessor& processor;
    std::atomic<float>* clean = nullptr;
    juce::Rectangle<float> plot;
    static constexpr float rangeDb = 24.0f;
    bool advanced = false;
    int selected = -1, hovered = -1, dragging = -1;

    Analyser pre, post;
    std::vector<float> scratch;
    std::unique_ptr<juce::dsp::FFT> fft;
    RefreshThrottle throttle;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

//==============================================================================
// Botón AUTO LIMPIEZA con progreso animado.
class AutoCleanButton : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    explicit AutoCleanButton (WareVocalEQProcessor& p) : processor (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Reproduce la voz ~8 s: encuentra y recorta las frecuencias molestas y ajusta los cortes");
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition()))
            return;
        if (processor.analysing.load())
            processor.cancelAutoClean();
        else
            processor.startAutoClean();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        const bool active = processor.analysing.load();
        const auto accent = colours::red;

        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.3f + 0.1f * hover), b.getX(), b.getY(),
                                                 colours::orange.withAlpha (0.25f + 0.1f * hover), b.getRight(), b.getBottom(), false));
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
        g.drawText (active ? "ANALIZANDO " + juce::String (juce::roundToInt (shownProgress * 100.0f)) + "%" : juce::String ("AUTO LIMPIEZA"),
                    b.withTrimmedBottom (b.getHeight() * 0.35f), juce::Justification::centredBottom);
        g.setFont (font (9.5f, true));
        g.setColour (colours::text.withAlpha (0.65f));
        g.drawText (active ? "canta / reproduce la voz  (clic = cancelar)" : "detecta frecuencias molestas",
                    b.withTrimmedTop (b.getHeight() * 0.62f), juce::Justification::centredTop);
    }

private:
    void tick()
    {
        const bool active = processor.analysing.load();
        const bool a = approach (hover, isMouseOver() ? 1.0f : 0.0f, 0.2f);
        const bool b = approach (shownProgress, active ? processor.analysisProgress.load() : 0.0f, 0.15f);
        if (active) phase += 0.1f;
        if (a || b || active || active != wasActive)
            repaint();
        if (wasActive && ! active && onFinished)
            onFinished();
        wasActive = active;
    }

public:
    std::function<void()> onFinished;

private:
    WareVocalEQProcessor& processor;
    float hover = 0.0f, shownProgress = 0.0f, phase = 0.0f;
    bool wasActive = false;
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};
}
