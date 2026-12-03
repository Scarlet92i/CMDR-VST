#include "Kick.h"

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

    // Coefficients d'un filtre à variables d'état « TPT », stable à toutes les fréquences.
    struct SvfCoefs
    {
        float a1, a2, a3, k;
        SvfCoefs (float hz, float sampleRate, float k_) : k (k_)
        {
            const float g = std::tan (pi * std::min (hz, 0.45f * sampleRate) / sampleRate);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
    };

    // Renvoie passe-bas (lp) et passe-bande (bp) ; ic1/ic2 = mémoire du filtre.
    inline void svf (const SvfCoefs& c, float in, float& ic1, float& ic2, float& lp, float& bp)
    {
        const float v3 = in - ic2;
        bp = c.a1 * ic1 + c.a2 * v3;
        lp = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2.0f * bp - ic1;
        ic2 = 2.0f * lp - ic2;
    }
} // namespace

void Kick::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void Kick::reset()
{
    voices[0] = Voice();
    voices[1] = Voice();
    lowState1 = lowState2 = 0.0f;
}

float Kick::noise()
{
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return (float) (randomState & 0xffffff) / (float) 0x800000 - 1.0f;
}

void Kick::start (const Hit& hit)
{
    // Le kick précédent n'est pas coupé net (ça claquerait) : il s'éteint en 4 ms.
    for (auto& v : voices)
        if (v.active)
            v.fading = true;

    auto& v = ! voices[0].active ? voices[0] : (! voices[1].active ? voices[1] : (voices[0].time > voices[1].time ? voices[0] : voices[1]));
    v = Voice();
    v.active = true;
    v.velocity = std::clamp (hit.velocity, 0.0f, 1.0f);
}

void Kick::render (float* out, int numSamples, const Settings& s, const Hit* hits, int numHits)
{
    const float dt = 1.0f / (float) sampleRate;
    const float bend = std::max (0.5f, s.bendMs) * 0.001f;
    const float decay = std::max (10.0f, s.decayMs) * 0.001f;
    const float sweepRatio = std::exp2 (s.sweepSt / 12.0f) - 1.0f;
    const float fadeStep = dt / 0.004f;
    const float driveGain = std::pow (10.0f, s.drive * 30.0f / 20.0f);
    const float outGain = std::pow (10.0f, s.levelDb / 20.0f);

    // Clic : bruit filtré passe-bande, centré de 800 Hz à 10 kHz selon tone.
    const float clickHz = 800.0f * std::pow (12.5f, std::clamp (s.tone, 0.0f, 1.0f));
    const SvfCoefs clickFilter (clickHz, (float) sampleRate, 1.2f);
    const float clickLevel = s.click * 0.8f;

    // Passe-bas final 12 dB/oct.
    const SvfCoefs lowFilter (s.lowHz, (float) sampleRate, 1.41f);

    int next = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (next < numHits && hits[next].offset <= i)
            start (hits[next++]);

        float x = 0.0f;
        for (auto& v : voices)
        {
            if (! v.active)
                continue;

            const float t = v.time;
            const float freq = s.pitchHz * (1.0f + sweepRatio * std::exp (-t / bend));
            v.phase += (double) freq / sampleRate;
            v.phase -= std::floor (v.phase);

            // Enveloppe « grasse » : le corps tient, puis tombe d'un coup
            // (-40 dB au bout de decay).
            const float r = t / decay;
            const float body = std::exp (-4.6f * r * r) * (float) std::sin (twoPi * v.phase);

            float click = 0.0f;
            if (clickLevel > 0.0f && t < 0.03f)
            {
                float lp, bp;
                svf (clickFilter, noise(), v.clickLp, v.clickBp, lp, bp);
                click = bp * clickLevel * std::exp (-t / 0.0025f) * 2.5f;
            }

            float voiceOut = (body + click) * v.velocity;
            if (v.fading)
            {
                v.fade -= fadeStep;
                if (v.fade <= 0.0f)
                {
                    v.active = false;
                    continue;
                }
                voiceOut *= v.fade;
            }
            x += voiceOut;

            v.time += dt;
            if (r > 1.6f)
                v.active = false;
        }

        // Distorsion : soft = chaude, hard = écrêtage franc, fold = repliement.
        x *= driveGain;
        switch (s.dist)
        {
            case Dist::soft: x = fastTanh (x); break;
            case Dist::hard: x = std::clamp (x, -1.0f, 1.0f); x = 1.5f * x - 0.5f * x * x * x; break;
            case Dist::fold: x = std::sin (x * pi * 0.5f); break;
        }

        float lp, bp;
        svf (lowFilter, x, lowState1, lowState2, lp, bp);
        if (! std::isfinite (lowState1) || ! std::isfinite (lowState2))
            lowState1 = lowState2 = lp = 0.0f;

        out[i] += lp * outGain;
    }
}
} // namespace cmdr::dsp
