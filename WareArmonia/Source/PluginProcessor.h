#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Intervalo de una voz de armonía: grados de la escala (MAYOR / MENOR) o semitonos (LIBRE).
struct HarmonyInterval
{
    const char* name;
    int steps, semitones;
};

// Estilos prearmados (ajustan todos los controles a la vez).
struct HarmonyStyle
{
    const char* name;
    int voice1, voice2;
    float level1, level2, width, humanize;
};

// Armonizador de voz simple, con latencia cero: la voz pasa intacta y se le suman hasta dos voces.
// Detecta la nota que cantas y calcula cada voz para que caiga dentro de la tonalidad elegida.
class WareArmoniaProcessor : public juce::AudioProcessor
{
public:
    static const std::array<const char*, 12> noteNames;
    static const std::array<HarmonyInterval, 11> intervals;
    static const std::array<HarmonyStyle, 5> styles;

    WareArmoniaProcessor();
    ~WareArmoniaProcessor() override = default;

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
    double getTailLengthSeconds() const override { return 0.1; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Nota de la armonía para una nota cantada (MIDI), según tonalidad, escala e intervalo. -1 = voz apagada.
    static int harmonyNote (int sungNote, int key, int scale, int interval);
    static juce::String noteName (int midiNote);   // "La4"

    int getKey() const      { return juce::jlimit (0, 11, (int) keyParam->load()); }
    int getScale() const    { return juce::jlimit (0, 2, (int) scaleParam->load()); }
    int getInterval (int voice) const;

    void applyStyle (int index);

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas (escritas por el hilo de audio) ---
    std::atomic<float> sungPitch { -1.0f };   // nota cantada en MIDI con decimales, o -1 si no hay voz
    std::atomic<int> sungNote { -1 };
    std::atomic<int> voiceNote[2] { { -1 }, { -1 } };
    std::atomic<float> inputLevel { 0.0f };

private:
    // Detector de tono (YIN) sobre la señal mono reducida a ~24 kHz.
    class PitchDetector
    {
    public:
        void prepare (double sampleRate);
        void reset();
        // Devuelve true cuando hay una lectura nueva en "pitch" (MIDI, o -1 si no hay tono claro).
        bool push (float sample);
        float pitch = -1.0f;

    private:
        void analyse();

        static constexpr int bufferSize = 1024, window = 512, hop = 128;
        std::array<float, bufferSize * 2> ring {};
        std::array<float, window + 1> diff {};
        int writePos = 0, hopCount = 0, decimation = 1, decimCount = 0;
        float decimSum = 0.0f;
        double analysisRate = 24000.0;
        int tauMin = 20, tauMax = 480;
    };

    // Transpositor por delay con dos lecturas cruzadas (sin latencia agregada a la voz original).
    class Shifter
    {
    public:
        void prepare (double sampleRate);
        void reset();
        float process (float x, float ratio, float extraDelay);
        // Ajusta la ventana a un múltiplo del período de la voz: las dos lecturas quedan en fase y el cruce no se oye.
        void setPeriod (float periodSamples);

    private:
        float read (double delay) const;

        std::vector<float> line;
        int writePos = 0, mask = 0;
        float phase = 0.0f, windowSamples = 1000.0f, targetWindow = 1000.0f, windowSmooth = 0.001f;
        float minWindow = 400.0f, maxWindow = 2400.0f;
    };

    std::atomic<float>* keyParam      = nullptr;
    std::atomic<float>* scaleParam    = nullptr;
    std::atomic<float>* voiceParam[2] = { nullptr, nullptr };
    std::atomic<float>* levelParam[2] = { nullptr, nullptr };
    std::atomic<float>* widthParam    = nullptr;
    std::atomic<float>* humanParam    = nullptr;
    std::atomic<float>* soloParam     = nullptr;

    PitchDetector detector;
    std::array<Shifter, 2> shifters;

    int currentNote = -1;          // nota cantada estable (con histéresis)
    int silentReadings = 0;
    std::array<float, 2> semis { 0.0f, 0.0f }, targetSemis { 0.0f, 0.0f };
    float glideCoeff = 0.0f;

    juce::SmoothedValue<float> gain[2], pan[2], human, dryMix { 1.0f };
    double driftPhase[2] { 0.0, 1.7 };
    double driftInc = 0.0;
    float levelEnv = 0.0f, levelRelease = 0.0f;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareArmoniaProcessor)
};
