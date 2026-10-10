#pragma once

#include "PluginProcessor.h"
#include "ReverbUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class ReverbView : public juce::Component
{
public:
    static constexpr int baseWidth = 900, baseHeight = 580;

    explicit ReverbView (WareReverbProcessor&);
    ~ReverbView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    WareReverbProcessor& reverb;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox styleBox;
    wl::PillButton perfButton { "PERFORMANCE", wl::colours::green };

    wr::ReverbScope scope { reverb };
    wl::Knob mix, decay, predelay, dark, width, duck, lowCut;
    wl::PillButton wetOnlyButton { "SOLO REVERB", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> wetOnlyAttachment;
    wr::HelpBar help;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverbView)
};

class WareReverbEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareReverbEditor (WareReverbProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    ReverbView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareReverbEditor)
};
