// /arp : voix mono d'arpège, façon acid. Deux oscillateurs légèrement
// désaccordés (largeur stéréo), filtre passe-bas résonant qui claque sur
// chaque note, saturation, glissé. Sans JUCE.
#pragma once

namespace cmdr::dsp
{
class Arp
{
public:
    enum class Wave { saw, square, pulse };

    struct Settings
    {
        Wave wave = Wave::saw;
        float cutoffHz = 900.0f;
        float reso = 0.6f;          // 0..1
        float envAmount = 0.5f;     // 0..1 (jusqu'à +5 octaves)
        float decayMs = 150.0f;
        float drive = 0.3f;         // 0..1
        float glideMs = 0.0f;
        float width = 0.4f;         // 0..1 : désaccord et écart stéréo
        float cutoffOctaves = 0.0f; // décalage du filtre (sweep), en octaves
        float levelDb = -10.0f;
    };

    struct Note
    {
        int offset = 0;
        float midiNote = 60.0f;
        float velocity = 0.8f;      // accent = 1
        int gateSamples = 1000;
    };

    void prepare (double sampleRate);
    void reset();

    // Ajoute l'arpège (stéréo) dans left/right.
    void render (float* left, float* right, int numSamples, const Settings& settings, const Note* notes, int numNotes);

private:
    double sampleRate = 48000.0;
    double phase1 = 0.0, phase2 = 0.25;
    float freq = 220.0f, targetFreq = 220.0f;
    float velocity = 0.8f;
    int gateLeft = 0;
    float amp = 0.0f, filterEnv = 0.0f;
    float l1 = 0.0f, l2 = 0.0f, r1 = 0.0f, r2 = 0.0f;
};
} // namespace cmdr::dsp
