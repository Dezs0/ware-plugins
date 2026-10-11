#pragma once

#include "PluginProcessor.h"
#include "ArmoniaUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class ArmoniaView : public juce::Component
{
public:
    static constexpr int baseWidth = 900, baseHeight = 572;

    explicit ArmoniaView (WareArmoniaProcessor&);
    ~ArmoniaView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    WareArmoniaProcessor& armonia;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox styleBox;
    wl::SegmentedControl keyControl, scaleControl;
    wa::NoteView noteView { armonia };

    juce::ComboBox voiceBox[2];
    std::unique_ptr<ComboAttachment> voiceAttachment[2];
    wl::Knob level1, level2, width, humanize;
    wl::PillButton soloButton { "SOLO ARMONIAS", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> soloAttachment;
    wa::HelpBar help;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArmoniaView)
};

class WareArmoniaEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareArmoniaEditor (WareArmoniaProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ArmoniaView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareArmoniaEditor)
};
