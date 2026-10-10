#include "PluginProcessor.h"
#include "PluginEditor.h"

const std::array<MasterTarget, 6> WareMasterProcessor::targets {{
    { "Spotify / YouTube / Tidal   (-14 LUFS)", "SPOTIFY / YOUTUBE", -14.0f, -1.0f },
    { "Apple Music   (-16 LUFS)",               "APPLE MUSIC",       -16.0f, -1.0f },
    { "SoundCloud   (-9 LUFS)",                 "SOUNDCLOUD",         -9.0f, -1.0f },
    { "Club / DJ   (-8 LUFS)",                  "CLUB / DJ",          -8.0f, -0.5f },
    { "Trap / Reggaeton fuerte   (-7 LUFS)",    "TRAP / REGGAETON",   -7.0f, -0.5f },
    { "Personalizado",                          "TU OBJETIVO",         0.0f,  0.0f },
}};

namespace
{
    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (ms * 0.001f * (float) sampleRate));
    }

    constexpr float autoInputSeconds  = 8.0f;   // fase 1: medir la entrada
    constexpr float autoRefineSeconds = 6.0f;   // fases 2 y 3: corregir con la salida real
    constexpr float autoTotalSeconds  = autoInputSeconds + 2.0f * autoRefineSeconds;
    constexpr float limiterMarginDb   = 0.3f;   // margen fijo bajo el True Peak objetivo
}

WareMasterProcessor::WareMasterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    targetParam  = apvts.getRawParameterValue ("target");
    customLufs   = apvts.getRawParameterValue ("customLufs");
    customTp     = apvts.getRawParameterValue ("customTp");
    gainParam    = apvts.getRawParameterValue ("gain");
    glueParam    = apvts.getRawParameterValue ("glue");
    lowParam     = apvts.getRawParameterValue ("low");
    highParam    = apvts.getRawParameterValue ("high");
    widthParam   = apvts.getRawParameterValue ("width");
    compareParam = apvts.getRawParameterValue ("compare");
    tpSafeParam  = apvts.getRawParameterValue ("tpSafe");

    startTimerHz (15);
}

WareMasterProcessor::~WareMasterProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout WareMasterProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray targetNames;
    for (const auto& t : targets)
        targetNames.add (t.menuName);

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "target", 1 }, "Target", targetNames, 0));

    auto addFloat = [&layout] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };

    addFloat ("customLufs", "Custom LUFS",      { -24.0f, -5.0f, 0.1f }, -14.0f, "LUFS");
    addFloat ("customTp",   "Custom True Peak", { -3.0f, 0.0f, 0.1f }, -1.0f, "dBTP");
    addFloat ("gain",       "Loudness",         { -12.0f, 24.0f, 0.01f }, 0.0f, "dB");
    addFloat ("glue",       "Glue",             { 0.0f, 100.0f, 0.1f }, 30.0f, "%");
    addFloat ("low",        "Low",              { -6.0f, 6.0f, 0.01f }, 0.0f, "dB");
    addFloat ("high",       "High",             { -6.0f, 6.0f, 0.01f }, 0.0f, "dB");
    addFloat ("width",      "Width",            { 0.0f, 200.0f, 0.1f }, 100.0f, "%");
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "compare", 1 }, "Compare", false));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "tpSafe", 1 }, "True Peak Safe", true));

    return layout;
}

float WareMasterProcessor::getTargetLufs() const
{
    const int index = juce::jlimit (0, (int) targets.size() - 1, (int) targetParam->load());
    return index == customTargetIndex ? customLufs->load() : targets[(size_t) index].lufs;
}

float WareMasterProcessor::getTargetTruePeak() const
{
    const int index = juce::jlimit (0, (int) targets.size() - 1, (int) targetParam->load());
    return index == customTargetIndex ? customTp->load() : targets[(size_t) index].truePeak;
}

juce::String WareMasterProcessor::getTargetName() const
{
    const int index = juce::jlimit (0, (int) targets.size() - 1, (int) targetParam->load());
    return targets[(size_t) index].shortName;
}

bool WareMasterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareMasterProcessor::setShelf (Biquad& f, bool high, float freq, float gainDb, double sampleRate)
{
    // Estanterías RBJ (pendiente S = 1).
    const double a     = std::pow (10.0, gainDb / 40.0);
    const double w0    = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cosw  = std::cos (w0);
    const double alpha = std::sin (w0) / 2.0 * std::sqrt (2.0);
    const double sqA   = 2.0 * std::sqrt (a) * alpha;
    double b0, b1, b2, a0, a1, a2;

    if (high)
    {
        b0 = a * ((a + 1) + (a - 1) * cosw + sqA);
        b1 = -2 * a * ((a - 1) + (a + 1) * cosw);
        b2 = a * ((a + 1) + (a - 1) * cosw - sqA);
        a0 = (a + 1) - (a - 1) * cosw + sqA;
        a1 = 2 * ((a - 1) - (a + 1) * cosw);
        a2 = (a + 1) - (a - 1) * cosw - sqA;
    }
    else
    {
        b0 = a * ((a + 1) - (a - 1) * cosw + sqA);
        b1 = 2 * a * ((a - 1) - (a + 1) * cosw);
        b2 = a * ((a + 1) - (a - 1) * cosw - sqA);
        a0 = (a + 1) + (a - 1) * cosw + sqA;
        a1 = -2 * ((a - 1) + (a + 1) * cosw);
        a2 = (a + 1) + (a - 1) * cosw - sqA;
    }

    f.b0 = (float) (b0 / a0); f.b1 = (float) (b1 / a0); f.b2 = (float) (b2 / a0);
    f.a1 = (float) (a1 / a0); f.a2 = (float) (a2 / a0);
}

void WareMasterProcessor::updateTone()
{
    const float low = lowParam->load(), high = highParam->load();

    if (std::abs (low - lastLow) > 0.005f)
    {
        for (auto& f : lowShelf) setShelf (f, false, 120.0f, low, currentSampleRate);
        lastLow = low;
    }
    if (std::abs (high - lastHigh) > 0.005f)
    {
        for (auto& f : highShelf) setShelf (f, true, 10000.0f, high, currentSampleRate);
        lastHigh = high;
    }
}

void WareMasterProcessor::resetLookahead()
{
    for (auto* lines : { &detectDelay, &audioDelay, &rawDelay })
        for (auto& v : *lines)
            std::fill (v.begin(), v.end(), 0.0f);
    std::fill (minWindow.begin(), minWindow.end(), 1.0f);
    std::fill (avgWindow.begin(), avgWindow.end(), 1.0f);
    for (auto& tp : limiterTp)
        tp.reset();
    detectPos = audioPos = rawPos = minPos = avgPos = 0;
    avgSum = (double) lookahead;
    lookEnv = 1.0f;
}

void WareMasterProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;

    lookahead = juce::jmax (8, juce::roundToInt (sampleRate * 0.0015));
    for (auto& v : detectDelay) v.assign ((size_t) tpDetectDelay, 0.0f);
    for (auto& v : audioDelay)  v.assign ((size_t) (lookahead - 1), 0.0f);
    for (auto& v : rawDelay)    v.assign ((size_t) getLookaheadLatency(), 0.0f);
    minWindow.assign ((size_t) lookahead, 1.0f);
    avgWindow.assign ((size_t) lookahead, 1.0f);
    for (auto& tp : limiterTp)
        tp.prepare (sampleRate);
    resetLookahead();

    tpSafeActive = tpSafeParam->load() > 0.5f;
    setLatencySamples (tpSafeActive ? getLookaheadLatency() : 0);

    for (auto* s : { &gain, &ceiling, &compareGain })
        s->reset (sampleRate, 0.05);
    width.reset (sampleRate, 0.05);
    compareMix.reset (sampleRate, 0.03);

    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainParam->load()));
    tpGuardDb = 0.0f;
    ceiling.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (getTargetTruePeak() - limiterMarginDb));
    compareGain.setCurrentAndTargetValue (1.0f);
    width.setCurrentAndTargetValue (widthParam->load() * 0.01f);
    compareMix.setCurrentAndTargetValue (compareParam->load() > 0.5f ? 1.0f : 0.0f);

    for (auto& f : lowShelf)  f = {};
    for (auto& f : highShelf) f = {};
    lastLow = lastHigh = 1000.0f;
    updateTone();

    glueState = 0.0f;
    glueAttack  = msToCoeff (25.0f, sampleRate);
    glueRelease = msToCoeff (250.0f, sampleRate);
    limEnv = 1.0f;
    limRelease = msToCoeff (80.0f, sampleRate);

    outMeter.prepare (sampleRate);
    inMeter.prepare (sampleRate);
    autoMeter.prepare (sampleRate);
    for (auto& tp : truePeak)
        tp.prepare (sampleRate);

    historyFifo.reset();
}

int WareMasterProcessor::popHistory (LoudnessPoint* dest, int maxPoints)
{
    int start1, size1, start2, size2;
    historyFifo.prepareToRead (maxPoints, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) dest[i] = historyData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = historyData[(size_t) (start2 + i)];

    historyFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

void WareMasterProcessor::startAutoMaster()
{
    autoGainDb = gainParam->load();
    autoMasterProgress = 0.0f;
    autoMasterActive = true;
    autoStartRequested = true;
}

void WareMasterProcessor::cancelAutoMaster()
{
    autoCancelRequested = true;
}

void WareMasterProcessor::timerCallback()
{
    // El cambio de latencia se avisa al DAW desde el hilo de mensajes.
    const int wantedLatency = tpSafeParam->load() > 0.5f ? getLookaheadLatency() : 0;
    if (getLatencySamples() != wantedLatency)
        setLatencySamples (wantedLatency);

    // Hilo de mensajes: refleja en el parámetro "Loudness" lo que ajusta el AUTO MASTER.
    if (autoMasterActive.load() || autoFinished.load())
    {
        if (auto* p = apvts.getParameter ("gain"))
        {
            const float value = p->convertTo0to1 (autoGainDb.load());
            if (std::abs (value - p->getValue()) > 1.0e-4f)
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (value);
                p->endChangeGesture();
            }
        }

        if (autoFinished.exchange (false))
            resetMeters();
    }
}

void WareMasterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0)
        return;

    // --- Peticiones desde la interfaz ---
    if (resetRequested.exchange (false))
    {
        outMeter.reset();
        for (auto& tp : truePeak) tp.reset();
        truePeakMax = -100.0f;
        momentary = shortTerm = integrated = -100.0f;
        lra = 0.0f;
    }

    if (autoCancelRequested.exchange (false))
    {
        autoPhase = 0;
        autoMasterActive = false;
        autoFinished = true;
    }

    if (autoStartRequested.exchange (false))
    {
        autoPhase = 1;
        autoPhaseSeconds = 0.0f;
        autoMeter.reset();
    }

    if (const bool wantSafe = tpSafeParam->load() > 0.5f; wantSafe != tpSafeActive)
    {
        tpSafeActive = wantSafe;
        resetLookahead();
        limEnv = 1.0f;
    }

    // --- Parámetros del bloque ---
    const float targetLufs = getTargetLufs();
    const float glue = glueParam->load() * 0.01f;
    const float glueThreshold = targetLufs + 6.0f;     // actúa sobre los picos por encima de la sonoridad objetivo
    const float glueRatio = 1.0f + 1.5f * glue;
    const bool compare = compareParam->load() > 0.5f;

    updateTone();
    gain.setTargetValue (juce::Decibels::decibelsToGain (autoPhase > 0 ? autoGainDb.load() : gainParam->load()));
    const float tpTarget = getTargetTruePeak();
    if (tpSafeActive)
        tpGuardDb = 0.0f;
    ceiling.setTargetValue (juce::Decibels::decibelsToGain (tpTarget - limiterMarginDb + tpGuardDb));
    width.setTargetValue (widthParam->load() * 0.01f);
    compareMix.setTargetValue (compare ? 1.0f : 0.0f);

    // Comparación con el mismo volumen: original subido/bajado a la sonoridad del master.
    const float inS = inMeter.shortTerm, outS = outMeter.shortTerm;
    compareGain.setTargetValue (inS > -60.0f && outS > -60.0f ? juce::Decibels::decibelsToGain (juce::jlimit (-24.0f, 24.0f, outS - inS)) : 1.0f);

    float* channels[2] = { buffer.getWritePointer (0), numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    float blockGr = 0.0f;
    float blockTp = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float g    = gain.getNextValue();
        const float ceil = ceiling.getNextValue();
        const float w    = width.getNextValue();
        const float cMix = compareMix.getNextValue();
        const float cGain = compareGain.getNextValue();

        float raw[2] = { channels[0][i], channels[numChannels - 1][i] };
        float x[2];

        // EQ de estantería
        for (int ch = 0; ch < numChannels; ++ch)
            x[ch] = highShelf[(size_t) ch].process (lowShelf[(size_t) ch].process (raw[ch]));
        if (numChannels == 1)
            x[1] = x[0];

        inMeter.process (raw[0], raw[1], numChannels);

        if (autoPhase == 1 && autoMeter.process (x[0], x[1], numChannels))
        {
            if (autoMeter.momentary > -50.0f)
                autoPhaseSeconds += 0.1f;

            autoMasterProgress = autoPhaseSeconds / autoTotalSeconds;

            if (autoPhaseSeconds >= autoInputSeconds && autoMeter.integrated > -70.0f)
            {
                autoGainDb = juce::jlimit (-12.0f, 24.0f, targetLufs - autoMeter.integrated);
                autoMeter.reset();
                autoPhase = 2;
                autoPhaseSeconds = 0.0f;
            }
        }

        // Ganancia
        x[0] *= g;
        x[1] *= g;

        // Glue: compresión suave enlazada
        if (glue > 0.0f)
        {
            const float levelDb = juce::Decibels::gainToDecibels (juce::jmax (std::abs (x[0]), std::abs (x[1])), -120.0f);
            const float over = levelDb - glueThreshold;
            constexpr float knee = 8.0f;
            float target = 0.0f;
            if (over > knee * 0.5f)
                target = (1.0f - 1.0f / glueRatio) * over;
            else if (over > -knee * 0.5f)
                target = (1.0f - 1.0f / glueRatio) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

            glueState = target + (glueState - target) * (target > glueState ? glueAttack : glueRelease);
            const float gg = juce::Decibels::decibelsToGain (-glueState);
            x[0] *= gg;
            x[1] *= gg;
        }
        else
        {
            glueState = 0.0f;
        }

        // Anchura estéreo (M/S)
        if (numChannels > 1)
        {
            const float mid = 0.5f * (x[0] + x[1]);
            const float side = 0.5f * (x[0] - x[1]) * w;
            x[0] = mid + side;
            x[1] = mid - side;
        }

        float out[2];
        float limGain = 1.0f;

        if (tpSafeActive)
        {
            // Limitador con anticipación: detecta también los picos entre muestras (interpolación 4x),
            // baja la ganancia en rampa ANTES de que llegue el pico y nunca lo deja pasar.
            float peak = 0.0f, delayed[2];
            for (int ch = 0; ch < 2; ++ch)
            {
                peak = juce::jmax (peak, limiterTp[(size_t) ch].process (x[ch], ch));
                auto& d = detectDelay[(size_t) ch];
                delayed[ch] = d[(size_t) detectPos];
                d[(size_t) detectPos] = x[ch];
                peak = juce::jmax (peak, std::abs (delayed[ch]));
            }
            detectPos = (detectPos + 1) % tpDetectDelay;

            // Mínimo de la ganancia necesaria en la ventana, suavizado con media móvil (rampa de ataque).
            minWindow[(size_t) minPos] = peak > ceil ? ceil / peak : 1.0f;
            minPos = (minPos + 1) % lookahead;
            float windowMin = 1.0f;
            for (float v : minWindow)
                windowMin = juce::jmin (windowMin, v);

            avgSum += (double) windowMin - (double) avgWindow[(size_t) avgPos];
            avgWindow[(size_t) avgPos] = windowMin;
            avgPos = (avgPos + 1) % lookahead;
            const float attackGain = (float) (avgSum / (double) lookahead);

            lookEnv = attackGain < lookEnv ? attackGain : attackGain + (lookEnv - attackGain) * limRelease;
            limGain = lookEnv;

            for (int ch = 0; ch < 2; ++ch)
            {
                auto& a = audioDelay[(size_t) ch];
                const float sample = a.empty() ? delayed[ch] : a[(size_t) audioPos];
                if (! a.empty())
                    a[(size_t) audioPos] = delayed[ch];
                out[ch] = juce::jlimit (-ceil, ceil, sample * limGain);
            }
            if (lookahead > 1)
                audioPos = (audioPos + 1) % (lookahead - 1);
        }
        else
        {
            // Limitador de latencia cero (attack instantáneo, enlazado)
            const float peak = juce::jmax (std::abs (x[0]), std::abs (x[1]));
            const float target = peak > ceil ? ceil / peak : 1.0f;
            limEnv = target < limEnv ? target : target + (limEnv - target) * limRelease;
            limGain = limEnv;

            for (int ch = 0; ch < 2; ++ch)
                out[ch] = juce::jlimit (-ceil, ceil, x[ch] * limEnv);
        }

        blockGr = juce::jmax (blockGr, glueState - juce::Decibels::gainToDecibels (limGain, -60.0f));

        // Medición de la salida masterizada
        for (int ch = 0; ch < numChannels; ++ch)
            blockTp = juce::jmax (blockTp, truePeak[(size_t) ch].process (out[ch], ch));

        if (outMeter.process (out[0], out[1], numChannels))
        {
            momentary  = outMeter.momentary;
            shortTerm  = outMeter.shortTerm;
            integrated = outMeter.integrated;
            lra        = outMeter.lra;

            int s1, n1, s2, n2;
            historyFifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 > 0) historyData[(size_t) s1] = { outMeter.momentary, outMeter.shortTerm };
            historyFifo.finishedWrite (n1);
        }

        if (autoPhase >= 2 && autoMeter.process (out[0], out[1], numChannels))
        {
            if (autoMeter.momentary > -50.0f)
                autoPhaseSeconds += 0.1f;

            autoMasterProgress = (autoInputSeconds + (float) (autoPhase - 2) * autoRefineSeconds + autoPhaseSeconds) / autoTotalSeconds;

            if (autoPhaseSeconds >= autoRefineSeconds && autoMeter.integrated > -70.0f)
            {
                autoGainDb = juce::jlimit (-12.0f, 24.0f, autoGainDb.load() + juce::jlimit (-6.0f, 6.0f, targetLufs - autoMeter.integrated));
                autoMeter.reset();
                autoPhaseSeconds = 0.0f;

                if (++autoPhase > 3)
                {
                    autoPhase = 0;
                    autoMasterProgress = 1.0f;
                    autoMasterActive = false;
                    autoFinished = true;
                }
            }
        }

        // Salida (o el original al mismo volumen si se está comparando)
        if (tpSafeActive)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& r = rawDelay[(size_t) ch];
                const float delayedRaw = r[(size_t) rawPos];
                r[(size_t) rawPos] = raw[ch];
                raw[ch] = delayedRaw;
            }
            rawPos = (rawPos + 1) % getLookaheadLatency();
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float original = juce::jlimit (-1.0f, 1.0f, raw[ch] * cGain);
            channels[ch][i] = cMix > 0.0f ? out[ch] + cMix * (original - out[ch]) : out[ch];
        }
    }

    const float tpDb = juce::Decibels::gainToDecibels (blockTp, -100.0f);
    if (tpDb > truePeakMax.load())
        truePeakMax = tpDb;

    // Protector de True Peak (sin latencia): si hubo picos entre muestras por encima del objetivo,
    // baja el techo del limitador lo necesario; lo recupera despacio solo en pasajes más suaves.
    if (tpSafeActive)
        {}
    else if (tpDb > tpTarget - 0.1f)
        tpGuardDb = juce::jmax (-6.0f, tpGuardDb - (tpDb - tpTarget) - 0.2f);
    else if (tpDb < tpTarget - 1.5f)
        tpGuardDb = juce::jmin (0.0f, tpGuardDb + 0.2f * (float) numSamples / (float) currentSampleRate);

    float current = gainReduction.load();
    while (blockGr > current && ! gainReduction.compare_exchange_weak (current, blockGr)) {}
}

void WareMasterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareMasterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* WareMasterProcessor::createEditor()
{
    return new WareMasterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareMasterProcessor();
}
