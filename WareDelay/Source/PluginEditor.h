#pragma once

#include "PluginProcessor.h"
#include "DelayUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class DelayView : public juce::Component
{
public:
    static constexpr int baseWidth = 900, baseHeight = 580;

    explicit DelayView (WareDelayProcessor&);
    ~DelayView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void tick();

    WareDelayProcessor& delay;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox styleBox;
    wl::PillButton perfButton { "PERFORMANCE", wl::colours::green };

    wd::EchoView echoView { delay };
    wl::SegmentedControl timeControl;
    wl::Knob echo, feedback, dark, width, duck, dirt, bpm;
    wl::PillButton wetOnlyButton { "SOLO ECO", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> wetOnlyAttachment;
    wd::HelpBar help;

    // Lo que muestra la línea de tiempo (se repinta solo si cambia).
    float shownBpm = 0.0f, shownMs = 0.0f;
    bool shownHost = false;
    int shownDivision = -1;

    juce::TooltipWindow tooltips { this, 600 };
    juce::VBlankAttachment vblank { this, [this] { tick(); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DelayView)
};

class WareDelayEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareDelayEditor (WareDelayProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    DelayView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareDelayEditor)
};
