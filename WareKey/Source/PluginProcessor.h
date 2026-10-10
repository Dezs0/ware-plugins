#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include "Analysis.h"

// Resultado que muestra la interfaz (uno para el archivo y otro para lo que suena en FL).
struct DetectionResult
{
    analysis::TempoResult tempo;
    analysis::KeyResult key;
    float seconds = 0.0f;   // audio analizado
};

// Detector de BPM y tonalidad, con latencia cero: el audio de FL pasa intacto.
// Fuentes: un archivo cargado (que también se puede escuchar desde el plugin) o lo que suena en FL.
class WareKeyProcessor : public juce::AudioProcessor,
                         private juce::Thread
{
public:
    enum class FileState { empty, loading, ready, error };
    static constexpr int sourceFile = 0, sourceLive = 1;
    static constexpr float liveWindowSeconds = 40.0f;   // en vivo se analizan los últimos 40 s
    static constexpr float liveMinSeconds = 8.0f;       // primer resultado tras ~8 s de música
    static constexpr int overviewSize = 1200;

    WareKeyProcessor();
    ~WareKeyProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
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

    float getLatencyMs() const { return 1000.0f * (float) getLatencySamples() / (float) currentSampleRate; }
    int getSource() const { return sourceParam->load() > 0.5f ? sourceLive : sourceFile; }

    // --- Archivo ---
    static bool isSupportedFile (const juce::File& f);
    static juce::String supportedWildcard() { return "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.m4a"; }
    void loadFile (const juce::File& f);
    void togglePlay();
    void seek (float proportion);
    bool isPlaying() const { return transport.isPlaying(); }
    float getPlayPosition() const;   // 0..1

    juce::String getFileName() const;
    juce::String getFileError() const;
    float getFileLengthSeconds() const;
    std::vector<float> getOverview() const;

    // --- En vivo ---
    void resetLive() { liveResetRequested = true; notify(); }

    DetectionResult getResult (int source) const;

    juce::AudioProcessorValueTreeState apvts;

    // --- Lecturas ---
    std::atomic<FileState> fileState { FileState::empty };
    std::atomic<float> fileProgress { 0.0f };
    std::atomic<float> liveSeconds { 0.0f };   // música acumulada para el análisis en vivo
    std::atomic<float> liveLevel { 0.0f };     // pico de entrada (para el medidor)
    std::atomic<bool> liveAnalysing { false };
    std::atomic<float> hostBpm { -1.0f };      // tempo del proyecto de FL, o -1

    std::atomic<bool> performanceMode { false };

private:
    void run() override;
    void loadAndAnalyse (const juce::File& f);
    void drainLive();
    void analyseLive();

    std::atomic<float>* sourceParam  = nullptr;
    std::atomic<float>* previewParam = nullptr;

    // Reproducción del archivo (se suma a la salida).
    juce::AudioFormatManager formats;
    juce::TimeSliceThread readAheadThread { "Ware Key lectura" };
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;
    juce::AudioTransportSource transport;
    juce::AudioBuffer<float> previewBuffer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> previewGain { 1.0f };

    // Audio en vivo: el hilo de audio lo deja en el FIFO; el hilo de análisis lo junta.
    juce::AbstractFifo liveFifo { 1 << 18 };
    std::vector<float> liveFifoData = std::vector<float> (1 << 18);
    std::vector<float> liveHistory;
    int liveWrite = 0, liveFilled = 0, liveSinceAnalysis = 0;
    std::atomic<bool> liveResetRequested { false };
    std::atomic<double> liveSampleRate { 44100.0 };
    double liveHistoryRate = 0.0;

    // Datos compartidos con la interfaz.
    mutable juce::CriticalSection resultLock;
    DetectionResult fileResult, liveResult;
    juce::File currentFile, pendingFile;
    bool filePending = false;
    juce::String fileError;
    float fileLength = 0.0f;
    std::vector<float> overview;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WareKeyProcessor)
};
