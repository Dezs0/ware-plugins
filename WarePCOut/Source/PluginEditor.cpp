#include "PluginEditor.h"

using namespace wl;

//==============================================================================
void PCMeter::tick()
{
    bool changed = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float peak = bridge.takePeak (ch);
        const float target = juce::jmax (peak, level[ch] * 0.9f);
        if (std::abs (target - level[ch]) > 0.0005f)
        {
            level[ch] = target;
            changed = true;
        }
    }

    if (changed)
        repaint();
}

void PCMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    const float barH = (b.getHeight() - 6.0f) * 0.5f;

    for (int ch = 0; ch < 2; ++ch)
    {
        auto bar = b.removeFromTop (barH);
        b.removeFromTop (6.0f);

        g.setColour (juce::Colour (0xff10131b));
        g.fillRoundedRectangle (bar, 3.0f);

        const float db = juce::Decibels::gainToDecibels (level[ch], -60.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        auto fill = bar.withWidth (bar.getWidth() * frac);

        g.setGradientFill (juce::ColourGradient (colours::cyan, bar.getX(), 0.0f,
                                                 level[ch] >= 0.99f ? colours::red : colours::violet,
                                                 bar.getRight(), 0.0f, false));
        g.fillRoundedRectangle (fill, 3.0f);
    }
}

//==============================================================================
WarePCOutEditor::WarePCOutEditor (WarePCOutProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      volume (p.state, "volume", "VOLUMEN PC", colours::cyan,
              [] (double v) { return v <= -59.9 ? juce::String ("MUTE")
                                                : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; }),
      activeAttachment (p.state, "active", activeButton),
      lowLatencyAttachment (p.state, "lowlatency", lowLatencyButton),
      meter (p.getBridge())
{
    setLookAndFeel (&lookAndFeel);

    deviceBox.setTooltip (juce::String::fromUTF8 ("Por dónde sale la copia del audio"));
    deviceBox.onChange = [this]
    {
        const int id = deviceBox.getSelectedId();
        proc.setChosenDevice (id <= 1 ? juce::String() : shownNames[id - 2]);
    };

    addAndMakeVisible (deviceBox);
    addAndMakeVisible (volume);
    addAndMakeVisible (activeButton);
    addAndMakeVisible (lowLatencyButton);
    lowLatencyButton.setTooltip (juce::String::fromUTF8 ("Menos retraso en la salida PC. Si se corta, el plugin agrega margen solo."));
    lowLatencyButton.onClick = [this] { proc.refreshDevice(); };
    addAndMakeVisible (meter);

    refreshDeviceList();
    timerCallback();
    startTimerHz (4);

    setSize (440, 300);
}

WarePCOutEditor::~WarePCOutEditor()
{
    setLookAndFeel (nullptr);
}

void WarePCOutEditor::refreshDeviceList()
{
    shownNames = proc.getOutputDeviceNames();
    auto chosen = proc.getChosenDevice();

    // Si el dispositivo guardado no está conectado, se muestra igual para no perder la elección.
    if (chosen.isNotEmpty() && ! shownNames.contains (chosen))
        shownNames.add (chosen);

    deviceBox.clear (juce::dontSendNotification);
    deviceBox.addItem (juce::String::fromUTF8 ("Automático (salida del computador)"), 1);
    for (int i = 0; i < shownNames.size(); ++i)
        deviceBox.addItem (shownNames[i], i + 2);

    const int idx = shownNames.indexOf (chosen);
    deviceBox.setSelectedId (chosen.isEmpty() || idx < 0 ? 1 : idx + 2, juce::dontSendNotification);
}

void WarePCOutEditor::timerCallback()
{
    auto names = proc.getOutputDeviceNames();
    if (names != shownNames && ! deviceBox.isPopupActive())
    {
        auto withChosen = names;
        if (proc.getChosenDevice().isNotEmpty() && ! names.contains (proc.getChosenDevice()))
            withChosen.add (proc.getChosenDevice());
        if (withChosen != shownNames)
            refreshDeviceList();
    }

    const auto open = proc.getOpenDeviceName();
    juce::String text;

    if (open.isNotEmpty())
    {
        auto& bridge = proc.getBridge();
        const auto sep = juce::String::fromUTF8 ("   \xc2\xb7   ");
        text = "Sonando en: " + open + sep
             + juce::String (bridge.getDeviceRate() / 1000.0, 1) + " kHz" + sep
             + juce::String (juce::roundToInt (bridge.getLatencyMs())) + " ms";
    }
    else
    {
        text = proc.getLastError().isNotEmpty() ? proc.getLastError() : juce::String ("Buscando salida...");
    }

    if (text != statusText || connected != open.isNotEmpty())
    {
        statusText = text;
        connected = open.isNotEmpty();
        repaint();
    }
}

void WarePCOutEditor::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (colours::bg1, 0.0f, 0.0f, colours::bg0, 0.0f, b.getBottom(), false));
    g.fillAll();

    auto header = b.removeFromTop (52.0f).reduced (18.0f, 0.0f);
    g.setFont (font (19.0f, true));
    g.setColour (colours::text);
    g.drawText ("WARE", header.removeFromLeft (64.0f), juce::Justification::centredLeft);
    g.setColour (colours::cyan);
    g.drawText ("PC OUT", header, juce::Justification::centredLeft);

    g.setFont (font (10.5f));
    g.setColour (colours::textDim);
    g.drawText ("copia del master a otra salida", header, juce::Justification::centredRight);

    g.setColour (colours::edge);
    g.drawHorizontalLine (52, 18.0f, b.getRight() - 18.0f);

    g.setFont (font (10.5f, true));
    g.setColour (colours::textDim);
    g.drawText ("SALIDA", 18, 64, 200, 14, juce::Justification::centredLeft);
    g.drawText ("NIVEL", 150, 168, 200, 14, juce::Justification::centredLeft);

    // Estado
    auto status = juce::Rectangle<float> (18.0f, (float) getHeight() - 38.0f, (float) getWidth() - 36.0f, 24.0f);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (status, 6.0f);
    const auto led = connected ? colours::green : colours::amber;
    auto dot = juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ status.getX() + 13.0f, status.getCentreY() });
    g.setColour (led.withAlpha (0.3f));
    g.fillEllipse (dot.expanded (3.0f));
    g.setColour (led);
    g.fillEllipse (dot);
    g.setFont (font (11.5f));
    g.setColour (colours::text);
    g.drawFittedText (statusText, status.withTrimmedLeft (26.0f).withTrimmedRight (8.0f).toNearestInt(),
                      juce::Justification::centredLeft, 1);
}

void WarePCOutEditor::resized()
{
    deviceBox.setBounds (18, 82, getWidth() - 36, 30);
    volume.setBounds (22, 122, 110, 130);
    activeButton.setBounds (150, 132, 128, 26);
    lowLatencyButton.setBounds (288, 132, getWidth() - 306, 26);
    meter.setBounds (150, 186, getWidth() - 168, 36);
}
