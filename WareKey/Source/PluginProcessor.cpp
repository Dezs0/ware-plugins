#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr double maxFileSeconds = 15.0 * 60.0;   // se analizan hasta 15 minutos
    constexpr float liveSilence = 1.0e-4f;          // -80 dB: con FL parado no se acumula nada
    constexpr double liveEverySeconds = 2.0;        // en vivo se recalcula cada 2 s de música
}

WareKeyProcessor::WareKeyProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("Ware Key analisis"),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    sourceParam  = apvts.getRawParameterValue ("source");
    previewParam = apvts.getRawParameterValue ("preview");

    formats.registerBasicFormats();
    readAheadThread.startThread (juce::Thread::Priority::normal);
    startThread (juce::Thread::Priority::low);
}

WareKeyProcessor::~WareKeyProcessor()
{
    stopThread (5000);
    transport.setSource (nullptr);
    readerSource = nullptr;
    readAheadThread.stopThread (2000);
}

juce::AudioProcessorValueTreeState::ParameterLayout WareKeyProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, "Source",
                                                        StringArray { "Archivo", "En vivo (FL)" }, sourceLive));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "preview", 1 }, "File Volume",
                                                       NormalisableRange<float> { -30.0f, 6.0f, 0.1f }, -6.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    return layout;
}

bool WareKeyProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareKeyProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0);

    transport.prepareToPlay (juce::jmax (512, samplesPerBlock), sampleRate);
    previewBuffer.setSize (2, juce::jmax (4096, samplesPerBlock));
    previewGain.reset (sampleRate, 0.05);
    previewGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (previewParam->load()));

    if (! juce::exactlyEqual (liveSampleRate.load(), sampleRate))
    {
        liveSampleRate = sampleRate;
        liveResetRequested = true;
    }
}

void WareKeyProcessor::releaseResources()
{
    transport.releaseResources();
}

//==============================================================================
bool WareKeyProcessor::isSupportedFile (const juce::File& f)
{
    return f.existsAsFile() && supportedWildcard().containsIgnoreCase ("*" + f.getFileExtension().toLowerCase() + ";");
}

void WareKeyProcessor::loadFile (const juce::File& f)
{
    {
        const juce::ScopedLock sl (resultLock);
        pendingFile = f;
        filePending = true;
    }
    fileState = FileState::loading;
    fileProgress = 0.0f;

    if (auto* p = apvts.getParameter ("source"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) sourceFile));
    notify();
}

void WareKeyProcessor::togglePlay()
{
    if (fileState.load() != FileState::ready)
        return;

    if (transport.isPlaying())
    {
        transport.stop();
    }
    else
    {
        if (transport.hasStreamFinished())
            transport.setPosition (0.0);
        transport.start();
    }
}

void WareKeyProcessor::seek (float proportion)
{
    if (fileState.load() == FileState::ready)
        transport.setPosition (juce::jlimit (0.0f, 1.0f, proportion) * transport.getLengthInSeconds());
}

float WareKeyProcessor::getPlayPosition() const
{
    const double length = transport.getLengthInSeconds();
    return length > 0.0 ? (float) juce::jlimit (0.0, 1.0, transport.getCurrentPosition() / length) : 0.0f;
}

juce::String WareKeyProcessor::getFileName() const
{
    const juce::ScopedLock sl (resultLock);
    return (filePending ? pendingFile : currentFile).getFileName();
}

juce::String WareKeyProcessor::getFileError() const
{
    const juce::ScopedLock sl (resultLock);
    return fileError;
}

float WareKeyProcessor::getFileLengthSeconds() const
{
    const juce::ScopedLock sl (resultLock);
    return fileLength;
}

std::vector<float> WareKeyProcessor::getOverview() const
{
    const juce::ScopedLock sl (resultLock);
    return overview;
}

DetectionResult WareKeyProcessor::getResult (int source) const
{
    const juce::ScopedLock sl (resultLock);
    return source == sourceLive ? liveResult : fileResult;
}

//==============================================================================
void WareKeyProcessor::run()
{
    while (! threadShouldExit())
    {
        juce::File job;
        {
            const juce::ScopedLock sl (resultLock);
            if (filePending)
            {
                job = pendingFile;
                filePending = false;
            }
        }

        if (job != juce::File())
            loadAndAnalyse (job);

        drainLive();
        if (getSource() == sourceLive)
            analyseLive();

        wait (250);
    }
}

void WareKeyProcessor::loadAndAnalyse (const juce::File& f)
{
    auto fail = [this, &f] (const juce::String& message)
    {
        const juce::ScopedLock sl (resultLock);
        currentFile = f;
        fileError = message;
        fileResult = {};
        overview.clear();
        fileLength = 0.0f;
        fileState = FileState::error;
    };

    // 1) Reproducción: se reemplaza la fuente del transporte (bloqueo interno, seguro con el audio).
    transport.stop();
    transport.setSource (nullptr);
    readerSource = nullptr;

    auto* playReader = formats.createReaderFor (f);
    if (playReader == nullptr)
        return fail ("No se pudo abrir el archivo (formato no soportado o archivo danado).");

    readerSource = std::make_unique<juce::AudioFormatReaderSource> (playReader, true);
    transport.setSource (readerSource.get(), 32768, &readAheadThread, playReader->sampleRate, 2);

    // 2) Lectura completa en mono para el análisis, y forma de onda para la vista.
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
        return fail ("El archivo esta vacio o no se puede leer.");

    const double sr = reader->sampleRate;
    const auto total = (juce::int64) juce::jmin ((double) reader->lengthInSamples, maxFileSeconds * sr);
    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

    // El análisis trabaja a ~22 kHz (filtro antialias + diezmado): menos memoria con temas largos.
    const int factor = juce::jmax (1, juce::roundToInt (sr / 22050.0));
    const double analysisRate = sr / factor;
    analysis::detail::Biquad lp1, lp2;
    lp1.lowPass (analysisRate * 0.4, sr);
    lp2 = lp1;

    std::vector<float> mono;
    mono.reserve ((size_t) (total / factor + 1));
    std::vector<float> peaks ((size_t) overviewSize, 0.0f);
    juce::AudioBuffer<float> chunk (channels, 1 << 16);

    for (juce::int64 pos = 0; pos < total; pos += chunk.getNumSamples())
    {
        if (threadShouldExit())
            return;
        {
            const juce::ScopedLock sl (resultLock);
            if (filePending)
                return;   // llegó otro archivo: se abandona este
        }

        const int n = (int) juce::jmin ((juce::int64) chunk.getNumSamples(), total - pos);
        reader->read (&chunk, 0, n, pos, true, channels > 1);
        for (int i = 0; i < n; ++i)
        {
            const float v = channels > 1 ? 0.5f * (chunk.getSample (0, i) + chunk.getSample (1, i)) : chunk.getSample (0, i);
            const float filtered = factor > 1 ? (float) lp2.process (lp1.process (v)) : v;
            if ((pos + i) % factor == 0)
                mono.push_back (filtered);
            auto& peak = peaks[(size_t) ((pos + i) * overviewSize / total)];
            peak = juce::jmax (peak, std::abs (v));
        }
        fileProgress = 0.6f * (float) (pos + n) / (float) total;
    }

    {
        const juce::ScopedLock sl (resultLock);
        currentFile = f;
        fileError = {};
        overview = peaks;
        fileLength = (float) ((double) reader->lengthInSamples / sr);
    }

    // 3) Análisis.
    DetectionResult r;
    r.seconds = (float) ((double) total / sr);
    r.tempo = analysis::estimateTempo (mono.data(), (int) mono.size(), analysisRate);
    fileProgress = 0.85f;
    r.key = analysis::estimateKey (mono.data(), (int) mono.size(), analysisRate);
    fileProgress = 1.0f;

    {
        const juce::ScopedLock sl (resultLock);
        if (filePending)
            return;
        fileResult = r;
    }

    if (! r.tempo.valid && ! r.key.valid)
        return fail ("El tema es demasiado corto o esta en silencio.");

    fileState = FileState::ready;
}

void WareKeyProcessor::drainLive()
{
    const double rate = liveSampleRate.load();
    if (liveResetRequested.exchange (false) || ! juce::exactlyEqual (rate, liveHistoryRate))
    {
        liveHistoryRate = rate;
        liveHistory.assign ((size_t) (rate * liveWindowSeconds), 0.0f);
        liveWrite = liveFilled = liveSinceAnalysis = 0;
        liveFifo.reset();
        const juce::ScopedLock sl (resultLock);
        liveResult = {};
    }

    int start1, size1, start2, size2;
    liveFifo.prepareToRead (liveFifo.getNumReady(), start1, size1, start2, size2);
    const int size = (int) liveHistory.size();
    auto copy = [&] (int start, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            liveHistory[(size_t) liveWrite] = liveFifoData[(size_t) (start + i)];
            liveWrite = (liveWrite + 1) % size;
        }
    };
    copy (start1, size1);
    copy (start2, size2);
    liveFifo.finishedRead (size1 + size2);

    liveFilled = juce::jmin (size, liveFilled + size1 + size2);
    liveSinceAnalysis += size1 + size2;
    liveSeconds = (float) (liveFilled / rate);
}

void WareKeyProcessor::analyseLive()
{
    const double rate = liveHistoryRate;
    if (liveFilled < rate * liveMinSeconds || liveSinceAnalysis < rate * liveEverySeconds)
        return;

    liveSinceAnalysis = 0;
    liveAnalysing = true;

    const int size = (int) liveHistory.size();
    std::vector<float> audio ((size_t) liveFilled);
    for (int i = 0; i < liveFilled; ++i)
        audio[(size_t) i] = liveHistory[(size_t) ((liveWrite - liveFilled + i + size) % size)];

    DetectionResult r;
    r.seconds = (float) (liveFilled / rate);
    r.tempo = analysis::estimateTempo (audio.data(), liveFilled, rate);
    r.key = analysis::estimateKey (audio.data(), liveFilled, rate);

    {
        const juce::ScopedLock sl (resultLock);
        liveResult = r;
    }
    liveAnalysing = false;
}

//==============================================================================
void WareKeyProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0)
        return;

    float tempo = -1.0f;
    if (auto* playHead = getPlayHead())
        if (auto position = playHead->getPosition())
            if (auto bpm = position->getBpm())
                tempo = (float) *bpm;
    hostBpm = tempo;

    // En vivo: copia (en mono) lo que suena en FL para analizarlo. El audio no se modifica.
    if (getSource() == sourceLive)
    {
        const float* l = buffer.getReadPointer (0);
        const float* r = buffer.getReadPointer (numChannels - 1);
        float peak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
            peak = juce::jmax (peak, std::abs (l[i]), std::abs (r[i]));
        liveLevel = juce::jmax (liveLevel.load(), peak);

        if (peak > liveSilence)
        {
            int s1, n1, s2, n2;
            liveFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
            for (int i = 0; i < n1; ++i) liveFifoData[(size_t) (s1 + i)] = 0.5f * (l[i] + r[i]);
            for (int i = 0; i < n2; ++i) liveFifoData[(size_t) (s2 + i)] = 0.5f * (l[n1 + i] + r[n1 + i]);
            liveFifo.finishedWrite (n1 + n2);
        }
    }

    // Archivo: se suma a la salida para escucharlo desde FL.
    previewGain.setTargetValue (juce::Decibels::decibelsToGain (previewParam->load()));
    if (transport.isPlaying() || transport.getCurrentPosition() > 0.0)
    {
        for (int pos = 0; pos < numSamples;)
        {
            const int n = juce::jmin (numSamples - pos, previewBuffer.getNumSamples());
            juce::AudioSourceChannelInfo info (&previewBuffer, 0, n);
            transport.getNextAudioBlock (info);

            for (int i = 0; i < n; ++i)
            {
                const float g = previewGain.getNextValue();
                if (numChannels > 1)
                {
                    buffer.addSample (0, pos + i, g * previewBuffer.getSample (0, i));
                    buffer.addSample (1, pos + i, g * previewBuffer.getSample (1, i));
                }
                else
                {
                    buffer.addSample (0, pos + i, g * 0.5f * (previewBuffer.getSample (0, i) + previewBuffer.getSample (1, i)));
                }
            }
            pos += n;
        }
    }
}

//==============================================================================
void WareKeyProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);
    {
        const juce::ScopedLock sl (resultLock);
        state.setProperty ("file", (filePending ? pendingFile : currentFile).getFullPathName(), nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareKeyProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            const juce::String path = state.getProperty ("file", "").toString();
            apvts.replaceState (state);

            // Vuelve a cargar el tema que estaba (sin cambiar la fuente elegida).
            if (path.isNotEmpty() && juce::File::isAbsolutePath (path) && isSupportedFile (juce::File (path)))
            {
                const auto source = sourceParam->load();
                loadFile (juce::File (path));
                if (auto* p = apvts.getParameter ("source"))
                    p->setValueNotifyingHost (p->convertTo0to1 (source));
            }
        }
}

juce::AudioProcessorEditor* WareKeyProcessor::createEditor()
{
    return new WareKeyEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareKeyProcessor();
}
