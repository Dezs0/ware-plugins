#include "PluginProcessor.h"
#include "PluginEditor.h"

const std::array<DelayDivision, 7> WareDelayProcessor::divisions {{
    { "1/2",   "blanca",               2.0 },
    { "1/4",   "negra",                1.0 },
    { "1/4 .", "negra con puntillo",   1.5 },
    { "1/8",   "corchea",              0.5 },
    { "1/8 .", "corchea con puntillo", 0.75 },
    { "1/8 T", "corchea de tresillo",  1.0 / 3.0 },
    { "1/16",  "semicorchea",          0.25 },
}};

//                                       nota  rep.   eco   oscur. ancho  duck   suciedad
const std::array<DelayStyle, 5> WareDelayProcessor::styles {{
    { "Under (estilo Carti)",            1,   45.0f, 35.0f, 65.0f, 80.0f, 60.0f, 25.0f },
    { "Rage / Whole Lotta Red",          3,   55.0f, 40.0f, 50.0f, 100.0f, 45.0f, 60.0f },
    { "Rebote corto",                    6,   30.0f, 30.0f, 40.0f, 100.0f, 50.0f, 10.0f },
    { "Eco largo oscuro",                0,   60.0f, 30.0f, 80.0f, 60.0f, 70.0f, 20.0f },
    { "Limpio",                          2,   35.0f, 30.0f, 20.0f, 50.0f, 30.0f, 0.0f },
}};

namespace
{
    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
    }

    constexpr double maxDelaySeconds = 4.5;
    constexpr float lowCutHz = 220.0f;         // las repeticiones no llevan graves (no embarran la voz)
    constexpr float glideSeconds = 0.06f;      // al cambiar de nota o de BPM el tiempo se desliza (efecto cinta)
    constexpr float maxWobbleMs = 1.2f;        // vaivén de cinta con SUCIEDAD al máximo

    // OSCURIDAD: 0% -> 16 kHz, 100% -> 1.2 kHz (escala logarítmica).
    float darkToHz (float dark01)
    {
        return 16000.0f * std::pow (1200.0f / 16000.0f, dark01);
    }
}

WareDelayProcessor::WareDelayProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    divisionParam = apvts.getRawParameterValue ("division");
    feedbackParam = apvts.getRawParameterValue ("feedback");
    echoParam     = apvts.getRawParameterValue ("echo");
    darkParam     = apvts.getRawParameterValue ("dark");
    widthParam    = apvts.getRawParameterValue ("width");
    duckParam     = apvts.getRawParameterValue ("duck");
    dirtParam     = apvts.getRawParameterValue ("dirt");
    bpmParam      = apvts.getRawParameterValue ("bpm");
    wetOnlyParam  = apvts.getRawParameterValue ("wetOnly");
}

juce::AudioProcessorValueTreeState::ParameterLayout WareDelayProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray divisionNames;
    for (const auto& d : divisions)
        divisionNames.add (d.name);

    const auto& s = styles[0];   // por defecto: Under (estilo Carti)
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "division", 1 }, "Time", divisionNames, s.division));

    auto addFloat = [&layout] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };

    addFloat ("echo",     "Echo Level", { 0.0f, 100.0f, 0.1f }, s.echo, "%");
    addFloat ("feedback", "Feedback",   { 0.0f, 95.0f, 0.1f }, s.feedback, "%");
    addFloat ("dark",     "Darkness",   { 0.0f, 100.0f, 0.1f }, s.dark, "%");
    addFloat ("width",    "Width",      { 0.0f, 100.0f, 0.1f }, s.width, "%");
    addFloat ("duck",     "Ducking",    { 0.0f, 100.0f, 0.1f }, s.duck, "%");
    addFloat ("dirt",     "Dirt",       { 0.0f, 100.0f, 0.1f }, s.dirt, "%");
    addFloat ("bpm",      "Manual BPM", { 40.0f, 240.0f, 1.0f }, 140.0f, "BPM");
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "wetOnly", 1 }, "Echo Only", false));

    return layout;
}

int WareDelayProcessor::getDivisionIndex() const
{
    return juce::jlimit (0, (int) divisions.size() - 1, (int) divisionParam->load());
}

void WareDelayProcessor::applyStyle (int index)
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

    set ("division", (float) s.division);
    set ("feedback", s.feedback);
    set ("echo", s.echo);
    set ("dark", s.dark);
    set ("width", s.width);
    set ("duck", s.duck);
    set ("dirt", s.dirt);
}

bool WareDelayProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareDelayProcessor::setFilter (Biquad& f, bool highPass, float freq, double sampleRate)
{
    // Butterworth de 2º orden (RBJ, Q = 0.707): sin picos, no realimenta de más.
    const double w0    = juce::MathConstants<double>::twoPi * juce::jmin ((double) freq, sampleRate * 0.45) / sampleRate;
    const double cosw  = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * juce::MathConstants<double>::sqrt2 * 0.5);
    const double a0    = 1.0 + alpha;
    const double k     = highPass ? (1.0 + cosw) * 0.5 : (1.0 - cosw) * 0.5;

    f.b0 = (float) (k / a0);
    f.b1 = (float) ((highPass ? -2.0 : 2.0) * k / a0);
    f.b2 = f.b0;
    f.a1 = (float) (-2.0 * cosw / a0);
    f.a2 = (float) ((1.0 - alpha) / a0);
}

void WareDelayProcessor::resetDelay()
{
    for (auto& l : lines)
        std::fill (l.begin(), l.end(), 0.0f);
    for (auto& f : lowCut)  { f.z1 = f.z2 = 0.0f; }
    for (auto& f : highCut) { f.z1 = f.z2 = 0.0f; }
    writePos = 0;
    duckEnv = 0.0f;
    wobblePhase = 0.0;
}

void WareDelayProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0);

    const int size = juce::nextPowerOfTwo ((int) std::ceil (sampleRate * maxDelaySeconds) + 8);
    for (auto& l : lines)
        l.assign ((size_t) size, 0.0f);
    lineMask = size - 1;
    resetDelay();

    for (auto& f : lowCut) setFilter (f, true, lowCutHz, sampleRate);
    lastDark = -1.0f;

    for (auto* s : { &echo, &feedback, &width, &duck, &dirt, &dryMix })
        s->reset (sampleRate, 0.05);
    echo.setCurrentAndTargetValue (echoParam->load() * 0.01f);
    feedback.setCurrentAndTargetValue (feedbackParam->load() * 0.01f);
    width.setCurrentAndTargetValue (widthParam->load() * 0.01f);
    duck.setCurrentAndTargetValue (duckParam->load() * 0.01f);
    dirt.setCurrentAndTargetValue (dirtParam->load() * 0.01f);
    dryMix.setCurrentAndTargetValue (wetOnlyParam->load() > 0.5f ? 0.0f : 1.0f);

    delaySamples = 0.0;   // se fija en el primer bloque, sin deslizar
    delayGlide = 1.0 - std::exp (-1.0 / (glideSeconds * sampleRate));

    duckAttack  = msToCoeff (4.0f, sampleRate);
    duckRelease = msToCoeff (280.0f, sampleRate);
    wobbleInc = juce::MathConstants<double>::twoPi * 0.9 / sampleRate;

    historyHop = juce::jmax (1, juce::roundToInt (sampleRate * 0.01));
    historyCount = 0;
    historyPeak = {};
    historyFifo.reset();
}

int WareDelayProcessor::popHistory (LevelPoint* dest, int maxPoints)
{
    int start1, size1, start2, size2;
    historyFifo.prepareToRead (maxPoints, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) dest[i] = historyData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = historyData[(size_t) (start2 + i)];

    historyFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

float WareDelayProcessor::readDelay (const std::vector<float>& line, double d) const
{
    // Interpolación Hermite de 4 puntos (tiempos fraccionarios sin "zumbido" al deslizar).
    const double pos = (double) writePos - d;
    const double floorPos = std::floor (pos);
    const int i = (int) floorPos;
    const float t = (float) (pos - floorPos);

    const float y0 = line[(size_t) ((i - 1) & lineMask)];
    const float y1 = line[(size_t) (i & lineMask)];
    const float y2 = line[(size_t) ((i + 1) & lineMask)];
    const float y3 = line[(size_t) ((i + 2) & lineMask)];

    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void WareDelayProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0 || lines[0].empty())
        return;

    // --- Tempo: el del DAW si lo informa; si no, el BPM manual ---
    float bpm = -1.0f;
    if (auto* playHead = getPlayHead())
        if (auto position = playHead->getPosition())
            if (auto hostTempo = position->getBpm())
                bpm = (float) *hostTempo;

    hostBpm = bpm > 0.0f ? bpm : -1.0f;
    if (bpm <= 0.0f)
        bpm = bpmParam->load();
    bpm = juce::jlimit (20.0f, 400.0f, bpm);
    bpmInUse = bpm;

    const double maxDelay = (double) lineMask - currentSampleRate * maxWobbleMs * 0.002 - 4.0;
    const double targetDelay = juce::jlimit (4.0, maxDelay, getDivisionBeats() * 60.0 / bpm * currentSampleRate);
    if (delaySamples <= 0.0)
        delaySamples = targetDelay;
    delayMs = (float) (1000.0 * targetDelay / currentSampleRate);

    // --- Parámetros del bloque ---
    echo.setTargetValue (echoParam->load() * 0.01f);
    feedback.setTargetValue (feedbackParam->load() * 0.01f);
    width.setTargetValue (widthParam->load() * 0.01f);
    duck.setTargetValue (duckParam->load() * 0.01f);
    dirt.setTargetValue (dirtParam->load() * 0.01f);
    dryMix.setTargetValue (wetOnlyParam->load() > 0.5f ? 0.0f : 1.0f);

    if (const float dark = darkParam->load(); std::abs (dark - lastDark) > 0.01f)
    {
        for (auto& f : highCut) setFilter (f, false, darkToHz (dark * 0.01f), currentSampleRate);
        lastDark = dark;
    }

    float* channels[2] = { buffer.getWritePointer (0), numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    const float wobbleDepth = (float) currentSampleRate * maxWobbleMs * 0.001f;
    float blockDuck = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float e  = echo.getNextValue();
        const float fb = feedback.getNextValue();
        const float w  = width.getNextValue();
        const float dk = duck.getNextValue();
        const float dt = dirt.getNextValue();
        const float dm = dryMix.getNextValue();

        const float inL = channels[0][i];
        const float inR = numChannels > 1 ? channels[1][i] : inL;

        // Tiempo de delay (deslizándose al nuevo valor) con vaivén de cinta según SUCIEDAD.
        delaySamples += (targetDelay - delaySamples) * delayGlide;
        wobblePhase += wobbleInc;
        if (wobblePhase > juce::MathConstants<double>::twoPi)
            wobblePhase -= juce::MathConstants<double>::twoPi;
        const float wobble = dt * wobbleDepth;
        const double dL = delaySamples + wobble * (1.0f + (float) std::sin (wobblePhase));
        const double dR = delaySamples + wobble * (1.0f + (float) std::sin (wobblePhase + 1.9));

        // Repeticiones: sin graves, más oscuras cuanto más OSCURIDAD, y saturadas con SUCIEDAD.
        float y[2] = { readDelay (lines[0], dL), readDelay (lines[1], dR) };
        const float drive = 1.0f + 4.0f * dt;
        for (int ch = 0; ch < 2; ++ch)
        {
            float v = highCut[(size_t) ch].process (lowCut[(size_t) ch].process (y[ch]));
            const float saturated = std::tanh (v * drive) / drive;   // ganancia <= 1: nunca se dispara
            v += dt * (saturated - v);
            y[ch] = juce::jlimit (-4.0f, 4.0f, v);
        }

        // ANCHO: 0% = eco en el centro; 100% = rebota izquierda / derecha (ping-pong).
        const float mono = 0.5f * (inL + inR);
        const float feedL = (1.0f - w) * inL + w * mono;
        const float feedR = (1.0f - w) * inR;
        lines[0][(size_t) writePos] = feedL + fb * ((1.0f - w) * y[0] + w * y[1]);
        lines[1][(size_t) writePos] = feedR + fb * ((1.0f - w) * y[1] + w * y[0]);
        writePos = (writePos + 1) & lineMask;

        // DUCKING: mientras la voz suena el eco baja; vuelve en los huecos. Sin anticipación = latencia 0.
        const float level = juce::jmax (std::abs (inL), std::abs (inR));
        duckEnv = level + (duckEnv - level) * (level > duckEnv ? duckAttack : duckRelease);
        const float envDb = juce::Decibels::gainToDecibels (duckEnv, -100.0f);
        const float duckAmount = dk * 0.9f * juce::jlimit (0.0f, 1.0f, (envDb + 36.0f) / 24.0f);
        blockDuck = juce::jmax (blockDuck, duckAmount);
        const float wetGain = e * (1.0f - duckAmount);

        float wetPeak;
        if (numChannels > 1)
        {
            channels[0][i] = dm * inL + wetGain * y[0];
            channels[1][i] = dm * inR + wetGain * y[1];
            wetPeak = juce::jmax (std::abs (y[0]), std::abs (y[1])) * wetGain;
        }
        else
        {
            const float wetMono = (y[0] + y[1]) * (0.5f + 0.5f * w) * wetGain;
            channels[0][i] = dm * inL + wetMono;
            wetPeak = std::abs (wetMono);
        }

        // Historial para la vista (cada 10 ms).
        historyPeak.dry = juce::jmax (historyPeak.dry, level);
        historyPeak.wet = juce::jmax (historyPeak.wet, wetPeak);
        if (++historyCount >= historyHop)
        {
            int s1, n1, s2, n2;
            historyFifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 > 0) historyData[(size_t) s1] = historyPeak;
            historyFifo.finishedWrite (n1);
            historyPeak = {};
            historyCount = 0;
        }
    }

    duckDepth = blockDuck;
}

void WareDelayProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareDelayProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* WareDelayProcessor::createEditor()
{
    return new WareDelayEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareDelayProcessor();
}
