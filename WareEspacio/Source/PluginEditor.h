#pragma once

#include "PluginProcessor.h"
#include "EspacioUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class EspacioView : public juce::Component
{
public:
    static constexpr int baseWidth = 900, baseHeight = 596;

    explicit EspacioView (WareEspacioProcessor&);
    ~EspacioView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showGuide (bool show);

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    WareEspacioProcessor& espacio;
    wl::WareLookAndFeel lookAndFeel;

    we::GuideButton guideButton;
    we::SidechainStatus status { espacio };
    we::SpectrumView spectrum { espacio };
    wl::Knob amount, range, attack, release, low, high;
    wl::PillButton listenButton { "ESCUCHAR SIDECHAIN", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> listenAttachment;
    we::HelpBar help;
    we::SidechainGuide guide;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EspacioView)
};

class WareEspacioEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareEspacioEditor (WareEspacioProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    EspacioView& getView() { return view; }

private:
    EspacioView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareEspacioEditor)
};
