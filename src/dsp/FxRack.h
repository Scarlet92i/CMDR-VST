// /fx : rack d'effets façon Serum, dix emplacements dans l'ordre choisi.
// HARM (harmoniques), DIST, FILTER (filtre DJ), EQ, HYPER (largeur),
// MOD (chorus / flanger / phaser), GRAIN (stutter, reverse, tape stop),
// SHIFT (frequency shifter / ring), DELAY (dub), REVERB (abyssale).
// Code DSP pur (sans JUCE) : testable seul et réutilisable partout.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace cmdr::dsp
{
class FxRack
{
public:
    static constexpr int numSlots = 10;
    enum Slot { harm, dist, filter, eq, hyper, mod, grain, shift, delay, reverb };

    struct Harm
    {
        bool on = false;
        float freqHz = 120.0f;     // centre de la zone où naissent les harmoniques
        float widthOct = 1.0f;     // largeur de la zone, en octaves
        int harmonic = 3;          // 2 à 8
        int spread = 0;            // 0 seule, 1 impaires, 2 paires, 3 toutes
        float amount = 0.45f;      // 0..1
        float sub = 0.0f;          // 0..1, octave en dessous
        float toneHz = 6000.0f;    // passe-bas sur ce qui est ajouté
        float mix = 1.0f;
    };

    struct Dist
    {
        bool on = false;
        int type = 0;              // tube, clip, fold, diode, rect, crush
        float drive = 0.5f;        // 0..1
        float bias = 0.0f;         // -1..1
        float toneHz = 12000.0f;
        int filter = 0;            // off, pré passe-haut, pré passe-bas, post passe-haut, post passe-bas
        float filterHz = 200.0f;
        float mix = 1.0f;
        float outDb = 0.0f;
    };

    struct Filter
    {
        bool on = false;
        float pos = 0.0f;          // -1 (passe-bas fermé) .. 0 (ouvert) .. +1 (passe-haut fermé)
        float reso = 0.3f;
        float drive = 0.0f;
        int slope = 1;             // 0 = 12 dB, 1 = 24 dB
        int lfo = 0;               // 0 off, sinon 1/4, 1/2, 1, 2, 4, 8 mesures
        float depth = 0.3f;
        int shape = 0;             // sine, tri, saw, square
        float mix = 1.0f;
    };

    struct Eq
    {
        bool on = false;
        float lowCutHz = 20.0f;
        float lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f;
        float midHz = 1000.0f, midQ = 1.0f;
        float outDb = 0.0f;
    };

    struct Hyper
    {
        bool on = false;
        int voices = 4;            // 2 à 7
        float detune = 0.25f;
        float width = 0.8f;
        float monoHz = 150.0f;     // en dessous, le son reste mono
        float mix = 0.5f;
    };

    struct Mod
    {
        bool on = false;
        int mode = 1;              // chorus, flanger, phaser
        float rateHz = 0.3f;
        int sync = 0;              // 0 libre, sinon 1/4, 1/2, 1, 2, 4, 8 mesures
        float depth = 0.6f;
        float feedback = 0.5f;
        float spread = 0.5f;       // décalage gauche / droite, 0..1 = 0..180°
        float mix = 0.5f;
    };

    struct Grain
    {
        bool on = false;
        int mode = 0;              // repeat, reverse, tapestop
        int size = 2;              // 1/4, 1/8, 1/16, 1/32
        float decay = 0.0f;        // baisse de volume à chaque répétition
        float pitchSt = 0.0f;
        int stop = 2;              // durée du tape stop : 1/4, 1/2, 1, 2, 4 temps
        bool hold = false;         // geste live : maintenu = actif
        int autoBars = 0;          // 0 off, sinon déclenché sur le dernier temps de 1, 2, 4, 8 mesures
        float mix = 1.0f;
    };

    struct Shift
    {
        bool on = false;
        int mode = 0;              // shift, ring
        float freqHz = 35.0f;      // -2000..2000
        float spreadHz = 0.0f;     // écart gauche / droite
        float feedback = 0.0f;
        float mix = 0.5f;
    };

    struct Delay
    {
        bool on = false;
        int time = 3;              // 1/16, 1/8T, 1/8, 3/16, 1/4, 3/8, 1/2, 1 mesure
        int mode = 1;              // stereo, pingpong, mono
        float feedback = 0.5f;     // 0..1.1 (au-delà de 1 : auto-oscillation tenue par la saturation)
        float hpHz = 200.0f, lpHz = 4000.0f;
        float sat = 0.2f;
        float duck = 0.0f;
        float mix = 0.25f;
    };

    struct Reverb
    {
        bool on = false;
        float size = 0.8f;
        float decayS = 6.0f;
        float predelayMs = 20.0f;
        float damp = 0.6f;
        float lowCutHz = 200.0f;
        float mod = 0.3f;
        float duck = 0.0f;
        float mix = 0.2f;
    };

    struct Settings
    {
        Harm harm;
        Dist dist;
        Filter filter;
        Eq eq;
        Hyper hyper;
        Mod mod;
        Grain grain;
        Shift shift;
        Delay delay;
        Reverb reverb;
        std::array<int, numSlots> order { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    };

    struct Transport
    {
        double bpm = 0.0;
        double ppq = 0.0;
        bool hasPosition = false;
    };

    void prepare (double sampleRate);
    void reset();

    // Traite un bloc stéréo en place, emplacement par emplacement dans l'ordre.
    void process (float* left, float* right, int numSamples, const Settings& settings, const Transport& transport);

    // Vrai quand au moins un emplacement est allumé (ou en train de s'éteindre).
    bool active (const Settings& settings) const;

    static constexpr int chunk = 64;

private:
    // Filtre à variables d'état linéaire (TPT).
    struct Svf
    {
        float ic1 = 0.0f, ic2 = 0.0f;
        float lp = 0.0f, bp = 0.0f, hp = 0.0f;
        void tick (float x, float g, float k);
    };

    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] { 0.0f, 0.0f }, z2[2] { 0.0f, 0.0f };
        float run (float x, int ch);
    };

    // Ligne à retard circulaire avec lecture interpolée.
    struct Line
    {
        std::vector<float> data;
        int write = 0;
        void allocate (int size);
        void clear();
        void push (float x);
        float read (float delaySamples) const;   // 0 = dernier échantillon écrit
        float at (int absoluteIndex) const;
        int size() const { return (int) data.size(); }
    };

    struct Context
    {
        double sampleRate = 48000.0;
        double bpm = 140.0;
        double ppq = 0.0;          // position au début du morceau traité
        bool hasPosition = false;
    };

    void runHarm (float* l, float* r, int n, const Harm& s);
    void runDist (float* l, float* r, int n, const Dist& s);
    void runFilter (float* l, float* r, int n, const Filter& s, const Context& c);
    void runEq (float* l, float* r, int n, const Eq& s);
    void runHyper (float* l, float* r, int n, const Hyper& s);
    void runMod (float* l, float* r, int n, const Mod& s, const Context& c);
    void runGrain (float* l, float* r, int n, const Grain& s, const Context& c);
    void runShift (float* l, float* r, int n, const Shift& s);
    void runDelay (float* l, float* r, int n, const Delay& s, const Context& c);
    void runReverb (float* l, float* r, int n, const Reverb& s);
    void resetSlot (int slot);
    static bool isOn (const Settings& s, int slot);

    double sampleRate = 48000.0;
    double freePhase = 0.0;      // position (en temps) quand Ableton est arrêté
    std::array<float, numSlots> slotGain {};
    std::array<bool, numSlots> wasOn {};

    // HARM
    struct HarmState { Svf band, sub1, sub2, tone; float env = 0.0f, dcIn = 0.0f, dcOut = 0.0f; bool flip = false, armed = true; };
    HarmState harmState[2];

    // DIST
    struct DistState { Svf pre, post, tone; float dcIn = 0.0f, dcOut = 0.0f, hold = 0.0f; };
    DistState distState[2];
    float crushCounter = 0.0f;

    // FILTER
    struct FilterState { Svf a, b; };
    FilterState filterState[2];
    float filterPos = 0.0f;

    // EQ
    Biquad eqCut1, eqCut2, eqLow, eqMid, eqHigh;
    Eq eqCached;
    bool eqValid = false;

    // HYPER
    Line hyperLine[2];
    double hyperPhase[7] {};
    struct HpState { float x1 = 0.0f, y1 = 0.0f; float run (float x, float a); };
    HpState hyperHp[6];   // côté, mid traité, mid sec (2 pôles chacun)

    // MOD
    Line modLine[2];
    float modFeedback[2] { 0.0f, 0.0f };
    float phaserState[2][6] {};
    double modFree = 0.0;

    // GRAIN
    Line grainLine[2];
    bool grainEngaged = false;
    float grainWet = 0.0f;
    int grainStart = 0;          // index absolu du début du morceau capturé
    double grainPos = 0.0;       // position de lecture dans le morceau
    double grainSpeed = 1.0;     // tape stop
    float grainLevel = 1.0f;
    int grainPass = 0;
    int grainSegment = 1;

    // SHIFT
    struct Allpass { float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f; };
    struct HilbertState { Allpass a[4], b[4]; float delayed = 0.0f, feedback = 0.0f; };
    HilbertState hilbert[2];
    double shiftPhase[2] { 0.0, 0.0 };

    // DELAY
    Line delayLine[2];
    Svf delayHp[2], delayLp[2];
    float delaySamples = -1.0f;
    float delayEnv = 0.0f;

    // REVERB
    static constexpr int fdnSize = 8;
    Line fdn[fdnSize];
    float fdnDamp[fdnSize] {};
    Line predelay[2];
    Line diffuser[4];
    HpState reverbCut[2][2];
    double reverbLfo = 0.0;
    float reverbEnv = 0.0f;

    std::array<float, chunk> dryL {}, dryR {};
};
} // namespace cmdr::dsp
