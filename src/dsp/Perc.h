// /perc : quatre percussions synthétisées, froides et métalliques.
//   metal : FM inharmonique (charley sèche → cloche fausse)
//   ring  : corde / tube frappé (Karplus-Strong)
//   tom   : tom tribal avec chute de hauteur
//   clap  : bruit filtré en plusieurs claquements
// Chaque voix a son « dirt » (saturation puis repli), le bus entier passe
// dans un drive et un crush. Sortie stéréo (pan par voix). Sans JUCE.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace cmdr::dsp
{
class Perc
{
public:
    static constexpr int numVoices = 4;
    enum Voice { metal = 0, ring = 1, tom = 2, clap = 3 };

    struct VoiceSettings
    {
        float tuneHz = 1000.0f;
        float decayMs = 100.0f;
        float color = 0.5f;   // 0..1, sens propre à chaque voix
        float dirt = 0.0f;    // 0..1
        float levelDb = -12.0f;
        float pan = 0.0f;     // -1..+1
    };

    struct Settings
    {
        std::array<VoiceSettings, numVoices> voices;
        float drive = 0.0f;   // 0..1, bus
        float crush = 0.0f;   // 0..1, bus
        Settings();
    };

    struct Hit
    {
        int offset = 0;
        int voice = 0;
        float velocity = 1.0f;
    };

    void prepare (double sampleRate);
    void reset();

    // Ajoute le son dans left/right.
    void render (float* left, float* right, int numSamples, const Settings& settings, const Hit* hits, int numHits);

private:
    struct VoiceState
    {
        float amp = 0.0f;       // enveloppe d'amplitude
        float mod = 0.0f;       // enveloppe secondaire (indice FM, hauteur…)
        float velocity = 1.0f;
        double phase[4] {};
        int age = 0;            // échantillons depuis le coup
        float bp1 = 0.0f, bp2 = 0.0f, hp1 = 0.0f, hp2 = 0.0f; // états de filtres
    };

    float renderVoice (int v, const VoiceSettings& s);
    float noise();

    double sampleRate = 48000.0;
    std::array<VoiceState, numVoices> state {};
    std::vector<float> delay;   // ligne de retard de « ring »
    int delayWrite = 0;
    float ringLp = 0.0f;
    int ringExcite = 0;
    std::uint32_t seed = 0x2545F491u;
    float crushHoldL = 0.0f, crushHoldR = 0.0f;
    float crushCounter = 0.0f;
};
} // namespace cmdr::dsp
