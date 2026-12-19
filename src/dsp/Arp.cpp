#include "Arp.h"

#include <algorithm>
#include <cmath>

namespace cmdr::dsp
{
namespace
{
    constexpr float pi = 3.14159265f;

    inline float fastTanh (float x)
    {
        x = std::clamp (x, -3.0f, 3.0f);
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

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

    inline float oscillator (Arp::Wave wave, double phase, double dt)
    {
        switch (wave)
        {
            case Arp::Wave::saw:
                return (float) (2.0 * phase - 1.0) - polyBlep (phase, dt);
            case Arp::Wave::square:
            case Arp::Wave::pulse:
            {
                const double width = wave == Arp::Wave::square ? 0.5 : 0.22;
                float y = phase < width ? 1.0f : -1.0f;
                y += polyBlep (phase, dt);
                y -= polyBlep (std::fmod (phase + 1.0 - width, 1.0), dt);
                return y;
            }
        }
        return 0.0f;
    }

    inline float midiToHz (float note)
    {
        return 440.0f * std::exp2 ((note - 69.0f) / 12.0f);
    }
} // namespace

void Arp::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void Arp::reset()
{
    phase1 = 0.0;
    phase2 = 0.25;
    gateLeft = 0;
    amp = filterEnv = 0.0f;
    l1 = l2 = r1 = r2 = 0.0f;
}

void Arp::render (float* left, float* right, int numSamples, const Settings& s, const Note* notes, int numNotes)
{
    const float fs = (float) sampleRate;
    const float attackStep = 1.0f / (0.001f * fs);
    const float releaseCoef = std::exp (-1.0f / (0.008f * fs));
    const float filterCoef = std::exp (std::log (0.01f) / (std::max (5.0f, s.decayMs) * 0.001f * fs));
    const float glideCoef = s.glideMs > 0.5f ? 1.0f - std::exp (-1.0f / (s.glideMs * 0.001f * fs)) : 1.0f;
    const float k = 2.0f - 1.92f * std::clamp (s.reso, 0.0f, 1.0f);
    const float driveGain = 1.0f + s.drive * 14.0f;
    const float driveMakeup = 1.0f / fastTanh (std::min (3.0f, driveGain * 0.5f));
    const float outGain = std::pow (10.0f, s.levelDb / 20.0f);
    const float maxCutoff = 0.45f * fs;
    const float width = std::clamp (s.width, 0.0f, 1.0f);
    const float detune = std::exp2 (width * 18.0f / 1200.0f); // jusqu'à 18 centièmes
    const float cross = 1.0f - 0.8f * width;                    // 1 = mono, 0.2 = large
    const float baseCutoff = s.cutoffHz * std::exp2 (s.cutoffOctaves);

    int next = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (next < numNotes && notes[next].offset <= i)
        {
            const auto& n = notes[next++];
            targetFreq = midiToHz (n.midiNote);
            if (amp < 0.01f || s.glideMs <= 0.5f)
                freq = targetFreq;
            velocity = std::clamp (n.velocity, 0.0f, 1.0f);
            gateLeft = std::max (1, n.gateSamples);
            filterEnv = 1.0f;
        }

        if (gateLeft > 0)
        {
            --gateLeft;
            amp = std::min (1.0f, amp + attackStep);
        }
        else
        {
            amp *= releaseCoef;
        }
        if (amp < 1.0e-5f && gateLeft == 0)
            continue;

        freq += (targetFreq - freq) * glideCoef;
        const double dt1 = (double) freq / sampleRate;
        const double dt2 = dt1 * detune;
        const float o1 = oscillator (s.wave, phase1, dt1);
        const float o2 = oscillator (s.wave, phase2, dt2);
        phase1 += dt1;
        if (phase1 >= 1.0)
            phase1 -= 1.0;
        phase2 += dt2;
        if (phase2 >= 1.0)
            phase2 -= 1.0;

        const float inL = 0.5f * (o1 + cross * o2);
        const float inR = 0.5f * (o2 + cross * o1);

        const float accent = 0.55f + 0.45f * velocity;
        const float octaves = s.envAmount * 5.0f * filterEnv * accent;
        filterEnv *= filterCoef;
        const float fc = std::clamp (baseCutoff * std::exp2 (octaves), 20.0f, maxCutoff);
        const float g = std::tan (pi * fc / fs);
        const float a1 = 1.0f / (1.0f + g * (g + k));
        const float a2 = g * a1;
        const float a3 = g * a2;

        auto lowpass = [&] (float x, float& ic1, float& ic2)
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            if (! std::isfinite (ic1) || ! std::isfinite (ic2))
                ic1 = ic2 = 0.0f;
            return v2;
        };
        const float yl = lowpass (inL, l1, l2);
        const float yr = lowpass (inR, r1, r2);

        const float gain = amp * (0.75f + 0.25f * velocity) * outGain * driveMakeup;
        left[i] += fastTanh (yl * driveGain * 0.5f) * gain;
        right[i] += fastTanh (yr * driveGain * 0.5f) * gain;
    }
}
} // namespace cmdr::dsp
