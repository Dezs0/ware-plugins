#pragma once

#include "PluginProcessor.h"
#include "KeyUI.h"

// Toda la interfaz se diseña a un tamaño base y se escala al redimensionar la ventana.
class KeyView : public juce::Component,
                public juce::FileDragAndDropTarget
{
public:
    static constexpr int baseWidth = 960, baseHeight = 600;

    explicit KeyView (WareKeyProcessor&);
    ~KeyView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Arrastrar un tema desde el explorador o desde el navegador de FL.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { sourcePanel.setDragHighlight (true); }
    void fileDragExit (const juce::StringArray&) override { sourcePanel.setDragHighlight (false); }
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void chooseFile();
    void updateSourceState (bool live);

    WareKeyProcessor& detector;
    wl::WareLookAndFeel lookAndFeel;

    wl::SegmentedControl sourceControl;
    juce::ParameterAttachment sourceWatcher;
    wl::PillButton perfButton { "PERFORMANCE", wl::colours::green };

    wk::SourcePanel sourcePanel { detector };
    wk::ActionButton uploadButton { "SUBIR ARCHIVO", "o arrastra el tema", wl::colours::amber };
    wk::ActionButton resetButton { "REINICIAR", "escuchar de cero", wl::colours::green };
    wk::PlayButton playButton { detector };
    wl::Knob preview;

    wk::BpmCard bpmCard { detector };
    wk::KeyCard keyCard { detector };
    wk::ChromaView chroma { detector };
    wk::StatusBar status { detector };
    wk::HelpBar help;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyView)
};

class WareKeyEditor : public juce::AudioProcessorEditor
{
public:
    explicit WareKeyEditor (WareKeyProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    KeyView view;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareKeyEditor)
};
