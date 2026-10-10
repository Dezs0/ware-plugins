#pragma once

#include "PluginProcessor.h"
#include "MasterUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class MasterView : public juce::Component
{
public:
    static constexpr int baseWidth = 960, baseHeight = 640;

    explicit MasterView (WareMasterProcessor&);
    ~MasterView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void updateCustomState();

    WareMasterProcessor& master;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox targetBox;
    std::unique_ptr<ComboAttachment> targetAttachment;
    wl::PillButton perfButton { "PERFORMANCE", wl::colours::green };

    wm::LoudnessHistory history { master };
    wm::LoudnessScale scale { master };
    wm::ReadoutPanel readouts { master };
    wm::StatusBar status { master };

    wl::Knob loudness, glue, low, high, width, customLufs, customTp;
    wm::AutoMasterButton autoButton { master };
    wl::PillButton compareButton { "COMPARAR", wl::colours::amber };
    std::unique_ptr<ButtonAttachment> compareAttachment;
    wl::PillButton tpSafeButton { "TRUE PEAK SEGURO", wl::colours::green };
    std::unique_ptr<ButtonAttachment> tpSafeAttachment;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterView)
};

class WareMasterEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareMasterEditor (WareMasterProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    MasterView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareMasterEditor)
};
