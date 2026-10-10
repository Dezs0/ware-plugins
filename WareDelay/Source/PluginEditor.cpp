#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
    juce::String formatBpm (double v)     { return juce::String (juce::roundToInt (v)) + " BPM"; }

    juce::StringArray divisionNames()
    {
        juce::StringArray names;
        for (const auto& d : WareDelayProcessor::divisions)
            names.add (d.name);
        return names;
    }

    // Zonas fijas del diseño base.
    const juce::Rectangle<float> timePanel     { 16.0f, 274.0f, 868.0f, 52.0f };
    const juce::Rectangle<float> controlsPanel { 16.0f, 336.0f, 868.0f, 176.0f };
    const juce::Rectangle<int>   timeReadout   { 700, 278, 172, 44 };
}

DelayView::DelayView (WareDelayProcessor& p)
    : delay (p),
      timeControl (*p.apvts.getParameter ("division"), divisionNames(), violet),
      echo     (p.apvts, "echo",     "ECO",          violet, formatPercent),
      feedback (p.apvts, "feedback", "REPETICIONES", violet, formatPercent),
      dark     (p.apvts, "dark",     "OSCURIDAD",    orange, formatPercent),
      width    (p.apvts, "width",    "ANCHO",        cyan,   formatPercent),
      duck     (p.apvts, "duck",     "DUCKING",      amber,  formatPercent),
      dirt     (p.apvts, "dirt",     "SUCIEDAD",     red,    formatPercent),
      bpm      (p.apvts, "bpm",      "BPM MANUAL",   green,  formatBpm)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    for (int i = 0; i < (int) WareDelayProcessor::styles.size(); ++i)
        styleBox.addItem (WareDelayProcessor::styles[(size_t) i].name, i + 1);
    styleBox.setTextWhenNothingSelected ("Elegir estilo...");
    styleBox.onChange = [this] { delay.applyStyle (styleBox.getSelectedId() - 1); };
    addAndMakeVisible (styleBox);

    perfButton.setToggleState (delay.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { delay.performanceMode = perfButton.getToggleState(); };
    addAndMakeVisible (perfButton);

    addAndMakeVisible (echoView);
    addAndMakeVisible (timeControl);

    for (auto* k : { &echo, &feedback, &dark, &width, &duck, &dirt, &bpm })
        addAndMakeVisible (k);

    wetOnlyAttachment = std::make_unique<ButtonAttachment> (delay.apvts, "wetOnly", wetOnlyButton);
    addAndMakeVisible (wetOnlyButton);

    // Qué hace cada cosa (barra de ayuda + tooltips).
    help.add (styleBox, "ESTILO",
              "Sonidos ya armados: ajusta todos los controles de una. Under = eco oscuro detras de la voz, como Carti.", violet);
    help.add (perfButton, "PERFORMANCE",
              "Para PCs lentas: la interfaz se refresca a 30 fps. No cambia el sonido.", green);
    help.add (timeControl, "TIEMPO",
              "Cada cuanto se repite el eco, en notas del tempo. Se sincroniza solo con el BPM del DAW. 1/4 = un golpe, 1/8 = medio.", violet);
    help.add (echo, "ECO",
              "Volumen del eco. La voz original no se toca: el eco se suma encima.", violet);
    help.add (feedback, "REPETICIONES",
              "Cuantas veces se repite el eco antes de apagarse. Poco = un rebote; mucho = una cola larga.", violet);
    help.add (dark, "OSCURIDAD",
              "Cuanto brillo le saca a cada repeticion. Alto = eco oscuro y lejano, se queda debajo de la voz.", orange);
    help.add (width, "ANCHO",
              "0% = eco en el centro. 100% = rebota izquierda / derecha (ping-pong).", cyan);
    help.add (duck, "DUCKING",
              "El eco baja mientras cantas y aparece en los huecos. Asi se entiende la letra aunque haya mucho eco.", amber);
    help.add (dirt, "SUCIEDAD",
              "Saturacion y vaiven de cinta en las repeticiones: suena mas sucio, lo-fi y vivo.", red);
    help.add (bpm, "BPM MANUAL",
              "Solo se usa si el DAW no informa el tempo (por ejemplo en la app independiente). Con DAW se apaga solo.", green);
    help.add (wetOnlyButton, "SOLO ECO",
              "Quita la voz original y deja solo el eco. Usalo si pones el plugin en un bus / envio.", amber);
    help.add (echoView, "VISTA",
              "Arriba la voz (blanco) y el eco (violeta). Abajo el patron: cada barra es una repeticion, en el momento en que suena.", violet);
    addAndMakeVisible (help);

    setSize (baseWidth, baseHeight);
}

DelayView::~DelayView()
{
    setLookAndFeel (nullptr);
}

void DelayView::tick()
{
    const float hostTempo = delay.hostBpm.load();
    const bool host = hostTempo > 0.0f;
    const float bpmNow = delay.bpmInUse.load(), msNow = delay.delayMs.load();

    const float bpmAlpha = host ? 0.3f : 1.0f;
    if (! juce::exactlyEqual (bpm.getAlpha(), bpmAlpha))
        bpm.setAlpha (bpmAlpha);

    const int divisionNow = delay.getDivisionIndex();
    if (host != shownHost || divisionNow != shownDivision || std::abs (bpmNow - shownBpm) > 0.05f || std::abs (msNow - shownMs) > 0.05f)
    {
        shownHost = host;
        shownBpm = bpmNow;
        shownMs = msNow;
        shownDivision = divisionNow;
        repaint (timeReadout);
    }
}

void DelayView::paint (juce::Graphics& g)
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
    g.drawText ("DELAY", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("DELAY SINCRONIZADO AL BPM  |  LATENCIA " + juce::String (delay.getLatencyMs(), 1) + " ms",
                juce::Rectangle<float> (19.0f, 36.0f, 320.0f, 14.0f), juce::Justification::centredLeft);

    g.setFont (wl::font (10.0f, true));
    g.drawText ("ESTILO", juce::Rectangle<float> (330.0f, 14.0f, 60.0f, 30.0f), juce::Justification::centredLeft);

    auto fillPanel = [&] (juce::Rectangle<float> r)
    {
        g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, r.getY(), wl::colours::panel, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 10.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
    };

    // Fila del tiempo
    fillPanel (timePanel);
    g.setFont (wl::font (11.0f, true));
    g.setColour (text);
    g.drawText ("TIEMPO", juce::Rectangle<float> (30.0f, 283.0f, 100.0f, 16.0f), juce::Justification::centredLeft);
    g.setFont (wl::font (9.5f));
    g.setColour (textDim);
    g.drawText ("nota del eco", juce::Rectangle<float> (30.0f, 300.0f, 100.0f, 14.0f), juce::Justification::centredLeft);

    const auto& div = WareDelayProcessor::divisions[(size_t) delay.getDivisionIndex()];
    auto readout = timeReadout.toFloat();
    g.setFont (wl::font (17.0f, true));
    g.setColour (violet);
    g.drawText (juce::String (juce::roundToInt (shownMs)) + " ms", readout.removeFromTop (24.0f), juce::Justification::centredRight);
    g.setFont (wl::font (9.5f, true));
    g.setColour (shownHost ? green : amber);
    g.drawText (juce::String (juce::roundToInt (shownBpm)) + (shownHost ? " BPM DEL DAW" : " BPM MANUAL") + "  |  "
                    + juce::String (div.longName).toUpperCase(),
                readout, juce::Justification::centredRight);

    // Panel de controles
    fillPanel (controlsPanel);
    auto sectionTitle = [&] (const juce::String& t, float x, float w)
    {
        g.setFont (wl::font (10.0f, true));
        g.setColour (textDim);
        g.drawText (t, juce::Rectangle<float> (x, 344.0f, w, 14.0f), juce::Justification::centred);
    };
    sectionTitle ("SONIDO DEL ECO", 28.0f, 624.0f);
    sectionTitle ("EXTRA", 664.0f, 220.0f);

    g.setColour (edge);
    g.drawVerticalLine (664, 352.0f, 500.0f);
}

void DelayView::resized()
{
    styleBox.setBounds (384, 15, 260, 30);
    perfButton.setBounds (764, 17, 120, 26);

    echoView.setBounds (16, 64, 868, 200);
    timeControl.setBounds (130, 284, 560, 32);

    const int knobW = 104;
    wl::Knob* knobs[] = { &echo, &feedback, &dark, &width, &duck, &dirt };
    for (int i = 0; i < 6; ++i)
        knobs[i]->setBounds (28 + i * knobW, 364, knobW, 140);

    bpm.setBounds (676, 364, 100, 140);
    wetOnlyButton.setBounds (784, 418, 92, 28);

    help.setBounds (16, 522, 868, 46);
}

//==============================================================================
WareDelayEditor::WareDelayEditor (WareDelayProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (DelayView::baseWidth * 3 / 4, DelayView::baseHeight * 3 / 4,
                     DelayView::baseWidth * 2, DelayView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) DelayView::baseWidth / DelayView::baseHeight);
    setSize (DelayView::baseWidth, DelayView::baseHeight);
}

void WareDelayEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareDelayEditor::resized()
{
    view.setBounds (0, 0, DelayView::baseWidth, DelayView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) DelayView::baseWidth));
}
