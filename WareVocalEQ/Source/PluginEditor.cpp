#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatFreq (double v)  { return wv::freqText (v); }
    juce::String formatGain (double v)  { return wv::gainText (v); }
    juce::String formatQ (double v)     { return juce::String (v, v < 10.0 ? 2 : 1); }
    juce::String formatDb (double v)    { return juce::String (v, 1) + " dB"; }
    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
}

//==============================================================================
BandPanel::BandPanel (WareVocalEQProcessor& p) : processor (p) {}

BandPanel::~BandPanel()
{
    clearControls();
}

void BandPanel::clearControls()
{
    // Primero los attachments (apuntan a los controles), luego los controles.
    buttonAttachments.clear();
    comboAttachments.clear();
    controls.clear();
    onButton = dynButton = soloButton = nullptr;
    deleteButton = nullptr;
    typeBox = slopeBox = placeBox = nullptr;
    freqKnob = gainKnob = qKnob = threshKnob = rangeKnob = nullptr;
}

juce::ComboBox* BandPanel::addCombo (const juce::String& paramId, const juce::StringArray& items)
{
    auto box = std::make_unique<juce::ComboBox>();
    box->addItemList (items, 1);
    auto* raw = box.get();
    addAndMakeVisible (raw);
    controls.push_back (std::move (box));
    comboAttachments.push_back (std::make_unique<ComboAttachment> (processor.apvts, paramId, *raw));
    return raw;
}

wl::Knob* BandPanel::addKnob (const juce::String& paramId, const juce::String& title, wl::Knob::Formatter format)
{
    auto knob = std::make_unique<wl::Knob> (processor.apvts, paramId, title, wv::sourceColour (source), std::move (format));
    auto* raw = knob.get();
    addAndMakeVisible (raw);
    controls.push_back (std::move (knob));
    return raw;
}

void BandPanel::setSource (int s)
{
    if (s == source)
        return;

    clearControls();
    source = s;
    processor.soloSource = -1;

    if (source < 0)
    {
        repaint();
        return;
    }

    const auto colour = wv::sourceColour (source);
    auto addPill = [this, colour] (const juce::String& label)
    {
        auto pill = std::make_unique<wl::PillButton> (label, colour);
        auto* raw = pill.get();
        addAndMakeVisible (raw);
        controls.push_back (std::move (pill));
        return raw;
    };

    if (const auto id = WareVocalEQProcessor::onId (source); id.isNotEmpty())
    {
        onButton = addPill ("ON");
        buttonAttachments.push_back (std::make_unique<ButtonAttachment> (processor.apvts, id, *onButton));
    }

    soloButton = addPill ("SOLO");
    soloButton->setTooltip ("Escucha solo esta zona de frecuencias");
    soloButton->onClick = [this] { processor.soloSource = soloButton->getToggleState() ? source : -1; };

    freqKnob = addKnob (WareVocalEQProcessor::freqId (source), "FREQ", formatFreq);
    if (const auto id = WareVocalEQProcessor::gainId (source); id.isNotEmpty())
        gainKnob = addKnob (id, sources::isAuto (source) ? "PROFUNDIDAD" : "GAIN", formatGain);
    if (const auto id = WareVocalEQProcessor::qId (source); id.isNotEmpty())
        qKnob = addKnob (id, "Q", formatQ);

    if (source == sources::lowCut)  slopeBox = addCombo ("lowCutSlope", eq::slopeNames);
    if (source == sources::highCut) slopeBox = addCombo ("highCutSlope", eq::slopeNames);

    if (sources::isUser (source))
    {
        const juce::String b = "b" + juce::String (source - sources::firstUser);
        typeBox  = addCombo (b + "Type", eq::typeNames);
        slopeBox = addCombo (b + "Slope", eq::slopeNames);
        placeBox = addCombo (b + "Place", eq::placementNames);

        dynButton = addPill ("DINAMICO");
        dynButton->setTooltip ("La banda actua solo cuando su zona supera el umbral");
        buttonAttachments.push_back (std::make_unique<ButtonAttachment> (processor.apvts, b + "Dyn", *dynButton));
        threshKnob = addKnob (b + "Thresh", "UMBRAL", formatDb);
        rangeKnob  = addKnob (b + "Range", "RANGO", formatGain);

        auto del = std::make_unique<juce::TextButton> ("BORRAR");
        deleteButton = del.get();
        deleteButton->setColour (juce::TextButton::buttonColourId, juce::Colour (0xff171b26));
        deleteButton->setColour (juce::TextButton::textColourOffId, textDim);
        deleteButton->onClick = [this, b]
        {
            wv::setParamGesture (processor.apvts, b + "On", 0.0f);
            // Asíncrono: este botón se destruye al cambiar de banda.
            juce::Component::SafePointer<BandPanel> safe (this);
            juce::MessageManager::callAsync ([safe]
            {
                if (safe != nullptr && safe->onBandDeleted)
                    safe->onBandDeleted();
            });
        };
        addAndMakeVisible (deleteButton);
        controls.push_back (std::move (del));
    }

    resized();
    repaint();
}

void BandPanel::tick()
{
    if (! sources::isUser (source))
        return;

    const auto band = processor.readBands()[(size_t) source];
    const float dynAlpha = band.dynamic && band.hasGain() ? 1.0f : 0.3f;
    for (auto* k : { threshKnob, rangeKnob })
        if (k != nullptr && ! juce::exactlyEqual (k->getAlpha(), dynAlpha))
            k->setAlpha (dynAlpha);
    if (slopeBox != nullptr)
        slopeBox->setEnabled (band.isCut());
    if (gainKnob != nullptr)
        gainKnob->setAlpha (band.hasGain() ? 1.0f : 0.3f);
}

void BandPanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, b.getY(), wl::colours::panel, 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (b, 10.0f, 1.0f);

    if (source < 0)
    {
        g.setColour (textDim);
        g.setFont (wl::font (12.0f, true));
        g.drawText ("Selecciona un punto del grafico o haz doble clic para crear una banda", b, juce::Justification::centred);
        return;
    }

    const auto c = wv::sourceColour (source);
    g.setColour (c);
    g.fillEllipse (14.0f, 14.0f, 10.0f, 10.0f);
    g.setFont (wl::font (13.0f, true));
    g.setColour (text);
    g.drawText (WareVocalEQProcessor::sourceName (source), juce::Rectangle<float> (30.0f, 8.0f, 120.0f, 22.0f), juce::Justification::centredLeft);

    if (sources::isUser (source))
    {
        g.setColour (edge);
        g.drawVerticalLine (452, 40.0f, b.getBottom() - 10.0f);
        g.setFont (wl::font (9.5f));
        g.setColour (textDim);
        g.drawFittedText ("Actua solo cuando la zona supera el UMBRAL; RANGO es cuanto sube o baja como maximo.",
                          juce::Rectangle<int> (464, 76, 112, 90), juce::Justification::topLeft, 6);
    }
}

void BandPanel::resized()
{
    if (onButton != nullptr)   onButton->setBounds (156, 8, 64, 24);
    if (soloButton != nullptr) soloButton->setBounds (226, 8, 74, 24);
    if (deleteButton != nullptr) deleteButton->setBounds (getWidth() - 96, 8, 84, 24);

    int y = 44;
    for (auto* box : { typeBox, slopeBox, placeBox })
        if (box != nullptr)
        {
            box->setBounds (12, y, 150, 26);
            y += 34;
        }

    int x = 176;
    for (auto* k : { freqKnob, gainKnob, qKnob })
        if (k != nullptr)
        {
            k->setBounds (x, 36, 88, 136);
            x += 90;
        }

    if (dynButton != nullptr)  dynButton->setBounds (464, 42, 112, 26);
    if (threshKnob != nullptr) threshKnob->setBounds (584, 36, 88, 136);
    if (rangeKnob != nullptr)  rangeKnob->setBounds (672, 36, 88, 136);
}

//==============================================================================
VocalView::VocalView (WareVocalEQProcessor& p)
    : eqProcessor (p),
      modeControl (*p.apvts.getParameter ("uiMode"), { "Simple", "Avanzado" }, cyan),
      modeAttachment (*p.apvts.getParameter ("uiMode"), [this] (float v) { advancedMode = v > 0.5f; resized(); repaint(); }),
      zeroLatencyWatcher (*p.apvts.getParameter ("zeroLatency"), [this] (float) { repaint (0, 30, 400, 26); }),
      lowCut  (p.apvts, "lowCutFreq",  "LOW CUT",  juce::Colour (0xffc9d2e3), formatFreq),
      highCut (p.apvts, "highCutFreq", "HIGH CUT", juce::Colour (0xffc9d2e3), formatFreq),
      clean   (p.apvts, "clean",       "LIMPIEZA", red,    formatPercent),
      mud     (p.apvts, "mudGain",     "MUD",      amber,  formatGain),
      harsh   (p.apvts, "harshGain",   "HARSH",    orange, formatGain),
      output  (p.apvts, "output",      "OUTPUT",   cyan,   formatGain)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    addAndMakeVisible (modeControl);

    zeroLatencyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (eqProcessor.apvts, "zeroLatency", zeroLatencyButton);
    zeroLatencyButton.setTooltip ("Apagado: fase lineal (sin distorsion de fase, ~43 ms de latencia compensada por el DAW). "
                                  "Encendido: fase minima, latencia 0 (ideal para grabar).");
    addAndMakeVisible (zeroLatencyButton);

    perfButton.setToggleState (eqProcessor.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { eqProcessor.performanceMode = perfButton.getToggleState(); };
    perfButton.setTooltip ("Modo para PCs lentos: analizador mas liviano y 30 fps (no cambia el sonido)");
    addAndMakeVisible (perfButton);

    graph.onSelect = [this] (int s) { graph.setSelected (s); bandPanel.setSource (s); };
    bandPanel.onBandDeleted = [this] { graph.onSelect (-1); };
    addAndMakeVisible (graph);
    addAndMakeVisible (bandPanel);
    addAndMakeVisible (autoButton);
    autoButton.onFinished = [this] { summary = eqProcessor.getAnalysisSummary(); repaint(); };
    summary = eqProcessor.getAnalysisSummary();

    lowCut.setTooltip ("Corta los graves por debajo de esta frecuencia (ruido, golpes, retumbe)");
    highCut.setTooltip ("Corta los agudos residuales por encima de esta frecuencia");
    clean.setTooltip ("Cuanto recortan las frecuencias molestas que encontro AUTO LIMPIEZA");
    mud.setTooltip ("Barro / encajonado (frecuencia ajustada por AUTO LIMPIEZA)");
    harsh.setTooltip ("Aspereza / estridencia (frecuencia ajustada por AUTO LIMPIEZA)");

    for (auto* k : { &lowCut, &highCut, &clean, &mud, &harsh, &output })
        addAndMakeVisible (k);

    modeAttachment.sendInitialUpdate();
    setSize (baseWidth, baseHeight);
}

VocalView::~VocalView()
{
    eqProcessor.soloSource = -1;
    setLookAndFeel (nullptr);
}

bool VocalView::isAdvanced() const
{
    return advancedMode;
}

void VocalView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (red.withAlpha (0.07f), 90.0f, 28.0f, red.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (red, 18.0f, 0.0f, orange, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("VOCAL EQ", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    const bool zero = eqProcessor.apvts.getRawParameterValue ("zeroLatency")->load() > 0.5f;
    g.drawText (juce::String (zero ? "FASE MINIMA" : "FASE LINEAL") + "  |  LATENCIA " + juce::String (eqProcessor.getLatencyMs(), 1) + " ms",
                juce::Rectangle<float> (19.0f, 36.0f, 320.0f, 14.0f), juce::Justification::centredLeft);

    // Panel inferior
    const bool adv = isAdvanced();
    auto bottom = adv ? juce::Rectangle<float> (16.0f, 466.0f, 172.0f, 178.0f) : juce::Rectangle<float> (16.0f, 404.0f, 948.0f, 240.0f);
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, bottom.getY(), wl::colours::panel, 0.0f, bottom.getBottom(), false));
    g.fillRoundedRectangle (bottom, 10.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (bottom.reduced (0.5f), 10.0f, 1.0f);

    if (! adv)
    {
        g.setColour (summary.isNotEmpty() ? text.withAlpha (0.85f) : textDim);
        g.setFont (wl::font (11.5f));
        g.drawFittedText (summary.isNotEmpty() ? summary
                                               : juce::String ("Pulsa AUTO LIMPIEZA y reproduce la voz: el plugin encuentra las frecuencias molestas, "
                                                               "las recorta y ajusta los cortes de graves y agudos."),
                          juce::Rectangle<int> (32, 496, 220, 136), juce::Justification::topLeft, 8);

        g.setColour (edge);
        g.drawVerticalLine (266, 420.0f, 628.0f);
    }
}

void VocalView::resized()
{
    modeControl.setBounds (380, 15, 200, 30);
    zeroLatencyButton.setBounds (700, 17, 128, 26);
    perfButton.setBounds (840, 17, 124, 26);

    const bool adv = isAdvanced();
    graph.setAdvanced (adv);
    bandPanel.setVisible (adv);
    for (auto* k : { &lowCut, &highCut, &clean, &mud, &harsh })
        k->setVisible (! adv);

    if (adv)
    {
        graph.setBounds (16, 64, 948, 392);
        bandPanel.setBounds (196, 466, 768, 178);
        autoButton.setBounds (26, 478, 152, 54);
        output.setBounds (40, 536, 124, 104);
    }
    else
    {
        graph.setBounds (16, 64, 948, 330);
        autoButton.setBounds (30, 420, 222, 64);
        const int w = 112;
        wl::Knob* knobs[] = { &lowCut, &highCut, &clean, &mud, &harsh, &output };
        for (int i = 0; i < 6; ++i)
            knobs[i]->setBounds (282 + i * w, 424, w, 196);
    }
}

//==============================================================================
WareVocalEQEditor::WareVocalEQEditor (WareVocalEQProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (VocalView::baseWidth * 3 / 4, VocalView::baseHeight * 3 / 4,
                     VocalView::baseWidth * 2, VocalView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) VocalView::baseWidth / VocalView::baseHeight);
    setSize (VocalView::baseWidth, VocalView::baseHeight);
}

void WareVocalEQEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareVocalEQEditor::resized()
{
    view.setBounds (0, 0, VocalView::baseWidth, VocalView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) VocalView::baseWidth));
}
