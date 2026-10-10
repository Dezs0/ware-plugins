// Pruebas sin DAW: latencia real en ambos modos, respuesta de una banda, AUTO LIMPIEZA con una voz sintética,
// y capturas de la interfaz (modo simple y avanzado).
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

namespace
{
    constexpr double sr = 48000.0;
    constexpr int block = 512;

    void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    void setParam (WareVocalEQProcessor& p, const juce::String& id, float v)
    {
        auto* param = p.apvts.getParameter (id);
        param->setValueNotifyingHost (param->convertTo0to1 (v));
    }

    // Procesa silencio mientras la convolución carga el filtro en segundo plano.
    void settle (WareVocalEQProcessor& p)
    {
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (int i = 0; i < 40; ++i)
        {
            buf.clear();
            p.processBlock (buf, midi);
            pump (10);
            juce::Thread::sleep (5);
        }
    }

    int measureDelay (WareVocalEQProcessor& p)
    {
        settle (p);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        int peakIndex = -1;
        float peak = 0.0f;
        for (int b = 0; b < 40; ++b)
        {
            buf.clear();
            if (b == 0) { buf.setSample (0, 100, 1.0f); buf.setSample (1, 100, 1.0f); }
            p.processBlock (buf, midi);
            for (int i = 0; i < block; ++i)
                if (std::abs (buf.getSample (0, i)) > peak) { peak = std::abs (buf.getSample (0, i)); peakIndex = b * block + i - 100; }
        }
        return peakIndex;
    }

    float measureGainDb (WareVocalEQProcessor& p, double freq)
    {
        settle (p);
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        double phase = 0.0, inSum = 0.0, outSum = 0.0;
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const float x = 0.1f * (float) std::sin (phase);
                phase += juce::MathConstants<double>::twoPi * freq / sr;
                buf.setSample (0, i, x);
                buf.setSample (1, i, x);
                if (b >= 100) inSum += (double) x * x;
            }
            p.processBlock (buf, midi);
            if (b >= 100)
                for (int i = 0; i < block; ++i)
                    outSum += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        return (float) (10.0 * std::log10 (outSum / inSum));
    }

    void snapshot (juce::Component& c, const juce::File& f)
    {
        auto image = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
        juce::FileOutputStream stream (f);
        stream.setPosition (0);
        stream.truncate();
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir (argc > 1 ? argv[1] : ".");
    bool ok = true;

    // 1) Latencia y respuesta en ambos modos
    for (int zero = 0; zero <= 1; ++zero)
    {
        WareVocalEQProcessor p;
        p.setPlayConfigDetails (2, 2, sr, block);
        setParam (p, "zeroLatency", (float) zero);
        setParam (p, "b0On", 1.0f);
        setParam (p, "b0Freq", 1000.0f);
        setParam (p, "b0Gain", 6.0f);
        setParam (p, "b0Q", 1.0f);
        p.prepareToPlay (sr, block);
        pump (100);

        const int delay = measureDelay (p);
        const float gain1k = measureGainDb (p, 1000.0);
        const float gain40 = measureGainDb (p, 40.0);
        std::cout << (zero ? "ZERO LATENCY" : "FASE LINEAL ") << ": latencia reportada " << p.getLatencySamples()
                  << ", medida " << delay << " muestras | +6 dB a 1 kHz -> " << gain1k
                  << " dB | 40 Hz (low cut 80 Hz) -> " << gain40 << " dB\n";
        ok = ok && std::abs (delay - p.getLatencySamples()) <= 1 && std::abs (gain1k - 6.0f) < 0.3f && gain40 < -9.0f;
    }

    // 2) AUTO LIMPIEZA con una voz sintética (tono que varía + resonancias en 650 Hz y 3.15 kHz)
    WareVocalEQProcessor p;
    p.setPlayConfigDetails (2, 2, sr, block);
    setParam (p, "zeroLatency", 1.0f);
    p.prepareToPlay (sr, block);

    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    auto resonance = [] (double f, double centre, double q, double gainDb)
    {
        const double x = std::log2 (f / centre) * q * 1.5;
        return gainDb * std::exp (-x * x);
    };
    auto envelopeDb = [&] (double f)
    {
        double db = f < 500.0 ? 0.0 : -6.0 * std::log2 (f / 500.0);
        db += resonance (f, 650.0, 5.0, 8.0) + resonance (f, 3150.0, 6.0, 10.0);
        return db;
    };

    juce::Random rng (3);
    std::array<double, 60> phases {};
    double f0 = 200.0, target = 200.0;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    long long n = 0;

    auto sing = [&] (double seconds)
    {
        for (int b = 0; b < (int) (seconds * sr / block); ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                if (n % 9600 == 0) target = 160.0 + rng.nextDouble() * 100.0;   // nueva nota cada 200 ms
                f0 += (target - f0) * 0.0005;
                const double vibrato = 1.0 + 0.01 * std::sin (n * juce::MathConstants<double>::twoPi * 5.5 / sr);
                double x = 0.0;
                for (int h = 1; h <= (int) phases.size(); ++h)
                {
                    const double fh = f0 * vibrato * h;
                    if (fh > 16000.0) break;
                    phases[(size_t) (h - 1)] += juce::MathConstants<double>::twoPi * fh / sr;
                    x += std::pow (10.0, envelopeDb (fh) / 20.0) * std::sin (phases[(size_t) (h - 1)]);
                }
                x = 0.05 * x + 0.01 * std::sin (n * juce::MathConstants<double>::twoPi * 40.0 / sr) + 0.002 * (rng.nextDouble() - 0.5);
                buf.setSample (0, i, (float) x);
                buf.setSample (1, i, (float) x);
            }
            p.processBlock (buf, midi);
            if (b % 4 == 0) pump (5);
        }
    };

    sing (1.0);
    p.startAutoClean();
    sing (10.0);
    for (int i = 0; i < 10; ++i) pump (20);

    std::cout << "AUTO LIMPIEZA: " << p.getAnalysisSummary() << "\n";
    const auto bands = p.readBands();
    bool found650 = false, found3k = false;
    for (int s = sources::firstAuto; s < sources::firstAuto + sources::numAuto; ++s)
        if (bands[(size_t) s].on)
        {
            std::cout << "   corte " << bands[(size_t) s].freq << " Hz  " << bands[(size_t) s].gain << " dB  Q " << bands[(size_t) s].q << "\n";
            found650 = found650 || std::abs (std::log2 (bands[(size_t) s].freq / 650.0)) < 0.15;
            found3k  = found3k  || std::abs (std::log2 (bands[(size_t) s].freq / 3150.0)) < 0.15;
        }
    std::cout << "resonancia 650 Hz: " << (found650 ? "DETECTADA" : "NO") << ",  3.15 kHz: " << (found3k ? "DETECTADA" : "NO") << "\n";
    ok = ok && found650 && found3k;

    sing (3.0);
    snapshot (*editor, outDir.getChildFile ("vocal_simple.png"));

    // Modo avanzado con algunas bandas
    setParam (p, "uiMode", 1.0f);
    setParam (p, "b0On", 1.0f); setParam (p, "b0Type", 2.0f); setParam (p, "b0Freq", 9000.0f); setParam (p, "b0Gain", 3.0f);
    setParam (p, "b1On", 1.0f); setParam (p, "b1Freq", 1200.0f); setParam (p, "b1Gain", 2.5f); setParam (p, "b1Q", 0.8f);
    setParam (p, "b2On", 1.0f); setParam (p, "b2Freq", 5500.0f); setParam (p, "b2Gain", 0.0f); setParam (p, "b2Q", 3.0f);
    setParam (p, "b2Dyn", 1.0f); setParam (p, "b2Thresh", -40.0f); setParam (p, "b2Range", -6.0f); setParam (p, "b2Place", 1.0f);
    pump (100);
    sing (3.0);
    if (auto* view = editor->getChildComponent (0))
        if (auto* graph = dynamic_cast<wv::EqGraph*> (view->getChildComponent (3)))
            if (graph->onSelect) graph->onSelect (sources::firstUser + 2);
    sing (1.0);
    snapshot (*editor, outDir.getChildFile ("vocal_advanced.png"));

    editor = nullptr;
    std::cout << (ok ? "TODO OK" : "ALGO FALLO") << "\n";
    return ok ? 0 : 1;
}
