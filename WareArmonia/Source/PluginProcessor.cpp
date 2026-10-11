#include "PluginProcessor.h"
#include "PluginEditor.h"

const std::array<const char*, 12> WareArmoniaProcessor::noteNames {{
    "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si"
}};

//                                                   grados  semitonos (LIBRE)
const std::array<HarmonyInterval, 11> WareArmoniaProcessor::intervals {{
    { "Apagada",        0,   0 },
    { "3a arriba",      2,   4 },
    { "4a arriba",      3,   5 },
    { "5a arriba",      4,   7 },
    { "6a arriba",      5,   9 },
    { "Octava arriba",  7,  12 },
    { "3a abajo",      -2,  -4 },
    { "4a abajo",      -3,  -5 },
    { "5a abajo",      -4,  -7 },
    { "6a abajo",      -5,  -9 },
    { "Octava abajo",  -7, -12 },
}};

//                                              voz 1  voz 2  vol 1  vol 2  ancho  humanizar
const std::array<HarmonyStyle, 5> WareArmoniaProcessor::styles {{
    { "Coro pop (3a + 5a arriba)",       1,  3,  70.0f, 55.0f, 60.0f, 30.0f },
    { "Duo (3a arriba)",                 1,  0,  75.0f,  0.0f,  0.0f, 20.0f },
    { "Voz grave (octava abajo)",       10,  0,  60.0f,  0.0f,  0.0f, 15.0f },
    { "Angelical (octava + 5a arriba)",  5,  3,  50.0f, 45.0f, 80.0f, 40.0f },
    { "Oscuro (3a + 6a abajo)",          6,  9,  65.0f, 50.0f, 70.0f, 30.0f },
}};

namespace
{
    constexpr int majorScale[7] { 0, 2, 4, 5, 7, 9, 11 };
    constexpr int minorScale[7] { 0, 2, 3, 5, 7, 8, 10 };

    constexpr float glideSeconds   = 0.02f;   // al cambiar de nota la armonía se desliza (suena natural)
    constexpr float maxDriftCents  = 10.0f;   // desafinación lenta con HUMANIZAR al máximo
    constexpr int   silenceReadings = 24;     // ~120 ms sin tono claro = "no estás cantando"

    int floorDiv (int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }

    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
    }
}

//==============================================================================
void WareArmoniaProcessor::PitchDetector::prepare (double sampleRate)
{
    decimation = juce::jmax (1, juce::roundToInt (sampleRate / 24000.0));
    analysisRate = sampleRate / decimation;
    tauMin = juce::jmax (2, (int) (analysisRate / 1000.0));            // hasta 1000 Hz
    tauMax = juce::jmin (bufferSize - window - 2, (int) (analysisRate / 60.0));   // desde 60 Hz
    reset();
}

void WareArmoniaProcessor::PitchDetector::reset()
{
    ring.fill (0.0f);
    writePos = hopCount = decimCount = 0;
    decimSum = 0.0f;
    pitch = -1.0f;
}

bool WareArmoniaProcessor::PitchDetector::push (float sample)
{
    decimSum += sample;
    if (++decimCount < decimation)
        return false;

    const float v = decimSum / (float) decimation;
    decimSum = 0.0f;
    decimCount = 0;

    // Buffer duplicado: los últimos "bufferSize" valores siempre están contiguos.
    ring[(size_t) writePos] = v;
    ring[(size_t) (writePos + bufferSize)] = v;
    writePos = (writePos + 1) % bufferSize;

    if (++hopCount < hop)
        return false;

    hopCount = 0;
    analyse();
    return true;
}

void WareArmoniaProcessor::PitchDetector::analyse()
{
    const float* x = ring.data() + writePos + bufferSize - (window + tauMax + 1);

    double energy = 0.0;
    for (int j = 0; j < window; ++j)
        energy += (double) x[j] * x[j];

    if (energy / window < 1.0e-5)   // por debajo de ~-50 dB: no hay voz
    {
        pitch = -1.0f;
        return;
    }

    // YIN: diferencia cuadrada, normalizada por la media acumulada.
    diff[0] = 1.0f;
    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double d = 0.0;
        for (int j = 0; j < window; ++j)
        {
            const float delta = x[j] - x[j + tau];
            d += (double) delta * delta;
        }
        running += d;
        diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
    }

    int best = -1;
    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (diff[(size_t) tau] < 0.15f)
        {
            while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    }

    if (best < 0)
    {
        pitch = -1.0f;
        return;
    }

    const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
    const float denom = a - 2.0f * b + c;
    const float refined = (float) best + (std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f);
    const float freq = (float) analysisRate / refined;
    pitch = 69.0f + 12.0f * std::log2 (freq / 440.0f);
}

//==============================================================================
void WareArmoniaProcessor::Shifter::prepare (double sampleRate)
{
    const int size = juce::nextPowerOfTwo ((int) (sampleRate * 0.25));
    line.assign ((size_t) size, 0.0f);
    mask = size - 1;
    windowSamples = targetWindow = (float) (sampleRate * 0.03);
    minWindow = (float) (sampleRate * 0.012);
    maxWindow = (float) (sampleRate * 0.05);
    windowSmooth = 1.0f - std::exp (-1.0f / (0.03f * (float) sampleRate));
    reset();
}

void WareArmoniaProcessor::Shifter::setPeriod (float periodSamples)
{
    if (periodSamples <= 1.0f)
        return;
    // Media ventana = número entero de períodos, cerca de 15 ms.
    const float half = 0.5f * (minWindow + maxWindow) * 0.5f;
    const float periods = juce::jmax (1.0f, std::round (half / periodSamples));
    targetWindow = juce::jlimit (minWindow, maxWindow, 2.0f * periods * periodSamples);
}

void WareArmoniaProcessor::Shifter::reset()
{
    std::fill (line.begin(), line.end(), 0.0f);
    writePos = 0;
    phase = 0.0f;
}

float WareArmoniaProcessor::Shifter::read (double delay) const
{
    const double pos = (double) writePos - delay;
    const double floorPos = std::floor (pos);
    const int i = (int) floorPos;
    const float t = (float) (pos - floorPos);
    const float a = line[(size_t) (i & mask)];
    const float b = line[(size_t) ((i + 1) & mask)];
    return a + t * (b - a);
}

float WareArmoniaProcessor::Shifter::process (float x, float ratio, float extraDelay)
{
    line[(size_t) writePos] = x;
    windowSamples += (targetWindow - windowSamples) * windowSmooth;

    // Dos lecturas que recorren la ventana a distinta velocidad que la escritura (eso cambia el tono),
    // desfasadas media ventana y cruzadas con sen² / cos² (suman siempre 1).
    phase += (1.0f - ratio) / windowSamples;
    phase -= std::floor (phase);
    const float phase2 = phase + 0.5f - (phase >= 0.5f ? 1.0f : 0.0f);
    const float g1 = juce::square (std::sin (juce::MathConstants<float>::pi * phase));

    const float base = 2.0f + extraDelay;
    const float y = g1 * read (base + phase * windowSamples) + (1.0f - g1) * read (base + phase2 * windowSamples);

    writePos = (writePos + 1) & mask;
    return y;
}

//==============================================================================
WareArmoniaProcessor::WareArmoniaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    keyParam      = apvts.getRawParameterValue ("key");
    scaleParam    = apvts.getRawParameterValue ("scale");
    voiceParam[0] = apvts.getRawParameterValue ("voice1");
    voiceParam[1] = apvts.getRawParameterValue ("voice2");
    levelParam[0] = apvts.getRawParameterValue ("level1");
    levelParam[1] = apvts.getRawParameterValue ("level2");
    widthParam    = apvts.getRawParameterValue ("width");
    humanParam    = apvts.getRawParameterValue ("humanize");
    soloParam     = apvts.getRawParameterValue ("solo");
}

juce::AudioProcessorValueTreeState::ParameterLayout WareArmoniaProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray keys, intervalNames;
    for (auto* n : noteNames) keys.add (n);
    for (const auto& i : intervals) intervalNames.add (i.name);

    const auto& s = styles[0];   // por defecto: Coro pop
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", keys, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", StringArray { "Mayor", "Menor", "Libre" }, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "voice1", 1 }, "Voice 1", intervalNames, s.voice1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "voice2", 1 }, "Voice 2", intervalNames, s.voice2));

    auto addFloat = [&layout] (const char* id, const char* name, float def)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> { 0.0f, 100.0f, 0.1f }, def,
                                                           AudioParameterFloatAttributes().withLabel ("%")));
    };

    addFloat ("level1",   "Voice 1 Level", s.level1);
    addFloat ("level2",   "Voice 2 Level", s.level2);
    addFloat ("width",    "Width",         s.width);
    addFloat ("humanize", "Humanize",      s.humanize);
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "solo", 1 }, "Harmonies Only", false));

    return layout;
}

int WareArmoniaProcessor::getInterval (int voice) const
{
    return juce::jlimit (0, (int) intervals.size() - 1, (int) voiceParam[voice]->load());
}

int WareArmoniaProcessor::harmonyNote (int sung, int key, int scale, int interval)
{
    if (sung < 0 || interval <= 0 || interval >= (int) intervals.size())
        return -1;

    const auto& iv = intervals[(size_t) interval];
    if (scale == 2)   // LIBRE: intervalo fijo en semitonos
        return sung + iv.semitones;

    const int* sc = scale == 0 ? majorScale : minorScale;
    const int rel = sung - key;
    const int octave = floorDiv (rel, 12);
    const int pc = rel - 12 * octave;

    // Grado de la escala de la nota cantada (si está fuera de la escala, el grado de abajo).
    int degree = 0;
    for (int i = 0; i < 7; ++i)
        if (sc[i] <= pc)
            degree = i;

    const int target = degree + iv.steps;
    const int targetOctave = floorDiv (target, 7);
    return key + 12 * (octave + targetOctave) + sc[target - 7 * targetOctave];
}

juce::String WareArmoniaProcessor::noteName (int midiNote)
{
    if (midiNote < 0)
        return "-";
    return juce::String (noteNames[(size_t) (midiNote % 12)]) + juce::String (midiNote / 12 - 1);
}

void WareArmoniaProcessor::applyStyle (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) styles.size()))
        return;

    const auto& s = styles[(size_t) index];
    auto set = [this] (const char* id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    };

    set ("voice1", (float) s.voice1);
    set ("voice2", (float) s.voice2);
    set ("level1", s.level1);
    set ("level2", s.level2);
    set ("width", s.width);
    set ("humanize", s.humanize);
}

bool WareArmoniaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareArmoniaProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0);

    detector.prepare (sampleRate);
    for (auto& s : shifters)
        s.prepare (sampleRate);

    currentNote = -1;
    silentReadings = silenceReadings;
    semis = targetSemis = { 0.0f, 0.0f };
    glideCoeff = 1.0f - std::exp (-1.0f / (glideSeconds * (float) sampleRate));

    for (auto* s : { &gain[0], &gain[1], &pan[0], &pan[1], &human, &dryMix })
        s->reset (sampleRate, 0.05);
    gain[0].setCurrentAndTargetValue (0.0f);
    gain[1].setCurrentAndTargetValue (0.0f);
    pan[0].setCurrentAndTargetValue (0.0f);
    pan[1].setCurrentAndTargetValue (0.0f);
    human.setCurrentAndTargetValue (humanParam->load() * 0.01f);
    dryMix.setCurrentAndTargetValue (soloParam->load() > 0.5f ? 0.0f : 1.0f);

    driftPhase[0] = 0.0;
    driftPhase[1] = 1.7;
    driftInc = juce::MathConstants<double>::twoPi * 0.31 / sampleRate;
    levelEnv = 0.0f;
    levelRelease = msToCoeff (250.0f, sampleRate);

    sungPitch = -1.0f;
    sungNote = -1;
    voiceNote[0] = voiceNote[1] = -1;
}

void WareArmoniaProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0)
        return;

    const int key = getKey(), scale = getScale();
    const int iv[2] = { getInterval (0), getInterval (1) };
    const bool on[2] = { iv[0] > 0, iv[1] > 0 };

    // Nota de cada voz para la última nota cantada (se recalcula si cambias tonalidad o intervalo).
    auto updateTargets = [&]
    {
        for (int v = 0; v < 2; ++v)
        {
            const int target = harmonyNote (currentNote, key, scale, iv[v]);
            if (target >= 0)
                targetSemis[(size_t) v] = (float) (target - currentNote);
        }
    };
    updateTargets();

    const float w = widthParam->load() * 0.01f;
    for (int v = 0; v < 2; ++v)
    {
        gain[v].setTargetValue (on[v] && currentNote >= 0 ? levelParam[v]->load() * 0.01f : 0.0f);
        // Con una sola voz va al centro; con dos, ANCHO las abre a izquierda y derecha.
        pan[v].setTargetValue (on[0] && on[1] ? (v == 0 ? -w : w) : 0.0f);
    }
    human.setTargetValue (humanParam->load() * 0.01f);
    dryMix.setTargetValue (soloParam->load() > 0.5f ? 0.0f : 1.0f);

    float* channels[2] = { buffer.getWritePointer (0), numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    const float delayScale = (float) currentSampleRate;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inL = channels[0][i];
        const float inR = numChannels > 1 ? channels[1][i] : inL;
        const float mono = 0.5f * (inL + inR);

        const float level = std::abs (mono);
        levelEnv = level > levelEnv ? level : level + (levelEnv - level) * levelRelease;

        if (detector.push (mono))
        {
            const float p = detector.pitch;
            if (p > 0.0f)
            {
                silentReadings = 0;
                // Histéresis: no salta de nota por el vibrato.
                if (currentNote < 0 || std::abs (p - (float) currentNote) > 0.65f)
                {
                    const bool first = currentNote < 0;
                    currentNote = juce::roundToInt (p);
                    updateTargets();
                    if (first)
                        semis = targetSemis;   // la primera nota entra sin deslizarse
                }
                sungPitch = p;

                const float period = (float) currentSampleRate / (440.0f * std::exp2 ((p - 69.0f) / 12.0f));
                for (auto& s : shifters)
                    s.setPeriod (period);
            }
            else if (++silentReadings >= silenceReadings)
            {
                sungPitch = -1.0f;
            }

            for (int v = 0; v < 2; ++v)
                gain[v].setTargetValue (on[v] && currentNote >= 0 ? levelParam[v]->load() * 0.01f : 0.0f);
        }

        const float h = human.getNextValue();
        const float dm = dryMix.getNextValue();
        float outL = dm * inL, outR = dm * inR;

        for (int v = 0; v < 2; ++v)
        {
            const float g = gain[v].getNextValue();
            const float pn = pan[v].getNextValue();
            semis[(size_t) v] += (targetSemis[(size_t) v] - semis[(size_t) v]) * glideCoeff;

            driftPhase[v] += driftInc * (v == 0 ? 1.0 : 1.37);
            if (driftPhase[v] > juce::MathConstants<double>::twoPi)
                driftPhase[v] -= juce::MathConstants<double>::twoPi;
            const float cents = h * maxDriftCents * (float) std::sin (driftPhase[v]);
            const float ratio = std::exp2 ((semis[(size_t) v] + cents * 0.01f) / 12.0f);

            // HUMANIZAR también atrasa un poco cada voz (como un cantante de verdad que entra después).
            const float extra = h * delayScale * (v == 0 ? 0.006f : 0.011f);
            const float y = shifters[(size_t) v].process (mono, ratio, extra) * g;

            if (numChannels > 1)
            {
                const float angle = (pn + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
                outL += y * juce::jmin (1.0f, juce::MathConstants<float>::sqrt2 * std::cos (angle));
                outR += y * juce::jmin (1.0f, juce::MathConstants<float>::sqrt2 * std::sin (angle));
            }
            else
            {
                outL += y;
            }
        }

        channels[0][i] = outL;
        if (numChannels > 1)
            channels[1][i] = outR;
    }

    inputLevel = levelEnv;
    const bool singing = sungPitch.load() > 0.0f;
    sungNote = singing ? currentNote : -1;
    for (int v = 0; v < 2; ++v)
        voiceNote[v] = singing ? harmonyNote (currentNote, key, scale, iv[v]) : -1;
}

void WareArmoniaProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void WareArmoniaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* WareArmoniaProcessor::createEditor()
{
    return new WareArmoniaEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareArmoniaProcessor();
}
