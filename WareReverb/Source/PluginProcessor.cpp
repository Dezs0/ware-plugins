#include "PluginProcessor.h"
#include "PluginEditor.h"

//                                          reverb  durac. pred.  oscur. ancho  duck   graves fuera
const std::array<ReverbStyle, 5> WareReverbProcessor::styles {{
    { "Plate vocal (rap)",                  22.0f, 1.4f, 25.0f, 45.0f, 80.0f, 50.0f, 300.0f },
    { "Atmosfera (estilo Travis)",          35.0f, 4.5f, 40.0f, 55.0f, 100.0f, 40.0f, 250.0f },
    { "Sala grande",                        28.0f, 2.8f, 30.0f, 40.0f, 90.0f, 20.0f, 200.0f },
    { "Cuarto chico",                       20.0f, 0.6f, 5.0f, 30.0f, 60.0f, 10.0f, 200.0f },
    { "Oscura debajo de la voz",            30.0f, 2.2f, 60.0f, 80.0f, 85.0f, 70.0f, 300.0f },
}};

namespace
{
    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
    }

    constexpr float maxPredelayMs = 200.0f;
    constexpr int   writeWrap = 1 << 24;          // múltiplo de todos los tamaños de línea: el índice nunca desborda

    // Largos de la red (ms): primos entre sí para que la cola no suene metálica.
    constexpr std::array<float, WareReverbProcessor::numLines> lineMs { 31.3f, 37.9f, 41.7f, 47.3f, 53.9f, 59.3f, 67.1f, 73.7f };
    constexpr std::array<float, 4> diffuserMs { 4.77f, 3.59f, 12.73f, 9.31f };
    constexpr float diffusion = 0.7f;
    constexpr float modMs = 0.25f;                // vaivén leve de las líneas (cola más suave, sin "timbre")
    constexpr float wetGain = 1.6f;               // nivela la reverb al 100% con la voz
    constexpr float earlyGain = 0.5f;             // la entrada difusa también sale directo: la reverb arranca justo al terminar el PREDELAY

    // Signos de salida de cada línea a izquierda / derecha (decorrelados entre sí).
    constexpr std::array<float, WareReverbProcessor::numLines> outL {  1, -1,  1, -1,  1,  1, -1, -1 };
    constexpr std::array<float, WareReverbProcessor::numLines> outR {  1,  1, -1, -1,  1, -1,  1, -1 };

    // OSCURIDAD: 0% -> 16 kHz, 100% -> 1.5 kHz (escala logarítmica).
    float darkToHz (float dark01)
    {
        return 16000.0f * std::pow (1500.0f / 16000.0f, dark01);
    }
}

WareReverbProcessor::WareReverbProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    mixParam      = apvts.getRawParameterValue ("mix");
    decayParam    = apvts.getRawParameterValue ("decay");
    predelayParam = apvts.getRawParameterValue ("predelay");
    darkParam     = apvts.getRawParameterValue ("dark");
    widthParam    = apvts.getRawParameterValue ("width");
    duckParam     = apvts.getRawParameterValue ("duck");
    lowCutParam   = apvts.getRawParameterValue ("lowcut");
    wetOnlyParam  = apvts.getRawParameterValue ("wetOnly");
}

juce::AudioProcessorValueTreeState::ParameterLayout WareReverbProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };

    const auto& s = styles[0];   // por defecto: Plate vocal (rap)
    addFloat ("mix",      "Reverb Level", { 0.0f, 100.0f, 0.1f }, s.mix, "%");
    addFloat ("decay",    "Decay",        { 0.3f, 8.0f, 0.01f, 0.4f }, s.decay, "s");
    addFloat ("predelay", "Pre-Delay",    { 0.0f, maxPredelayMs, 0.1f, 0.6f }, s.predelay, "ms");
    addFloat ("dark",     "Darkness",     { 0.0f, 100.0f, 0.1f }, s.dark, "%");
    addFloat ("width",    "Width",        { 0.0f, 100.0f, 0.1f }, s.width, "%");
    addFloat ("duck",     "Ducking",      { 0.0f, 100.0f, 0.1f }, s.duck, "%");
    addFloat ("lowcut",   "Low Cut",      { 20.0f, 800.0f, 1.0f, 0.4f }, s.lowCut, "Hz");
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "wetOnly", 1 }, "Reverb Only", false));

    return layout;
}

void WareReverbProcessor::applyStyle (int index)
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

    set ("mix", s.mix);
    set ("decay", s.decay);
    set ("predelay", s.predelay);
    set ("dark", s.dark);
    set ("width", s.width);
    set ("duck", s.duck);
    set ("lowcut", s.lowCut);
}

bool WareReverbProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareReverbProcessor::setHighPass (Biquad& f, float freq, double sampleRate)
{
    // Butterworth de 2º orden (RBJ, Q = 0.707).
    const double w0    = juce::MathConstants<double>::twoPi * juce::jmin ((double) freq, sampleRate * 0.45) / sampleRate;
    const double cosw  = std::cos (w0);
    const double alpha = std::sin (w0) / (2.0 * juce::MathConstants<double>::sqrt2 * 0.5);
    const double a0    = 1.0 + alpha;
    const double k     = (1.0 + cosw) * 0.5;

    f.b0 = (float) (k / a0);
    f.b1 = (float) (-2.0 * k / a0);
    f.b2 = f.b0;
    f.a1 = (float) (-2.0 * cosw / a0);
    f.a2 = (float) ((1.0 - alpha) / a0);
}

void WareReverbProcessor::resetReverb()
{
    for (auto& l : predelayLines) std::fill (l.data.begin(), l.data.end(), 0.0f);
    for (auto& side : diffusers)
        for (auto& l : side) std::fill (l.data.begin(), l.data.end(), 0.0f);
    for (auto& l : lines) std::fill (l.data.begin(), l.data.end(), 0.0f);
    for (auto& f : lowCut) { f.z1 = f.z2 = 0.0f; }
    damp.fill (0.0f);
    writePos = 0;
    duckEnv = 0.0f;
    modPhase = 0.0;
}

void WareReverbProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0);

    const float msToSamples = (float) sampleRate * 0.001f;
    modDepth = modMs * msToSamples;

    for (auto& l : predelayLines)
        l.setSize ((int) std::ceil (maxPredelayMs * msToSamples) + 4);

    for (int ch = 0; ch < 2; ++ch)
        for (size_t k = 0; k < diffuserMs.size(); ++k)
        {
            // El canal derecho un poco más largo: izquierda y derecha suenan distintas (estéreo natural).
            const int len = juce::roundToInt ((diffuserMs[k] + (float) ch * 0.37f) * msToSamples);
            diffuserLengths[(size_t) ch][k] = juce::jmax (1, len);
            diffusers[(size_t) ch][k].setSize (len + 2);
        }

    for (size_t i = 0; i < lines.size(); ++i)
    {
        lineLengths[i] = lineMs[i] * msToSamples;
        lines[i].setSize ((int) std::ceil (lineLengths[i] + modDepth) + 4);
    }

    resetReverb();
    lastLowCut = -1.0f;
    lastDark = -1.0f;

    for (auto* s : { &mix, &width, &duck, &dryMix, &predelaySamples })
        s->reset (sampleRate, 0.05);
    decay.reset (sampleRate, 0.1);
    mix.setCurrentAndTargetValue (mixParam->load() * 0.01f);
    width.setCurrentAndTargetValue (widthParam->load() * 0.01f);
    duck.setCurrentAndTargetValue (duckParam->load() * 0.01f);
    dryMix.setCurrentAndTargetValue (wetOnlyParam->load() > 0.5f ? 0.0f : 1.0f);
    predelaySamples.setCurrentAndTargetValue (predelayParam->load() * msToSamples);
    decay.setCurrentAndTargetValue (decayParam->load());

    modInc = juce::MathConstants<double>::twoPi * 0.6 / sampleRate;

    duckAttack  = msToCoeff (4.0f, sampleRate);
    duckRelease = msToCoeff (300.0f, sampleRate);

    historyHop = juce::jmax (1, juce::roundToInt (sampleRate * 0.01));
    historyCount = 0;
    historyPeak = {};
    historyFifo.reset();
}

int WareReverbProcessor::popHistory (LevelPoint* dest, int maxPoints)
{
    int start1, size1, start2, size2;
    historyFifo.prepareToRead (maxPoints, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) dest[i] = historyData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = historyData[(size_t) (start2 + i)];

    historyFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

void WareReverbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0 || lines[0].data.empty())
        return;

    // --- Parámetros del bloque ---
    mix.setTargetValue (mixParam->load() * 0.01f);
    width.setTargetValue (widthParam->load() * 0.01f);
    duck.setTargetValue (duckParam->load() * 0.01f);
    dryMix.setTargetValue (wetOnlyParam->load() > 0.5f ? 0.0f : 1.0f);
    predelaySamples.setTargetValue (predelayParam->load() * (float) currentSampleRate * 0.001f);
    decay.setTargetValue (decayParam->load());

    if (const float lc = lowCutParam->load(); std::abs (lc - lastLowCut) > 0.5f)
    {
        for (auto& f : lowCut) setHighPass (f, lc, currentSampleRate);
        lastLowCut = lc;
    }

    if (const float dark = darkParam->load(); std::abs (dark - lastDark) > 0.01f)
    {
        dampCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * darkToHz (dark * 0.01f) / (float) currentSampleRate);
        lastDark = dark;
    }

    // DURACION: cada línea pierde lo justo para caer 60 dB en ese tiempo (se recalcula por bloque).
    const float rt60 = decay.getCurrentValue();
    decay.skip (numSamples);
    for (size_t i = 0; i < gains.size(); ++i)
        gains[i] = std::pow (10.0f, -3.0f * lineLengths[i] / (rt60 * (float) currentSampleRate));

    float* channels[2] = { buffer.getWritePointer (0), numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    const float lineNorm = 1.0f / std::sqrt ((float) numLines);
    float blockDuck = 0.0f;

    for (int n = 0; n < numSamples; ++n)
    {
        const float m  = mix.getNextValue();
        const float w  = width.getNextValue();
        const float dk = duck.getNextValue();
        const float dm = dryMix.getNextValue();
        const float pd = predelaySamples.getNextValue();

        const float inL = channels[0][n];
        const float inR = numChannels > 1 ? channels[1][n] : inL;

        // Entrada: sin graves (no embarra la voz), con PREDELAY y difusa (sin ecos sueltos).
        float x[2] = { lowCut[0].process (inL), lowCut[1].process (inR) };
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& pre = predelayLines[(size_t) ch];
            pre.write (writePos, x[ch]);
            float v = pre.read (writePos, pd);

            for (size_t k = 0; k < 4; ++k)
            {
                auto& ap = diffusers[(size_t) ch][k];
                const float delayed = ap.data[(size_t) ((writePos - diffuserLengths[(size_t) ch][k]) & ap.mask)];
                const float s = v + diffusion * delayed;
                ap.write (writePos, s);
                v = delayed - diffusion * s;
            }
            x[ch] = v;
        }

        // Red de 8 líneas: leer (con vaivén leve), oscurecer, perder energía, mezclar (Householder) y volver a escribir.
        modPhase += modInc;
        if (modPhase > juce::MathConstants<double>::twoPi)
            modPhase -= juce::MathConstants<double>::twoPi;
        const float ms = (float) std::sin (modPhase), mc = (float) std::cos (modPhase);

        std::array<float, numLines> v;
        float sum = 0.0f;
        for (size_t i = 0; i < (size_t) numLines; ++i)
        {
            const float angle = (float) i * 0.785f;
            const float mod = modDepth * (1.0f + ms * std::cos (angle) + mc * std::sin (angle)) * 0.5f;
            const float d = lines[i].read (writePos, lineLengths[i] + mod);
            damp[i] += dampCoeff * (d - damp[i]);
            v[i] = damp[i] * gains[i];
            sum += v[i];
        }

        const float householder = sum * (2.0f / (float) numLines);
        float wetL = x[0] * earlyGain, wetR = x[1] * earlyGain;
        for (size_t i = 0; i < (size_t) numLines; ++i)
        {
            lines[i].write (writePos, v[i] - householder + x[i % 2] * lineNorm);
            wetL += outL[i] * v[i];
            wetR += outR[i] * v[i];
        }
        writePos = (writePos + 1) & (writeWrap - 1);

        // ANCHO: 0% = reverb en el centro; 100% = abierta a los lados.
        const float mid = 0.5f * (wetL + wetR) * lineNorm * wetGain;
        const float side = 0.5f * (wetL - wetR) * lineNorm * wetGain * w;
        float y[2] = { juce::jlimit (-4.0f, 4.0f, mid + side), juce::jlimit (-4.0f, 4.0f, mid - side) };

        // DUCKING: mientras la voz suena la reverb baja; vuelve en los huecos. Sin anticipación = latencia 0.
        const float level = juce::jmax (std::abs (inL), std::abs (inR));
        duckEnv = level + (duckEnv - level) * (level > duckEnv ? duckAttack : duckRelease);
        const float envDb = juce::Decibels::gainToDecibels (duckEnv, -100.0f);
        const float duckAmount = dk * 0.85f * juce::jlimit (0.0f, 1.0f, (envDb + 36.0f) / 24.0f);
        blockDuck = juce::jmax (blockDuck, duckAmount);
        const float g = m * (1.0f - duckAmount);

        float wetPeak;
        if (numChannels > 1)
        {
            channels[0][n] = dm * inL + g * y[0];
            channels[1][n] = dm * inR + g * y[1];
            wetPeak = juce::jmax (std::abs (y[0]), std::abs (y[1])) * g;
        }
        else
        {
            const float wetMono = mid * g;
            channels[0][n] = dm * inL + wetMono;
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

void WareReverbProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareReverbProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* WareReverbProcessor::createEditor()
{
    return new WareReverbEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareReverbProcessor();
}
