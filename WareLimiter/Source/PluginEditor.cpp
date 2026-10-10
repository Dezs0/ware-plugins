#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatDb (double v)     { return juce::String (v, 1) + " dB"; }
    juce::String formatPlusDb (double v) { return (v > 0.005 ? "+" : "") + juce::String (v, 1) + " dB"; }
    juce::String formatPercent (double v) { return juce::String (juce::roundToInt (v)) + "%"; }
    juce::String formatRatio (double v)  { return juce::String (v, v < 10.0 ? 1 : 0) + ":1"; }
    juce::String formatHz (double v)     { return v <= 20.5 ? juce::String ("OFF") : juce::String (juce::roundToInt (v)) + " Hz"; }

    juce::String formatMs (double v)
    {
        if (v >= 1000.0) return juce::String (v / 1000.0, 2) + " s";
        if (v >= 100.0)  return juce::String (juce::roundToInt (v)) + " ms";
        if (v >= 10.0)   return juce::String (v, 1) + " ms";
        return juce::String (v, 2) + " ms";
    }
}

MainView::MainView (WareLimiterProcessor& p)
    : limiter (p),
      threshold   (p.apvts, "threshold",   "THRESHOLD", amber, formatDb),
      ratio       (p.apvts, "ratio",       "RATIO",     amber, formatRatio),
      attack      (p.apvts, "attack",      "ATTACK",    amber, formatMs),
      compRelease (p.apvts, "compRelease", "RELEASE",   amber, formatMs),
      knee        (p.apvts, "knee",        "KNEE",      amber, formatDb),
      makeup      (p.apvts, "makeup",      "MAKEUP",    amber, formatPlusDb),
      compMix     (p.apvts, "compMix",     "MIX",       amber, formatPercent),
      scHpf       (p.apvts, "scHpf",       "SC HPF",    amber, formatHz),
      satType     (*p.apvts.getParameter ("satType"), { "Soft", "Warm", "Hard" }, orange),
      drive       (p.apvts, "drive",       "DRIVE",     orange, formatPlusDb),
      satMix      (p.apvts, "satMix",      "MIX",       orange, formatPercent),
      gain        (p.apvts, "gain",        "INPUT GAIN", cyan, formatPlusDb),
      ceiling     (p.apvts, "ceiling",     "CEILING",   cyan, formatDb),
      limRelease  (p.apvts, "release",     "RELEASE",   cyan, formatMs)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    for (int i = 0; i < limiter.getNumPrograms(); ++i)
        presetBox.addItem (limiter.getProgramName (i), i + 1);
    presetBox.setSelectedId (limiter.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { limiter.setCurrentProgram (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);

    perfButton.setToggleState (limiter.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { limiter.performanceMode = perfButton.getToggleState(); };
    perfButton.setTooltip ("Modo para PCs lentos: la interfaz se refresca a 30 fps (no cambia el sonido)");
    perfButton.setClickingTogglesState (true);
    addAndMakeVisible (perfButton);

    addAndMakeVisible (deltaButton);
    addAndMakeVisible (linkButton);
    addAndMakeVisible (visualizer);
    addAndMakeVisible (meters);

    addAndMakeVisible (compPanel);
    addAndMakeVisible (satPanel);
    addAndMakeVisible (limPanel);

    compPanel.addAndMakeVisible (compPower);
    compPanel.addAndMakeVisible (transferCurve);
    compPanel.addAndMakeVisible (compAuto);
    for (auto* k : { &threshold, &ratio, &attack, &compRelease, &knee, &makeup, &compMix, &scHpf })
        compPanel.addAndMakeVisible (k);

    satPanel.addAndMakeVisible (satPower);
    satPanel.addAndMakeVisible (satType);
    satPanel.addAndMakeVisible (drive);
    satPanel.addAndMakeVisible (satMix);

    limPanel.addAndMakeVisible (gain);
    limPanel.addAndMakeVisible (ceiling);
    limPanel.addAndMakeVisible (limRelease);
    limPanel.addAndMakeVisible (limAuto);

    auto attach = [this] (const char* id, juce::Button& b)
    {
        buttonAttachments.push_back (std::make_unique<ButtonAttachment> (limiter.apvts, id, b));
    };

    attach ("delta",    deltaButton);
    attach ("link",     linkButton);
    attach ("compOn",   compPower);
    attach ("satOn",    satPower);
    attach ("compAuto", compAuto);
    attach ("limAuto",  limAuto);

    deltaButton.setTooltip ("Escucha solo lo que el plugin quita");
    linkButton.setTooltip ("Misma reducción de ganancia en ambos canales");

    setSize (baseWidth, baseHeight);
}

MainView::~MainView()
{
    setLookAndFeel (nullptr);
}

void MainView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();

    // Brillo sutil detrás del logo
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.08f), 90.0f, 28.0f,
                                             cyan.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (cyan, 18.0f, 0.0f, violet, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("LIMITER", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 200.0f, 30.0f), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("COMPRESSOR  /  SATURATION  /  LIMITER", juce::Rectangle<float> (19.0f, 36.0f, 300.0f, 14.0f),
                juce::Justification::centredLeft);

    // Insignia de latencia con LED pulsante
    const float pulse = 0.5f + 0.5f * std::sin (pulsePhase);
    g.setColour (green.withAlpha (0.08f));
    g.fillRoundedRectangle (badgeArea, 12.0f);
    g.setColour (green.withAlpha (0.35f));
    g.drawRoundedRectangle (badgeArea, 12.0f, 1.0f);
    auto led = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ badgeArea.getX() + 14.0f, badgeArea.getCentreY() });
    g.setColour (green.withAlpha (0.25f * pulse));
    g.fillEllipse (led.expanded (4.0f * pulse));
    g.setColour (green);
    g.fillEllipse (led);
    g.setFont (wl::font (10.0f, true));
    g.drawText ("0 ms LATENCY", badgeArea.withTrimmedLeft (24.0f), juce::Justification::centredLeft);
}

void MainView::resized()
{
    presetBox.setBounds (300, 15, 232, 28);
    perfButton.setBounds (544, 16, 120, 26);
    deltaButton.setBounds (796, 16, 80, 26);
    linkButton.setBounds (884, 16, 80, 26);

    visualizer.setBounds (16, 64, 748, 300);
    meters.setBounds (776, 64, 188, 300);

    compPanel.setBounds (16, 376, 460, 248);
    satPanel.setBounds (488, 376, 200, 248);
    limPanel.setBounds (700, 376, 264, 248);

    // Compresor
    compPower.setBounds (compPanel.getWidth() - 54, 8, 40, 20);
    transferCurve.setBounds (14, 44, 132, 140);
    compAuto.setBounds (14, 196, 132, 28);

    const int knobW = 73, knobH = 98, gridX = 156;
    wl::Knob* grid[] = { &threshold, &ratio, &attack, &compRelease, &knee, &makeup, &compMix, &scHpf };
    for (int i = 0; i < 8; ++i)
        grid[i]->setBounds (gridX + (i % 4) * knobW, 40 + (i / 4) * (knobH + 4), knobW, knobH);

    // Saturación
    satPower.setBounds (satPanel.getWidth() - 54, 8, 40, 20);
    satType.setBounds (14, 46, 172, 28);
    drive.setBounds (8, 86, 92, 140);
    satMix.setBounds (100, 86, 92, 140);

    // Limitador
    gain.setBounds (12, 40, 120, 116);
    ceiling.setBounds (132, 40, 120, 116);
    limRelease.setBounds (16, 160, 96, 84);
    limAuto.setBounds (128, 190, 116, 28);
}

//==============================================================================
WareLimiterEditor::WareLimiterEditor (WareLimiterProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (MainView::baseWidth * 3 / 4, MainView::baseHeight * 3 / 4,
                     MainView::baseWidth * 2, MainView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) MainView::baseWidth / MainView::baseHeight);
    setSize (MainView::baseWidth, MainView::baseHeight);
}

void WareLimiterEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareLimiterEditor::resized()
{
    view.setBounds (0, 0, MainView::baseWidth, MainView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) MainView::baseWidth));
}
