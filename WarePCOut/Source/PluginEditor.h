#pragma once

#include "PluginProcessor.h"
#include "WareUI.h"

// Medidor estéreo de lo que está saliendo por el PC.
class PCMeter : public juce::Component
{
public:
    explicit PCMeter (OutputBridge& b) : bridge (b) {}

    void paint (juce::Graphics&) override;

private:
    void tick();

    OutputBridge& bridge;
    float level[2] {};
    juce::VBlankAttachment vblank { this, [this] { tick(); } };
};

class WarePCOutEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit WarePCOutEditor (WarePCOutProcessor&);
    ~WarePCOutEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshDeviceList();

    WarePCOutProcessor& proc;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox deviceBox;
    juce::StringArray shownNames;

    wl::Knob volume;
    wl::PillButton activeButton { "SALIDA PC", wl::colours::green };
    juce::AudioProcessorValueTreeState::ButtonAttachment activeAttachment;
    wl::PillButton lowLatencyButton { "BAJA LATENCIA", wl::colours::amber };
    juce::AudioProcessorValueTreeState::ButtonAttachment lowLatencyAttachment;
    PCMeter meter;

    juce::String statusText;
    bool connected = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WarePCOutEditor)
};
