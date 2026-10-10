#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Valores de nota del delay (en negras) y sus nombres.
struct DelayDivision
{
    const char* name;
    const char* longName;
    double beats;
};

// Estilos prearmados (ajustan todos los controles a la vez).
struct DelayStyle
{
    const char* name;
    int division;
    float feedback, echo, dark, width, duck, dirt;
};

// Punto del historial de la señal (cada 10 ms): pico de la voz y del eco.
struct LevelPoint
{
    float dry = 0.0f, wet = 0.0f;
};

// Delay sincronizado al BPM, con latencia cero:
// la voz pasa intacta y el eco se suma encima. Las repeticiones se oscurecen,
// rebotan entre izquierda y derecha y se apartan mientras la voz suena (ducking).
class WareDelayProcessor : public juce::AudioProcessor
{
public:
    static const std::array<DelayDivision, 7> divisions;
    static const std::array<DelayStyle, 5> styles;

    WareDelayProcessor();
    ~WareDelayProcessor() override = default;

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
    double getTailLengthSeconds() const override { return 10.0; }   // cola de las repeticiones (no es latencia)

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }
    int getDivisionIndex() const;
    double getDivisionBeats() const { return divisions[(size_t) getDivisionIndex()].beats; }

    // --- Acciones desde la interfaz ---
    void applyStyle (int index);
    int popHistory (LevelPoint* dest, int maxPoints);

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas (escritas por el hilo de audio) ---
    std::atomic<float> hostBpm { -1.0f };     // BPM del DAW, o -1 si no lo informa
    std::atomic<float> bpmInUse { 140.0f };
    std::atomic<float> delayMs { 0.0f };
    std::atomic<float> duckDepth { 0.0f };    // 0..1, cuánto se está apartando el eco ahora

    std::atomic<bool> performanceMode { false };

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        float process (float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    static void setFilter (Biquad& f, bool highPass, float freq, double sampleRate);
    float readDelay (const std::vector<float>& line, double delaySamples) const;
    void resetDelay();

    std::atomic<float>* divisionParam = nullptr;
    std::atomic<float>* feedbackParam = nullptr;
    std::atomic<float>* echoParam     = nullptr;
    std::atomic<float>* darkParam     = nullptr;
    std::atomic<float>* widthParam    = nullptr;
    std::atomic<float>* duckParam     = nullptr;
    std::atomic<float>* dirtParam     = nullptr;
    std::atomic<float>* bpmParam      = nullptr;
    std::atomic<float>* wetOnlyParam  = nullptr;

    juce::SmoothedValue<float> echo { 0.0f }, feedback { 0.0f }, width { 0.0f }, duck { 0.0f }, dirt { 0.0f }, dryMix { 1.0f };

    std::array<std::vector<float>, 2> lines;
    int writePos = 0, lineMask = 0;
    double delaySamples = 0.0, delayGlide = 0.0;   // tiempo actual (se desliza hacia el nuevo al cambiar)

    std::array<Biquad, 2> lowCut, highCut;
    float lastDark = -1.0f;

    float duckEnv = 0.0f, duckAttack = 0.0f, duckRelease = 0.0f;
    double wobblePhase = 0.0, wobbleInc = 0.0;

    juce::AbstractFifo historyFifo { 4096 };
    std::array<LevelPoint, 4096> historyData;
    int historyHop = 480, historyCount = 0;
    LevelPoint historyPeak;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareDelayProcessor)
};
