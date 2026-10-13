#include "PluginProcessor.h"
#include "PluginEditor.h"

WarePCOutProcessor::WarePCOutProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "WarePCOut", createLayout())
{
    volumeParam = state.getRawParameterValue ("volume");
    activeParam = state.getRawParameterValue ("active");
    lowLatencyParam = state.getRawParameterValue ("lowlatency");

#if JUCE_MAC
    deviceType.reset (juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
#elif JUCE_WINDOWS
    deviceType.reset (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
#endif

    triggerAsyncUpdate();
    startTimer (2000);
}

WarePCOutProcessor::~WarePCOutProcessor()
{
    stopTimer();
    cancelPendingUpdate();
    closeDevice();
}

juce::AudioProcessorValueTreeState::ParameterLayout WarePCOutProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "volume", 1 }, "Volumen PC",
        juce::NormalisableRange<float> (-60.0f, 12.0f, 0.1f, 2.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "active", 1 }, "Salida PC", true));

    layout.add (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "lowlatency", 1 }, "Baja latencia", false));

    return layout;
}

bool WarePCOutProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono())
        && layouts.getMainInputChannelSet() == out;
}

//==============================================================================
void WarePCOutProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    bridge.prepareHost (sampleRate, samplesPerBlock);
    gain.reset (sampleRate, 0.05);
    gain.setCurrentAndTargetValue (0.0f);
}

void WarePCOutProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    // El audio del master pasa intacto; solo se copia hacia la otra salida.
    const float db = volumeParam->load();
    const bool on = activeParam->load() > 0.5f && db > -59.9f;
    gain.setTargetValue (on ? juce::Decibels::decibelsToGain (db) : 0.0f);

    const float g0 = gain.getCurrentValue();
    gain.skip (buffer.getNumSamples());
    bridge.push (buffer, g0, gain.getCurrentValue());
}

//==============================================================================
// Manejo del dispositivo de salida (hilo de mensajes)
void WarePCOutProcessor::rescan()
{
    if (deviceType == nullptr)
        return;

    deviceType->scanForDevices();
    deviceNames = deviceType->getDeviceNames (false);
}

juce::String WarePCOutProcessor::pickDevice() const
{
    if (chosenDevice.isNotEmpty())
        return deviceNames.contains (chosenDevice) ? chosenDevice : juce::String();

    // Automático: la salida propia del computador (audífonos o parlantes internos).
    // Nunca elige la interfaz, para no duplicar el audio ahí.
    for (const char* key : { "aud\xc3\xad" "fonos", "audifonos", "headphone", "auriculares",
                             "macbook", "built-in", "integrad", "altavoces", "speakers",
                             "realtek" })
        for (auto& name : deviceNames)
            if (name.containsIgnoreCase (juce::CharPointer_UTF8 (key)))
                return name;

    return {};
}

juce::String WarePCOutProcessor::getOpenDeviceName() const
{
    return device != nullptr && device->isPlaying() ? device->getName() : juce::String();
}

void WarePCOutProcessor::setChosenDevice (const juce::String& name)
{
    chosenDevice = name;
    triggerAsyncUpdate();
}

void WarePCOutProcessor::closeDevice()
{
    if (device != nullptr)
    {
        device->stop();
        device->close();
        device.reset();
    }
}

void WarePCOutProcessor::handleAsyncUpdate()
{
    rescan();
    const auto wanted = pickDevice();
    const bool low = lowLatencyParam->load() > 0.5f;
    bridge.setLowLatency (low);

    if (device != nullptr && device->isPlaying() && device->getName() == wanted && low == openedLowLatency)
        return;

    closeDevice();

    if (wanted.isEmpty())
    {
        lastError = deviceNames.isEmpty() ? "No hay salidas disponibles"
                                          : (chosenDevice.isEmpty() ? juce::String::fromUTF8 ("No encontré la salida del computador")
                                                                    : "\"" + chosenDevice + juce::String::fromUTF8 ("\" no está conectado"));
        return;
    }

    device.reset (deviceType->createDevice (wanted, {}));
    if (device == nullptr)
    {
        lastError = "No se pudo abrir " + wanted;
        return;
    }

    // Misma frecuencia que el DAW si se puede (si no, el puente remuestrea).
    const double hostRate = getSampleRate();
    double rate = 0.0;
    for (auto r : device->getAvailableSampleRates())
        if (hostRate > 0.0 && std::abs (r - hostRate) < 1.0)
            rate = r;

    // Normal: buffer de 256 (estable). Baja latencia: 64 (o lo más chico que acepte sobre eso).
    const int minBuffer = low ? 64 : 256;
    int bufferSize = device->getDefaultBufferSize();
    for (auto b : device->getAvailableBufferSizes())
        if (b >= minBuffer) { bufferSize = b; break; }

    juce::BigInteger outs;
    outs.setRange (0, juce::jmin (2, device->getOutputChannelNames().size()), true);

    lastError = device->open ({}, outs, rate, bufferSize);
    if (lastError.isNotEmpty())
    {
        device.reset();
        return;
    }

    openedLowLatency = low;
    device->start (&bridge);
}

void WarePCOutProcessor::timerCallback()
{
    // Reconecta si se desenchufaron/enchufaron audífonos o cambió la lista de salidas.
    const auto before = deviceNames;
    rescan();

    const bool lost = device == nullptr || ! device->isPlaying()
                   || ! deviceNames.contains (device->getName());

    const bool modeChanged = (lowLatencyParam->load() > 0.5f) != openedLowLatency;

    if (lost || modeChanged || before != deviceNames)
        triggerAsyncUpdate();
}

//==============================================================================
void WarePCOutProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    copy.setProperty ("device", chosenDevice, nullptr);
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, destData);
}

void WarePCOutProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            chosenDevice = tree.getProperty ("device").toString();
            state.replaceState (tree);
            triggerAsyncUpdate();
        }
}

juce::AudioProcessorEditor* WarePCOutProcessor::createEditor()
{
    return new WarePCOutEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WarePCOutProcessor();
}
