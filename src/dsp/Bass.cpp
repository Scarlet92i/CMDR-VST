#include "Bass.h"

#include <algorithm>
#include <cmath>

namespace cmdr::dsp
{
namespace
{
    constexpr double twoPi = 6.28318530717958647692;
    constexpr float pi = 3.14159265f;

    inline float fastTanh (float x)
    {
        x = std::clamp (x, -3.0f, 3.0f);
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    // Correction PolyBLEP : enlève l'essentiel du repliement des formes à angles vifs.
    inline float polyBlep (double t, double dt)
    {
        if (t < dt)
        {
            t /= dt;
            return (float) (t + t - t * t - 1.0);
        }
        if (t > 1.0 - dt)
        {
            t = (t - 1.0) / dt;
            return (float) (t * t + t + t + 1.0);
        }
        return 0.0f;
    }

    inline float midiToHz (float note)
    {
        return 440.0f * std::exp2 ((note - 69.0f) / 12.0f);
    }
} // namespace

void Bass::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void Bass::reset()
{
    phase = 0.0;
    gateLeft = 0;
    amp = filterEnv = 0.0f;
    ic1 = ic2 = 0.0f;
    duckEnv = 0.0f;
    duckGain = 1.0f;
}

void Bass::render (float* out, int numSamples, const Settings& s,
                   const Note* notes, int numNotes, const int* duckOffsets, int numDucks)
{
    const float fs = (float) sampleRate;
    const float attackStep = 1.0f / (0.001f * fs);           // 1 ms
    const float releaseCoef = std::exp (-1.0f / (0.006f * fs)); // ~6 ms
    const float filterCoef = std::exp (std::log (0.01f) / (std::max (5.0f, s.decayMs) * 0.001f * fs));
    const float glideCoef = s.glideMs > 0.5f ? 1.0f - std::exp (-1.0f / (s.glideMs * 0.001f * fs)) : 1.0f;
    const float duckRelease = std::exp (-1.0f / (0.110f * fs));
    const float duckSmooth = 1.0f - std::exp (-1.0f / (0.0015f * fs));
    const float k = 2.0f - 1.9f * std::clamp (s.reso, 0.0f, 1.0f);
    const float driveGain = 1.0f + s.drive * 14.0f;
    const float driveMakeup = 1.0f / fastTanh (std::min (3.0f, driveGain * 0.5f));
    const float outGain = std::pow (10.0f, s.levelDb / 20.0f);
    const float maxCutoff = 0.45f * fs;

    int nextNote = 0, nextDuck = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (nextNote < numNotes && notes[nextNote].offset <= i)
        {
            const auto& n = notes[nextNote++];
            targetFreq = midiToHz (n.midiNote);
            if (amp < 0.01f || s.glideMs <= 0.5f)
                freq = targetFreq;
            if (amp < 0.01f)
                phase = 0.0;
            velocity = std::clamp (n.velocity, 0.0f, 1.0f);
            gateLeft = std::max (1, n.gateSamples);
            filterEnv = 1.0f;
        }
        while (nextDuck < numDucks && duckOffsets[nextDuck] <= i)
        {
            duckEnv = 1.0f;
            ++nextDuck;
        }

        // Enveloppe de volume : 1 ms de montée, tenue pendant la note, 6 ms de chute.
        if (gateLeft > 0)
        {
            --gateLeft;
            amp = std::min (1.0f, amp + attackStep);
        }
        else
        {
            amp *= releaseCoef;
        }

        freq += (targetFreq - freq) * glideCoef;
        const double dt = (double) freq / sampleRate;

        float osc = 0.0f;
        switch (s.wave)
        {
            case Wave::saw:
                osc = (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);
                break;
            case Wave::square:
            {
                osc = phase < 0.5 ? 1.0f : -1.0f;
                osc += polyBlep (phase, dt);
                osc -= polyBlep (std::fmod (phase + 0.5, 1.0), dt);
                break;
            }
            case Wave::sub:
                osc = (float) std::sin (twoPi * phase);
                break;
        }
        phase += dt;
        if (phase >= 1.0)
            phase -= 1.0;

        // Filtre passe-bas résonant, ouvert par l'enveloppe à chaque note.
        const float octaves = s.envAmount * 5.0f * filterEnv * (0.55f + 0.45f * velocity);
        filterEnv *= filterCoef;
        const float fc = std::clamp (s.cutoffHz * std::exp2 (octaves), 20.0f, maxCutoff);
        const float g = std::tan (pi * fc / fs);
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float a3 = g * a2;
        const float v3 = osc - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        if (! std::isfinite (ic1) || ! std::isfinite (ic2))
            ic1 = ic2 = 0.0f;

        float y = fastTanh (v2 * driveGain * 0.5f) * driveMakeup;

        // Duck : la basse s'efface quand le kick frappe, puis revient.
        const float duckTarget = 1.0f - s.duck * duckEnv;
        duckEnv *= duckRelease;
        duckGain += (duckTarget - duckGain) * duckSmooth;

        y *= amp * (0.8f + 0.2f * velocity) * duckGain;
        out[i] += y * outGain;
    }
}
} // namespace cmdr::dsp
