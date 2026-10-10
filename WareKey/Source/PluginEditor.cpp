#include "PluginEditor.h"

namespace
{
    using namespace wl::colours;

    juce::String formatDb (double v) { return std::abs (v) < 0.05 ? juce::String ("0.0 dB") : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; }
}

KeyView::KeyView (WareKeyProcessor& p)
    : detector (p),
      sourceControl (*p.apvts.getParameter ("source"), { "Archivo", "En vivo (FL)" }, amber),
      sourceWatcher (*p.apvts.getParameter ("source"), [this] (float v) { updateSourceState (v > 0.5f); }),
      preview (p.apvts, "preview", "VOLUMEN", amber, formatDb)
{
    setLookAndFeel (&lookAndFeel);
    setOpaque (true);

    addAndMakeVisible (sourceControl);

    perfButton.setToggleState (detector.performanceMode.load(), juce::dontSendNotification);
    perfButton.onClick = [this] { detector.performanceMode = perfButton.getToggleState(); };
    addAndMakeVisible (perfButton);

    uploadButton.onClick = [this] { chooseFile(); };
    resetButton.onClick = [this] { detector.resetLive(); };

    for (auto* c : std::initializer_list<juce::Component*> { &sourcePanel, &uploadButton, &resetButton, &playButton, &preview,
                                                             &bpmCard, &keyCard, &chroma, &status })
        addAndMakeVisible (c);

    // Qué hace cada cosa (barra de ayuda + tooltips).
    help.add (sourceControl, "FUENTE",
              "ARCHIVO: analiza un tema que subes. EN VIVO: analiza lo que esta sonando en FL (pon el plugin en el master y dale play).", amber);
    help.add (perfButton, "PERFORMANCE",
              "Para PCs lentas: la interfaz se refresca a 30 fps. No cambia el sonido ni la deteccion.", green);
    help.add (uploadButton, "SUBIR ARCHIVO",
              "Elige un tema (WAV, MP3, AIFF, FLAC, OGG, M4A). Tambien puedes arrastrarlo desde la carpeta o desde el navegador de FL.", amber);
    help.add (playButton, "PLAY",
              "Escucha el tema cargado desde FL (sale por la pista donde esta el plugin). Clic en la forma de onda para saltar.", amber);
    help.add (preview, "VOLUMEN",
              "Volumen del tema cargado cuando le das PLAY. No afecta al resto de FL.", amber);
    help.add (resetButton, "REINICIAR",
              "Borra lo escuchado y empieza de cero. Usalo al cambiar de tema en FL.", green);
    help.add (sourcePanel, "TEMA",
              "Archivo: forma de onda (clic para saltar). En vivo: la senal que llega desde FL; se analizan los ultimos 40 s.", amber);
    help.add (bpmCard, "BPM",
              "Tempo detectado. Si tu tema se siente a la mitad o al doble, usa los valores MITAD / DOBLE. SEGURIDAD = que tan claro esta.", amber);
    help.add (keyCard, "TONALIDAD",
              "Tonalidad como en Auto-Tune / MetaTune: pon el mismo KEY y SCALE en tu autotune. CAMELOT sirve para mezclar temas compatibles.", green);
    help.add (chroma, "NOTAS",
              "Cuanto suena cada nota en el tema, empezando por la tonica. Las verdes son las notas de la escala: usalas para tus melodias.", green);
    addAndMakeVisible (help);

    sourceWatcher.sendInitialUpdate();
    setSize (baseWidth, baseHeight);
}

KeyView::~KeyView()
{
    setLookAndFeel (nullptr);
}

void KeyView::updateSourceState (bool live)
{
    playButton.setVisible (! live);
    preview.setVisible (! live);
    resetButton.setVisible (live);
    sourcePanel.repaint();
}

void KeyView::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Elegir un tema",
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   WareKeyProcessor::supportedWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f.existsAsFile())
                                  detector.loadFile (f);
                          });
}

bool KeyView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (WareKeyProcessor::isSupportedFile (juce::File (f)))
            return true;
    return false;
}

void KeyView::filesDropped (const juce::StringArray& files, int, int)
{
    sourcePanel.setDragHighlight (false);
    for (const auto& f : files)
        if (WareKeyProcessor::isSupportedFile (juce::File (f)))
        {
            detector.loadFile (juce::File (f));
            return;
        }
}

void KeyView::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (bg1, 0.0f, 0.0f, bg0, 0.0f, b.getBottom(), false));
    g.fillAll();
    g.setGradientFill (juce::ColourGradient (amber.withAlpha (0.07f), 90.0f, 28.0f, amber.withAlpha (0.0f), 330.0f, 28.0f, true));
    g.fillRect (0, 0, 420, 70);

    // Logo
    const auto wareFont = wl::font (25.0f, true);
    const float wareWidth = juce::GlyphArrangement::getStringWidth (wareFont, "WARE");
    g.setGradientFill (juce::ColourGradient (amber, 18.0f, 0.0f, green, 18.0f + wareWidth, 0.0f, false));
    g.setFont (wareFont);
    g.drawText ("WARE", juce::Rectangle<float> (18.0f, 8.0f, wareWidth + 4.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (text);
    g.setFont (wl::font (25.0f));
    g.drawText ("BPM & KEY", juce::Rectangle<float> (24.0f + wareWidth, 8.0f, 220.0f, 30.0f), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (wl::font (9.5f, true));
    g.drawText ("DETECTOR DE TEMPO Y TONALIDAD  |  LATENCIA " + juce::String (detector.getLatencyMs(), 1) + " ms",
                juce::Rectangle<float> (19.0f, 36.0f, 340.0f, 14.0f), juce::Justification::centredLeft);

    g.setFont (wl::font (10.0f, true));
    g.drawText ("FUENTE", juce::Rectangle<float> (390.0f, 14.0f, 60.0f, 30.0f), juce::Justification::centredLeft);
}

void KeyView::resized()
{
    sourceControl.setBounds (444, 15, 260, 30);
    perfButton.setBounds (824, 17, 120, 26);

    sourcePanel.setBounds (16, 64, 928, 160);
    preview.setBounds (686, 72, 110, 146);
    uploadButton.setBounds (808, 78, 124, 52);
    playButton.setBounds (808, 144, 124, 30);
    resetButton.setBounds (808, 144, 124, 52);

    bpmCard.setBounds (16, 236, 300, 234);
    keyCard.setBounds (328, 236, 320, 234);
    chroma.setBounds (660, 236, 284, 234);

    status.setBounds (16, 482, 928, 44);
    help.setBounds (16, 538, 928, 46);
}

//==============================================================================
WareKeyEditor::WareKeyEditor (WareKeyProcessor& p)
    : AudioProcessorEditor (&p), view (p)
{
    setOpaque (true);
    addAndMakeVisible (view);

    setResizable (true, true);
    setResizeLimits (KeyView::baseWidth * 3 / 4, KeyView::baseHeight * 3 / 4,
                     KeyView::baseWidth * 2, KeyView::baseHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) KeyView::baseWidth / KeyView::baseHeight);
    setSize (KeyView::baseWidth, KeyView::baseHeight);
}

void WareKeyEditor::paint (juce::Graphics& g)
{
    g.fillAll (wl::colours::bg0);
}

void WareKeyEditor::resized()
{
    view.setBounds (0, 0, KeyView::baseWidth, KeyView::baseHeight);
    view.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) KeyView::baseWidth));
}
