#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Estilos prearmados (ajustan todos los controles a la vez).
struct ReverbStyle
{
    const char* name;
    float mix, decay, predelay, dark, width, duck, lowCut;
};

// Punto del historial de la señal (cada 10 ms): pico de la voz y de la reverb.
struct LevelPoint
{
    float dry = 0.0f, wet = 0.0f;
};

// Reverb algorítmica (red de 8 líneas realimentadas), con latencia cero:
// la voz pasa intacta y la reverb se suma encima. La cola se oscurece, se abre a los lados
// y se aparta mientras la voz suena (ducking).
class WareReverbProcessor : public juce::AudioProcessor
{
public:
    static constexpr int numLines = 8;
    static const std::array<ReverbStyle, 5> styles;

    WareReverbProcessor();
    ~WareReverbProcessor() override = default;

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
    double getTailLengthSeconds() const override { return 10.0; }   // cola de la reverb (no es latencia)

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }

    // --- Acciones desde la interfaz ---
    void applyStyle (int index);
    int popHistory (LevelPoint* dest, int maxPoints);

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas (escritas por el hilo de audio) ---
    std::atomic<float> duckDepth { 0.0f };    // 0..1, cuánto se está apartando la reverb ahora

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

    // Línea de retardo circular (tamaño potencia de 2).
    struct Line
    {
        std::vector<float> data;
        int mask = 0;

        void setSize (int minSize)
        {
            const int size = juce::nextPowerOfTwo (minSize);
            data.assign ((size_t) size, 0.0f);
            mask = size - 1;
        }

        float read (int at, float delay) const
        {
            // Parte entera y fracción por separado: el índice crece mucho y en float perdería precisión.
            const int whole = (int) delay;
            const float t = delay - (float) whole;
            const int i = at - whole;
            const float a = data[(size_t) (i & mask)], b = data[(size_t) ((i - 1) & mask)];
            return a + t * (b - a);
        }

        void write (int at, float v) { data[(size_t) (at & mask)] = v; }
    };

    static void setHighPass (Biquad& f, float freq, double sampleRate);
    void resetReverb();

    std::atomic<float>* mixParam      = nullptr;
    std::atomic<float>* decayParam    = nullptr;
    std::atomic<float>* predelayParam = nullptr;
    std::atomic<float>* darkParam     = nullptr;
    std::atomic<float>* widthParam    = nullptr;
    std::atomic<float>* duckParam     = nullptr;
    std::atomic<float>* lowCutParam   = nullptr;
    std::atomic<float>* wetOnlyParam  = nullptr;

    juce::SmoothedValue<float> mix { 0.0f }, width { 0.0f }, duck { 0.0f }, dryMix { 1.0f }, predelaySamples { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> decay { 1.0f };

    std::array<Line, 2> predelayLines;
    std::array<std::array<Line, 4>, 2> diffusers;   // difusión de entrada: 4 allpass por canal
    std::array<std::array<int, 4>, 2> diffuserLengths {};
    std::array<Line, numLines> lines;
    std::array<float, numLines> lineLengths {}, gains {}, damp {};
    int writePos = 0;

    std::array<Biquad, 2> lowCut;
    float lastLowCut = -1.0f, dampCoeff = 1.0f, lastDark = -1.0f;

    double modPhase = 0.0, modInc = 0.0;
    float modDepth = 0.0f;

    float duckEnv = 0.0f, duckAttack = 0.0f, duckRelease = 0.0f;

    juce::AbstractFifo historyFifo { 4096 };
    std::array<LevelPoint, 4096> historyData;
    int historyHop = 480, historyCount = 0;
    LevelPoint historyPeak;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareReverbProcessor)
};
