#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

// Un punto del visualizador: picos lineales de entrada/salida y reducción de ganancia en dB (positiva).
struct MeterFrame
{
    float in = 0.0f, out = 0.0f, compGr = 0.0f, limGr = 0.0f;
};

// Compresor + saturación + limitador, todo con latencia cero:
// sin lookahead ni oversampling. El limitador usa attack instantáneo,
// así que la salida nunca supera el techo (ceiling).
class WareLimiterProcessor : public juce::AudioProcessor
{
public:
    WareLimiterProcessor();
    ~WareLimiterProcessor() override = default;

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

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Curva estática del compresor (soft knee): dB de reducción para un nivel de entrada en dB.
    static float compGainReductionDb (float levelDb, float thresholdDb, float ratio, float kneeDb)
    {
        const float over = levelDb - thresholdDb;
        const float slope = 1.0f - 1.0f / ratio;

        if (kneeDb > 0.0f && std::abs (over) <= kneeDb * 0.5f)
            return slope * (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.0f * kneeDb);

        return over > 0.0f ? slope * over : 0.0f;
    }

    juce::AudioProcessorValueTreeState apvts;

    // --- Medición: el hilo de audio acumula máximos, la interfaz los lee y los pone a cero ---
    int popFrames (MeterFrame* dest, int maxFrames);

    std::atomic<float> inPeak[2], outPeak[2];
    std::atomic<float> compGrDb, limGrDb;
    std::atomic<float> compDetector;     // nivel del detector del compresor (lineal)
    std::atomic<float> lufsMomentary, lufsShortTerm;

    // Modo PERFORMANCE: la interfaz se refresca a 30 fps y dibuja menos puntos (no afecta al sonido).
    std::atomic<bool> performanceMode { false };

    static void atomicMax (std::atomic<float>& a, float v)
    {
        float current = a.load();
        while (v > current && ! a.compare_exchange_weak (current, v)) {}
    }

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        double process (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void reset() { z1 = z2 = 0; }
    };

    // Pasa-altos de 12 dB/oct (SVF) para el sidechain; solo filtra el detector, no el audio.
    struct SidechainHpf
    {
        float g = 0, k = 1.41421356f, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;

        void setCutoff (float fc, float fs)
        {
            g  = std::tan (juce::MathConstants<float>::pi * juce::jmin (fc, fs * 0.45f) / fs);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        float process (float v0)
        {
            const float v3 = v0 - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            return v0 - k * v1 - v2;
        }

        void reset() { ic1 = ic2 = 0; }
    };

    void designKWeighting (double fs);
    void pushFrame (const MeterFrame&);

    std::atomic<float>* inputGainParam = nullptr;
    std::atomic<float>* ceilingParam   = nullptr;
    std::atomic<float>* releaseParam   = nullptr;
    std::atomic<float>* limAutoParam   = nullptr;
    std::atomic<float>* linkParam      = nullptr;
    std::atomic<float>* deltaParam     = nullptr;
    std::atomic<float>* satOnParam     = nullptr;
    std::atomic<float>* driveParam     = nullptr;
    std::atomic<float>* satMixParam    = nullptr;
    std::atomic<float>* satTypeParam   = nullptr;
    std::atomic<float>* compOnParam    = nullptr;
    std::atomic<float>* thresholdParam = nullptr;
    std::atomic<float>* ratioParam     = nullptr;
    std::atomic<float>* attackParam    = nullptr;
    std::atomic<float>* compRelParam   = nullptr;
    std::atomic<float>* compAutoParam  = nullptr;
    std::atomic<float>* kneeParam      = nullptr;
    std::atomic<float>* makeupParam    = nullptr;
    std::atomic<float>* compMixParam   = nullptr;
    std::atomic<float>* scHpfParam     = nullptr;

    using Multiplicative = juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>;
    Multiplicative inputGain { 1.0f }, ceiling { 1.0f }, drive { 1.0f }, makeup { 1.0f };
    juce::SmoothedValue<float> satMix { 0.0f }, compAmount { 0.0f };

    std::array<float, 2> limEnv { 1.0f, 1.0f };     // ganancia del limitador (1 = sin reducción)
    std::array<float, 2> compState { 0.0f, 0.0f };  // reducción del compresor en dB
    std::array<float, 2> dcX1 {}, dcY1 {};
    std::array<SidechainHpf, 2> scHpf;
    float lastScFreq = -1.0f;
    float dcCoeff = 0.999f;

    // Auto release: factor de cresta (pico / RMS) del detector.
    float crestPeak = 0.0f, crestMs = 0.0f, crestPeakCoeff = 0.0f, crestMsCoeff = 0.0f;
    float compRelCoeff = 0.0f, limRelCoeff = 0.0f;
    int crestCounter = 0;

    // LUFS (ITU-R BS.1770): filtro K y bloques de 100 ms.
    std::array<Biquad, 2> kShelf, kHighPass;
    std::array<double, 30> lufsBins {};
    double lufsBinSum = 0.0;
    int lufsBinCount = 0, lufsBinLength = 4800, lufsBinIndex = 0, lufsBinsFilled = 0;

    // Visualizador
    MeterFrame frameAccum;
    float frameLimMinGain = 1.0f;
    int frameCounter = 0, frameLength = 256;
    juce::AbstractFifo fifo { 8192 };
    std::array<MeterFrame, 8192> fifoData;

    double currentSampleRate = 44100.0;
    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareLimiterProcessor)
};
