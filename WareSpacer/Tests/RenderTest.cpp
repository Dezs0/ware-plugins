// Prueba sin DAW: transparente sin voz, baja solo las frecuencias de la voz, semáforo de la sidechain y captura de la interfaz.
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

static void setParam (WareSpacerProcessor& proc, const char* id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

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

static const double sr = 48000.0;
static const int block = 480;

// Beat: cuatro tonos (graves, medios de la voz, presencia y brillo).
static float beatSample (long long n)
{
    const double t = (double) n / sr;
    float v = 0.0f;
    for (double f : { 200.0, 1000.0, 3000.0, 8000.0 })
        v += 0.1f * (float) std::sin (juce::MathConstants<double>::twoPi * f * t + f);
    return v;
}

// Corre el plugin: beat en la entrada principal y "voz" (tono de 1 kHz) en la sidechain.
static std::vector<float> run (WareSpacerProcessor& proc, double seconds, float voiceAmp, std::vector<float>* input = nullptr, bool sideOnly = false)
{
    juce::MidiBuffer midi;
    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);

    const int numIn = proc.getTotalNumInputChannels();
    juce::AudioBuffer<float> buf (juce::jmax (numIn, 2), block);
    std::vector<float> out;
    juce::Random rng (11);
    long long n = 0;
    for (int b = 0; b < (int) (seconds * sr / block); ++b)
    {
        for (int i = 0; i < block; ++i, ++n)
        {
            const float beat = input != nullptr ? rng.nextFloat() * 0.5f - 0.25f : beatSample (n);
            if (input != nullptr) input->push_back (beat);
            const float voice = voiceAmp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (double) n / sr);
            buf.setSample (0, i, beat);
            buf.setSample (1, i, sideOnly ? -beat : beat);
            for (int ch = 2; ch < numIn; ++ch)
                buf.setSample (ch, i, voice);
        }
        proc.processBlock (buf, midi);
        for (int i = 0; i < block; ++i)
            out.push_back (buf.getSample (0, i));
    }
    return out;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outFile (argc > 1 ? argv[1] : "render.png");
    const juce::File guideFile (outFile.getSiblingFile (outFile.getFileNameWithoutExtension() + "-guia.png"));
    bool ok = true;

    // 1) Sin voz en la sidechain: sale exactamente lo mismo, atrasado la latencia reportada.
    {
        WareSpacerProcessor proc;
        std::vector<float> in;
        auto out = run (proc, 2.0, 0.0f, &in);
        const int lat = proc.getLatencySamples();
        float maxErr = 0.0f;
        for (size_t i = (size_t) lat + 4096; i < out.size(); ++i)
            maxErr = juce::jmax (maxErr, std::abs (out[i] - in[i - (size_t) lat]));
        std::printf ("sin voz: latencia %d muestras (%.1f ms), diferencia maxima %.6f, semaforo %d (1 = conectada sin senal)\n",
                     lat, proc.getLatencyMs(), maxErr, proc.sidechainState.load());
        ok = ok && maxErr < 1.0e-4f && proc.sidechainState.load() == (int) SidechainState::silent;
    }

    // 2) Con voz (1 kHz): baja el beat en 1 kHz y deja casi igual 200 Hz, 3 kHz y 8 kHz.
    for (float amount : { 60.0f, 100.0f })
    {
        WareSpacerProcessor ref, proc;
        setParam (proc, "amount", amount);
        const auto dry = run (ref, 2.0, 0.0f);
        const auto wet = run (proc, 2.0, 0.25f);
        const std::vector<float> dryTail (dry.end() - 48000, dry.end()), wetTail (wet.end() - 48000, wet.end());

        std::printf ("con voz, CANTIDAD %.0f%%: semaforo %d, baja mas %.1f dB |", amount, proc.sidechainState.load(), proc.maxReduction.load());
        for (double f : { 200.0, 1000.0, 3000.0, 8000.0 })
        {
            const double db = 20.0 * std::log10 (toneLevel (wetTail, f, sr) / toneLevel (dryTail, f, sr));
            std::printf (" %.0f Hz: %+.1f dB |", f, db);
            if (f == 1000.0) ok = ok && db < -(amount / 100.0 * 12.0) * 0.6;
            else             ok = ok && db > -1.5;
        }
        std::printf ("\n");
        ok = ok && proc.sidechainState.load() == (int) SidechainState::receiving;
    }

    // 2b) MID/SIDE en "SIDE 100": un fondo solo al centro queda igual, uno solo a los costados baja.
    for (bool sideOnly : { false, true })
    {
        WareSpacerProcessor ref, proc;
        setParam (proc, "amount", 100.0f);
        setParam (proc, "pan", -100.0f);
        const auto dry = run (ref, 2.0, 0.0f, nullptr, sideOnly);
        const auto wet = run (proc, 2.0, 0.25f, nullptr, sideOnly);
        const std::vector<float> dryTail (dry.end() - 48000, dry.end()), wetTail (wet.end() - 48000, wet.end());
        const double db = 20.0 * std::log10 (toneLevel (wetTail, 1000.0, sr) / toneLevel (dryTail, 1000.0, sr));
        std::printf ("MID/SIDE = SIDE 100, fondo %s: 1000 Hz %+.1f dB\n", sideOnly ? "a los costados" : "al centro", db);
        ok = ok && (sideOnly ? db < -7.0 : db > -0.5);
    }

    // 3) Sin entrada sidechain (el DAW no la da): semáforo en rojo y no toca nada.
    {
        WareSpacerProcessor proc;
        if (auto* bus = proc.getBus (true, 1))
            bus->enable (false);
        auto out = run (proc, 1.0, 0.25f);
        std::printf ("sin sidechain: canales de entrada %d, semaforo %d (0 = sin conectar)\n",
                     proc.getTotalNumInputChannels(), proc.sidechainState.load());
        ok = ok && proc.sidechainState.load() == (int) SidechainState::notConnected;
    }

    // 4) ESCUCHAR SIDECHAIN: sale la voz.
    {
        WareSpacerProcessor proc;
        setParam (proc, "listen", 1.0f);
        auto out = run (proc, 1.0, 0.25f);
        const std::vector<float> tail (out.end() - 24000, out.end());
        const double l = toneLevel (tail, 1000.0, sr) * 4.0;
        std::printf ("escuchar sidechain: nivel de la voz a la salida %.3f (esperado 0.25)\n", l);
        ok = ok && std::abs (l - 0.25) < 0.02;
    }

    // 5) Capturas de la interfaz: funcionando, y con la guía abierta.
    WareSpacerProcessor proc;
    setParam (proc, "amount", 80.0f);
    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);

    ignoreX11Errors();
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (0);
    editor->setVisible (true);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buf (4, block);
    long long n = 0;
    juce::Random rng (2);
    for (int b = 0; b < (int) (1.5 * sr / block); ++b)
    {
        for (int i = 0; i < block; ++i, ++n)
        {
            const double t = (double) n / sr;
            const float beat = 0.6f * beatSample (n) + (rng.nextFloat() - 0.5f) * 0.08f;
            float voice = 0.0f;
            for (int h = 1; h <= 12; ++h)
                voice += (float) (0.3 / h * std::sin (juce::MathConstants<double>::twoPi * 180.0 * h * t));
            buf.setSample (0, i, beat);
            buf.setSample (1, i, beat);
            buf.setSample (2, i, voice);
            buf.setSample (3, i, voice);
        }
        proc.processBlock (buf, midi);
        if (b % 4 == 0)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    }
    for (int i = 0; i < 20; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (16);

    auto snapshot = [&] (const juce::File& file)
    {
        auto* view = editor->getChildComponent (0);
        auto image = view->createComponentSnapshot (view->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream stream (file);
        stream.setPosition (0);
        stream.truncate();
        juce::PNGImageFormat().writeImageToStream (image, stream);
    };
    snapshot (outFile);

    static_cast<WareSpacerEditor*> (editor.get())->getView().showGuide (true);
    for (int i = 0; i < 5; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (16);
    snapshot (guideFile);

    editor = nullptr;
    std::cout << (ok ? "RESULTADO OK" : "RESULTADO CON ERRORES") << "\n";
    return ok ? 0 : 1;
}
