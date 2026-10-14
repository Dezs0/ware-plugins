#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Nivel de voz (por banda) desde el que empieza a bajar el beat, y nivel donde baja todo el RANGO.
    constexpr float presenceFloorDb = -60.0f, presenceSpanDb = 36.0f;
    constexpr float silenceDb = -60.0f;

    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
    }

    float timeToFrameCoeff (float ms, double frameSeconds)
    {
        return 1.0f - std::exp ((float) (-frameSeconds / (juce::jmax (0.5f, ms) * 0.001)));
    }
}

WareSpacerProcessor::WareSpacerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    amountParam  = apvts.getRawParameterValue ("amount");
    rangeParam   = apvts.getRawParameterValue ("range");
    attackParam  = apvts.getRawParameterValue ("attack");
    releaseParam = apvts.getRawParameterValue ("release");
    lowParam     = apvts.getRawParameterValue ("low");
    highParam    = apvts.getRawParameterValue ("high");
    listenParam  = apvts.getRawParameterValue ("listen");
    panParam     = apvts.getRawParameterValue ("pan");

    for (int b = 0; b < numBands; ++b)
    {
        beatDb[(size_t) b] = -100.0f;
        voiceDb[(size_t) b] = -100.0f;
        reductionDb[(size_t) b] = 0.0f;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout WareSpacerProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };

    auto logRange = [] (float lo, float hi, float centre)
    {
        NormalisableRange<float> r { lo, hi };
        r.setSkewForCentre (centre);
        return r;
    };

    addFloat ("amount",  "Amount",    { 0.0f, 100.0f, 0.1f }, 50.0f, "%");
    addFloat ("range",   "Range",     { 3.0f, 24.0f, 0.1f }, 12.0f, "dB");
    addFloat ("attack",  "Attack",    logRange (1.0f, 100.0f, 10.0f), 8.0f, "ms");
    addFloat ("release", "Release",   logRange (20.0f, 1000.0f, 150.0f), 150.0f, "ms");
    addFloat ("low",     "Low Limit", logRange (20.0f, 1000.0f, 150.0f), 100.0f, "Hz");
    addFloat ("high",    "High Limit", logRange (2000.0f, 20000.0f, 8000.0f), 14000.0f, "Hz");
    addFloat ("pan",     "Mid/Side",  { -100.0f, 100.0f, 1.0f }, 0.0f, "");
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "listen", 1 }, "Listen Sidechain", false));

    return layout;
}

float WareSpacerProcessor::bandCentreHz (int band)
{
    return lowestHz * std::pow (highestHz / lowestHz, ((float) band + 0.5f) / (float) numBands);
}

bool WareSpacerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    if (out != layouts.getMainInputChannelSet())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto& sc = layouts.inputBuses[1];
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void WareSpacerProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    // Ventana de ~21 ms a cualquier frecuencia de muestreo.
    const int order = sampleRate <= 50000.0 ? 10 : sampleRate <= 100000.0 ? 11 : 12;
    fft = std::make_unique<juce::dsp::FFT> (order);
    fftSize = 1 << order;
    hop = fftSize / 4;
    setLatencySamples (fftSize);   // el DAW la compensa sola

    window.resize ((size_t) fftSize);
    for (int k = 0; k < fftSize; ++k)
        window[(size_t) k] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) k / (float) fftSize);

    for (auto& r : inRing)  r.assign ((size_t) fftSize, 0.0f);
    for (auto& r : outRing) r.assign ((size_t) fftSize, 0.0f);
    scRing.assign ((size_t) fftSize, 0.0f);
    work.assign ((size_t) fftSize * 2, 0.0f);
    scWork.assign ((size_t) fftSize * 2, 0.0f);
    binDb.assign ((size_t) fftSize / 2 + 1, 0.0f);
    ringPos = hopCount = 0;

    // Cada bin de la FFT: a qué banda pertenece y su posición (con decimales) entre bandas.
    bandPosOfBin.resize ((size_t) fftSize / 2 + 1);
    const float logSpan = std::log (highestHz / lowestHz);
    for (int k = 0; k <= fftSize / 2; ++k)
    {
        const float hz = juce::jmax (1.0f, (float) (k * sampleRate / fftSize));
        const float pos = std::log (hz / lowestHz) / logSpan * (float) numBands;
        bandPosOfBin[(size_t) k] = juce::jlimit (0.0f, (float) numBands - 1.0f, pos - 0.5f);
    }

    // Bins de cada banda. Las bandas graves más angostas que un bin usan el bin más cercano a su centro.
    const double binHz = sampleRate / fftSize;
    for (int b = 0; b < numBands; ++b)
    {
        const double lo = lowestHz * std::pow (highestHz / lowestHz, (double) b / numBands);
        const double hi = lowestHz * std::pow (highestHz / lowestHz, (double) (b + 1) / numBands);
        int first = (int) std::ceil (lo / binHz), last = (int) std::ceil (hi / binHz) - 1;
        if (b == 0) first = 1;
        if (b == numBands - 1) last = fftSize / 2;
        if (last < first)
            first = last = juce::jlimit (1, fftSize / 2, juce::roundToInt (bandCentreHz (b) / binHz));
        bandFirstBin[(size_t) b] = juce::jlimit (1, fftSize / 2, first);
        bandLastBin[(size_t) b] = juce::jlimit (1, fftSize / 2, last);
    }

    reduction.fill (0.0f);
    silentSeconds = 10.0f;
    scPeakEnv = 0.0f;
    scPeakRelease = msToCoeff (300.0f, sampleRate);
}

void WareSpacerProcessor::processFrame (int numMain, bool hasSidechain)
{
    const float norm = 1.0f / juce::square ((float) fftSize * 0.25f);   // seno de amplitud 1 = 0 dB
    const int half = fftSize / 2;

    auto loadFrame = [this] (const std::vector<float>& ring, std::vector<float>& dest)
    {
        for (int k = 0; k < fftSize; ++k)
            dest[(size_t) k] = ring[(size_t) ((ringPos + k) & (fftSize - 1))] * window[(size_t) k];
        std::fill (dest.begin() + fftSize, dest.end(), 0.0f);
    };

    auto bandLevels = [&] (const std::vector<float>& spectrum, std::array<float, numBands>& power, float scale)
    {
        for (int b = 0; b < numBands; ++b)
            for (int k = bandFirstBin[(size_t) b]; k <= bandLastBin[(size_t) b]; ++k)
            {
                const float re = spectrum[(size_t) (2 * k)], im = spectrum[(size_t) (2 * k + 1)];
                power[(size_t) b] += (re * re + im * im) * norm * scale;
            }
    };

    // --- Fuente (sidechain): nivel por banda ---
    std::array<float, numBands> voicePower {};
    if (hasSidechain)
    {
        loadFrame (scRing, scWork);
        fft->performRealOnlyForwardTransform (scWork.data());
        bandLevels (scWork, voicePower, 1.0f);
    }

    // --- Cuánto baja cada banda ---
    const float amount = amountParam->load() * 0.01f;
    const float range = rangeParam->load();
    const float lowHz = lowParam->load(), highHz = highParam->load();
    const double frameSeconds = (double) hop / currentSampleRate;
    const float attackCoeff = timeToFrameCoeff (attackParam->load(), frameSeconds);
    const float releaseCoeff = timeToFrameCoeff (releaseParam->load(), frameSeconds);

    float maxRed = 0.0f;
    for (int b = 0; b < numBands; ++b)
    {
        const float vDb = 10.0f * std::log10 (voicePower[(size_t) b] + 1.0e-12f);
        const float presence = juce::jlimit (0.0f, 1.0f, (vDb - presenceFloorDb) / presenceSpanDb);

        // DESDE / HASTA con bordes suaves (1/3 de octava).
        const float fc = bandCentreHz (b);
        const float inside = juce::jlimit (0.0f, 1.0f, std::log2 (fc / lowHz) * 3.0f + 1.0f)
                           * juce::jlimit (0.0f, 1.0f, std::log2 (highHz / fc) * 3.0f + 1.0f);

        const float target = hasSidechain ? range * amount * presence * inside : 0.0f;
        auto& r = reduction[(size_t) b];
        r += (target - r) * (target > r ? attackCoeff : releaseCoeff);

        voiceDb[(size_t) b] = vDb;
        reductionDb[(size_t) b] = r;
        maxRed = juce::jmax (maxRed, r);
    }
    maxReduction = maxRed;

    // Ganancia de cada bin, interpolada entre bandas (sin escalones).
    for (int k = 0; k <= half; ++k)
    {
        const float pos = bandPosOfBin[(size_t) k];
        const int b0 = (int) pos;
        const int b1 = juce::jmin (numBands - 1, b0 + 1);
        const float t = pos - (float) b0;
        binDb[(size_t) k] = reduction[(size_t) b0] + t * (reduction[(size_t) b1] - reduction[(size_t) b0]);
    }

    // MID/SIDE: -100 = solo los costados, 0 = todo, +100 = solo el centro. En mono se aplica entero.
    const float pan = panParam->load() * 0.01f;
    const float chanScale[2] = { numMain < 2 ? 1.0f : juce::jmin (1.0f, 1.0f + pan),
                                 juce::jmin (1.0f, 1.0f - pan) };

    // --- Pista: aplicar y volver a armar la señal (overlap-add) ---
    std::array<float, numBands> beatPower {};
    const float olaScale = 1.0f / 1.5f;   // suma de Hann² con 75% de solapamiento
    for (int ch = 0; ch < numMain; ++ch)
    {
        loadFrame (inRing[(size_t) ch], work);
        fft->performRealOnlyForwardTransform (work.data());

        const float scale = chanScale[ch];
        for (int k = 0; k <= half; ++k)
        {
            const float g = juce::Decibels::decibelsToGain (-binDb[(size_t) k] * scale);
            work[(size_t) (2 * k)] *= g;
            work[(size_t) (2 * k + 1)] *= g;
            if (k > 0 && k < half)
            {
                work[(size_t) (2 * (fftSize - k))] *= g;
                work[(size_t) (2 * (fftSize - k) + 1)] *= g;
            }
        }

        bandLevels (work, beatPower, 1.0f);      // la pista ya con el hueco (lo que se ve)
        fft->performRealOnlyInverseTransform (work.data());

        auto& out = outRing[(size_t) ch];
        for (int k = 0; k < fftSize; ++k)
            out[(size_t) ((ringPos + k) & (fftSize - 1))] += work[(size_t) k] * window[(size_t) k] * olaScale;
    }

    for (int b = 0; b < numBands; ++b)
        beatDb[(size_t) b] = 10.0f * std::log10 (beatPower[(size_t) b] + 1.0e-12f);
}

void WareSpacerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto main = getBusBuffer (buffer, false, 0);
    const int numSamples = buffer.getNumSamples();
    const int numMain = juce::jmin (2, main.getNumChannels());
    if (numMain == 0 || fft == nullptr)
        return;

    // Sidechain: puede no existir (el DAW no la ofrece) o estar desactivada.
    juce::AudioBuffer<float> sc;
    bool hasSidechain = false;
    if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
    {
        sc = getBusBuffer (buffer, true, 1);
        hasSidechain = sc.getNumChannels() > 0;
    }

    const bool listen = listenParam->load() > 0.5f;
    const float* scChans[2] = { hasSidechain ? sc.getReadPointer (0) : nullptr,
                                hasSidechain ? sc.getReadPointer (juce::jmin (1, sc.getNumChannels() - 1)) : nullptr };
    float* chans[2] = { main.getWritePointer (0), numMain > 1 ? main.getWritePointer (1) : nullptr };
    float scPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float scSample = hasSidechain ? 0.5f * (scChans[0][i] + scChans[1][i]) : 0.0f;
        scRing[(size_t) ringPos] = scSample;
        scPeak = juce::jmax (scPeak, std::abs (scSample));

        // En estéreo se procesa en mid/side (0 = centro, 1 = costados).
        if (numMain == 2)
        {
            inRing[0][(size_t) ringPos] = 0.5f * (chans[0][i] + chans[1][i]);
            inRing[1][(size_t) ringPos] = 0.5f * (chans[0][i] - chans[1][i]);
            const float mid = outRing[0][(size_t) ringPos], side = outRing[1][(size_t) ringPos];
            chans[0][i] = listen ? scSample : mid + side;
            chans[1][i] = listen ? scSample : mid - side;
            outRing[0][(size_t) ringPos] = outRing[1][(size_t) ringPos] = 0.0f;
        }
        else
        {
            inRing[0][(size_t) ringPos] = chans[0][i];
            chans[0][i] = listen ? scSample : outRing[0][(size_t) ringPos];
            outRing[0][(size_t) ringPos] = 0.0f;
        }

        ringPos = (ringPos + 1) & (fftSize - 1);
        if (++hopCount >= hop)
        {
            hopCount = 0;
            processFrame (numMain, hasSidechain);
        }
    }

    // Semáforo de la sidechain.
    scPeakEnv = juce::jmax (scPeak, scPeakEnv * std::pow (scPeakRelease, (float) numSamples));
    sidechainLevel = scPeakEnv;
    if (juce::Decibels::gainToDecibels (scPeak, -100.0f) > silenceDb)
        silentSeconds = 0.0f;
    else
        silentSeconds += (float) (numSamples / currentSampleRate);

    sidechainState = (int) (! hasSidechain ? SidechainState::notConnected
                            : silentSeconds < 0.6f ? SidechainState::receiving : SidechainState::silent);
}

void WareSpacerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void WareSpacerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* WareSpacerProcessor::createEditor()
{
    return new WareSpacerEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareSpacerProcessor();
}
