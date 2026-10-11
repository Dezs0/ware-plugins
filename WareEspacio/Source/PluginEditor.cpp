#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
    juce::String formatDb (double v)      { return "-" + juce::String (v, 1) + " dB"; }
    juce::String formatMs (double v)      { return juce::String (juce::roundToInt (v)) + " ms"; }
    juce::String formatHz (double v)
    {
        return v >= 1000.0 ? juce::String (v / 1000.0, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz";
    }

    const juce::Rectangle<float> controlsPanel { 16.0f, 370.0f, 868.0f, 158.0f };
}

EspacioView::EspacioView (WareEspacioProcessor& p)
    : espacio (p),
      amount  (p.apvts, "amount",  "CANTIDAD", cyan,   formatPercent),
      range   (p.apvts, "range",   "MAXIMO",   red,    formatDb),
      attack  (p.apvts, "attack",  "ATAQUE",   violet, formatMs),
      release (p.apvts, "release", "SOLTAR",   violet, formatMs),
      low     (p.apvts, "low",     "DESDE",    green,  formatHz),
      high    (p.apvts, "high",    "HASTA",    green,  formatHz),
      help ("Pasa el mouse por cualquier control y aca te explica que hace. Primero conecta la sidechain (semaforo en verde) "
            "y despues sube CANTIDAD hasta que la voz se entienda.")
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    guideButton.onClick = [this] { showGuide (true); };
    addAndMakeVisible (guideButton);

    status.onClick = [this] { showGuide (true); };
    addAndMakeVisible (status);
    addAndMakeVisible (spectrum);

    for (auto* k : { &amount, &range, &attack, &release, &low, &high })
        addAndMakeVisible (k);

    listenAttachment = std::make_unique<ButtonAttachment> (espacio.apvts, "listen", listenButton);
    addAndMakeVisible (listenButton);

    help.add (guideButton, "COMO CONECTO",
              "Abre la guia paso a paso para mandar la voz a la sidechain en FL Studio, Ableton, Logic, Studio One, Cubase o Reaper.", amber);
    help.add (status, "SEMAFORO",
              "Rojo = no hay sidechain. Amarillo = esta conectada pero no llega voz. Verde = todo bien. Toca para ver la guia.", green);
    help.add (spectrum, "VISTA",
              "Celeste = el beat. Amarillo = la voz que llega. Rojo = cuanto baja el beat en cada frecuencia para dejarle lugar a la voz.", cyan);
    help.add (amount, "CANTIDAD",
              "Cuanto lugar le hace el beat a la voz. Empieza en 50-60% y sube hasta que la voz se entienda sin subirle el volumen.", cyan);
    help.add (range, "MAXIMO",
              "Lo maximo que puede bajar el beat en una frecuencia. 6-12 dB es natural; mas de 15 dB ya se nota el efecto.", red);
    help.add (attack, "ATAQUE",
              "Que tan rapido baja el beat cuando entra la voz. Rapido = mas claro; lento = mas suave.", violet);
    help.add (release, "SOLTAR",
              "Que tan rapido vuelve el beat cuando la voz para. Corto = mas vivo; largo = mas parejo.", violet);
    help.add (low, "DESDE",
              "Por debajo de esta frecuencia no toca nada (asi el bajo y el 808 quedan enteros).", green);
    help.add (high, "HASTA",
              "Por encima de esta frecuencia no toca nada (asi los hi-hats y el brillo quedan enteros).", green);
    help.add (listenButton, "ESCUCHAR SIDECHAIN",
              "Te deja escuchar lo que le llega al plugin por la sidechain. Si escuchas la voz, esta bien conectado. Apagalo despues.", amber);
    addAndMakeVisible (help);

    guide.onClose = [this] { showGuide (false); };
    addChildComponent (guide);

    setSize (baseWidth, baseHeight);
}

EspacioView::~EspacioView()
{
    setLookAndFeel (nullptr);
}

void EspacioView::showGuide (bool show)
{
    guide.setVisible (show);
    if (show)
        guide.toFront (false);
}

void EspacioView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.08f), 90.0f, 28.0f, cyan.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (cyan, 18.0f, 0.0f, amber, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("ESPACIO", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("LE HACE LUGAR A LA VOZ EN EL BEAT  |  LATENCIA " + juce::String (espacio.getLatencyMs(), 1) + " ms (EL DAW LA COMPENSA)",
                juce::Rectangle<float> (19.0f, 36.0f, 480.0f, 14.0f), juce::Justification::centredLeft);

    // Controles
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, controlsPanel.getY(), wl::colours::panel, 0.0f, controlsPanel.getBottom(), false));
    g.fillRoundedRectangle (controlsPanel, 10.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (controlsPanel.reduced (0.5f), 10.0f, 1.0f);

    auto sectionTitle = [&] (const juce::String& t, float x, float w)
    {
        g.setFont (wl::font (10.0f, true));
        g.setColour (textDim);
        g.drawText (t, juce::Rectangle<float> (x, 378.0f, w, 14.0f), juce::Justification::centred);
    };
    sectionTitle ("CUANTO", 28.0f, 212.0f);
    sectionTitle ("VELOCIDAD", 240.0f, 212.0f);
    sectionTitle ("EN QUE FRECUENCIAS", 452.0f, 212.0f);
    sectionTitle ("COMPROBAR", 664.0f, 220.0f);

    g.setColour (edge);
    for (int x : { 240, 452, 664 })
        g.drawVerticalLine (x, 386.0f, 518.0f);
}

void EspacioView::resized()
{
    guideButton.setBounds (594, 15, 290, 30);
    status.setBounds (16, 60, 868, 86);
    spectrum.setBounds (16, 156, 868, 204);

    wl::Knob* knobs[] = { &amount, &range, &attack, &release, &low, &high };
    for (int i = 0; i < 6; ++i)
        knobs[i]->setBounds (32 + (i / 2) * 212 + (i % 2) * 102, 396, 102, 124);

    listenButton.setBounds (680, 444, 188, 30);
    help.setBounds (16, 538, 868, 46);
    guide.setBounds (getLocalBounds());
}

//==============================================================================
WareEspacioEditor::WareEspacioEditor (WareEspacioProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (EspacioView::baseWidth * 3 / 4, EspacioView::baseHeight * 3 / 4,
                     EspacioView::baseWidth * 2, EspacioView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) EspacioView::baseWidth / EspacioView::baseHeight);
    setSize (EspacioView::baseWidth, EspacioView::baseHeight);
}

void WareEspacioEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareEspacioEditor::resized()
{
    view.setBounds (0, 0, EspacioView::baseWidth, EspacioView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) EspacioView::baseWidth));
}
