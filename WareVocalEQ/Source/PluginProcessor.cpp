#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    // Rango logarítmico (frecuencias, Q).
    juce::NormalisableRange<float> logRange (float lo, float hi)
    {
        return { lo, hi,
                 [] (float s, float e, float v) { return s * std::pow (e / s, v); },
                 [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
                 [] (float s, float e, float v) { return juce::jlimit (s, e, v); } };
    }

    constexpr float userDefaultFreqs[sources::numUser] = { 80.0f, 160.0f, 320.0f, 640.0f, 1280.0f, 2560.0f, 5120.0f, 10240.0f };
    constexpr float analysisSeconds = 8.0f;
    constexpr int analysisOrder = 12;   // FFT de 4096 puntos

    juce::String hzText (float f)
    {
        return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz";
    }
}

//==============================================================================
juce::String WareVocalEQProcessor::freqId (int s)
{
    if (s == sources::lowCut)  return "lowCutFreq";
    if (s == sources::highCut) return "highCutFreq";
    if (s == sources::mud)     return "mudFreq";
    if (s == sources::harsh)   return "harshFreq";
    if (sources::isAuto (s))   return "autoFreq" + juce::String (s - sources::firstAuto);
    return "b" + juce::String (s - sources::firstUser) + "Freq";
}

juce::String WareVocalEQProcessor::gainId (int s)
{
    if (s == sources::lowCut || s == sources::highCut) return {};
    if (s == sources::mud)   return "mudGain";
    if (s == sources::harsh) return "harshGain";
    if (sources::isAuto (s)) return "autoGain" + juce::String (s - sources::firstAuto);
    return "b" + juce::String (s - sources::firstUser) + "Gain";
}

juce::String WareVocalEQProcessor::qId (int s)
{
    if (s == sources::lowCut || s == sources::highCut) return {};
    if (s == sources::mud)   return "mudQ";
    if (s == sources::harsh) return "harshQ";
    if (sources::isAuto (s)) return "autoQ" + juce::String (s - sources::firstAuto);
    return "b" + juce::String (s - sources::firstUser) + "Q";
}

juce::String WareVocalEQProcessor::onId (int s)
{
    if (s == sources::lowCut)  return "lowCutOn";
    if (s == sources::highCut) return "highCutOn";
    if (s == sources::mud || s == sources::harsh) return {};
    if (sources::isAuto (s))   return "autoOn" + juce::String (s - sources::firstAuto);
    return "b" + juce::String (s - sources::firstUser) + "On";
}

juce::String WareVocalEQProcessor::sourceName (int s)
{
    if (s == sources::lowCut)  return "LOW CUT";
    if (s == sources::highCut) return "HIGH CUT";
    if (s == sources::mud)     return "MUD";
    if (s == sources::harsh)   return "HARSH";
    if (sources::isAuto (s))   return "AUTO " + juce::String (s - sources::firstAuto + 1);
    return "BANDA " + juce::String (s - sources::firstUser + 1);
}

//==============================================================================
WareVocalEQProcessor::WareVocalEQProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    auto raw = [this] (const juce::String& id) { return id.isEmpty() ? nullptr : apvts.getRawParameterValue (id); };

    for (int s = 0; s < sources::count; ++s)
    {
        auto& p = params[(size_t) s];
        p.on   = raw (onId (s));
        p.freq = raw (freqId (s));
        p.gain = raw (gainId (s));
        p.q    = raw (qId (s));
    }

    params[sources::lowCut].slope  = raw ("lowCutSlope");
    params[sources::highCut].slope = raw ("highCutSlope");

    for (int i = 0; i < sources::numUser; ++i)
    {
        auto& p = params[(size_t) (sources::firstUser + i)];
        const juce::String b = "b" + juce::String (i);
        p.type      = raw (b + "Type");
        p.slope     = raw (b + "Slope");
        p.place     = raw (b + "Place");
        p.dyn       = raw (b + "Dyn");
        p.threshold = raw (b + "Thresh");
        p.range     = raw (b + "Range");
        dynamicGainDb[(size_t) i] = 0.0f;
    }

    zeroLatencyParam = raw ("zeroLatency");
    outputParam      = raw ("output");
    cleanParam       = raw ("clean");

    preData.resize (analyserFifoSize);
    postData.resize (analyserFifoSize);
    analysisData.resize ((size_t) analysisFifo.getTotalSize());

    startTimerHz (20);
}

WareVocalEQProcessor::~WareVocalEQProcessor()
{
    stopTimer();
}

juce::AudioProcessorValueTreeState::ParameterLayout WareVocalEQProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const String& id, const String& name, NormalisableRange<float> range, float def, const String& label)
    {
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                                                           AudioParameterFloatAttributes().withLabel (label)));
    };
    auto addBool = [&layout] (const String& id, const String& name, bool def)
    {
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
    };
    auto addChoice = [&layout] (const String& id, const String& name, const StringArray& choices, int def)
    {
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, choices, def));
    };

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "uiMode", 1 }, "Mode", StringArray { "Simple", "Avanzado" }, 0,
                                                        AudioParameterChoiceAttributes().withAutomatable (false)));
    addBool  ("zeroLatency", "Zero Latency", false);
    addFloat ("output", "Output", { -24.0f, 24.0f, 0.01f }, 0.0f, "dB");

    // Modo simple
    addBool   ("lowCutOn",    "Low Cut", true);
    addFloat  ("lowCutFreq",  "Low Cut Freq", logRange (20.0f, 500.0f), 80.0f, "Hz");
    addChoice ("lowCutSlope", "Low Cut Slope", eq::slopeNames, 1);
    addBool   ("highCutOn",   "High Cut", true);
    addFloat  ("highCutFreq", "High Cut Freq", logRange (1000.0f, 20000.0f), 18000.0f, "Hz");
    addChoice ("highCutSlope","High Cut Slope", eq::slopeNames, 0);
    addFloat  ("clean",       "Clean", { 0.0f, 100.0f, 0.1f }, 100.0f, "%");
    addFloat  ("mudFreq",     "Mud Freq", logRange (100.0f, 800.0f), 300.0f, "Hz");
    addFloat  ("mudGain",     "Mud", { -12.0f, 6.0f, 0.01f }, 0.0f, "dB");
    addFloat  ("mudQ",        "Mud Q", logRange (0.3f, 6.0f), 1.0f, "");
    addFloat  ("harshFreq",   "Harsh Freq", logRange (1000.0f, 10000.0f), 3500.0f, "Hz");
    addFloat  ("harshGain",   "Harsh", { -12.0f, 6.0f, 0.01f }, 0.0f, "dB");
    addFloat  ("harshQ",      "Harsh Q", logRange (0.3f, 6.0f), 1.5f, "");

    // Cortes encontrados por AUTO LIMPIEZA
    for (int i = 0; i < sources::numAuto; ++i)
    {
        const String n = String (i);
        addBool  ("autoOn" + n,   "Auto " + String (i + 1) + " On", false);
        addFloat ("autoFreq" + n, "Auto " + String (i + 1) + " Freq", logRange (20.0f, 20000.0f), 1000.0f, "Hz");
        addFloat ("autoGain" + n, "Auto " + String (i + 1) + " Depth", { -18.0f, 0.0f, 0.01f }, -4.0f, "dB");
        addFloat ("autoQ" + n,    "Auto " + String (i + 1) + " Q", logRange (0.3f, 30.0f), 4.0f, "");
    }

    // Bandas libres (modo avanzado)
    for (int i = 0; i < sources::numUser; ++i)
    {
        const String b = "b" + String (i), name = "Band " + String (i + 1) + " ";
        addBool   (b + "On",     name + "On", false);
        addChoice (b + "Type",   name + "Type", eq::typeNames, 0);
        addFloat  (b + "Freq",   name + "Freq", logRange (20.0f, 20000.0f), userDefaultFreqs[i], "Hz");
        addFloat  (b + "Gain",   name + "Gain", { -30.0f, 30.0f, 0.01f }, 0.0f, "dB");
        addFloat  (b + "Q",      name + "Q", logRange (0.1f, 30.0f), 1.0f, "");
        addChoice (b + "Slope",  name + "Slope", eq::slopeNames, 1);
        addChoice (b + "Place",  name + "Placement", eq::placementNames, 0);
        addBool   (b + "Dyn",    name + "Dynamic", false);
        addFloat  (b + "Thresh", name + "Threshold", { -60.0f, 0.0f, 0.1f }, -24.0f, "dB");
        addFloat  (b + "Range",  name + "Range", { -24.0f, 24.0f, 0.1f }, -6.0f, "dB");
    }

    return layout;
}

std::array<eq::Band, sources::count> WareVocalEQProcessor::readBands() const
{
    std::array<eq::Band, sources::count> bands;
    const float clean = cleanParam->load() * 0.01f;
    auto slopeOf = [] (std::atomic<float>* p) { return 12 * (juce::roundToInt (p->load()) + 1); };

    for (int s = 0; s < sources::count; ++s)
    {
        const auto& p = params[(size_t) s];
        auto& b = bands[(size_t) s];
        b.freq = p.freq->load();

        if (s == sources::lowCut || s == sources::highCut)
        {
            b.on = p.on->load() > 0.5f;
            b.type = s == sources::lowCut ? eq::Type::lowCut : eq::Type::highCut;
            b.q = 0.7071f;
            b.slope = slopeOf (p.slope);
        }
        else if (s == sources::mud || s == sources::harsh)
        {
            b.gain = p.gain->load();
            b.on = std::abs (b.gain) > 0.05f;
            b.q = p.q->load();
        }
        else if (sources::isAuto (s))
        {
            b.gain = p.gain->load() * clean;
            b.on = p.on->load() > 0.5f && clean > 0.005f;
            b.q = p.q->load();
        }
        else
        {
            b.on = p.on->load() > 0.5f;
            b.type = (eq::Type) juce::roundToInt (p.type->load());
            b.gain = p.gain->load();
            b.q = p.q->load();
            b.slope = slopeOf (p.slope);
            b.place = (eq::Placement) juce::roundToInt (p.place->load());
            b.dynamic = p.dyn->load() > 0.5f;
            b.threshold = p.threshold->load();
            b.range = p.range->load();
        }
    }
    return bands;
}

bool WareVocalEQProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return out == layouts.getMainInputChannelSet();
}

void WareVocalEQProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxBlock = juce::jmax (1, samplesPerBlock);

    // ~43 ms de latencia en fase lineal a cualquier frecuencia de muestreo.
    irSize = sampleRate > 50000.0 ? (sampleRate > 100000.0 ? 16384 : 8192) : 4096;

    // Calibración de escala de la FFT inversa (espectro plano -> impulso unitario).
    {
        const int order = juce::roundToInt (std::log2 ((double) irSize));
        juce::dsp::FFT fft (order);
        std::vector<float> data ((size_t) irSize * 2, 0.0f);
        for (int k = 0; k <= irSize / 2; ++k)
            data[(size_t) (2 * k)] = 1.0f;
        fft.performRealOnlyInverseTransform (data.data());
        irScale = std::abs (data[0]) > 1.0e-9f ? 1.0f / data[0] : 1.0f;
    }

    convolution.prepare ({ sampleRate, (juce::uint32) maxBlock, 2 });
    convolution.reset();
    msBuffer.setSize (2, maxBlock);

    for (auto& s : slots) { s = {}; }
    for (auto& b : designed) b.on = false, b.freq = -1.0f;   // fuerza el rediseño
    for (auto& d : detectors) d = {};
    detAttack  = std::exp (-1.0f / (0.003f * (float) sampleRate));
    detRelease = std::exp (-1.0f / (0.080f * (float) sampleRate));

    outputGain.reset (sampleRate, 0.03);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    for (auto& s : soloState) s.reset();
    lastSolo = -1;

    linearActive = zeroLatencyParam->load() < 0.5f;
    setLatencySamples (linearActive ? linearLatency() : 0);
    irDirty = true;
    rebuildLinearPhase();

    preFifo.reset();
    postFifo.reset();
}

//==============================================================================
void WareVocalEQProcessor::rebuildLinearPhase()
{
    // FIR de fase lineal: respuesta en magnitud de todas las bandas estáticas (las dinámicas van aparte).
    const int n = irSize;
    const int order = juce::roundToInt (std::log2 ((double) n));
    const auto bands = readBands();
    const double sr = currentSampleRate;

    std::vector<double> magMid ((size_t) (n / 2 + 1), 1.0), magSide ((size_t) (n / 2 + 1), 1.0);
    std::array<eq::Coeffs, 4> c;

    for (const auto& b : bands)
    {
        if (! b.on || b.isDynamic())
            continue;

        const int sections = eq::design (b, sr, b.gain, c);
        for (int k = 0; k <= n / 2; ++k)
        {
            const double w = juce::MathConstants<double>::twoPi * (double) k / (double) n;
            double m = 1.0;
            for (int i = 0; i < sections; ++i)
                m *= c[(size_t) i].magnitude (w);
            if (b.onMid())  magMid[(size_t) k] *= m;
            if (b.onSide()) magSide[(size_t) k] *= m;
        }
    }

    juce::dsp::FFT fft (order);
    juce::AudioBuffer<float> ir (2, n);
    std::vector<float> data ((size_t) n * 2);

    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& mag = ch == 0 ? magMid : magSide;
        std::fill (data.begin(), data.end(), 0.0f);
        for (int k = 0; k <= n / 2; ++k)
            data[(size_t) (2 * k)] = (float) mag[(size_t) k];

        fft.performRealOnlyInverseTransform (data.data());

        auto* out = ir.getWritePointer (ch);
        for (int i = 0; i < n; ++i)
        {
            const float window = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n);
            out[i] = data[(size_t) ((i + n / 2) % n)] * irScale * window;
        }
    }

    convolution.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::yes,
                                     juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    irDirty = false;
}

void WareVocalEQProcessor::timerCallback()
{
    const bool zeroLatency = zeroLatencyParam->load() > 0.5f;
    const int wantedLatency = zeroLatency ? 0 : linearLatency();
    if (getLatencySamples() != wantedLatency)
        setLatencySamples (wantedLatency);

    if (! zeroLatency)
    {
        // Firma de las bandas estáticas: solo se reconstruye el FIR cuando algo cambia.
        juce::uint64 sig = 1469598103934665603ull;
        auto mix = [&sig] (double v) { sig = (sig ^ (juce::uint64) std::llround (v * 1000.0)) * 1099511628211ull; };
        for (const auto& b : readBands())
        {
            if (! b.on || b.isDynamic()) { mix (-1); continue; }
            mix ((double) b.type); mix (b.freq); mix (b.gain); mix (b.q); mix (b.slope); mix ((double) b.place);
        }

        if (sig != lastIrSignature || irDirty)
        {
            lastIrSignature = sig;
            rebuildLinearPhase();
        }
    }
    else
    {
        irDirty = true;
    }

    if (analysing.load())
        runAnalysis();
}

int WareVocalEQProcessor::popAnalyser (bool post, float* dest, int max)
{
    auto& fifo = post ? postFifo : preFifo;
    auto& data = post ? postData : preData;
    int s1, n1, s2, n2;
    fifo.prepareToRead (max, s1, n1, s2, n2);
    std::copy_n (data.data() + s1, n1, dest);
    std::copy_n (data.data() + s2, n2, dest + n1);
    fifo.finishedRead (n1 + n2);
    return n1 + n2;
}

//==============================================================================
void WareVocalEQProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    const int numChannels = juce::jmin (2, getTotalNumOutputChannels());
    if (numChannels == 0 || numSamples == 0)
        return;

    const double sr = currentSampleRate;
    const bool stereo = numChannels > 1;

    // --- Modo de fase ---
    if (const bool wantLinear = zeroLatencyParam->load() < 0.5f; wantLinear != linearActive)
    {
        linearActive = wantLinear;
        for (auto& s : slots) s.reset();
        convolution.reset();
    }

    // --- Rediseño de bandas que cambiaron ---
    const auto bands = readBands();
    for (int s = 0; s < sources::count; ++s)
    {
        const auto& b = bands[(size_t) s];
        auto& old = designed[(size_t) s];
        if (b == old)
            continue;

        auto& slot = slots[(size_t) s];
        const bool structural = b.on != old.on || b.type != old.type || b.slope != old.slope || b.place != old.place;
        slot.dynamic = b.isDynamic();
        slot.onMid = b.onMid();
        slot.onSide = b.onSide() && stereo;
        slot.sections = eq::design (b, sr, b.gain, slot.c);
        if (structural)
            slot.reset();

        if (sources::isUser (s) && slot.dynamic)
        {
            auto& d = detectors[(size_t) (s - sources::firstUser)];
            const auto detType = b.type == eq::Type::lowShelf ? eq::Type::highCut
                               : b.type == eq::Type::highShelf ? eq::Type::lowCut : eq::Type::bandPass;
            d.c = eq::rbj (detType, sr, b.freq, b.type == eq::Type::bell ? juce::jmax (0.5f, b.q) : 0.7071f, 0.0);
        }
        old = b;
    }

    // --- Solo de banda ---
    const int solo = soloSource.load();
    if (solo != lastSolo)
    {
        for (auto& st : soloState) st.reset();
        lastSolo = solo;
    }
    if (juce::isPositiveAndBelow (solo, sources::count))
    {
        const auto& b = bands[(size_t) solo];
        soloCoeffs = b.type == eq::Type::lowCut  ? eq::rbj (eq::Type::highCut, sr, b.freq, 0.7071, 0.0)
                   : b.type == eq::Type::highCut ? eq::rbj (eq::Type::lowCut, sr, b.freq, 0.7071, 0.0)
                                                 : eq::rbj (eq::Type::bandPass, sr, b.freq, juce::jmax (0.7f, b.q), 0.0);
    }

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    // --- L/R -> M/S ---
    msBuffer.setSize (2, numSamples, false, false, true);
    auto* left  = buffer.getWritePointer (0);
    auto* right = stereo ? buffer.getWritePointer (1) : nullptr;
    auto* mid   = msBuffer.getWritePointer (0);
    auto* side  = msBuffer.getWritePointer (1);

    {
        int s1, n1, s2, n2;
        preFifo.prepareToWrite (numSamples, s1, n1, s2, n2);
        const bool feedAnalysis = analysing.load();
        int a1 = 0, an1 = 0, a2 = 0, an2 = 0;
        if (feedAnalysis)
            analysisFifo.prepareToWrite (numSamples, a1, an1, a2, an2);

        for (int i = 0; i < numSamples; ++i)
        {
            mid[i]  = stereo ? 0.5f * (left[i] + right[i]) : left[i];
            side[i] = stereo ? 0.5f * (left[i] - right[i]) : 0.0f;

            if (i < n1) preData[(size_t) (s1 + i)] = mid[i];
            else if (i - n1 < n2) preData[(size_t) (s2 + i - n1)] = mid[i];

            if (feedAnalysis)
            {
                if (i < an1) analysisData[(size_t) (a1 + i)] = mid[i];
                else if (i - an1 < an2) analysisData[(size_t) (a2 + i - an1)] = mid[i];
            }
        }
        preFifo.finishedWrite (n1 + n2);
        if (feedAnalysis)
            analysisFifo.finishedWrite (an1 + an2);
    }

    // --- Fase lineal: convolución de las bandas estáticas ---
    if (linearActive)
    {
        float* chans[2] = { mid, side };
        juce::dsp::AudioBlock<float> block (chans, stereo ? 2 : 1, (size_t) numSamples);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    // --- Bandas de fase mínima (todas en ZERO LATENCY; solo las dinámicas en fase lineal) ---
    constexpr int chunk = 16;
    for (int start = 0; start < numSamples; start += chunk)
    {
        const int end = juce::jmin (numSamples, start + chunk);

        // Ganancia de las bandas dinámicas para este tramo
        for (int i = 0; i < sources::numUser; ++i)
        {
            const int s = sources::firstUser + i;
            auto& slot = slots[(size_t) s];
            if (! slot.dynamic)
            {
                dynamicGainDb[(size_t) i] = 0.0f;
                continue;
            }

            const auto& b = bands[(size_t) s];
            const float levelDb = juce::Decibels::gainToDecibels (detectors[(size_t) i].env, -100.0f);
            const float amount = juce::jlimit (0.0f, 1.0f, (levelDb - b.threshold) / 6.0f);
            const float dynGain = b.range * amount;
            slot.c[0] = eq::rbj (b.type, sr, b.freq, b.q, b.gain + dynGain);
            dynamicGainDb[(size_t) i] = dynGain;
        }

        for (int n = start; n < end; ++n)
        {
            float m = mid[n], sd = side[n];

            for (int i = 0; i < sources::numUser; ++i)
            {
                auto& slot = slots[(size_t) (sources::firstUser + i)];
                if (! slot.dynamic)
                    continue;

                auto& d = detectors[(size_t) i];
                float level = slot.onMid ? std::abs (d.mid.process (d.c, m)) : 0.0f;
                if (slot.onSide)
                    level = juce::jmax (level, std::abs (d.side.process (d.c, sd)));
                d.env = level > d.env ? d.env * detAttack + level * (1.0f - detAttack)
                                      : d.env * detRelease + level * (1.0f - detRelease);
            }

            for (auto& slot : slots)
            {
                if (slot.sections == 0 || (linearActive && ! slot.dynamic))
                    continue;

                for (int k = 0; k < slot.sections; ++k)
                {
                    if (slot.onMid)  m  = slot.mid[(size_t) k].process (slot.c[(size_t) k], m);
                    if (slot.onSide) sd = slot.side[(size_t) k].process (slot.c[(size_t) k], sd);
                }
            }

            mid[n] = m;
            side[n] = sd;
        }
    }

    // --- M/S -> L/R, salida, solo y analizador ---
    int p1, pn1, p2, pn2;
    postFifo.prepareToWrite (numSamples, p1, pn1, p2, pn2);
    const bool soloing = juce::isPositiveAndBelow (solo, sources::count);

    for (int i = 0; i < numSamples; ++i)
    {
        const float g = outputGain.getNextValue();
        float l = (mid[i] + side[i]) * g;
        float r = (mid[i] - side[i]) * g;

        if (soloing)
        {
            l = soloState[0].process (soloCoeffs, l);
            r = soloState[1].process (soloCoeffs, r);
        }

        left[i] = l;
        if (stereo)
            right[i] = r;

        const float mono = stereo ? 0.5f * (l + r) : l;
        if (i < pn1) postData[(size_t) (p1 + i)] = mono;
        else if (i - pn1 < pn2) postData[(size_t) (p2 + i - pn1)] = mono;
    }
    postFifo.finishedWrite (pn1 + pn2);
}

//==============================================================================
void WareVocalEQProcessor::startAutoClean()
{
    const int n = 1 << analysisOrder;
    analysisFifo.reset();
    analysisFrame.assign ((size_t) n, 0.0f);
    analysisPower.assign ((size_t) (n / 2 + 1), 0.0);
    analysisEnvelope.assign ((size_t) (n / 2 + 1), 0.0);
    analysisFrames = 0;
    analysisFill = 0;
    analysisProgress = 0.0f;
    analysisSummary = "Analizando la voz...";
    analysing = true;
}

void WareVocalEQProcessor::runAnalysis()
{
    const int n = 1 << analysisOrder, hop = n / 2;
    juce::dsp::FFT fft (analysisOrder);
    std::vector<float> fftData ((size_t) n * 2);

    for (;;)
    {
        int s1, n1, s2, n2;
        analysisFifo.prepareToRead (n - analysisFill, s1, n1, s2, n2);
        std::copy_n (analysisData.data() + s1, n1, analysisFrame.data() + analysisFill);
        std::copy_n (analysisData.data() + s2, n2, analysisFrame.data() + analysisFill + n1);
        analysisFifo.finishedRead (n1 + n2);
        analysisFill += n1 + n2;

        if (analysisFill < n)
            break;

        // Solo cuenta las partes con voz (no los silencios).
        double sum = 0.0;
        for (float v : analysisFrame) sum += (double) v * v;
        const double rmsDb = 10.0 * std::log10 (sum / n + 1.0e-20);

        if (rmsDb > -50.0)
        {
            for (int i = 0; i < n; ++i)
                fftData[(size_t) i] = analysisFrame[(size_t) i] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) n));
            std::fill (fftData.begin() + n, fftData.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            for (int k = 0; k <= n / 2; ++k)
                analysisPower[(size_t) k] += (double) fftData[(size_t) k] * fftData[(size_t) k];

            // Envolvente de picos (une las cimas de los armónicos): no depende de la nota cantada,
            // así que las resonancias fijas sobresalen y los armónicos de cada nota no.
            const int half = juce::jmax (2, juce::roundToInt (175.0 * n / currentSampleRate));
            for (int k = 0; k <= n / 2; ++k)
            {
                float peak = 0.0f;
                for (int j = juce::jmax (0, k - half); j <= juce::jmin (n / 2, k + half); ++j)
                    peak = juce::jmax (peak, fftData[(size_t) j]);
                analysisEnvelope[(size_t) k] += 20.0 * std::log10 ((double) peak + 1.0e-9);
            }
            ++analysisFrames;
        }

        std::copy (analysisFrame.begin() + hop, analysisFrame.end(), analysisFrame.begin());
        analysisFill = n - hop;
    }

    const float seconds = (float) analysisFrames * (float) hop / (float) currentSampleRate;
    analysisProgress = juce::jmin (1.0f, seconds / analysisSeconds);

    if (seconds >= analysisSeconds)
        finishAnalysis();
}

void WareVocalEQProcessor::finishAnalysis()
{
    analysing = false;
    const int n = 1 << analysisOrder;
    const double binHz = currentSampleRate / n;

    // Espectro promedio sobre una rejilla logarítmica de 1/24 de octava (40 Hz - 16 kHz).
    constexpr int perOctave = 24;
    std::vector<float> freqs, fine, envelope;
    for (double f = 40.0; f <= juce::jmin (16000.0, currentSampleRate * 0.45); f *= std::pow (2.0, 1.0 / perOctave))
    {
        const double lo = f * std::pow (2.0, -1.0 / (2 * perOctave)), hi = f * std::pow (2.0, 1.0 / (2 * perOctave));
        const int k0 = juce::jlimit (1, n / 2, (int) std::floor (lo / binHz));
        const int k1 = juce::jlimit (k0, n / 2, (int) std::ceil (hi / binHz));
        double p = 0.0;
        for (int k = k0; k <= k1; ++k) p += analysisPower[(size_t) k];
        freqs.push_back ((float) f);
        fine.push_back ((float) (10.0 * std::log10 (p / (k1 - k0 + 1) / juce::jmax (1, analysisFrames) + 1.0e-20)));

        double e = 0.0;
        for (int k = k0; k <= k1; ++k) e += analysisEnvelope[(size_t) k];
        envelope.push_back ((float) (e / (k1 - k0 + 1) / juce::jmax (1, analysisFrames)));
    }

    const int m = (int) fine.size();

    // Nota más grave de la voz: primera zona (desde 70 Hz, ignorando ruidos sordos) cerca del máximo.
    float refMax = -200.0f, allMax = -200.0f;
    for (int j = 0; j < m; ++j)
    {
        allMax = juce::jmax (allMax, fine[(size_t) j]);
        if (freqs[(size_t) j] >= 100.0f && freqs[(size_t) j] <= 1000.0f)
            refMax = juce::jmax (refMax, fine[(size_t) j]);
    }
    float lowestVoice = 120.0f;
    for (int j = 0; j < m; ++j)
        if (freqs[(size_t) j] >= 70.0f && fine[(size_t) j] > refMax - 15.0f) { lowestVoice = freqs[(size_t) j]; break; }

    // Envolvente suave (1 octava) de la envolvente de la voz: las resonancias son lo que sobresale.
    std::vector<float> excess ((size_t) m);
    for (int j = 0; j < m; ++j)
    {
        double sum = 0.0;
        int count = 0;
        for (int k = juce::jmax (0, j - perOctave / 2); k <= juce::jmin (m - 1, j + perOctave / 2); ++k, ++count)
            sum += envelope[(size_t) k];
        excess[(size_t) j] = envelope[(size_t) j] - (float) (sum / count);
    }
    // Por debajo de ~2 veces la nota más grave están la fundamental y sus primeros armónicos: no se tocan.
    const float minResonance = juce::jmax (200.0f, lowestVoice * 2.0f);

    // Exceso del espectro detallado (para afinar la frecuencia exacta de cada resonancia).
    std::vector<float> fineExcess ((size_t) m);
    for (int j = 0; j < m; ++j)
    {
        double sum = 0.0;
        int count = 0;
        for (int k = juce::jmax (0, j - perOctave / 2); k <= juce::jmin (m - 1, j + perOctave / 2); ++k, ++count)
            sum += fine[(size_t) k];
        fineExcess[(size_t) j] = fine[(size_t) j] - (float) (sum / count);
    }

    auto setParam = [this] (const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    };

    // Resonancias: picos que sobresalen > 2.5 dB, separados al menos 1/3 de octava.
    struct Peak { int index; float score; };
    std::vector<Peak> peaks;
    for (int j = 1; j < m - 1; ++j)
    {
        const float f = freqs[(size_t) j], d = excess[(size_t) j];
        // Más arriba de ~9 kHz está el aire y la sibilancia (eso es trabajo de un de-esser).
        if (f < minResonance || f > 9000.0f || d < (f > 6000.0f ? 3.0f : 2.0f) || d < excess[(size_t) (j - 1)] || d < excess[(size_t) (j + 1)])
            continue;
        const float weight = (f >= 2000.0f && f <= 6000.0f) ? 1.3f : (f >= 200.0f && f <= 500.0f) ? 1.15f : 1.0f;
        peaks.push_back ({ j, d * weight });
    }
    std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.score > b.score; });

    std::vector<int> chosen;
    for (const auto& p : peaks)
    {
        if ((int) chosen.size() >= sources::numAuto)
            break;
        bool farEnough = true;
        for (int c : chosen)
            farEnough = farEnough && std::abs (c - p.index) >= perOctave / 3;
        if (farEnough)
            chosen.push_back (p.index);
    }
    std::sort (chosen.begin(), chosen.end());

    juce::StringArray found;
    for (int i = 0; i < sources::numAuto; ++i)
    {
        const juce::String id = juce::String (i);
        if (i < (int) chosen.size())
        {
            // Afinar: el máximo del espectro detallado a +/- 1/4 de octava del pico de la envolvente.
            int j = chosen[(size_t) i];
            for (int k = juce::jmax (0, chosen[(size_t) i] - perOctave / 4); k <= juce::jmin (m - 1, chosen[(size_t) i] + perOctave / 4); ++k)
                if (fineExcess[(size_t) k] > fineExcess[(size_t) j])
                    j = k;
            const float d = juce::jmax (excess[(size_t) chosen[(size_t) i]], fineExcess[(size_t) j]);
            int lo = j, hi = j;
            const float half = excess[(size_t) chosen[(size_t) i]] * 0.5f;
            while (lo > 0 && excess[(size_t) lo] > half) --lo;
            while (hi < m - 1 && excess[(size_t) hi] > half) ++hi;
            const double bw = juce::jmax (1.0 / perOctave, (double) (hi - lo) / perOctave);
            const double q = std::sqrt (std::pow (2.0, bw)) / (std::pow (2.0, bw) - 1.0);

            setParam ("autoFreq" + id, freqs[(size_t) j]);
            setParam ("autoGain" + id, -juce::jlimit (2.0f, 9.0f, d));
            setParam ("autoQ" + id, (float) juce::jlimit (2.0, 12.0, q));
            setParam ("autoOn" + id, 1.0f);
            found.add (hzText (freqs[(size_t) j]));
        }
        else
        {
            setParam ("autoOn" + id, 0.0f);
        }
    }

    auto argmaxIn = [&] (float lo, float hi)
    {
        int best = -1;
        for (int j = 0; j < m; ++j)
            if (freqs[(size_t) j] >= lo && freqs[(size_t) j] <= hi && (best < 0 || excess[(size_t) j] > excess[(size_t) best]))
                best = j;
        return best;
    };
    if (const int j = argmaxIn (juce::jmax (180.0f, minResonance * 0.8f), 600.0f); j >= 0) setParam ("mudFreq", freqs[(size_t) j]);
    if (const int j = argmaxIn (2000.0f, 6000.0f); j >= 0) setParam ("harshFreq", freqs[(size_t) j]);

    // Low cut: justo debajo de la nota más grave. High cut: sobre el último contenido útil.
    const float lowCut = juce::jlimit (60.0f, 200.0f, lowestVoice * 0.7f);

    float highCut = 18000.0f;
    for (int j = m - 1; j >= 0; --j)
        if (fine[(size_t) j] > allMax - 55.0f) { highCut = juce::jlimit (10000.0f, 20000.0f, freqs[(size_t) j] * 1.15f); break; }

    setParam ("lowCutFreq", lowCut);
    setParam ("highCutFreq", highCut);
    setParam ("lowCutOn", 1.0f);
    setParam ("highCutOn", 1.0f);

    analysisSummary = (found.isEmpty() ? juce::String ("Voz limpia: no hay resonancias marcadas.")
                                       : juce::String (found.size()) + " frecuencias molestas: " + found.joinIntoString (", ") + ".")
                    + "  Low cut " + hzText (lowCut) + ", high cut " + hzText (highCut) + ".";
    analysisProgress = 1.0f;
}

//==============================================================================
void WareVocalEQProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("performance", performanceMode.load(), nullptr);
    state.setProperty ("analysis", analysisSummary, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void WareVocalEQProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto state = juce::ValueTree::fromXml (*xml);
            performanceMode = (bool) state.getProperty ("performance", false);
            analysisSummary = state.getProperty ("analysis", "").toString();
            apvts.replaceState (state);
        }
}

juce::AudioProcessorEditor* WareVocalEQProcessor::createEditor()
{
    return new WareVocalEQEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WareVocalEQProcessor();
}
