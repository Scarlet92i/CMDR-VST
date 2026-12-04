#include "Perc.h"

#include <algorithm>
#include <cmath>

namespace cmdr::dsp
{
namespace
{
    constexpr double twoPi = 6.283185307179586;
    constexpr float pi = 3.14159265f;

    float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }

    // Coefficient d'une décroissance exponentielle de -60 dB en `ms`.
    float decayCoeff (float ms, double sr)
    {
        return (float) std::exp (-6.9 / std::max (1.0, (double) ms * 0.001 * sr));
    }

    // Filtre d'état TPT (Simper) : un échantillon, renvoie {passe-bas, passe-bande, passe-haut}.
    struct Svf
    {
        float a1, a2, a3, k;
        Svf (float fc, float q, double sr)
        {
            const float g = (float) std::tan (pi * std::clamp ((double) fc, 10.0, sr * 0.45) / sr);
            k = 1.0f / q;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
        void run (float x, float& ic1, float& ic2, float& lp, float& bp, float& hp) const
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2;
            bp = v1;
            hp = x - k * v1 - v2;
        }
    };

    // « dirt » : saturation douce, puis repli d'onde dans la seconde moitié.
    float dirty (float x, float dirt)
    {
        if (dirt <= 0.001f)
            return x;
        const float g = 1.0f + dirt * 14.0f;
        float y = std::tanh (g * x) / std::sqrt (g);
        if (dirt > 0.5f)
            y = std::sin (y * (1.0f + (dirt - 0.5f) * 10.0f) * pi * 0.5f) * 0.7f;
        return y;
    }
} // namespace

Perc::Settings::Settings()
{
    voices[metal] = { 3200.0f, 60.0f, 0.6f, 0.0f, -14.0f, -0.3f };
    voices[ring] = { 330.0f, 600.0f, 0.55f, 0.0f, -12.0f, 0.35f };
    voices[tom] = { 120.0f, 260.0f, 0.45f, 0.2f, -9.0f, -0.15f };
    voices[clap] = { 1400.0f, 180.0f, 0.5f, 0.0f, -14.0f, 0.1f };
}

void Perc::prepare (double sr)
{
    sampleRate = sr;
    delay.assign ((size_t) (sr / 20.0) + 4, 0.0f); // jusqu'à 20 Hz
    reset();
}

void Perc::reset()
{
    state = {};
    for (auto& vs : state)
        vs.age = 1 << 30; // aucun coup en cours
    std::fill (delay.begin(), delay.end(), 0.0f);
    delayWrite = 0;
    ringLp = 0.0f;
    ringExcite = 0;
    crushHoldL = crushHoldR = 0.0f;
    crushCounter = 0.0f;
}

float Perc::noise()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (float) (seed >> 8) / 8388608.0f - 1.0f;
}

void Perc::render (float* left, float* right, int numSamples, const Settings& s, const Hit* hits, int numHits)
{
    const double sr = sampleRate;

    // Constantes du bloc.
    const auto& sm = s.voices[metal];
    const float metalAmp = decayCoeff (sm.decayMs, sr);
    const float metalMod = decayCoeff (sm.decayMs * 0.35f, sr);
    const double r1 = 1.41 + sm.color * 2.3;           // rapports inharmoniques
    const double r2 = r1 * 1.53 + 0.17;
    const float index = 1.0f + sm.color * 6.0f;
    const Svf metalHp (sm.tuneHz * 0.7f, 0.7f, sr);

    const auto& sr_ = s.voices[ring];
    const float period = (float) std::clamp (sr / std::max (20.0f, sr_.tuneHz), 2.0, (double) delay.size() - 3.0);
    const float ringFeedback = (float) std::exp (-6.9 * period / std::max (1.0, sr_.decayMs * 0.001 * sr));
    const float ringBright = 0.15f + 0.85f * sr_.color;

    const auto& st = s.voices[tom];
    const float tomAmp = decayCoeff (st.decayMs, sr);
    const float tomPitch = decayCoeff (35.0f, sr);
    const float tomDrop = st.color * 24.0f / 12.0f;     // jusqu'à 2 octaves
    const int clickLength = (int) (0.002 * sr);

    const auto& sc = s.voices[clap];
    const Svf clapBp (sc.tuneHz, 1.4f, sr);
    const int spacing = std::max (1, (int) ((0.004 + sc.color * 0.016) * sr));
    const float burst = decayCoeff (8.0f, sr);
    const float clapTail = decayCoeff (sc.decayMs, sr);

    float gain[numVoices], panL[numVoices], panR[numVoices];
    for (int v = 0; v < numVoices; ++v)
    {
        gain[v] = dbToGain (s.voices[(size_t) v].levelDb);
        const float p = (std::clamp (s.voices[(size_t) v].pan, -1.0f, 1.0f) + 1.0f) * 0.25f * pi;
        panL[v] = std::cos (p) * 1.41421356f;
        panR[v] = std::sin (p) * 1.41421356f;
    }

    const float driveGain = 1.0f + s.drive * 9.0f;
    const float driveNorm = 0.5f / std::tanh (driveGain * 0.5f);
    const float bits = 16.0f - s.crush * 13.0f;
    const float quantum = std::pow (2.0f, 1.0f - bits);
    const float holdSamples = 1.0f + s.crush * 15.0f;

    int nextHit = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        while (nextHit < numHits && hits[nextHit].offset <= i)
        {
            const auto& h = hits[nextHit++];
            if (h.voice < 0 || h.voice >= numVoices)
                continue;
            auto& vs = state[(size_t) h.voice];
            vs.amp = 1.0f;
            vs.mod = 1.0f;
            vs.age = 0;
            vs.velocity = std::clamp (h.velocity, 0.0f, 1.0f);
            if (h.voice == ring)
                ringExcite = (int) period;
        }

        float out[numVoices] {};

        // metal : deux paires FM, puis passe-haut froid.
        {
            auto& vs = state[metal];
            if (vs.amp > 1.0e-4f)
            {
                const double f = sm.tuneHz / sr;
                const float m1 = (float) std::sin (twoPi * vs.phase[1]);
                const float m2 = (float) std::sin (twoPi * vs.phase[3]);
                const float x = (float) (std::sin (twoPi * vs.phase[0] + index * vs.mod * m1)
                                         + 0.7 * std::sin (twoPi * vs.phase[2] + index * vs.mod * m2));
                vs.phase[0] = std::fmod (vs.phase[0] + f, 1.0);
                vs.phase[1] = std::fmod (vs.phase[1] + f * r1, 1.0);
                vs.phase[2] = std::fmod (vs.phase[2] + f * 1.47, 1.0);
                vs.phase[3] = std::fmod (vs.phase[3] + f * 1.47 * r2, 1.0);
                float lp, bp, hp;
                metalHp.run (x, vs.hp1, vs.hp2, lp, bp, hp);
                out[metal] = hp * 0.5f * vs.amp * vs.velocity;
                vs.amp *= metalAmp;
                vs.mod *= metalMod;
            }
        }

        // ring : Karplus-Strong (bruit dans une ligne de retard filtrée).
        {
            auto& vs = state[ring];
            float excite = 0.0f;
            if (ringExcite > 0)
            {
                --ringExcite;
                excite = noise() * vs.velocity;
                vs.bp1 += ringBright * (excite - vs.bp1); // excitation plus ou moins brillante
                excite = vs.bp1;
            }
            const int size = (int) delay.size();
            float readPos = (float) delayWrite - period;
            if (readPos < 0.0f)
                readPos += (float) size;
            const int i0 = (int) readPos;
            const float frac = readPos - (float) i0;
            const float a = delay[(size_t) i0], b = delay[(size_t) ((i0 + 1) % size)];
            const float read = a + frac * (b - a);
            ringLp += ringBright * (read - ringLp);
            float y = excite + ringFeedback * ringLp;
            y = std::clamp (y, -4.0f, 4.0f);
            delay[(size_t) delayWrite] = y;
            delayWrite = (delayWrite + 1) % size;
            out[ring] = y * 1.2f;
        }

        // tom : sinus qui tombe, petit claquement de peau.
        {
            auto& vs = state[tom];
            if (vs.amp > 1.0e-4f)
            {
                const double f = st.tuneHz * std::pow (2.0, tomDrop * vs.mod) / sr;
                float x = (float) std::sin (twoPi * vs.phase[0]);
                vs.phase[0] = std::fmod (vs.phase[0] + f, 1.0);
                if (vs.age < clickLength)
                    x += noise() * 0.3f * (1.0f - (float) vs.age / (float) clickLength);
                out[tom] = x * vs.amp * vs.velocity;
                vs.amp *= tomAmp;
                vs.mod *= tomPitch;
            }
        }

        // clap : trois claquements rapprochés, puis la queue.
        {
            auto& vs = state[clap];
            if (vs.age < 3 * spacing || vs.amp > 1.0e-4f)
            {
                float env;
                if (vs.age < 3 * spacing)
                    env = std::pow (burst, (float) (vs.age % spacing));
                else
                {
                    env = vs.amp;
                    vs.amp *= clapTail;
                }
                float lp, bp, hp;
                clapBp.run (noise(), vs.bp1, vs.bp2, lp, bp, hp);
                out[clap] = bp * 1.6f * env * vs.velocity;
            }
        }

        float l = 0.0f, r = 0.0f;
        for (int v = 0; v < numVoices; ++v)
        {
            const float x = dirty (out[v], s.voices[(size_t) v].dirt) * gain[v];
            l += x * panL[v];
            r += x * panR[v];
            ++state[(size_t) v].age;
        }
        // Âge plafonné pour ne pas déborder sur les longues sessions.
        for (auto& vs : state)
            vs.age = std::min (vs.age, 1 << 30);

        if (s.drive > 0.001f)
        {
            l = std::tanh (l * driveGain) * driveNorm;
            r = std::tanh (r * driveGain) * driveNorm;
        }
        if (s.crush > 0.001f)
        {
            crushCounter += 1.0f;
            if (crushCounter >= holdSamples)
            {
                crushCounter -= holdSamples;
                crushHoldL = std::round (l / quantum) * quantum;
                crushHoldR = std::round (r / quantum) * quantum;
            }
            l = crushHoldL;
            r = crushHoldR;
        }

        left[i] += l;
        right[i] += r;
    }
}
} // namespace cmdr::dsp
