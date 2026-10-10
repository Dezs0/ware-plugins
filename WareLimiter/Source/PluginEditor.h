#pragma once

#include "PluginProcessor.h"
#include "UIComponents.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class MainView : public juce::Component
{
public:
    static constexpr int baseWidth = 980, baseHeight = 640;

    explicit MainView (WareLimiterProcessor&);
    ~MainView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    WareLimiterProcessor& limiter;
    wl::WareLookAndFeel lookAndFeel;

    juce::ComboBox presetBox;
    wl::PillButton deltaButton { "DELTA", wl::colours::red };
    wl::PillButton linkButton  { "LINK",  wl::colours::cyan };
    wl::PillButton perfButton  { "PERFORMANCE", wl::colours::green };

    wl::Visualizer visualizer { limiter };
    wl::MeterPanel meters { limiter };

    wl::PowerSwitch compPower { wl::colours::amber };
    wl::PowerSwitch satPower  { wl::colours::orange };
    wl::ModulePanel compPanel { "COMPRESSOR", wl::colours::amber,  &compPower };
    wl::ModulePanel satPanel  { "SATURATION", wl::colours::orange, &satPower };
    wl::ModulePanel limPanel  { "LIMITER",    wl::colours::cyan,   nullptr };

    // Compresor
    wl::TransferCurve transferCurve { limiter };
    wl::Knob threshold, ratio, attack, compRelease, knee, makeup, compMix, scHpf;
    wl::PillButton compAuto { "AUTO REL", wl::colours::amber };

    // Saturación
    wl::SegmentedControl satType;
    wl::Knob drive, satMix;

    // Limitador
    wl::Knob gain, ceiling, limRelease;
    wl::PillButton limAuto { "AUTO REL", wl::colours::cyan };

    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    juce::Rectangle<float> badgeArea { 676.0f, 17.0f, 108.0f, 24.0f };
    float pulsePhase = 0.0f;
    wl::RefreshThrottle pulseThrottle;
    juce::VBlankAttachment vblank { this, [this]
    {
        if (const float frames = pulseThrottle.ready (limiter.performanceMode.load()); frames > 0.0f)
        {
            pulsePhase += 0.06f * frames;
            repaint (badgeArea.toNearestInt().expanded (4));
        }
    } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainView)
};

class WareLimiterEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareLimiterEditor (WareLimiterProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    MainView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareLimiterEditor)
};
