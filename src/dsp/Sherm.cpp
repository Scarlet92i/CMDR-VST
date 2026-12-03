#include "Sherm.h"

#include <algorithm>
#include <cmath>

namespace cmdr::dsp
{
namespace
{
    constexpr double pi = 3.14159265358979323846;

    // tanh rapide, exacte à quelques pour mille, plafonnée à ±1.
    inline float fastTanh (float x)
    {
        x = std::clamp (x, -3.0f, 3.0f);
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    // Saturation douce des condensateurs du filtre : c'est elle qui fait
    // chanter la résonance au lieu de la laisser exploser.
    inline float saturateState (float x)
    {
        return 4.0f * fastTanh (x * 0.25f);
    }

    inline float msToSamples (float ms, double sampleRate)
    {
        return std::max (1.0f, ms * 0.001f * (float) sampleRate);
    }
} // namespace

float Sherm::Filter::run (float in, float g, float k, Mode mode)
{
    // Filtre à variables d'état (topologie « TPT ») : stable même quand la
    // fréquence bouge à chaque échantillon.
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;

    const float v3 = in - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = saturateState (2.0f * v1 - ic1);
    ic2 = saturateState (2.0f * v2 - ic2);

    if (! std::isfinite (ic1) || ! std::isfinite (ic2))
        ic1 = ic2 = 0.0f;

    switch (mode)
    {
        case Mode::lowpass: return v2;
        case Mode::bandpass: return v1;
        case Mode::highpass: return in - k * v1 - v2;
        case Mode::off: break;
    }
    return in;
}

void Sherm::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void Sherm::reset()
{
    for (auto& c : channels)
        c = Channel();
    envelope = 0.0f;
    attacking = false;
    smoothingStarted = false;
    lfoPhase = 0.0;
    lastLfoCycle = -1.0;
    lfoHeld = 0.0f;
    ringPhase = 0.0;
    crushCounter = 0.0f;
}

float Sherm::noise()
{
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return (float) (randomState & 0xffffff) / (float) 0x800000 - 1.0f;
}

float Sherm::nextLfo (const Settings& s, const Transport& t, int sampleIndex)
{
    static constexpr double syncBeats[] = { 4.0, 2.0, 1.0, 0.5, 0.25 };
    bool newCycle = false;

    if (s.lfoSync > 0 && t.hasPosition && t.bpm > 0.0)
    {
        // Calé sur la position d'Ableton : le LFO retombe toujours sur les temps.
        const double beats = syncBeats[std::clamp (s.lfoSync, 1, 5) - 1];
        const double position = t.ppq + (double) sampleIndex * t.bpm / 60.0 / sampleRate;
        const double cycle = position / beats;
        const double whole = std::floor (cycle);
        newCycle = whole != lastLfoCycle;
        lastLfoCycle = whole;
        lfoPhase = cycle - whole;
    }
    else
    {
        double rate = s.lfoRateHz;
        if (s.lfoSync > 0 && t.bpm > 0.0)
            rate = t.bpm / 60.0 / syncBeats[std::clamp (s.lfoSync, 1, 5) - 1];

        lfoPhase += rate / sampleRate;
        if (lfoPhase >= 1.0)
        {
            lfoPhase -= std::floor (lfoPhase);
            newCycle = true;
        }
    }

    if (newCycle)
        lfoHeld = noise();

    const float p = (float) lfoPhase;
    switch (s.lfoShape)
    {
        case Shape::sine: return (float) std::sin (2.0 * pi * lfoPhase);
        case Shape::triangle: return 4.0f * std::abs (p - 0.5f) - 1.0f;
        case Shape::saw: return 1.0f - 2.0f * p;
        case Shape::square: return p < 0.5f ? 1.0f : -1.0f;
        case Shape::random: return lfoHeld;
    }
    return 0.0f;
}

void Sherm::process (float* left, float* right, int numSamples, const Settings& s,
                     const Transport& transport, const int* triggers, int numTriggers)
{
    float* io[2] = { left, right };
    const float fs = (float) sampleRate;
    const float nyquistLimit = 0.45f * fs;

    const float attackStep = 1.0f / msToSamples (s.attackMs, sampleRate);
    const float decayCoef = std::exp (std::log (0.001f) / msToSamples (s.decayMs, sampleRate));
    const float followUp = 1.0f - std::exp (-1.0f / msToSamples (s.attackMs, sampleRate));
    const float followDown = 1.0f - std::exp (-1.0f / msToSamples (s.decayMs, sampleRate));
    const float smoothCoef = 1.0f - std::exp (-1.0f / msToSamples (15.0f, sampleRate));

    const float driveGain = std::pow (10.0f, s.drive * 36.0f / 20.0f);
    const float bias = 0.15f * s.drive;
    const float biasOffset = fastTanh (bias);
    const float foldGain = 1.0f + 4.0f * s.fold;
    const float foldBlend = std::min (1.0f, s.fold * 4.0f);
    const float k1 = 2.0f - 2.02f * std::clamp (s.reso1, 0.0f, 1.0f);
    const float k2 = 2.0f - 2.02f * std::clamp (s.reso2, 0.0f, 1.0f);
    const float outGain = std::pow (10.0f, s.outDb / 20.0f);
    const float crushFactor = 1.0f + s.crush * s.crush * 31.0f;
    const float crushSteps = std::pow (2.0f, 15.0f - 13.0f * s.crush);

    const float targetLog1 = std::log2 (std::max (20.0f, s.freq1));
    const float targetLog2 = std::log2 (std::max (20.0f, s.freq2));
    if (! smoothingStarted)
    {
        smoothedLogF1 = targetLog1;
        smoothedLogF2 = targetLog2;
        smoothingStarted = true;
    }

    int nextTrigger = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (nextTrigger < numTriggers && triggers[nextTrigger] <= i)
        {
            attacking = true;
            ++nextTrigger;
        }

        // Enveloppe : déclenchée par les notes, ou qui suit le volume du son entrant.
        if (s.trigger == Trigger::notes)
        {
            if (attacking)
            {
                envelope += attackStep;
                if (envelope >= 1.0f)
                {
                    envelope = 1.0f;
                    attacking = false;
                }
            }
            else
            {
                envelope *= decayCoef;
            }
        }
        else
        {
            const float level = std::max (std::abs (left[i]), std::abs (right[i]));
            const float target = std::min (1.0f, level * 2.0f);
            envelope += (target > envelope ? followUp : followDown) * (target - envelope);
        }

        const float lfo = nextLfo (s, transport, i);
        const float octaves = s.envAmount * envelope * 6.0f + s.lfoDepth * lfo * 4.0f;

        smoothedLogF1 += (targetLog1 - smoothedLogF1) * smoothCoef;
        smoothedLogF2 += (targetLog2 - smoothedLogF2) * smoothCoef;
        const float fc1 = std::clamp (std::exp2 (smoothedLogF1 + octaves), 20.0f, nyquistLimit);
        const float fc2 = std::clamp (std::exp2 (smoothedLogF2 + octaves), 20.0f, nyquistLimit);
        const float g1 = (float) std::tan (pi * fc1 / fs);
        const float g2 = (float) std::tan (pi * fc2 / fs);

        float ringOsc = 0.0f;
        if (s.ring > 0.0f)
        {
            ringPhase += fc1 / fs;
            ringPhase -= std::floor (ringPhase);
            ringOsc = (float) std::sin (2.0 * pi * ringPhase);
        }

        bool takeCrushSample = true;
        if (s.crush > 0.0f)
        {
            crushCounter += 1.0f;
            takeCrushSample = crushCounter >= crushFactor;
            if (takeCrushSample)
                crushCounter -= crushFactor;
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& c = channels[ch];
            const float dry = io[ch][i];

            // Réinjection de la sortie + un souffle infime qui permet aux
            // filtres d'auto-osciller même sans son à l'entrée.
            float x = dry + s.feedback * 1.2f * fastTanh (c.feedback) + noise() * 1.0e-5f;

            // Drive légèrement asymétrique : harmoniques paires, ça grogne.
            x = fastTanh (x * driveGain + bias) - biasOffset;

            if (s.fold > 0.0f)
                x += foldBlend * ((float) std::sin (x * foldGain * (float) pi * 0.5f) - x);

            if (s.parallel)
            {
                float sum = 0.0f;
                int active = 0;
                if (s.mode1 != Mode::off) { sum += c.f1.run (x, g1, k1, s.mode1); ++active; }
                if (s.mode2 != Mode::off) { sum += c.f2.run (x, g2, k2, s.mode2); ++active; }
                if (active > 0)
                    x = sum / (float) active;
            }
            else
            {
                if (s.mode1 != Mode::off) x = c.f1.run (x, g1, k1, s.mode1);
                if (s.mode2 != Mode::off) x = c.f2.run (x, g2, k2, s.mode2);
            }

            if (s.ring > 0.0f)
                x = x * (1.0f - s.ring) + x * ringOsc * s.ring;

            if (s.crush > 0.0f)
            {
                if (takeCrushSample)
                    c.crushHold = std::round (x * crushSteps) / crushSteps;
                x = c.crushHold;
            }

            // Retire la composante continue (asymétrie, réinjection).
            const float blocked = x - c.dcIn + 0.995f * c.dcOut;
            c.dcIn = x;
            c.dcOut = std::isfinite (blocked) ? blocked : 0.0f;
            x = c.dcOut;

            c.feedback = x;
            io[ch][i] = dry + (x * outGain - dry) * s.mix;
        }
    }
}
} // namespace cmdr::dsp
