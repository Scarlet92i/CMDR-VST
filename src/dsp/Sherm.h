// /sherm : bloc filtres + saturation inspiré des filterbanks analogiques.
// Deux filtres résonants (jusqu'à l'auto-oscillation), drive, wavefolder,
// modulation en anneau, bitcrusher, réinjection, enveloppe et LFO.
// Code DSP pur (sans JUCE) : testable seul et réutilisable partout.
#pragma once

#include <cstdint>

namespace cmdr::dsp
{
class Sherm
{
public:
    enum class Mode { off, lowpass, bandpass, highpass };
    enum class Trigger { notes, input };
    enum class Shape { sine, triangle, saw, square, random };

    struct Settings
    {
        float drive = 0.25f;      // 0..1  (0 à +36 dB)
        float fold = 0.0f;        // 0..1
        float ring = 0.0f;        // 0..1
        float crush = 0.0f;       // 0..1
        float feedback = 0.0f;    // 0..1
        bool parallel = false;

        float freq1 = 800.0f, freq2 = 2000.0f;   // Hz
        float reso1 = 0.4f, reso2 = 0.2f;        // 0..1, 1 = auto-oscillation
        Mode mode1 = Mode::lowpass, mode2 = Mode::off;

        float envAmount = 0.4f;   // -1..1  (±6 octaves)
        Trigger trigger = Trigger::notes;
        float attackMs = 2.0f, decayMs = 250.0f;

        float lfoDepth = 0.0f;    // 0..1  (±4 octaves)
        float lfoRateHz = 1.0f;
        int lfoSync = 0;          // 0 = libre, sinon 1/1, 1/2, 1/4, 1/8, 1/16
        Shape lfoShape = Shape::sine;

        float mix = 1.0f;         // 0..1
        float outDb = 0.0f;
    };

    // Position de lecture de l'hôte, pour caler le LFO sur le tempo.
    struct Transport
    {
        double bpm = 0.0;
        double ppq = 0.0;
        bool hasPosition = false;
    };

    void prepare (double sampleRate);
    void reset();

    // Traite un bloc stéréo en place. triggers : positions (en échantillons)
    // des notes jouées dans ce bloc, triées, pour relancer l'enveloppe.
    void process (float* left, float* right, int numSamples, const Settings& settings,
                  const Transport& transport, const int* triggers, int numTriggers);

private:
    struct Filter
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        float run (float in, float g, float k, Mode mode);
    };

    struct Channel
    {
        Filter f1, f2;
        float feedback = 0.0f;
        float crushHold = 0.0f;
        float dcIn = 0.0f, dcOut = 0.0f;
    };

    float nextLfo (const Settings& s, const Transport& t, int sampleIndex);
    float noise();

    double sampleRate = 48000.0;
    Channel channels[2];

    float envelope = 0.0f;
    bool attacking = false;
    float smoothedLogF1 = 0.0f, smoothedLogF2 = 0.0f;
    bool smoothingStarted = false;

    double lfoPhase = 0.0, lastLfoCycle = -1.0;
    float lfoHeld = 0.0f;
    double ringPhase = 0.0;
    float crushCounter = 0.0f;
    std::uint32_t randomState = 0x12345678u;
};
} // namespace cmdr::dsp
