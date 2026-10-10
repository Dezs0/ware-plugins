#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Curvas de saturación (x ya multiplicado por el drive). Sin estado: cero latencia.
    float saturate (float x, int type)
    {
        switch (type)
        {
            case 1:  // Warm: tanh asimétrica -> armónicos pares (tipo cinta/válvula)
            {
                constexpr float bias = 0.3f;
                static const float offset = std::tanh (bias);
                return std::tanh (x + bias) - offset;
            }
            case 2:  // Hard: codo más duro, cercano a un clipper pero sin esquinas
            {
                const float a = std::abs (x);
                const float a4 = a * a * a * a;
                return x / std::pow (1.0f + a4 * a, 0.2f);
            }
            default: // Soft: tanh clásica (armónicos impares)
                return std::tanh (x);
        }
    }

    float msToCoeff (float ms, double sampleRate)
    {
        return std::exp (-1.0f / (juce::jmax (0.001f, ms) * 0.001f * (float) sampleRate));
    }

    struct Preset
    {
        const char* name;
        std::vector<std::pair<const char*, float>> values; // sobre los valores por defecto
    };

    const std::vector<Preset>& getPresets()
    {
        static const std::vector<Preset> presets {
            { "Default", {} },
            { "Transparent Master", { { "gain", 3.0f }, { "ceiling", -1.0f }, { "release", 120.0f }, { "limAuto", 1.0f } } },
            { "Loud Master", { { "compOn", 1.0f }, { "threshold", -12.0f }, { "ratio", 2.0f }, { "attack", 10.0f },
                               { "compRelease", 150.0f }, { "compAuto", 1.0f }, { "knee", 6.0f }, { "makeup", 2.0f },
                               { "satOn", 1.0f }, { "satType", 0.0f }, { "drive", 6.0f }, { "satMix", 40.0f },
                               { "gain", 6.0f }, { "ceiling", -0.3f }, { "release", 60.0f }, { "limAuto", 1.0f } } },
            { "Drum Bus Smash", { { "compOn", 1.0f }, { "threshold", -20.0f }, { "ratio", 6.0f }, { "attack", 3.0f },
                                  { "compRelease", 80.0f }, { "knee", 3.0f }, { "makeup", 6.0f }, { "compMix", 50.0f },
                                  { "satOn", 1.0f }, { "satType", 2.0f }, { "drive", 10.0f }, { "satMix", 60.0f },
                                  { "gain", 2.0f }, { "ceiling", -1.0f }, { "release", 30.0f } } },
            { "Vocal Glue", { { "compOn", 1.0f }, { "threshold", -18.0f }, { "ratio", 3.0f }, { "attack", 5.0f },
                              { "compRelease", 120.0f }, { "compAuto", 1.0f }, { "knee", 9.0f }, { "makeup", 4.0f },
                              { "scHpf", 120.0f }, { "satOn", 1.0f }, { "satType", 1.0f }, { "drive", 4.0f },
                              { "satMix", 30.0f }, { "ceiling", -1.0f }, { "release", 80.0f } } },
            { "Bass Warmth", { { "compOn", 1.0f }, { "threshold", -16.0f }, { "ratio", 4.0f }, { "attack", 20.0f },
                               { "compRelease", 200.0f }, { "knee", 6.0f }, { "makeup", 3.0f },
                               { "satOn", 1.0f }, { "satType", 1.0f }, { "drive", 9.0f }, { "satMix", 70.0f },
                               { "ceiling", -1.0f } } },
            { "Brickwall Clip", { { "satOn", 1.0f }, { "satType", 2.0f }, { "drive", 12.0f }, { "satMix", 100.0f },
                                  { "gain", 8.0f }, { "ceiling", -0.1f }, { "release", 20.0f } } },
        };
        return presets;
    }
}

WareLimiterProcessor::WareLimiterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    for (auto* a : { &inPeak[0], &inPeak[1], &outPeak[0], &outPeak[1], &compGrDb, &limGrDb, &compDetector })
        a->store (0.0f);
    lufsMomentary = -100.0f;
    lufsShortTerm = -100.0f;

    inputGainParam = apvts.getRawParameterValue ("gain");
    ceilingParam   = apvts.getRawParameterValue ("ceiling");
    releaseParam   = apvts.getRawParameterValue ("release");
    limAutoParam   = apvts.getRawParameterValue ("limAuto");
    linkParam      = apvts.getRawParameterValue ("link");
    deltaParam     = apvts.getRawParameterValue ("delta");
    satOnParam     = apvts.getRawParameterValue ("satOn");
    driveParam     = apvts.getRawParameterValue ("drive");
    satMixParam    = apvts.getRawParameterValue ("satMix");
    satTypeParam   = apvts.getRawParameterValue ("satType");
    compOnParam    = apvts.getRawParameterValue ("compOn");
    thresholdParam = apvts.getRawParameterValue ("threshold");
    ratioParam     = apvts.getRawParameterValue ("ratio");
    attackParam    = apvts.getRawParameterValue ("attack");
    compRelParam   = apvts.getRawParameterValue ("compRelease");
    compAutoParam  = apvts.getRawParameterValue ("compAuto");
    kneeParam      = apvts.getRawParameterValue ("knee");
    makeupParam    = apvts.getRawParameterValue ("makeup");
    compMixParam   = apvts.getRawParameterValue ("compMix");
    scHpfParam     = apvts.getRawParameterValue ("scHpf");
}

juce::AudioProcessorValueTreeState::ParameterLayout WareLimiterProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };

    auto addBool = [&layout] (const char* id, const char* name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };

    // Limitador
    addFloat ("gain",    "Input Gain", { 0.0f, 24.0f, 0.01f }, 0.0f, "dB");
    addFloat ("ceiling", "Ceiling",    { -12.0f, 0.0f, 0.01f }, -0.3f, "dB");
    addFloat ("release", "Release",    { 1.0f, 1000.0f, 0.1f, 0.4f }, 80.0f, "ms");
    addBool  ("limAuto", "Limiter Auto Release", false);
    addBool  ("link",    "Stereo Link", true);
    addBool  ("delta",   "Delta", false);

    // Saturación
    addBool  ("satOn",  "Saturation", false);
    addFloat ("drive",  "Drive",   { 0.0f, 24.0f, 0.01f }, 6.0f, "dB");
    addFloat ("satMix", "Sat Mix", { 0.0f, 100.0f, 0.1f }, 100.0f, "%");
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "satType", 1 }, "Sat Type",
                                                        StringArray { "Soft", "Warm", "Hard" }, 0));

    // Compresor
    addBool  ("compOn",      "Compressor", false);
    addFloat ("threshold",   "Threshold",    { -48.0f, 0.0f, 0.01f }, -18.0f, "dB");
    addFloat ("ratio",       "Ratio",        { 1.0f, 20.0f, 0.01f, 0.4f }, 4.0f, ":1");
    addFloat ("attack",      "Attack",       { 0.01f, 100.0f, 0.01f, 0.3f }, 10.0f, "ms");
    addFloat ("compRelease", "Comp Release", { 5.0f, 2000.0f, 0.1f, 0.35f }, 120.0f, "ms");
    addBool  ("compAuto",    "Comp Auto Release", false);
    addFloat ("knee",        "Knee",         { 0.0f, 24.0f, 0.01f }, 6.0f, "dB");
    addFloat ("makeup",      "Makeup",       { 0.0f, 24.0f, 0.01f }, 0.0f, "dB");
    addFloat ("compMix",     "Comp Mix",     { 0.0f, 100.0f, 0.1f }, 100.0f, "%");
    addFloat ("scHpf",       "Sidechain HPF", { 20.0f, 500.0f, 1.0f, 0.4f }, 20.0f, "Hz");

    return layout;
}

bool WareLimiterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareLimiterProcessor::designKWeighting (double fs)
{
    // Coeficientes de BS.1770 calculados para cualquier frecuencia de muestreo.
    {
        const double fc = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
        const double k  = std::tan (juce::MathConstants<double>::pi * fc / fs);
        const double vh = std::pow (10.0, gainDb / 20.0);
        const double vb = std::pow (vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;

        for (auto& f : kShelf)
        {
            f.b0 = (vh + vb * k / q + k * k) / a0;
            f.b1 = 2.0 * (k * k - vh) / a0;
            f.b2 = (vh - vb * k / q + k * k) / a0;
            f.a1 = 2.0 * (k * k - 1.0) / a0;
            f.a2 = (1.0 - k / q + k * k) / a0;
            f.reset();
        }
    }
    {
        const double fc = 38.13547087602444, q = 0.5003270373238773;
        const double k  = std::tan (juce::MathConstants<double>::pi * fc / fs);
        const double a0 = 1.0 + k / q + k * k;

        for (auto& f : kHighPass)
        {
            f.b0 = 1.0; f.b1 = -2.0; f.b2 = 1.0;
            f.a1 = 2.0 * (k * k - 1.0) / a0;
            f.a2 = (1.0 - k / q + k * k) / a0;
            f.reset();
        }
    }
}

void WareLimiterProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0);

    auto dbToGain = [] (std::atomic<float>* p) { return juce::Decibels::decibelsToGain (p->load()); };

    for (auto* s : { &inputGain, &ceiling, &drive, &makeup })
        s->reset (sampleRate, 0.02);
    satMix.reset (sampleRate, 0.02);
    compAmount.reset (sampleRate, 0.02);

    inputGain.setCurrentAndTargetValue (dbToGain (inputGainParam));
    ceiling.setCurrentAndTargetValue (dbToGain (ceilingParam));
    drive.setCurrentAndTargetValue (dbToGain (driveParam));
    makeup.setCurrentAndTargetValue (dbToGain (makeupParam));
    satMix.setCurrentAndTargetValue (satOnParam->load() > 0.5f ? satMixParam->load() * 0.01f : 0.0f);
    compAmount.setCurrentAndTargetValue (compOnParam->load() > 0.5f ? compMixParam->load() * 0.01f : 0.0f);

    dcCoeff = 1.0f - juce::MathConstants<float>::twoPi * 10.0f / (float) sampleRate;  // HPF ~10 Hz

    limEnv.fill (1.0f);
    compState.fill (0.0f);
    dcX1.fill (0.0f);
    dcY1.fill (0.0f);
    for (auto& f : scHpf)
        f.reset();
    lastScFreq = -1.0f;

    crestPeak = crestMs = 0.0f;
    crestPeakCoeff = msToCoeff (100.0f, sampleRate);
    crestMsCoeff   = msToCoeff (300.0f, sampleRate);
    compRelCoeff   = msToCoeff (compRelParam->load(), sampleRate);
    limRelCoeff    = msToCoeff (releaseParam->load(), sampleRate);
    crestCounter   = 0;

    designKWeighting (sampleRate);
    lufsBins.fill (0.0);
    lufsBinSum = 0.0;
    lufsBinCount = lufsBinIndex = lufsBinsFilled = 0;
    lufsBinLength = juce::jmax (1, juce::roundToInt (sampleRate * 0.1));

    // ~5 segundos de historia en 1024 puntos del visualizador.
    frameLength = juce::jmax (1, juce::roundToInt (sampleRate * 5.0 / 1024.0));
    frameCounter = 0;
    frameAccum = {};
    frameLimMinGain = 1.0f;
    fifo.reset();
}

void WareLimiterProcessor::pushFrame (const MeterFrame& frame)
{
    int start1, size1, start2, size2;
    fifo.prepareToWrite (1, start1, size1, start2, size2);

    if (size1 > 0)
        fifoData[(size_t) start1] = frame;
    else if (size2 > 0)
        fifoData[(size_t) start2] = frame;

    fifo.finishedWrite (size1 + size2);
}

int WareLimiterProcessor::popFrames (MeterFrame* dest, int maxFrames)
{
    int start1, size1, start2, size2;
    fifo.prepareToRead (maxFrames, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) dest[i] = fifoData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = fifoData[(size_t) (start2 + i)];

    fifo.finishedRead (size1 + size2);
    return size1 + size2;
}

void WareLimiterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0)
        return;

    const auto sr = currentSampleRate;

    // --- Parámetros del bloque ---
    const bool compOn = compOnParam->load() > 0.5f;
    inputGain.setTargetValue (juce::Decibels::decibelsToGain (inputGainParam->load()));
    ceiling.setTargetValue (juce::Decibels::decibelsToGain (ceilingParam->load()));
    drive.setTargetValue (juce::Decibels::decibelsToGain (driveParam->load()));
    makeup.setTargetValue (juce::Decibels::decibelsToGain (makeupParam->load()));
    satMix.setTargetValue (satOnParam->load() > 0.5f ? satMixParam->load() * 0.01f : 0.0f);
    compAmount.setTargetValue (compOn ? compMixParam->load() * 0.01f : 0.0f);

    const int   satType     = (int) satTypeParam->load();
    const float thresholdDb = thresholdParam->load();
    const float ratio       = ratioParam->load();
    const float kneeDb      = kneeParam->load();
    const float attackCoeff = msToCoeff (attackParam->load(), sr);
    const float compRelMs   = compRelParam->load();
    const float limRelMs    = releaseParam->load();
    const bool  compAuto    = compAutoParam->load() > 0.5f;
    const bool  limAuto     = limAutoParam->load() > 0.5f;
    const bool  linked      = linkParam->load() > 0.5f && numChannels > 1;
    const bool  delta       = deltaParam->load() > 0.5f;

    if (const float scFreq = scHpfParam->load(); ! juce::exactlyEqual (scFreq, lastScFreq))
    {
        for (auto& f : scHpf)
            f.setCutoff (scFreq, (float) sr);
        lastScFreq = scFreq;
    }

    // Apagado y sin transición en curso: el compresor no gasta CPU.
    const bool compActive = compOn || compAmount.isSmoothing() || compAmount.getCurrentValue() > 0.0f;
    if (! compActive)
        compState.fill (0.0f);

    float* channels[2] = { buffer.getWritePointer (0),
                           numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    float blockIn[2] = {}, blockOut[2] = {};
    float blockCompGr = 0.0f, blockLimMinGain = 1.0f, blockDetector = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float inGain = inputGain.getNextValue();
        const float ceil   = ceiling.getNextValue();
        const float drv    = drive.getNextValue();
        const float sMix   = satMix.getNextValue();
        const float cAmt   = compAmount.getNextValue();
        const float mkp    = makeup.getNextValue();

        float x[2] = {}, dry[2] = {}, det[2] = {};

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float raw = channels[ch][i];
            blockIn[ch] = juce::jmax (blockIn[ch], std::abs (raw));
            x[ch] = dry[ch] = raw * inGain;
            det[ch] = std::abs (scHpf[(size_t) ch].process (x[ch]));
        }

        const float detLinked = juce::jmax (det[0], det[numChannels - 1]);
        blockDetector = juce::jmax (blockDetector, detLinked);

        // --- Auto release: release rápido con transientes, lento con material denso ---
        crestPeak = detLinked > crestPeak ? detLinked : crestPeak * crestPeakCoeff;
        crestMs   = crestMs * crestMsCoeff + (1.0f - crestMsCoeff) * detLinked * detLinked;

        if (--crestCounter <= 0)
        {
            crestCounter = 32;
            const float crestDb = juce::Decibels::gainToDecibels ((crestPeak + 1.0e-9f) / std::sqrt (crestMs + 1.0e-18f));
            const float factor  = juce::jmap (juce::jlimit (3.0f, 15.0f, crestDb), 3.0f, 15.0f, 2.0f, 0.35f);
            compRelCoeff = msToCoeff (compAuto ? compRelMs * factor : compRelMs, sr);
            limRelCoeff  = msToCoeff (limAuto  ? limRelMs  * factor : limRelMs,  sr);
        }

        // --- Compresor (detección por picos en dominio logarítmico) ---
        if (compActive)
        {
            const int numDetectors = linked ? 1 : numChannels;
            float compGain[2] = { 1.0f, 1.0f };

            for (int d = 0; d < numDetectors; ++d)
            {
                const float level   = linked ? detLinked : det[d];
                const float levelDb = juce::Decibels::gainToDecibels (level, -120.0f);
                const float target  = compGainReductionDb (levelDb, thresholdDb, ratio, kneeDb);
                float& state = compState[(size_t) d];

                const float coeff = target > state ? attackCoeff : compRelCoeff;
                state = target + (state - target) * coeff;
                compGain[d] = juce::Decibels::decibelsToGain (-state) * mkp;
            }

            if (linked)
            {
                compState[1] = compState[0];
                compGain[1] = compGain[0];
            }

            for (int ch = 0; ch < numChannels; ++ch)
            {
                x[ch] += cAmt * (x[ch] * compGain[ch] - x[ch]);

                if (compOn)
                    blockCompGr = juce::jmax (blockCompGr, compState[(size_t) ch]);
            }
        }

        // --- Saturación ---
        if (sMix > 0.0f)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                // Se divide por el drive para que las señales bajas mantengan su nivel:
                // el drive solo cambia cuánto se redondean los picos.
                float wet = saturate (x[ch] * drv, satType) / drv;

                if (satType == 1)
                {
                    const float y = wet - dcX1[(size_t) ch] + dcCoeff * dcY1[(size_t) ch];
                    dcX1[(size_t) ch] = wet;
                    dcY1[(size_t) ch] = y;
                    wet = y;
                }

                x[ch] += sMix * (wet - x[ch]);
            }
        }

        // --- Limitador (attack instantáneo: cero latencia, cero overshoot) ---
        float peaks[2] = { std::abs (x[0]), std::abs (x[numChannels - 1]) };
        if (linked)
            peaks[0] = peaks[1] = juce::jmax (peaks[0], peaks[1]);

        double kSum = 0.0;
        float frameIn = 0.0f, frameOut = 0.0f, frameComp = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float target = peaks[ch] > ceil ? ceil / peaks[ch] : 1.0f;
            float& env = limEnv[(size_t) ch];

            if (target < env)
                env = target;
            else
                env = target + (env - target) * limRelCoeff;

            const float y = juce::jlimit (-ceil, ceil, x[ch] * env);   // seguro contra errores de redondeo
            const float out = delta ? dry[ch] - y : y;
            channels[ch][i] = out;

            blockOut[ch]    = juce::jmax (blockOut[ch], std::abs (out));
            blockLimMinGain = juce::jmin (blockLimMinGain, env);
            frameLimMinGain = juce::jmin (frameLimMinGain, env);
            frameIn   = juce::jmax (frameIn, std::abs (dry[ch]));
            frameOut  = juce::jmax (frameOut, std::abs (y));
            frameComp = juce::jmax (frameComp, compOn ? compState[(size_t) ch] : 0.0f);

            const double k = kHighPass[(size_t) ch].process (kShelf[(size_t) ch].process ((double) out));
            kSum += k * k;
        }

        // --- LUFS: bloques de 100 ms; momentáneo = 400 ms, corto plazo = 3 s ---
        lufsBinSum += kSum;
        if (++lufsBinCount >= lufsBinLength)
        {
            lufsBins[(size_t) lufsBinIndex] = lufsBinSum / lufsBinCount;
            lufsBinIndex = (lufsBinIndex + 1) % (int) lufsBins.size();
            lufsBinsFilled = juce::jmin (lufsBinsFilled + 1, (int) lufsBins.size());
            lufsBinSum = 0.0;
            lufsBinCount = 0;

            auto loudness = [this] (int numBins)
            {
                double sum = 0.0;
                for (int b = 1; b <= numBins; ++b)
                    sum += lufsBins[(size_t) ((lufsBinIndex - b + (int) lufsBins.size()) % (int) lufsBins.size())];
                const double mean = sum / numBins;
                return mean > 1.0e-10 ? (float) (-0.691 + 10.0 * std::log10 (mean)) : -100.0f;
            };

            lufsMomentary = loudness (juce::jmin (4, lufsBinsFilled));
            lufsShortTerm = loudness (lufsBinsFilled);
        }

        // --- Visualizador ---
        frameAccum.in     = juce::jmax (frameAccum.in, frameIn);
        frameAccum.out    = juce::jmax (frameAccum.out, frameOut);
        frameAccum.compGr = juce::jmax (frameAccum.compGr, frameComp);

        if (++frameCounter >= frameLength)
        {
            frameAccum.limGr = -juce::Decibels::gainToDecibels (frameLimMinGain, -60.0f);
            pushFrame (frameAccum);
            frameAccum = {};
            frameLimMinGain = 1.0f;
            frameCounter = 0;
        }
    }

    for (int ch = 0; ch < numChannels; ++ch)
    {
        atomicMax (inPeak[ch], blockIn[ch]);
        atomicMax (outPeak[ch], blockOut[ch]);
    }
    if (numChannels == 1)
    {
        atomicMax (inPeak[1], blockIn[0]);
        atomicMax (outPeak[1], blockOut[0]);
    }

    atomicMax (compGrDb, blockCompGr);
    atomicMax (limGrDb, -juce::Decibels::gainToDecibels (blockLimMinGain, -60.0f));
    atomicMax (compDetector, blockDetector);
}

int WareLimiterProcessor::getNumPrograms()
{
    return (int) getPresets().size();
}

const juce::String WareLimiterProcessor::getProgramName (int index)
{
    const auto& presets = getPresets();
    return juce::isPositiveAndBelow (index, (int) presets.size()) ? presets[(size_t) index].name : "";
}

void WareLimiterProcessor::setCurrentProgram (int index)
{
    const auto& presets = getPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size()))
        return;

    currentProgram = index;

    // Cada preset parte de los valores por defecto y cambia solo lo que define.
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
            ranged->setValueNotifyingHost (ranged->getDefaultValue());

    for (const auto& [id, value] : presets[(size_t) index].values)
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void WareLimiterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareLimiterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* WareLimiterProcessor::createEditor()
{
    return new WareLimiterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareLimiterProcessor();
}
