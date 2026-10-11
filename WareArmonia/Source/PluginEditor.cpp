#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }

    juce::StringArray keyNames()
    {
        juce::StringArray names;
        for (auto* n : WareArmoniaProcessor::noteNames)
            names.add (n);
        return names;
    }

    // Zonas fijas del diseño base.
    const juce::Rectangle<float> keyPanel      { 16.0f, 64.0f, 868.0f, 60.0f };
    const juce::Rectangle<float> controlsPanel { 16.0f, 334.0f, 868.0f, 170.0f };
}

ArmoniaView::ArmoniaView (WareArmoniaProcessor& p)
    : armonia (p),
      keyControl (*p.apvts.getParameter ("key"), keyNames(), amber),
      scaleControl (*p.apvts.getParameter ("scale"), { "Mayor", "Menor", "Libre" }, amber),
      level1   (p.apvts, "level1",   "VOLUMEN",   violet, formatPercent),
      level2   (p.apvts, "level2",   "VOLUMEN",   cyan,   formatPercent),
      width    (p.apvts, "width",    "ANCHO",     green,  formatPercent),
      humanize (p.apvts, "humanize", "HUMANIZAR", orange, formatPercent),
      help ("Pasa el mouse por cualquier control y aca te explica que hace. Para empezar: elige la TONALIDAD de tu cancion "
            "y un ESTILO arriba, y canta.")
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    for (int i = 0; i < (int) WareArmoniaProcessor::styles.size(); ++i)
        styleBox.addItem (WareArmoniaProcessor::styles[(size_t) i].name, i + 1);
    styleBox.setTextWhenNothingSelected ("Elegir estilo...");
    styleBox.onChange = [this] { armonia.applyStyle (styleBox.getSelectedId() - 1); };
    addAndMakeVisible (styleBox);

    addAndMakeVisible (keyControl);
    addAndMakeVisible (scaleControl);
    addAndMakeVisible (noteView);

    const char* voiceIds[2] = { "voice1", "voice2" };
    for (int v = 0; v < 2; ++v)
    {
        for (int i = 0; i < (int) WareArmoniaProcessor::intervals.size(); ++i)
            voiceBox[v].addItem (WareArmoniaProcessor::intervals[(size_t) i].name, i + 1);
        voiceAttachment[v] = std::make_unique<ComboAttachment> (armonia.apvts, voiceIds[v], voiceBox[v]);
        addAndMakeVisible (voiceBox[v]);
    }

    for (auto* k : { &level1, &level2, &width, &humanize })
        addAndMakeVisible (k);

    soloAttachment = std::make_unique<ButtonAttachment> (armonia.apvts, "solo", soloButton);
    addAndMakeVisible (soloButton);

    help.add (styleBox, "ESTILO",
              "Sonidos ya armados: elige las dos voces y su mezcla de una. Despues puedes cambiar lo que quieras.", violet);
    help.add (keyControl, "TONALIDAD",
              "La nota base de tu cancion (si no la sabes, usa Ware BPM Key). Las armonias siempre caen en notas de esta escala.", amber);
    help.add (scaleControl, "ESCALA",
              "MAYOR = alegre, MENOR = triste / oscuro (la mas comun en trap). LIBRE = intervalos fijos, sin escala.", amber);
    help.add (noteView, "NOTAS",
              "La nota que estas cantando (blanco) y la que canta cada voz (violeta y celeste). En el teclado se marca la escala.", violet);
    help.add (voiceBox[0], "VOZ 1",
              "Que canta la primera voz: 3a arriba es la armonia clasica. Apagada = no suena.", violet);
    help.add (voiceBox[1], "VOZ 2",
              "Una segunda voz para hacer un coro. 3a + 5a arriba = acorde completo.", cyan);
    help.add (level1, "VOLUMEN VOZ 1", "Cuanto se escucha la voz 1. Tu voz original no cambia.", violet);
    help.add (level2, "VOLUMEN VOZ 2", "Cuanto se escucha la voz 2. Tu voz original no cambia.", cyan);
    help.add (width, "ANCHO",
              "Con dos voces: 0% = las dos al centro, 100% = una a la izquierda y otra a la derecha.", green);
    help.add (humanize, "HUMANIZAR",
              "Desafina y atrasa un poquito cada voz para que suene a personas de verdad y no a robot.", orange);
    help.add (soloButton, "SOLO ARMONIAS",
              "Quita tu voz original y deja solo las armonias. Util para ponerlo en una pista duplicada o en un envio.", amber);
    addAndMakeVisible (help);

    setSize (baseWidth, baseHeight);
}

ArmoniaView::~ArmoniaView()
{
    setLookAndFeel (nullptr);
}

void ArmoniaView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (violet.withAlpha (0.08f), 90.0f, 28.0f, violet.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (violet, 18.0f, 0.0f, cyan, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("ARMONIA", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("ARMONIZADOR DE VOZ  |  LATENCIA 0 ms", juce::Rectangle<float> (19.0f, 36.0f, 320.0f, 14.0f),
                juce::Justification::centredLeft);

    g.setFont (wl::font (10.0f, true));
    g.drawText ("ESTILO", juce::Rectangle<float> (330.0f, 14.0f, 60.0f, 30.0f), juce::Justification::centredLeft);

    auto fillPanel = [&] (juce::Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, r.getY(), wl::colours::panel, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    };

    // Tonalidad y escala
    fillPanel (keyPanel);
    g.setFont (wl::font (11.0f, true));
    g.setColour (text);
    g.drawText ("TONALIDAD", juce::Rectangle<float> (30.0f, 76.0f, 100.0f, 16.0f), juce::Justification::centredLeft);
    g.drawText ("ESCALA", juce::Rectangle<float> (654.0f, 76.0f, 70.0f, 16.0f), juce::Justification::centredLeft);
    g.setFont (wl::font (9.5f));
    g.setColour (textDim);
    g.drawText ("de tu cancion", juce::Rectangle<float> (30.0f, 93.0f, 100.0f, 14.0f), juce::Justification::centredLeft);

    // Controles
    fillPanel (controlsPanel);
    auto sectionTitle = [&] (const juce::String& t, juce::Colour c, float x, float w)
    {
        g.setFont (wl::font (11.0f, true));
        g.setColour (c);
        g.drawText (t, juce::Rectangle<float> (x, 342.0f, w, 16.0f), juce::Justification::centred);
    };
    sectionTitle ("VOZ 1", violet, 28.0f, 208.0f);
    sectionTitle ("VOZ 2", cyan, 248.0f, 208.0f);
    sectionTitle ("MEZCLA", textDim, 468.0f, 416.0f);

    g.setColour (edge);
    g.drawVerticalLine (242, 350.0f, 494.0f);
    g.drawVerticalLine (464, 350.0f, 494.0f);
}

void ArmoniaView::resized()
{
    styleBox.setBounds (384, 15, 300, 30);

    keyControl.setBounds (130, 78, 510, 32);
    scaleControl.setBounds (716, 78, 156, 32);

    noteView.setBounds (16, 134, 868, 190);

    voiceBox[0].setBounds (42, 364, 180, 28);
    voiceBox[1].setBounds (262, 364, 180, 28);
    level1.setBounds (72, 396, 120, 102);
    level2.setBounds (292, 396, 120, 102);

    width.setBounds (500, 380, 120, 118);
    humanize.setBounds (620, 380, 120, 118);
    soloButton.setBounds (752, 424, 122, 28);

    help.setBounds (16, 514, 868, 46);
}

//==============================================================================
WareArmoniaEditor::WareArmoniaEditor (WareArmoniaProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (ArmoniaView::baseWidth * 3 / 4, ArmoniaView::baseHeight * 3 / 4,
                     ArmoniaView::baseWidth * 2, ArmoniaView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) ArmoniaView::baseWidth / ArmoniaView::baseHeight);
    setSize (ArmoniaView::baseWidth, ArmoniaView::baseHeight);
}

void WareArmoniaEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareArmoniaEditor::resized()
{
    view.setBounds (0, 0, ArmoniaView::baseWidth, ArmoniaView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) ArmoniaView::baseWidth));
}
