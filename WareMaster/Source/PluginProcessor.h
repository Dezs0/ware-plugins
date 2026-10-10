#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Loudness.h"

// Objetivos de sonoridad por plataforma / estilo.
struct MasterTarget
{
    const char* menuName;
    const char* shortName;
    float lufs;
    float truePeak;
};

// Punto del historial de sonoridad (cada 100 ms).
struct LoudnessPoint
{
    float momentary = -100.0f, shortTerm = -100.0f;
};

// Masterización rápida por LUFS, con latencia cero:
// EQ de estantería -> Glue (compresión suave) -> Ganancia -> Anchura estéreo -> Limitador.
class WareMasterProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    static const std::array<MasterTarget, 6> targets;
    static constexpr int customTargetIndex = 5;
    static constexpr float greenTolerance = 1.0f;    // ±1 LU = perfecto
    static constexpr float yellowTolerance = 2.0f;   // ±2 LU = casi

    WareMasterProcessor();
    ~WareMasterProcessor() override;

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

    float getTargetLufs() const;
    float getTargetTruePeak() const;
    juce::String getTargetName() const;
    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }

    // --- Acciones desde la interfaz ---
    void startAutoMaster();
    void cancelAutoMaster();
    void resetMeters() { resetRequested = true; }
    int popHistory (LoudnessPoint* dest, int maxPoints);

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas (escritas por el hilo de audio) ---
    std::atomic<float> momentary { -100.0f }, shortTerm { -100.0f }, integrated { -100.0f }, lra { 0.0f };
    std::atomic<float> truePeakMax { -100.0f };    // dBTP máximo desde el último reset
    std::atomic<float> gainReduction { 0.0f };     // dB, máximo desde la última lectura
    std::atomic<bool>  autoMasterActive { false };
    std::atomic<float> autoMasterProgress { 0.0f };
    std::atomic<float> autoGainDb { 0.0f };

    std::atomic<bool> performanceMode { false };

private:
    void timerCallback() override;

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

    static void setShelf (Biquad& f, bool high, float freq, float gainDb, double sampleRate);
    void updateTone();

    std::atomic<float>* targetParam  = nullptr;
    std::atomic<float>* customLufs   = nullptr;
    std::atomic<float>* customTp     = nullptr;
    std::atomic<float>* gainParam    = nullptr;
    std::atomic<float>* glueParam    = nullptr;
    std::atomic<float>* lowParam     = nullptr;
    std::atomic<float>* highParam    = nullptr;
    std::atomic<float>* widthParam   = nullptr;
    std::atomic<float>* compareParam = nullptr;
    std::atomic<float>* tpSafeParam  = nullptr;

    using Multiplicative = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    Multiplicative gain { 1.0f }, ceiling { 1.0f }, compareGain { 1.0f };
    juce::SmoothedValue<float> width { 1.0f }, compareMix { 0.0f };

    std::array<Biquad, 2> lowShelf, highShelf;
    float lastLow = 1000.0f, lastHigh = 1000.0f;

    float glueState = 0.0f, glueAttack = 0.0f, glueRelease = 0.0f;
    float limEnv = 1.0f, limRelease = 0.0f;
    float tpGuardDb = 0.0f;   // protector de True Peak: baja el techo si aparecen picos entre muestras

    // TRUE PEAK SEGURO: limitador con anticipación (~1.5 ms) y detección de picos entre muestras.
    int lookahead = 72;                       // ventana W en muestras
    static constexpr int tpDetectDelay = 8;   // retardo de grupo del interpolador 4x
    bool tpSafeActive = false;
    std::array<TruePeakMeter, 2> limiterTp;
    std::array<std::vector<float>, 2> detectDelay, audioDelay, rawDelay;
    std::vector<float> minWindow, avgWindow;
    int detectPos = 0, audioPos = 0, rawPos = 0, minPos = 0, avgPos = 0;
    double avgSum = 0.0;
    float lookEnv = 1.0f;

    int getLookaheadLatency() const { return tpDetectDelay + lookahead - 1; }
    void resetLookahead();

    LoudnessMeter outMeter, inMeter, autoMeter;
    std::array<TruePeakMeter, 2> truePeak;

    // AUTO MASTER: 1) mide la entrada, 2) y 3) corrigen con la salida real.
    std::atomic<bool> autoStartRequested { false }, autoCancelRequested { false }, autoFinished { false };
    std::atomic<bool> resetRequested { false };
    int autoPhase = 0;
    float autoPhaseSeconds = 0.0f;

    juce::AbstractFifo historyFifo { 4096 };
    std::array<LoudnessPoint, 4096> historyData;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareMasterProcessor)
};
