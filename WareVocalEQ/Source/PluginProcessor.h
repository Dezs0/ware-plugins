#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "EqMath.h"

// Fuentes de bandas del EQ. Las primeras son las del modo simple (y las del análisis automático);
// las últimas son las 8 bandas libres del modo avanzado.
namespace sources
{
    constexpr int lowCut = 0, highCut = 1, mud = 2, harsh = 3;
    constexpr int firstAuto = 4, numAuto = 6;
    constexpr int firstUser = firstAuto + numAuto, numUser = 8;
    constexpr int count = firstUser + numUser;

    inline bool isAuto (int s) { return s >= firstAuto && s < firstAuto + numAuto; }
    inline bool isUser (int s) { return s >= firstUser && s < count; }
}

// Ware Vocal EQ: EQ para voces con limpieza automática de resonancias.
// Fase lineal (por defecto, con latencia) o fase mínima (ZERO LATENCY).
class WareVocalEQProcessor : public juce::AudioProcessor,
                             private juce::Timer
{
public:
    WareVocalEQProcessor();
    ~WareVocalEQProcessor() override;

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

    // IDs de parámetros por fuente (cadena vacía si la fuente no tiene ese control).
    static juce::String freqId (int source);
    static juce::String gainId (int source);
    static juce::String qId (int source);
    static juce::String onId (int source);
    static juce::String sourceName (int source);

    // Lee todas las bandas desde los parámetros (válido en cualquier hilo).
    std::array<eq::Band, sources::count> readBands() const;
    double getSampleRateForDisplay() const { return currentSampleRate; }
    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }

    // --- Análisis automático de la voz (AUTO LIMPIEZA) ---
    void startAutoClean();
    void cancelAutoClean() { analysing = false; }
    std::atomic<bool> analysing { false };
    std::atomic<float> analysisProgress { 0.0f };
    juce::String getAnalysisSummary() const { return analysisSummary; }   // solo hilo de mensajes

    // --- Analizador de espectro (la interfaz lee estos FIFO) ---
    static constexpr int analyserFifoSize = 1 << 15;
    juce::AbstractFifo preFifo { analyserFifoSize }, postFifo { analyserFifoSize };
    std::vector<float> preData, postData;
    int popAnalyser (bool post, float* dest, int max);

    std::array<std::atomic<float>, sources::numUser> dynamicGainDb;   // ganancia dinámica actual (para la curva)
    std::atomic<int> soloSource { -1 };

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<bool> performanceMode { false };

private:
    void timerCallback() override;
    void rebuildLinearPhase();
    void runAnalysis();
    void finishAnalysis();
    int linearLatency() const { return irSize / 2; }

    struct Slot
    {
        int sections = 0;
        std::array<eq::Coeffs, 4> c;
        bool onMid = false, onSide = false, dynamic = false;
        std::array<eq::BiquadState, 4> mid, side;

        void reset() { for (auto& s : mid) s.reset(); for (auto& s : side) s.reset(); }
    };

    struct Detector
    {
        eq::Coeffs c;
        eq::BiquadState mid, side;
        float env = 0.0f;
    };

    struct SourceParams
    {
        std::atomic<float>* on = nullptr;
        std::atomic<float>* type = nullptr;
        std::atomic<float>* freq = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* q = nullptr;
        std::atomic<float>* slope = nullptr;
        std::atomic<float>* place = nullptr;
        std::atomic<float>* dyn = nullptr;
        std::atomic<float>* threshold = nullptr;
        std::atomic<float>* range = nullptr;
    };
    std::array<SourceParams, sources::count> params;
    float irScale = 1.0f;
    std::atomic<float>* zeroLatencyParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* cleanParam = nullptr;

    std::array<eq::Band, sources::count> designed;
    std::array<Slot, sources::count> slots;
    std::array<Detector, sources::numUser> detectors;
    float detAttack = 0.0f, detRelease = 0.0f;

    // Fase lineal: convolución con un FIR simétrico construido desde la respuesta de las bandas.
    juce::dsp::Convolution convolution;
    int irSize = 4096;
    bool linearActive = true;
    juce::uint64 lastIrSignature = 0;
    bool irDirty = true;

    juce::AudioBuffer<float> msBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGain { 1.0f };

    std::array<eq::BiquadState, 2> soloState;
    int lastSolo = -1;
    eq::Coeffs soloCoeffs;

    // Análisis
    juce::AbstractFifo analysisFifo { 1 << 16 };
    std::vector<float> analysisData, analysisFrame;
    std::vector<double> analysisPower, analysisEnvelope;   // potencia media y envolvente media (dB)
    int analysisFrames = 0, analysisFill = 0;
    juce::String analysisSummary;

    double currentSampleRate = 44100.0;
    int maxBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareVocalEQProcessor)
};
