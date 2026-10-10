// Prueba sin DAW: temas sintéticos con BPM y tonalidad conocidos, por archivo y en vivo, y capturas de la interfaz.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <cstdio>

namespace
{
    struct Song
    {
        const char* name;
        double bpm;
        int key;                               // índice de tonalidad esperado (0..11 mayor, 12..23 menor)
        std::vector<std::vector<int>> chords;  // un acorde por compás (notas MIDI)
        std::vector<int> bass;                 // nota del bajo por compás
        bool fourOnFloor;
        double detuneCents;
    };

    double midiHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

    juce::AudioBuffer<float> render (const Song& s, double sr, double seconds)
    {
        const int n = (int) (sr * seconds);
        juce::AudioBuffer<float> out (2, n);
        juce::Random rng (11);
        const double beat = 60.0 / s.bpm, tune = std::pow (2.0, s.detuneCents / 1200.0);
        const double twoPi = juce::MathConstants<double>::twoPi;

        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const int bar = (int) (t / (4.0 * beat));
            const double inBeat = std::fmod (t, beat), inEighth = std::fmod (t, beat * 0.5);
            const int beatIndex = (int) (t / beat) % 4;
            const auto& chord = s.chords[(size_t) bar % s.chords.size()];
            const int bassNote = s.bass[(size_t) bar % s.bass.size()];

            double kick = 0.0;
            if (s.fourOnFloor || beatIndex == 0 || beatIndex == 2 || (beatIndex == 3 && inBeat > beat * 0.5))
            {
                const double kt = s.fourOnFloor || beatIndex != 3 ? inBeat : inBeat - beat * 0.5;
                kick = std::sin (twoPi * (45.0 * kt + 80.0 * (1.0 - std::exp (-kt * 30.0)) / 30.0)) * std::exp (-kt * 9.0);
            }
            const double snare = (beatIndex == 2 || (s.fourOnFloor && beatIndex == 1)) ? (rng.nextDouble() * 2.0 - 1.0) * std::exp (-inBeat * 25.0) * 0.5 : 0.0;
            const double hat = (rng.nextDouble() * 2.0 - 1.0) * std::exp (-inEighth * 70.0) * 0.18;

            double pad = 0.0;
            for (int note : chord)
                for (int h = 1; h <= 4; ++h)
                    pad += std::sin (twoPi * midiHz (note) * tune * h * t) / (h * h);
            pad *= 0.12 * (0.6 + 0.4 * std::exp (-inBeat * 3.0));

            const double bass = 0.35 * (std::sin (twoPi * midiHz (bassNote) * tune * t) + 0.3 * std::sin (twoPi * 2.0 * midiHz (bassNote) * tune * t));

            const float v = (float) (0.3 * (kick + snare + hat + pad + bass));
            out.setSample (0, i, v);
            out.setSample (1, i, v);
        }
        return out;
    }

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& audio, double sr)
    {
        f.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream> (f);
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sr, 2, 24, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release();
        return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }

    void pump (int ms)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
    }

    bool waitFor (std::function<bool()> condition, int timeoutMs)
    {
        for (int t = 0; t < timeoutMs; t += 20)
        {
            if (condition())
                return true;
            pump (20);
        }
        return condition();
    }

    void snapshot (juce::AudioProcessorEditor& editor, const juce::File& file)
    {
        for (int i = 0; i < 40; ++i) pump (16);
        auto* view = editor.getChildComponent (0);
        auto image = view->createComponentSnapshot (view->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream stream (file);
        stream.setPosition (0);
        stream.truncate();
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }

    bool check (const char* label, const DetectionResult& r, double bpm, int key)
    {
        const bool bpmOk = r.tempo.valid && std::abs (r.tempo.bpm - bpm) < 0.6;
        const bool keyOk = r.key.valid && r.key.key == key;
        std::printf ("  %-30s BPM %6.2f (esperado %5.1f) %s | tonalidad %-12s (esperado %-12s) %s | seg. bpm %.0f%% key %.0f%%\n", label,
                     r.tempo.precise, bpm, bpmOk ? "OK " : "MAL",
                     analysis::keyName (juce::jmax (0, r.key.key)).toRawUTF8(), analysis::keyName (key).toRawUTF8(), keyOk ? "OK " : "MAL",
                     r.tempo.confidence * 100.0f, r.key.confidence * 100.0f);
        if (! keyOk && r.key.valid)
        {
            std::printf ("    notas:");
            for (int i = 0; i < 12; ++i) std::printf (" %s %.2f", analysis::noteName (i).toRawUTF8(), r.key.chroma[(size_t) i]);
            std::printf ("  | 2da opcion %s\n", analysis::keyName (r.key.second).toRawUTF8());
        }
        return bpmOk && keyOk;
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir (argc > 1 ? argv[1] : juce::File::getCurrentWorkingDirectory().getFullPathName());

    const double sr = 44100.0;
    const std::vector<Song> songs {
        // A menor: Am - F - Dm - E (trap, 140, mitad de tiempo)
        { "trap_140_Am", 140.0, 12 + 9, { { 57, 60, 64 }, { 53, 57, 60 }, { 50, 53, 57 }, { 52, 56, 59 } }, { 33, 29, 26, 28 }, false, 0.0 },
        // Mib mayor: Eb - Ab - Bb - Eb
        { "rnb_92_Eb", 92.0, 3, { { 63, 67, 70 }, { 56, 60, 63 }, { 58, 62, 65 }, { 63, 67, 70 } }, { 39, 32, 34, 39 }, false, 0.0 },
        // Fa# menor: F#m - D - A - C# (4x4, 128) desafinado +30 cents
        { "house_128_F#m_detuned", 128.0, 12 + 6, { { 54, 57, 61 }, { 50, 54, 57 }, { 57, 61, 64 }, { 49, 53, 56 } }, { 30, 26, 33, 25 }, true, 30.0 },
        { "house_128_F#m", 128.0, 12 + 6, { { 54, 57, 61 }, { 50, 54, 57 }, { 57, 61, 64 }, { 49, 53, 56 } }, { 30, 26, 33, 25 }, true, 0.0 },
        // Sol menor: Gm - Eb - Bb - D (drill, 144)
        { "drill_144_Gm", 144.0, 12 + 7, { { 55, 58, 62 }, { 51, 55, 58 }, { 58, 62, 65 }, { 50, 54, 57 } }, { 31, 27, 34, 26 }, false, 0.0 },
    };

    bool ok = true;
    WareKeyProcessor proc;
    proc.setPlayConfigDetails (2, 2, sr, 512);
    proc.prepareToPlay (sr, 512);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    // 1) Por archivo.
    std::printf ("ARCHIVO:\n");
    for (const auto& s : songs)
    {
        const auto file = outDir.getChildFile (juce::String (s.name) + ".wav");
        if (! writeWav (file, render (s, sr, 45.0), sr))
        {
            std::printf ("  no se pudo escribir %s\n", s.name);
            return 1;
        }

        const double start = juce::Time::getMillisecondCounterHiRes();
        proc.loadFile (file);
        waitFor ([&] { pump (1); return proc.fileState.load() == WareKeyProcessor::FileState::ready
                                     || proc.fileState.load() == WareKeyProcessor::FileState::error; }, 30000);
        const double ms = juce::Time::getMillisecondCounterHiRes() - start;
        ok = check (s.name, proc.getResult (WareKeyProcessor::sourceFile), s.bpm, s.key) && ok;
        std::printf ("  (cargado y analizado en %.0f ms)\n", ms);
    }

    // Escuchar el archivo: tiene que sumarse a la salida sin tocar la entrada.
    {
        proc.togglePlay();
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        float added = 0.0f;
        for (int b = 0; b < 200; ++b)
        {
            buf.clear();
            proc.processBlock (buf, midi);
            added = juce::jmax (added, buf.getMagnitude (0, 512));
        }
        std::printf ("PLAY del archivo: pico en la salida %.3f %s\n", added, added > 0.01f ? "OK" : "MAL");
        ok = ok && added > 0.01f;
        snapshot (*editor, outDir.getChildFile ("key_archivo.png"));
        proc.togglePlay();
        for (int b = 0; b < 8; ++b) { buf.clear(); proc.processBlock (buf, midi); }   // fundido del STOP
    }

    // 2) En vivo: el tema de trap pasa por el plugin como si sonara en FL.
    std::printf ("EN VIVO:\n");
    if (auto* p = proc.apvts.getParameter ("source"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) WareKeyProcessor::sourceLive));
    proc.resetLive();
    pump (300);

    const auto& liveSong = songs[0];
    const auto audio = render (liveSong, sr, 30.0);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    bool passThrough = true;
    for (int pos = 0; pos + 512 <= audio.getNumSamples(); pos += 512)
    {
        for (int ch = 0; ch < 2; ++ch)
            buf.copyFrom (ch, 0, audio, ch, pos, 512);
        proc.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                passThrough = passThrough && juce::exactlyEqual (buf.getSample (ch, i), audio.getSample (ch, pos + i));
        if ((pos / 512) % 8 == 0)
            pump (12);   // ~tiempo real acelerado: deja trabajar al hilo de análisis
    }
    waitFor ([&] { return proc.getResult (WareKeyProcessor::sourceLive).tempo.valid; }, 10000);
    pump (2500);

    std::printf ("  latencia %d muestras, audio intacto: %s\n", proc.getLatencySamples(), passThrough ? "OK" : "MAL");
    ok = check ("en vivo (trap 140 Am)", proc.getResult (WareKeyProcessor::sourceLive), liveSong.bpm, liveSong.key) && ok;
    ok = ok && passThrough && proc.getLatencySamples() == 0;
    snapshot (*editor, outDir.getChildFile ("key_vivo.png"));

    editor = nullptr;
    std::cout << (ok ? "RESULTADO OK" : "RESULTADO CON ERRORES") << "\n";
    return ok ? 0 : 1;
}
