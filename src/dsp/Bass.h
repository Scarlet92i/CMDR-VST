// /bass : basse roulante mono (scie, carré ou sinus), filtre passe-bas
// qui claque sur chaque note, saturation, glissé et « duck » sous le kick.
// Sans JUCE.
#pragma once

namespace cmdr::dsp
{
class Bass
{
public:
    enum class Wave { saw, square, sub };

    struct Settings
    {
        Wave wave = Wave::saw;
        float cutoffHz = 300.0f;
        float reso = 0.45f;       // 0..1
        float envAmount = 0.5f;   // 0..1 (jusqu'à +5 octaves)
        float decayMs = 120.0f;   // descente du filtre
        float drive = 0.4f;       // 0..1
        float glideMs = 0.0f;
        float duck = 0.5f;        // 0..1 : baisse sous le kick
        float levelDb = -8.0f;
    };

    struct Note
    {
        int offset = 0;           // position dans le bloc
        float midiNote = 41.0f;
        float velocity = 1.0f;    // accent = 1, normal = 0.8
        int gateSamples = 1000;   // durée de la note
    };

    void prepare (double sampleRate);
    void reset();

    // Ajoute la basse (mono) dans out. duckOffsets : positions des coups de kick.
    void render (float* out, int numSamples, const Settings& settings,
                 const Note* notes, int numNotes, const int* duckOffsets, int numDucks);

private:
    double sampleRate = 48000.0;
    double phase = 0.0;
    float freq = 87.3f, targetFreq = 87.3f;
    float velocity = 1.0f;
    int gateLeft = 0;
    float amp = 0.0f;
    float filterEnv = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;
    float duckEnv = 0.0f, duckGain = 1.0f;
};
} // namespace cmdr::dsp
