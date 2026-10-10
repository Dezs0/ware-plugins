#pragma once

#include "PluginProcessor.h"
#include "VocalUI.h"

// Controles de la banda seleccionada (modo avanzado).
class BandPanel : public juce::Component
{
public:
    explicit BandPanel (WareVocalEQProcessor&);
    ~BandPanel() override;

    void setSource (int s);
    int getSource() const { return source; }
    std::function<void()> onBandDeleted;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    void clearControls();
    juce::ComboBox* addCombo (const juce::String& paramId, const juce::StringArray& items);
    wl::Knob* addKnob (const juce::String& paramId, const juce::String& title, wl::Knob::Formatter);

    WareVocalEQProcessor& processor;
    int source = -1;

    std::vector<std::unique_ptr<juce::Component>> controls;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;
    std::vector<std::unique_ptr<ComboAttachment>> comboAttachments;

    wl::PillButton* onButton = nullptr;
    wl::PillButton* dynButton = nullptr;
    wl::PillButton* soloButton = nullptr;
    juce::TextButton* deleteButton = nullptr;
    juce::ComboBox* typeBox = nullptr;
    juce::ComboBox* slopeBox = nullptr;
    juce::ComboBox* placeBox = nullptr;
    wl::Knob* freqKnob = nullptr;
    wl::Knob* gainKnob = nullptr;
    wl::Knob* qKnob = nullptr;
    wl::Knob* threshKnob = nullptr;
    wl::Knob* rangeKnob = nullptr;

    juce::VBlankAttachment vblank { this, [this] { tick(); } };
    void tick();
};

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class VocalView : public juce::Component
{
public:
    static constexpr int baseWidth = 980, baseHeight = 660;

    explicit VocalView (WareVocalEQProcessor&);
    ~VocalView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    bool isAdvanced() const;

    WareVocalEQProcessor& eqProcessor;
    wl::WareLookAndFeel lookAndFeel;

    wl::SegmentedControl modeControl;
    wl::PillButton zeroLatencyButton { "ZERO LATENCY", wl::colours::green };
    wl::PillButton perfButton { "PERFORMANCE", wl::colours::green };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> zeroLatencyAttachment;
    juce::ParameterAttachment modeAttachment;
    juce::ParameterAttachment zeroLatencyWatcher;

    wv::EqGraph graph { eqProcessor };
    BandPanel bandPanel { eqProcessor };
    wv::AutoCleanButton autoButton { eqProcessor };
    wl::Knob lowCut, highCut, clean, mud, harsh, output;
    juce::String summary;
    bool advancedMode = false;

    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalView)
};

class WareVocalEQEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareVocalEQEditor (WareVocalEQProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    VocalView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareVocalEQEditor)
};
