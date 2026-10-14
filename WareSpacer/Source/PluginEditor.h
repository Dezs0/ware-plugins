#pragma once

#include "PluginProcessor.h"
#include "SpacerUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class SpacerView : public juce::Component
{
public:
    static constexpr int baseWidth = 900, baseHeight = 596;

    explicit SpacerView (WareSpacerProcessor&);
    ~SpacerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showGuide (bool show);

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    WareSpacerProcessor& spacer;
    wl::WareLookAndFeel lookAndFeel;

    we::GuideButton guideButton;
    we::SidechainStatus status { spacer };
    we::SpectrumView spectrum { spacer };
    wl::Knob amount, range, attack, release, low, high, pan;
    wl::PillButton listenButton { "ESCUCHAR", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> listenAttachment;
    we::HelpBar help;
    we::SidechainGuide guide;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpacerView)
};

class WareSpacerEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareSpacerEditor (WareSpacerProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    SpacerView& getView() { return view; }

private:
    SpacerView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareSpacerEditor)
};
