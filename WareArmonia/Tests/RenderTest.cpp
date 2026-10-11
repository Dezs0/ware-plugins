// Prueba sin DAW: notas de armonía, detección de tono, transposición real, latencia 0 y captura de la interfaz.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>
#if JUCE_LINUX
 #include <dlfcn.h>
#endif

// En Linux sin gestor de ventanas (servidor de pruebas) X11 se queja de propiedades de ventana: se ignoran.
static void ignoreX11Errors()
{
   #if JUCE_LINUX
    using Handler = int (*) (void*, void*);
    if (auto* lib = dlopen ("libX11.so.6", RTLD_LAZY))
        if (auto* set = (Handler (*) (Handler)) dlsym (lib, "XSetErrorHandler"))
            set ([] (void*, void*) { return 0; });
   #endif
}

static void setParam (WareArmoniaProcessor& proc, const char* id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

// Voz sintética: fundamental + armónicos que caen (como una vocal).
static float voiceSample (double freq, long long n, double sr)
{
    const double t = (double) n / sr;
    float v = 0.0f;
    for (int h = 1; h <= 6; ++h)
        v += (float) (std::sin (juce::MathConstants<double>::twoPi * freq * h * t) / (h * h * 0.6 + 0.4));
    return 0.25f * v;
}

// Energía de la señal en una frecuencia (Goertzel).
static double toneLevel (const std::vector<float>& x, double freq, double sr)
{
    const double w = juce::MathConstants<double>::twoPi * freq / sr;
    double re = 0.0, im = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double hann = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * (double) i / (double) x.size());
        re += x[i] * hann * std::cos (w * (double) i);
        im += x[i] * hann * std::sin (w * (double) i);
    }
    return std::sqrt (re * re + im * im) / (double) x.size();
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outFile (argc > 1 ? argv[1] : "render.png");

    const double sr = 48000.0;
    const int block = 512;
    juce::MidiBuffer midi;
    bool ok = true;

    // 1) Teoría: notas de la armonía según tonalidad y escala.
    {
        struct Case { int sung, key, scale, interval, expected; const char* what; };
        const Case cases[] = {
            { 69, 9, 1, 1, 72, "La4 en La menor, 3a arriba = Do5" },
            { 64, 0, 0, 1, 67, "Mi4 en Do mayor, 3a arriba = Sol4" },
            { 60, 0, 0, 3, 67, "Do4 en Do mayor, 5a arriba = Sol4" },
            { 71, 0, 0, 1, 74, "Si4 en Do mayor, 3a arriba = Re5" },
            { 60, 0, 0, 6, 57, "Do4 en Do mayor, 3a abajo = La3" },
            { 62, 0, 0, 10, 50, "Re4, octava abajo = Re3" },
            { 60, 0, 2, 1, 64, "Libre: 3a arriba = +4 semitonos" },
            { 60, 0, 0, 0, -1, "Voz apagada" },
        };
        for (const auto& c : cases)
        {
            const int got = WareArmoniaProcessor::harmonyNote (c.sung, c.key, c.scale, c.interval);
            std::printf ("%-40s -> %s (%d)%s\n", c.what, WareArmoniaProcessor::noteName (got).toRawUTF8(), got,
                         got == c.expected ? "" : "  << ERROR");
            ok = ok && got == c.expected;
        }
    }

    // 2) Latencia 0: la voz original sale intacta en la muestra 0.
    {
        WareArmoniaProcessor proc;
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);
        juce::AudioBuffer<float> buf (2, block);
        buf.clear();
        buf.setSample (0, 0, 1.0f);
        buf.setSample (1, 0, 1.0f);
        proc.processBlock (buf, midi);
        std::printf ("latencia reportada %d, voz en la muestra 0: %.3f\n", proc.getLatencySamples(), buf.getSample (0, 0));
        ok = ok && proc.getLatencySamples() == 0 && std::abs (buf.getSample (0, 0) - 1.0f) < 1.0e-4f;
    }

    // 3) Canta La3 (220 Hz) en La menor: la voz 1 (3a arriba) debe sonar en Do4 (261.6 Hz).
    for (int voiceInterval : { 1, 3, 10 })
    {
        WareArmoniaProcessor proc;
        setParam (proc, "key", 9.0f);
        setParam (proc, "scale", 1.0f);
        setParam (proc, "voice1", (float) voiceInterval);
        setParam (proc, "voice2", 0.0f);
        setParam (proc, "level1", 100.0f);
        setParam (proc, "humanize", 0.0f);
        setParam (proc, "solo", 1.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);

        juce::AudioBuffer<float> buf (2, block);
        std::vector<float> tail;
        long long n = 0;
        const int blocks = (int) (1.5 * sr / block);
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
                buf.setSample (0, i, voiceSample (220.0, n, sr)), buf.setSample (1, i, buf.getSample (0, i));
            proc.processBlock (buf, midi);
            if (b >= blocks / 2)
                for (int i = 0; i < block; ++i)
                    tail.push_back (buf.getSample (0, i));
        }

        const int expectedNote = WareArmoniaProcessor::harmonyNote (57, 9, 1, voiceInterval);
        const double expectedHz = 440.0 * std::pow (2.0, (expectedNote - 69) / 12.0);
        auto bandLevel = [&] (double centre)
        {
            double sum = 0.0;
            for (double f = centre * 0.98; f <= centre * 1.02; f += 0.5)
                sum += juce::square (toneLevel (tail, f, sr));
            return std::sqrt (sum);
        };
        const double atTarget = bandLevel (expectedHz), atInput = bandLevel (220.0);
        double bestHz = 0.0, bestLevel = 0.0;
        for (double f = 80.0; f < 600.0; f += 0.5)
            if (const double l = toneLevel (tail, f, sr); l > bestLevel) { bestLevel = l; bestHz = f; }

        double rms = 0; for (float v : tail) rms += v * v; rms = std::sqrt (rms / tail.size());
        std::printf ("rms salida %.4f\n", rms);
        std::printf ("canta %s (detectado %.2f) -> voz 1 %s: esperado %.1f Hz, pico real %.1f Hz, nivel %.4f (en 220 Hz %.4f)\n",
                     WareArmoniaProcessor::noteName (proc.sungNote.load()).toRawUTF8(), proc.sungPitch.load(),
                     WareArmoniaProcessor::noteName (proc.voiceNote[0].load()).toRawUTF8(), expectedHz, bestHz, atTarget, atInput);
        ok = ok && proc.sungNote.load() == 57 && proc.voiceNote[0].load() == expectedNote
                && std::abs (bestHz - expectedHz) < 3.0 && atTarget > 2.0 * atInput;   // (octava abajo: 220 Hz es su 2º armónico)
    }

    // 4) Estabilidad: ruido fuerte y todo al máximo.
    {
        WareArmoniaProcessor proc;
        setParam (proc, "level1", 100.0f);
        setParam (proc, "level2", 100.0f);
        setParam (proc, "humanize", 100.0f);
        setParam (proc, "width", 100.0f);
        proc.setPlayConfigDetails (2, 2, sr, block);
        proc.prepareToPlay (sr, block);
        juce::Random rng (5);
        juce::AudioBuffer<float> buf (2, block);
        float peak = 0.0f;
        bool finite = true;
        for (int b = 0; b < (int) (10.0 * sr / block); ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    buf.setSample (ch, i, rng.nextFloat() * 2.0f - 1.0f);
            proc.processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    finite = finite && std::isfinite (buf.getSample (ch, i));
                    peak = std::max (peak, std::abs (buf.getSample (ch, i)));
                }
        }
        std::printf ("estabilidad con ruido: pico %.2f, finito %d\n", peak, (int) finite);
        ok = ok && finite && peak < 4.0f;
    }

    // 5) Captura de la interfaz cantando Mi4 en La menor con el estilo Coro pop.
    WareArmoniaProcessor proc;
    setParam (proc, "key", 9.0f);
    setParam (proc, "scale", 1.0f);
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    ignoreX11Errors();
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (0);
    editor->setVisible (true);

    juce::AudioBuffer<float> buf (2, block);
    long long n = 0;
    for (int b = 0; b < (int) (1.0 * sr / block); ++b)
    {
        for (int i = 0; i < block; ++i, ++n)
        {
            const float v = voiceSample (331.0, n, sr);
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
