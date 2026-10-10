// Prueba sin DAW: latencia 0, voz intacta, duración de la cola, estabilidad al máximo y captura de la interfaz.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

static void setParam (WareReverbProcessor& proc, const char* id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outFile (argc > 1 ? argv[1] : "render.png");

    const double sr = 48000.0;
    const int block = 512;
    juce::MidiBuffer midi;
    bool ok = true;

    // 1) Impulso: la voz sale intacta en la muestra 0 y la reverb arranca después del predelay.
    {
        WareReverbProcessor proc;
        setParam (proc, "predelay", 50.0f);
        setParam (proc, "duck", 0.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);

        const int total = (int) sr;
        juce::AudioBuffer<float> buf (2, block);
        std::vector<float> out ((size_t) total);
        for (int start = 0; start < total; start += block)
        {
            buf.clear();
            if (start == 0) { buf.setSample (0, 0, 1.0f); buf.setSample (1, 0, 1.0f); }
            proc.processBlock (buf, midi);
            for (int i = 0; i < block && start + i < total; ++i)
                out[(size_t) (start + i)] = buf.getSample (0, i);
        }

        int firstWet = -1;
        for (int i = 1; i < total && firstWet < 0; ++i)
            if (std::abs (out[(size_t) i]) > 1.0e-4f) firstWet = i;

        std::printf ("latencia reportada: %d muestras, voz en la muestra 0: %.4f\n", proc.getLatencySamples(), out[0]);
        std::printf ("reverb arranca en %.1f ms (predelay 50 ms)\n", 1000.0 * firstWet / sr);
        ok = ok && proc.getLatencySamples() == 0 && std::abs (out[0] - 1.0f) < 1.0e-4f && firstWet >= (int) (0.05 * sr) - 1 && firstWet < (int) (0.055 * sr);
    }

    // 2) Duración: con DURACION en 2 s la cola cae ~60 dB en ~2 s (medido de -5 a -35 dB).
    for (float rt : { 0.6f, 2.0f, 6.0f })
    {
        WareReverbProcessor proc;
        setParam (proc, "decay", rt);
        setParam (proc, "predelay", 0.0f);
        setParam (proc, "dark", 0.0f);
        setParam (proc, "lowcut", 20.0f);
        setParam (proc, "duck", 0.0f);
        setParam (proc, "mix", 100.0f);
        setParam (proc, "wetOnly", 1.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);

        // Ruido 200 ms, luego silencio; energía en ventanas de 10 ms.
        juce::Random rng (7);
        juce::AudioBuffer<float> buf (2, block);
        std::vector<double> energy;
        double acc = 0.0;
        int count = 0;
        const int total = (int) (sr * (0.2 + rt * 1.5 + 0.5));
        float noisePeakDb = -100.0f;
        for (int start = 0; start < total; start += block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    buf.setSample (ch, i, start + i < sr * 0.2 ? (rng.nextFloat() * 2.0f - 1.0f) * 0.5f : 0.0f);
            proc.processBlock (buf, midi);
            for (int i = 0; i < block; ++i)
            {
                acc += 0.5 * (buf.getSample (0, i) * buf.getSample (0, i) + buf.getSample (1, i) * buf.getSample (1, i));
                if (++count == (int) (sr * 0.01))
                {
                    energy.push_back (acc / count);
                    acc = 0.0; count = 0;
                }
            }
        }

        // Pico de la cola tras cortar el ruido, y cuándo cae 5 y 35 dB por debajo.
        const size_t cut = 20;
        size_t peakIdx = cut;
        for (size_t i = cut; i < cut + 10; ++i) if (energy[i] > energy[peakIdx]) peakIdx = i;
        const double peakDb = 10.0 * std::log10 (energy[peakIdx] + 1e-20);
        noisePeakDb = (float) peakDb;
        double t5 = -1, t35 = -1;
        for (size_t i = peakIdx; i < energy.size(); ++i)
        {
            const double db = 10.0 * std::log10 (energy[i] + 1e-20) - peakDb;
            if (t5 < 0 && db < -5.0) t5 = i * 0.01;
            if (t35 < 0 && db < -35.0) t35 = i * 0.01;
        }
        const double measured = (t35 - t5) * 2.0;
        std::printf ("DURACION %.1f s -> medida %.2f s (nivel de la cola %.1f dB)\n", rt, measured, noisePeakDb);
        ok = ok && t35 > 0 && std::abs (measured - rt) < rt * 0.3;
    }

    // 3) Estabilidad: duración máxima, sin oscuridad, ancho al máximo, 30 s con ruido.
    {
        WareReverbProcessor proc;
        setParam (proc, "decay", 8.0f);
        setParam (proc, "dark", 0.0f);
        setParam (proc, "width", 100.0f);
        setParam (proc, "mix", 100.0f);
        setParam (proc, "lowcut", 20.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);

        juce::Random rng (3);
        juce::AudioBuffer<float> buf (2, block);
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < (int) (30.0 * sr / block); ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    buf.setSample (ch, i, b * block < sr * 5 ? (rng.nextFloat() * 2.0f - 1.0f) * 0.5f : 0.0f);
            proc.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    const float v = buf.getSample (ch, i);
                    finite = finite && std::isfinite (v);
                    peak = std::max (peak, std::abs (v));
                }
        }
        std::printf ("estabilidad (8 s, 100%% reverb): pico %.2f, finito %d\n", peak, (int) finite);
        ok = ok && finite && peak < 8.0f;
    }

    // 4) Captura de la interfaz con una "voz" sintética (frases cortas y huecos).
    WareReverbProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    juce::AudioBuffer<float> buf (2, block);
    long long n = 0;
    for (int b = 0; b < (int) (7.0 * sr / block); ++b)
    {
        for (int i = 0; i < block; ++i, ++n)
        {
            const double t = (double) n / sr;
            const double phrase = std::fmod (t, 1.714);
            const float env = phrase < 0.3 ? (float) std::sin (juce::MathConstants<double>::pi * phrase / 0.3) : 0.0f;
            const float v = 0.4f * env * (float) (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                                + 0.4 * std::sin (juce::MathConstants<double>::twoPi * 660.0 * t));
            buf.setSample (0, i, v);
            buf.setSample (1, i, v);
        }
        proc.processBlock (buf, midi);
        if (b % 4 == 0)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }
    for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (16);

    auto* view = editor->getChildComponent (0);
    auto image = view->createComponentSnapshot (view->getLocalBounds(), true, 1.0f);
    juce::FileOutputStream stream (outFile);
    stream.setPosition (0);
    stream.truncate();
    juce::PNGImageFormat().writeImageToStream (image, stream);

    editor = nullptr;
    std::cout << (ok ? "RESULTADO OK" : "RESULTADO CON ERRORES") << "\n";
    return ok ? 0 : 1;
}
