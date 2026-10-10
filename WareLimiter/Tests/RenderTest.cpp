// Prueba sin DAW: procesa audio sintético, verifica el techo y guarda una captura de la interfaz.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outFile (argc > 1 ? argv[1] : "render.png");

    WareLimiterProcessor proc;
    proc.setCurrentProgram (2); // Loud Master
    const double sr = 48000.0;
    const int block = 256;
    proc.setPlayConfigDetails (2, 2, sr, block);
    proc.prepareToPlay (sr, block);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    editor->setTopLeftPosition (60, 60);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);

    juce::Random rng (42);
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    float maxOut = 0.0f;
    const float ceiling = juce::Decibels::decibelsToGain (proc.apvts.getRawParameterValue ("ceiling")->load());
    long long n = 0;

    auto render = [&] (int numBlocks)
    {
        for (int b = 0; b < numBlocks; ++b)
        {
            for (int i = 0; i < block; ++i, ++n)
            {
                const double t = (double) n / sr;
                const double beat = std::fmod (t, 0.5);
                const float kick = (float) (std::sin (juce::MathConstants<double>::twoPi * 55.0 * t) * std::exp (-beat * 12.0));
                const float hat  = (rng.nextFloat() * 2.0f - 1.0f) * (float) std::exp (-std::fmod (t, 0.125) * 60.0) * 0.4f;
                const float pad  = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * t);
                const float swell = 0.5f + 0.5f * (float) std::sin (t * 0.9);
                buf.setSample (0, i, 0.8f * swell * (kick + hat + pad));
                buf.setSample (1, i, 0.8f * swell * (kick + hat * 0.7f + pad));
            }
            proc.processBlock (buf, midi);
            for (int c = 0; c < 2; ++c)
                maxOut = juce::jmax (maxOut, buf.getMagnitude (c, 0, block));
        }
    };

    // Alterna audio y mensajes para que la interfaz anime como en tiempo real.
    for (int step = 0; step < 300; ++step)
    {
        render (3);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (16);
    }

    std::cout << "latency samples: " << proc.getLatencySamples() << "\n";
    std::cout << "max output: " << juce::Decibels::gainToDecibels (maxOut) << " dBFS (ceiling "
              << juce::Decibels::gainToDecibels (ceiling) << ")\n";
    std::cout << (maxOut <= ceiling + 1.0e-6f ? "CEILING OK" : "CEILING EXCEEDED") << "\n";

    auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    juce::FileOutputStream stream (outFile);
    stream.setPosition (0);
    stream.truncate();
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::cout << "saved " << outFile.getFullPathName() << "\n";

    editor = nullptr;
    return maxOut <= ceiling + 1.0e-6f ? 0 : 1;
}
