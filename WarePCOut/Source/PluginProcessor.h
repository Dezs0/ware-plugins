#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "OutputBridge.h"

// Ware PC Out: deja pasar el audio sin tocarlo y además manda una copia a otra salida
// del computador (por ejemplo la salida de audífonos del Mac), con su propio volumen.
class WarePCOutProcessor : public juce::AudioProcessor,
                           private juce::AsyncUpdater,
                           private juce::Timer
{
public:
    WarePCOutProcessor();
    ~WarePCOutProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    // Para la interfaz (solo desde el hilo de mensajes)
    juce::StringArray getOutputDeviceNames() const { return deviceNames; }
    juce::String getChosenDevice() const { return chosenDevice; }   // "" = automático
    void setChosenDevice (const juce::String& name);
    juce::String getOpenDeviceName() const;
    juce::String getLastError() const { return lastError; }
    void refreshDevice() { triggerAsyncUpdate(); }

    OutputBridge& getBridge() { return bridge; }

    juce::AudioProcessorValueTreeState state;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    void handleAsyncUpdate() override;
    void timerCallback() override;
    void rescan();
    juce::String pickDevice() const;
    void closeDevice();

    OutputBridge bridge;
    std::unique_ptr<juce::AudioIODeviceType> deviceType;
    std::unique_ptr<juce::AudioIODevice> device;
    juce::StringArray deviceNames;
    juce::String chosenDevice, lastError;

    std::atomic<float>* volumeParam = nullptr;
    std::atomic<float>* activeParam = nullptr;
    std::atomic<float>* lowLatencyParam = nullptr;
    bool openedLowLatency = false;
    juce::SmoothedValue<float> gain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WarePCOutProcessor)
};
