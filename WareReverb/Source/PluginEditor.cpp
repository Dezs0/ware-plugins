#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
    juce::String formatSeconds (double v) { return juce::String (v, v < 10.0 ? 1 : 0) + " s"; }
    juce::String formatMs (double v)      { return juce::String (juce::roundToInt (v)) + " ms"; }
    juce::String formatHz (double v)      { return juce::String (juce::roundToInt (v)) + " Hz"; }

    // Zonas fijas del diseño base.
    const juce::Rectangle<float> controlsPanel { 16.0f, 336.0f, 868.0f, 176.0f };
}

ReverbView::ReverbView (WareReverbProcessor& p)
    : reverb (p),
      mix      (p.apvts, "mix",      "REVERB",       violet, formatPercent),
      decay    (p.apvts, "decay",    "DURACION",     violet, formatSeconds),
      predelay (p.apvts, "predelay", "PREDELAY",     cyan,   formatMs),
      dark     (p.apvts, "dark",     "OSCURIDAD",    orange, formatPercent),
      width    (p.apvts, "width",    "ANCHO",        cyan,   formatPercent),
      duck     (p.apvts, "duck",     "DUCKING",      amber,  formatPercent),
      lowCut   (p.apvts, "lowcut",   "SIN GRAVES",   green,  formatHz)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    for (int i = 0; i < (int) WareReverbProcessor::styles.size(); ++i)
        styleBox.addItem (WareReverbProcessor::styles[(size_t) i].name, i + 1);
    styleBox.setTextWhenNothingSelected ("Elegir estilo...");
    styleBox.onChange = [this] { reverb.applyStyle (styleBox.getSelectedId() - 1); };
    addAndMakeVisible (styleBox);

    perfButton.setToggleState (reverb.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { reverb.performanceMode = perfButton.getToggleState(); };
    addAndMakeVisible (perfButton);

    addAndMakeVisible (scope);

    for (auto* k : { &mix, &decay, &predelay, &dark, &width, &duck, &lowCut })
        addAndMakeVisible (k);

    wetOnlyAttachment = std::make_unique<ButtonAttachment> (reverb.apvts, "wetOnly", wetOnlyButton);
    addAndMakeVisible (wetOnlyButton);

    // Qué hace cada cosa (barra de ayuda + tooltips).
    help.add (styleBox, "ESTILO",
              "Sonidos ya armados: ajusta todos los controles de una. Plate vocal = la reverb clasica de voz de rap.", violet);
    help.add (perfButton, "PERFORMANCE",
              "Para PCs lentas: la interfaz se refresca a 30 fps. No cambia el sonido.", green);
    help.add (mix, "REVERB",
              "Volumen de la reverb. La voz original no se toca: la reverb se suma encima.", violet);
    help.add (decay, "DURACION",
              "Cuanto tarda la cola en apagarse. Poco = cuarto chico; mucho = sala gigante / atmosfera.", violet);
    help.add (predelay, "PREDELAY",
              "Espera antes de que arranque la reverb. 20-60 ms deja la voz adelante y clara, con la reverb atras.", cyan);
    help.add (dark, "OSCURIDAD",
              "Cuanto brillo le saca a la cola. Alto = reverb oscura y lejana, no pelea con las S de la voz.", orange);
    help.add (width, "ANCHO",
              "0% = reverb en el centro. 100% = abierta a los lados, la voz queda sola en el medio.", cyan);
    help.add (duck, "DUCKING",
              "La reverb baja mientras cantas y aparece en los huecos. Asi se entiende la letra aunque haya mucha reverb.", amber);
    help.add (lowCut, "SIN GRAVES",
              "Le quita los graves a la reverb (no a la voz) para que no embarre la mezcla ni choque con el 808.", green);
    help.add (wetOnlyButton, "SOLO REVERB",
              "Quita la voz original y deja solo la reverb. Usalo si pones el plugin en un bus / envio.", amber);
    help.add (scope, "VISTA",
              "Arriba la voz (blanco) y la reverb (violeta). Abajo la forma de la cola: cuando arranca, cuanto dura y que tan oscura es.", violet);
    addAndMakeVisible (help);

    setSize (baseWidth, baseHeight);
}

ReverbView::~ReverbView()
{
    setLookAndFeel (nullptr);
}

void ReverbView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (violet.withAlpha (0.08f), 90.0f, 28.0f, violet.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (violet, 18.0f, 0.0f, red, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("REVERB", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("REVERB PARA VOCES  |  LATENCIA " + juce::String (reverb.getLatencyMs(), 1) + " ms",
                juce::Rectangle<float> (19.0f, 36.0f, 320.0f, 14.0f), juce::Justification::centredLeft);

    g.setFont (wl::font (10.0f, true));
    g.drawText ("ESTILO", juce::Rectangle<float> (330.0f, 14.0f, 60.0f, 30.0f), juce::Justification::centredLeft);

    // Panel de controles
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, controlsPanel.getY(), wl::colours::panel, 0.0f, controlsPanel.getBottom(), false));
    g.fillRoundedRectangle (controlsPanel, 10.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (controlsPanel.reduced (0.5f), 10.0f, 1.0f);

    auto sectionTitle = [&] (const juce::String& t, float x, float w)
    {
        g.setFont (wl::font (10.0f, true));
        g.setColour (textDim);
        g.drawText (t, juce::Rectangle<float> (x, 344.0f, w, 14.0f), juce::Justification::centred);
    };
    sectionTitle ("SONIDO DE LA REVERB", 28.0f, 624.0f);
    sectionTitle ("EXTRA", 664.0f, 220.0f);

    g.setColour (edge);
    g.drawVerticalLine (664, 352.0f, 500.0f);
}

void ReverbView::resized()
{
    styleBox.setBounds (384, 15, 260, 30);
    perfButton.setBounds (764, 17, 120, 26);

    scope.setBounds (16, 64, 868, 262);

    const int knobW = 104;
    wl::Knob* knobs[] = { &mix, &decay, &predelay, &dark, &width, &duck };
    for (int i = 0; i < 6; ++i)
        knobs[i]->setBounds (28 + i * knobW, 364, knobW, 140);

    lowCut.setBounds (668, 364, 92, 140);
    wetOnlyButton.setBounds (764, 418, 112, 28);

    help.setBounds (16, 522, 868, 46);
}

//==============================================================================
WareReverbEditor::WareReverbEditor (WareReverbProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (ReverbView::baseWidth * 3 / 4, ReverbView::baseHeight * 3 / 4,
                     ReverbView::baseWidth * 2, ReverbView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) ReverbView::baseWidth / ReverbView::baseHeight);
    setSize (ReverbView::baseWidth, ReverbView::baseHeight);
}

void WareReverbEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareReverbEditor::resized()
{
    view.setBounds (0, 0, ReverbView::baseWidth, ReverbView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) ReverbView::baseWidth));
}
