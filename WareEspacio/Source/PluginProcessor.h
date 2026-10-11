#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

// Estado de la entrada sidechain (lo que muestra el semáforo de la interfaz).
enum class SidechainState
{
    notConnected = 0,   // el DAW no le da entrada sidechain al plugin
    silent       = 1,   // está conectada pero no llega audio
    receiving    = 2,   // llega la voz
};

// Hace lugar a la voz dentro del beat (estilo Trackspacer): escucha la voz por la sidechain y
// baja en el beat solo las frecuencias donde la voz está sonando, en ese momento.
class WareEspacioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numBands = 32;
    static constexpr float lowestHz = 30.0f, highestHz = 18000.0f;

    WareEspacioProcessor();
    ~WareEspacioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static float bandCentreHz (int band);

    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas (escritas por el hilo de audio) ---
    std::array<std::atomic<float>, numBands> beatDb {}, voiceDb {}, reductionDb {};
    std::atomic<int> sidechainState { (int) SidechainState::notConnected };
    std::atomic<float> sidechainLevel { 0.0f };   // pico de la voz que llega (lineal)
    std::atomic<float> maxReduction { 0.0f };     // dB, la banda que más baja ahora

private:
    void processFrame (int numMain, bool hasSidechain);

    std::atomic<float>* amountParam  = nullptr;
    std::atomic<float>* rangeParam   = nullptr;
    std::atomic<float>* attackParam  = nullptr;
    std::atomic<float>* releaseParam = nullptr;
    std::atomic<float>* lowParam     = nullptr;
    std::atomic<float>* highParam    = nullptr;
    std::atomic<float>* listenParam  = nullptr;

    std::unique_ptr<juce::dsp::FFT> fft;
    int fftSize = 1024, hop = 256;
    std::vector<float> window;
    std::array<std::vector<float>, 2> inRing, outRing;   // beat (izq / der)
    std::vector<float> scRing;                            // voz (mono)
    std::vector<float> work, scWork;
    std::vector<float> binGain;
    std::array<int, numBands> bandFirstBin {}, bandLastBin {};   // si la banda no tiene bins propios: el más cercano
    std::vector<float> bandPosOfBin;
    int ringPos = 0, hopCount = 0;

    std::array<float, numBands> reduction {};
    float silentSeconds = 10.0f, scPeakEnv = 0.0f, scPeakRelease = 0.0f;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareEspacioProcessor)
};
