// Prueba sin DAW: latencia 0, tiempo del eco según el BPM, estabilidad al máximo y captura de la interfaz.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

static void setParam (WareDelayProcessor& proc, const char* id, float value)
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

    // 1) Impulso: la voz sale en la muestra 0 y el primer eco a 1/4 de 140 BPM (428.57 ms).
    {
        WareDelayProcessor proc;
        setParam (proc, "bpm", 140.0f);
        setParam (proc, "division", 1.0f);   // 1/4
        setParam (proc, "duck", 0.0f);
        setParam (proc, "dirt", 0.0f);
        setParam (proc, "dark", 0.0f);
        setParam (proc, "width", 0.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);

        const int total = (int) sr * 2;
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

        const int expected = juce::roundToInt (sr * 60.0 / 140.0);
        int peakAt = 1;
        for (int i = 1; i < total / 2; ++i)
            if (std::abs (out[(size_t) i]) > std::abs (out[(size_t) peakAt])) peakAt = i;

        std::printf ("latencia reportada: %d muestras, voz en la muestra 0: %.3f\n", proc.getLatencySamples(), out[0]);
        std::printf ("primer eco en la muestra %d (esperado ~%d, %.1f ms)\n", peakAt, expected, 1000.0 * peakAt / sr);
        ok = ok && proc.getLatencySamples() == 0 && out[0] > 0.99f && std::abs (peakAt - expected) <= 3;
    }

    // 2) Estabilidad: repeticiones y suciedad al máximo durante 30 s con ruido.
    {
        WareDelayProcessor proc;
        setParam (proc, "feedback", 95.0f);
        setParam (proc, "dirt", 100.0f);
        setParam (proc, "dark", 0.0f);
        setParam (proc, "width", 100.0f);
        setParam (proc, "echo", 100.0f);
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
        std::printf ("estabilidad (95%% repeticiones, 100%% suciedad): pico %.2f, finito %d\n", peak, (int) finite);
        ok = ok && finite && peak < 8.0f;
    }

    // 3) Captura de la interfaz con una "voz" sintética (frases cortas y huecos).
    WareDelayProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    juce::AudioBuffer<float> buf (2, block);
    long long n = 0;
    for (int b = 0; b < (int) (6.0 * sr / block); ++b)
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
