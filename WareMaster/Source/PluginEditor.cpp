#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatDb (double v)      { return std::abs (v) < 0.05 ? juce::String ("0.0 dB") : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; }
    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
    juce::String formatLufs (double v)    { return juce::String (v, 1) + " LUFS"; }
    juce::String formatTp (double v)      { return juce::String (v, 1) + " dBTP"; }
}

MasterView::MasterView (WareMasterProcessor& p)
    : master (p),
      loudness   (p.apvts, "gain",       "LOUDNESS",  cyan,   formatDb),
      glue       (p.apvts, "glue",       "GLUE",      amber,  formatPercent),
      low        (p.apvts, "low",        "LOW",       orange, formatDb),
      high       (p.apvts, "high",       "HIGH",      orange, formatDb),
      width      (p.apvts, "width",      "WIDTH",     violet, formatPercent),
      customLufs (p.apvts, "customLufs", "OBJETIVO",  green,  formatLufs),
      customTp   (p.apvts, "customTp",   "TRUE PEAK", green,  formatTp)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    for (int i = 0; i < (int) WareMasterProcessor::targets.size(); ++i)
        targetBox.addItem (WareMasterProcessor::targets[(size_t) i].menuName, i + 1);
    targetAttachment = std::make_unique<ComboAttachment> (master.apvts, "target", targetBox);
    targetBox.onChange = [this] { updateCustomState(); };
    tpSafeButton.onStateChange = [this] { repaint (0, 30, 340, 26); };
    addAndMakeVisible (targetBox);

    perfButton.setToggleState (master.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { master.performanceMode = perfButton.getToggleState(); };
    perfButton.setTooltip ("Modo para PCs lentos: la interfaz se refresca a 30 fps (no cambia el sonido)");
    addAndMakeVisible (perfButton);

    addAndMakeVisible (history);
    addAndMakeVisible (scale);
    addAndMakeVisible (readouts);
    addAndMakeVisible (status);

    for (auto* k : { &loudness, &glue, &low, &high, &width, &customLufs, &customTp })
        addAndMakeVisible (k);

    loudness.setTooltip ("Volumen del master. Ajustalo hasta entrar en la zona verde, o usa AUTO MASTER");
    glue.setTooltip ("Compresion suave que une la mezcla");
    low.setTooltip ("Graves (120 Hz)");
    high.setTooltip ("Brillo (10 kHz)");
    width.setTooltip ("Anchura estereo: 100% = original");

    addAndMakeVisible (autoButton);
    compareAttachment = std::make_unique<ButtonAttachment> (master.apvts, "compare", compareButton);
    compareButton.setTooltip ("Escucha el original al MISMO volumen que el master, para comparar honestamente");
    addAndMakeVisible (compareButton);

    tpSafeAttachment = std::make_unique<ButtonAttachment> (master.apvts, "tpSafe", tpSafeButton);
    tpSafeButton.setTooltip ("Encendido: garantiza los picos bajo el maximo (1.6 ms de anticipacion, el DAW la compensa). "
                             "Apagado: latencia 0, con protector de picos aproximado.");
    addAndMakeVisible (tpSafeButton);

    updateCustomState();
    setSize (baseWidth, baseHeight);
}

MasterView::~MasterView()
{
    setLookAndFeel (nullptr);
}

void MasterView::updateCustomState()
{
    const bool custom = targetBox.getSelectedId() - 1 == WareMasterProcessor::customTargetIndex;
    for (auto* k : { &customLufs, &customTp })
    {
        k->setEnabled (custom);
        k->setAlpha (custom ? 1.0f : 0.3f);
    }
}

void MasterView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();

    g.setGradientFill (juce::ColourGradient (green.withAlpha (0.07f), 90.0f, 28.0f, green.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (cyan, 18.0f, 0.0f, green, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("MASTER", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("MASTERIZACION RAPIDA POR LUFS  |  LATENCIA " + juce::String (master.getLatencyMs(), 1) + " ms",
                juce::Rectangle<float> (19.0f, 36.0f, 320.0f, 14.0f), juce::Justification::centredLeft);

    g.setFont (wl::font (10.0f, true));
    g.setColour (textDim);
    g.drawText ("OBJETIVO", juce::Rectangle<float> (300.0f, 14.0f, 70.0f, 30.0f), juce::Justification::centredLeft);

    // Panel de controles
    auto controls = juce::Rectangle<float> (16.0f, 442.0f, 928.0f, 182.0f);
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, controls.getY(), wl::colours::panel, 0.0f, controls.getBottom(), false));
    g.fillRoundedRectangle (controls, 10.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (controls.reduced (0.5f), 10.0f, 1.0f);

    auto sectionTitle = [&] (const juce::String& t, float x, float w)
    {
        g.setFont (wl::font (10.0f, true));
        g.setColour (textDim);
        g.drawText (t, juce::Rectangle<float> (x, 450.0f, w, 14.0f), juce::Justification::centred);
    };
    sectionTitle ("VOLUMEN", 28.0f, 280.0f);
    sectionTitle ("TONO Y CARACTER", 330.0f, 368.0f);
    sectionTitle ("OBJETIVO PERSONALIZADO", 726.0f, 200.0f);

    g.setColour (edge);
    for (float x : { 316.0f, 714.0f })
        g.drawVerticalLine ((int) x, 458.0f, 612.0f);
}

void MasterView::resized()
{
    targetBox.setBounds (370, 15, 300, 30);
    perfButton.setBounds (824, 17, 120, 26);

    history.setBounds (16, 64, 600, 300);
    scale.setBounds (628, 64, 92, 300);
    readouts.setBounds (732, 64, 212, 300);
    status.setBounds (16, 374, 928, 60);

    loudness.setBounds (28, 466, 124, 150);
    autoButton.setBounds (164, 478, 140, 52);
    compareButton.setBounds (164, 542, 140, 28);
    tpSafeButton.setBounds (164, 580, 140, 28);

    const int knobW = 92;
    wl::Knob* tone[] = { &glue, &low, &high, &width };
    for (int i = 0; i < 4; ++i)
        tone[i]->setBounds (330 + i * knobW, 470, knobW, 140);

    customLufs.setBounds (730, 470, knobW, 140);
    customTp.setBounds (830, 470, knobW, 140);
}

//==============================================================================
WareMasterEditor::WareMasterEditor (WareMasterProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (MasterView::baseWidth * 3 / 4, MasterView::baseHeight * 3 / 4,
                     MasterView::baseWidth * 2, MasterView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) MasterView::baseWidth / MasterView::baseHeight);
    setSize (MasterView::baseWidth, MasterView::baseHeight);
}

void WareMasterEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareMasterEditor::resized()
{
    view.setBounds (0, 0, MasterView::baseWidth, MasterView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) MasterView::baseWidth));
}
