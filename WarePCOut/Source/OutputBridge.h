#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

// Puente entre el hilo de audio del DAW y una segunda salida de audio (otro dispositivo).
// Los dos dispositivos tienen relojes distintos, así que el lado de salida lee con un
// remuestreo muy fino (Hermite) cuya velocidad se corrige según el llenado del buffer.
// Así no hay clics por deriva de reloj ni importa si las frecuencias de muestreo difieren.
class OutputBridge : public juce::AudioIODeviceCallback
{
public:
    OutputBridge()
    {
        for (auto& ch : ring)
            ch.assign ((size_t) capacity, 0.0f);
    }

    //==========================================================================
    // Lado del DAW (hilo de audio del plugin)
    void prepareHost (double sampleRate, int blockSize)
    {
        hostRate.store (sampleRate);
        hostBlock.store (juce::jmax (blockSize, 32));
    }

    // Baja latencia: menos audio de reserva. Si hay cortes, la reserva sube sola.
    void setLowLatency (bool shouldBeLow) { lowLatency.store (shouldBeLow); }

    void push (const juce::AudioBuffer<float>& buffer, float gainStart, float gainEnd)
    {
        const int n = buffer.getNumSamples();
        if (n <= 0 || buffer.getNumChannels() == 0)
            return;

        if (n > hostBlock.load (std::memory_order_relaxed))
            hostBlock.store (n, std::memory_order_relaxed);

        const auto w = writeCount.load (std::memory_order_relaxed);
        const auto r = readIndex.load (std::memory_order_acquire);

        if (w + (uint64_t) n - r > (uint64_t) capacity - 8)
            return; // la salida no está consumiendo (dispositivo cerrado o parado)

        const float* left  = buffer.getReadPointer (0);
        const float* right = buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1));
        const float step = (gainEnd - gainStart) / (float) n;

        for (int i = 0; i < n; ++i)
        {
            const float g = gainStart + step * (float) i;
            const auto idx = (size_t) ((w + (uint64_t) i) & mask);
            ring[0][idx] = left[i] * g;
            ring[1][idx] = right[i] * g;
        }

        writeCount.store (w + (uint64_t) n, std::memory_order_release);
    }

    //==========================================================================
    // Lado del dispositivo de salida
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override
    {
        deviceRate.store (device->getCurrentSampleRate());
        deviceBlock = juce::jmax (device->getCurrentBufferSizeSamples(), 16);
        extraMargin = 0.0;
        primed = false;
    }

    void audioDeviceStopped() override { primed = false; }

    void audioDeviceIOCallbackWithContext (const float* const*, int,
                                           float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputs[ch], numSamples);

        const double inRate = hostRate.load(), outRate = deviceRate.load();
        if (inRate <= 0.0 || outRate <= 0.0 || numOutputs == 0)
            return;

        const auto w = (double) writeCount.load (std::memory_order_acquire);
        const double baseRatio = inRate / outRate;
        const bool low = lowLatency.load (std::memory_order_relaxed);
        if (low != lastLowLatency)
        {
            lastLowLatency = low;
            extraMargin = 0.0;
            primed = false;
        }

        const double block = (double) hostBlock.load (std::memory_order_relaxed);
        const double target = (low ? 0.5 * block + deviceBlock * baseRatio + 64.0
                                   : block + 2.0 * deviceBlock * baseRatio + 256.0)
                            + extraMargin;
        targetFill.store (target);

        if (! primed)
        {
            if (w - target < 1.0)
                return;

            primed = true;
            readPos = w - target;
            smoothedFill = target;
        }

        double fill = w - readPos;

        // Se acumuló demasiado (el DAW mandó una ráfaga o venimos de una pausa): resincronizar.
        if (fill > target * 4.0 + 4096.0)
        {
            readPos = w - target;
            fill = target;
            smoothedFill = target;
        }

        smoothedFill += 0.02 * (fill - smoothedFill);
        const double error = (smoothedFill - target) / target;
        const double ratio = baseRatio * (1.0 + juce::jlimit (-0.005, 0.005, error * 0.002));

        float* outL = outputs[0];
        float* outR = numOutputs > 1 ? outputs[1] : nullptr;
        float peakL = 0.0f, peakR = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            const double base = std::floor (readPos);
            if (base + 2.0 >= w)
            {
                primed = false; // se quedó sin audio: esperar a rellenar y dar más margen
                extraMargin = juce::jmin (extraMargin + 64.0, 4096.0);
                underruns.fetch_add (1, std::memory_order_relaxed);
                break;
            }

            const auto idx = (uint64_t) base;
            const float t = (float) (readPos - base);
            const float l = hermite (ring[0], idx, t);
            const float r = hermite (ring[1], idx, t);

            if (outR != nullptr)
            {
                if (outL != nullptr) outL[i] = l;
                outR[i] = r;
            }
            else if (outL != nullptr)
            {
                outL[i] = 0.5f * (l + r);
            }

            peakL = juce::jmax (peakL, std::abs (l));
            peakR = juce::jmax (peakR, std::abs (r));
            readPos += ratio;
        }

        readIndex.store ((uint64_t) juce::jmax (0.0, std::floor (readPos) - 1.0), std::memory_order_release);

        storeMax (meterL, peakL);
        storeMax (meterR, peakR);
    }

    //==========================================================================
    // Información para la interfaz
    float takePeak (int channel)
    {
        return (channel == 0 ? meterL : meterR).exchange (0.0f);
    }

    double getLatencyMs() const
    {
        const double rate = hostRate.load();
        return rate > 0.0 ? 1000.0 * targetFill.load() / rate : 0.0;
    }

    double getDeviceRate() const { return deviceRate.load(); }
    int getUnderruns() const     { return underruns.load(); }

private:
    static constexpr int capacity = 1 << 17;
    static constexpr uint64_t mask = (uint64_t) capacity - 1;

    float hermite (const std::vector<float>& buf, uint64_t idx, float t) const
    {
        const float y0 = buf[(size_t) ((idx - 1) & mask)];
        const float y1 = buf[(size_t) (idx & mask)];
        const float y2 = buf[(size_t) ((idx + 1) & mask)];
        const float y3 = buf[(size_t) ((idx + 2) & mask)];

        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    static void storeMax (std::atomic<float>& a, float v)
    {
        auto current = a.load (std::memory_order_relaxed);
        while (v > current && ! a.compare_exchange_weak (current, v)) {}
    }

    std::array<std::vector<float>, 2> ring;
    std::atomic<uint64_t> writeCount { 1 }, readIndex { 0 };
    std::atomic<double> hostRate { 0.0 }, deviceRate { 0.0 }, targetFill { 0.0 };
    std::atomic<int> hostBlock { 512 }, underruns { 0 };
    std::atomic<float> meterL { 0.0f }, meterR { 0.0f };
    std::atomic<bool> lowLatency { false };

    // Solo los usa el hilo del dispositivo de salida
    double readPos = 1.0, smoothedFill = 0.0, deviceBlock = 256.0, extraMargin = 0.0;
    bool primed = false, lastLowLatency = false;
};
