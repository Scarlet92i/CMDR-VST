// /kick : kick tekno synthétisé. Un corps en sinus qui plonge en hauteur,
// un clic d'attaque, puis distorsion et passe-bas. Sans JUCE.
#pragma once

#include <cstdint>

namespace cmdr::dsp
{
class Kick
{
public:
    enum class Dist { soft, hard, fold };

    struct Settings
    {
        float pitchHz = 48.0f;    // hauteur finale du corps
        float sweepSt = 36.0f;    // descente au début, en demi-tons
        float bendMs = 35.0f;     // vitesse de la descente
        float decayMs = 320.0f;   // longueur du corps
        float click = 0.4f;       // 0..1
        float tone = 0.5f;        // 0..1 : clic sourd -> aigu
        float drive = 0.65f;      // 0..1  (0 à +30 dB)
        Dist dist = Dist::hard;
        float lowHz = 9000.0f;    // passe-bas final
        float levelDb = -9.0f;
    };

    struct Hit
    {
        int offset = 0;           // position dans le bloc
        float velocity = 1.0f;
    };

    void prepare (double sampleRate);
    void reset();

    // Ajoute le kick (mono) dans out. hits triés par position.
    void render (float* out, int numSamples, const Settings& settings, const Hit* hits, int numHits);

    bool isActive() const { return voices[0].active || voices[1].active; }

private:
    struct Voice
    {
        bool active = false;
        double phase = 0.0;
        float time = 0.0f;        // en secondes
        float velocity = 1.0f;
        float fade = 1.0f;        // < 1 : voix remplacée, s'éteint en douceur
        bool fading = false;
        float clickLp = 0.0f, clickBp = 0.0f;
    };

    void start (const Hit& hit);
    float noise();

    double sampleRate = 48000.0;
    Voice voices[2];
    float lowState1 = 0.0f, lowState2 = 0.0f;
    std::uint32_t randomState = 0x2545f491u;
};
} // namespace cmdr::dsp
