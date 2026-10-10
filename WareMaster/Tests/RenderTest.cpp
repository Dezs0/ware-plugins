// Prueba sin DAW: AUTO MASTER sobre una "canción" sintética, verifica LUFS/True Peak y guarda una captura.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

// Verifica los medidores con tonos de valor conocido.
static int testMeters()
{
    const double sr = 48000.0;
    auto run = [&] (double freq, double amp, double phase, const char* name, double expectedDb)
    {
        TruePeakMeter m; m.prepare (sr);
        float peak = 0, samplePeak = 0;
        for (int n = 0; n < 48000; ++n)
        {
            const float x = (float) (amp * std::sin (2.0 * M_PI * freq * n / sr + phase));
            samplePeak = std::max (samplePeak, std::abs (x));
            const float v = m.process (x, 0);
            if (n > 100) peak = std::max (peak, v);
        }
        std::printf ("%-28s sample %6.2f dB  true peak %6.2f dB  (esperado %6.2f)\n", name,
                     20 * std::log10 (samplePeak), 20 * std::log10 (peak), expectedDb);
    };
    run (12000.0, 1.0, M_PI / 4, "fs/4 fase 45 (overs +3dB)", 0.0);
    run (997.0, 0.5, 0.0, "997 Hz a -6 dB", -6.02);
    run (19000.0, 1.0, 0.3, "19 kHz a 0 dB", 0.0);

    LoudnessMeter lm; lm.prepare (sr);
    for (int n = 0; n < 48000 * 10; ++n)
    {
        const float x = (float) (std::pow (10.0, -23.0 / 20.0) * std::sin (2.0 * M_PI * 1000.0 * n / sr));
        lm.process (x, x, 2);
    }
    std::printf ("1 kHz estereo -23 dBFS: integrado %.2f LUFS (esperado -23.0 segun EBU Tech 3341)\n", lm.integrated);
    return 0;
}

int main (int argc, char** argv)
{
    if (argc > 1 && juce::String (argv[1]) == "meters")
        return testMeters();

    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outFile (argc > 1 ? argv[1] : "render.png");
    const int targetIndex = argc > 2 ? juce::String (argv[2]).getIntValue() : 0;

    WareMasterProcessor proc;
    if (auto* p = proc.apvts.getParameter ("target"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) targetIndex));

    const double sr = 48000.0;
    const int block = 512;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    juce::Random rng (7);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    long long n = 0;

    auto render = [&] (double seconds, int dispatchEvery)
    {
        const int blocks = (int) (seconds * sr / block);
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                const double t = (double) n / sr;
                const double beat = std::fmod (t, 0.5);
                const float kick = (float) (std::sin (juce::MathConstants<double>::twoPi * 50.0 * t) * std::exp (-beat * 10.0));
                const float hat  = (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-std::fmod (t, 0.125) * 50.0) * 0.3f;
                const float chord = 0.15f * (float) (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                                   + std::sin (juce::MathConstants<double>::twoPi * 277.2 * t)
                                                   + std::sin (juce::MathConstants<double>::twoPi * 329.6 * t));
                const float section = std::fmod (t, 16.0) < 8.0 ? 0.6f : 1.0f;   // estrofa / coro
                buf.setSample (0, i, 0.25f * section * (kick + hat + chord));
                buf.setSample (1, i, 0.25f * section * (kick + hat * 0.6f + chord * 0.9f));
            }
            proc.processBlock (buf, midi);
            if (b % dispatchEvery == 0)
                juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
    };

    render (4.0, 4);
    std::cout << "antes:  integrado " << proc.integrated.load() << " LUFS\n";

    proc.startAutoMaster();
    render (30.0, 4);
    std::cout << "AUTO MASTER activo: " << proc.autoMasterActive.load() << ", ganancia " << proc.autoGainDb.load() << " dB\n";

    render (32.0, 4);   // medir el resultado final (el reset ocurre al terminar el AUTO MASTER)
    for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (16);

    const float integrated = proc.integrated.load();
    const float target = proc.getTargetLufs();
    const float tp = proc.truePeakMax.load();
    std::cout << "latencia: " << proc.getLatencySamples() << " muestras\n";
    std::cout << "objetivo: " << target << " LUFS / " << proc.getTargetTruePeak() << " dBTP\n";
    std::cout << "despues: integrado " << integrated << " LUFS, true peak " << tp << " dBTP, LRA " << proc.lra.load() << "\n";
    const bool ok = std::abs (integrated - target) <= 1.0f && tp <= proc.getTargetTruePeak() + 0.05f;
    std::cout << (ok ? "RESULTADO OK" : "RESULTADO FUERA DE OBJETIVO") << "\n";

    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    juce::FileOutputStream stream (outFile);
    stream.setPosition (0);
    stream.truncate();
    juce::PNGImageFormat().writeImageToStream (image, stream);

    editor = nullptr;
    return ok ? 0 : 1;
}
