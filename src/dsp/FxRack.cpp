#include "FxRack.h"

#include <algorithm>
#include <cmath>

namespace cmdr::dsp
{
namespace
{
    constexpr double pi = 3.14159265358979323846;
    constexpr float twoPiF = 6.28318530717958647692f;

    inline float fastTanh (float x)
    {
        x = std::clamp (x, -3.0f, 3.0f);
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }

    // Coefficient « g » d'un filtre TPT pour une fréquence (bornée sous Nyquist).
    inline float tptG (float hz, double sampleRate)
    {
        const double f = std::clamp ((double) hz, 5.0, sampleRate * 0.45);
        return (float) std::tan (pi * f / sampleRate);
    }

    // Lissage exponentiel : fraction du chemin parcourue par échantillon.
    inline float smoothing (double seconds, double sampleRate)
    {
        return (float) (1.0 - std::exp (-1.0 / (seconds * sampleRate)));
    }

    // Coefficient d'un passe-haut à un pôle.
    inline float hpCoeff (float hz, double sampleRate)
    {
        return (float) (1.0 / (1.0 + 2.0 * pi * (double) hz / sampleRate));
    }

    // Loi de mélange des effets « ajoutés » (delay, réverb) : le son sec reste
    // plein jusqu'à 50 %, puis s'efface ; l'effet monte jusqu'à 50 % puis reste plein.
    inline void sendLaw (float mix, float& dryGain, float& wetGain)
    {
        dryGain = mix <= 0.5f ? 1.0f : 2.0f * (1.0f - mix);
        wetGain = mix <= 0.5f ? 2.0f * mix : 1.0f;
    }

    // Forme d'onde d'un LFO, phase en cycles.
    inline float lfoShape (double phase, int shape)
    {
        const float p = (float) (phase - std::floor (phase));
        switch (shape)
        {
            case 1: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;   // triangle
            case 2: return 2.0f * p - 1.0f;                                // dent de scie
            case 3: return p < 0.5f ? 1.0f : -1.0f;                        // carré
            default: return std::sin (twoPiF * p);
        }
    }

    // Longueurs synchronisées, en temps (noires).
    constexpr double syncBeats[] = { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };         // 1/4, 1/2, 1, 2, 4, 8 mesures
    constexpr double delayBeats[] = { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0 };
    constexpr double grainBeats[] = { 1.0, 0.5, 0.25, 0.125 };
    constexpr double stopBeats[] = { 0.25, 0.5, 1.0, 2.0, 4.0 };
    constexpr double autoBars[] = { 1.0, 2.0, 4.0, 8.0 };

    // Réverbération : longueurs des 8 lignes (ms) et des diffuseurs d'entrée.
    constexpr float fdnMs[] = { 31.7f, 37.3f, 41.9f, 47.5f, 53.1f, 59.3f, 67.1f, 73.9f };
    constexpr float diffuserMs[] = { 4.77f, 3.59f, 12.73f, 9.31f };
    constexpr float maxReverbScale = 1.6f;

    // Filtre de Hilbert (paires de passe-tout d'Olli Niemitalo) : deux sorties à 90°.
    constexpr float hilbertA[] = { 0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f };
    constexpr float hilbertB[] = { 0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f };
} // namespace

// ---------------------------------------------------------------------------
// Briques
// ---------------------------------------------------------------------------
void FxRack::Svf::tick (float x, float g, float k)
{
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    if (! std::isfinite (ic1) || ! std::isfinite (ic2))
        ic1 = ic2 = 0.0f;
    lp = v2;
    bp = v1;
    hp = x - k * v1 - v2;
}

float FxRack::Biquad::run (float x, int ch)
{
    const float y = b0 * x + z1[ch];
    z1[ch] = b1 * x - a1 * y + z2[ch];
    z2[ch] = b2 * x - a2 * y;
    return y;
}

float FxRack::HpState::run (float x, float a)
{
    const float y = a * (y1 + x - x1);
    x1 = x;
    y1 = y;
    return y;
}

void FxRack::Line::allocate (int size)
{
    data.assign ((size_t) std::max (4, size), 0.0f);
    write = 0;
}

void FxRack::Line::clear()
{
    std::fill (data.begin(), data.end(), 0.0f);
    write = 0;
}

void FxRack::Line::push (float x)
{
    data[(size_t) write] = x;
    if (++write >= (int) data.size())
        write = 0;
}

float FxRack::Line::read (float delaySamples) const
{
    // 1 = dernier échantillon écrit.
    const int size = (int) data.size();
    const float d = std::clamp (delaySamples, 1.0f, (float) (size - 2));
    const int whole = (int) d;
    const float frac = d - (float) whole;
    int i0 = write - whole;
    if (i0 < 0)
        i0 += size;
    int i1 = i0 - 1;
    if (i1 < 0)
        i1 += size;
    return data[(size_t) i0] + frac * (data[(size_t) i1] - data[(size_t) i0]);
}

float FxRack::Line::at (int absoluteIndex) const
{
    const int size = (int) data.size();
    return data[(size_t) (((absoluteIndex % size) + size) % size)];
}

// ---------------------------------------------------------------------------
// Rack
// ---------------------------------------------------------------------------
void FxRack::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    const auto samples = [this] (double seconds) { return (int) std::ceil (seconds * sampleRate); };

    for (auto& l : hyperLine)
        l.allocate (samples (0.06));
    for (auto& l : modLine)
        l.allocate (samples (0.05));
    for (auto& l : grainLine)
        l.allocate (samples (8.0));
    for (auto& l : delayLine)
        l.allocate (samples (6.5));   // une mesure à 40 BPM
    for (int i = 0; i < fdnSize; ++i)
        fdn[i].allocate (samples (fdnMs[i] * 0.001 * maxReverbScale + 0.01));
    for (auto& l : predelay)
        l.allocate (samples (0.26));
    for (int i = 0; i < 4; ++i)
        diffuser[i].allocate (samples (diffuserMs[i] * 0.001) + 4);

    reset();
}

void FxRack::reset()
{
    for (int i = 0; i < numSlots; ++i)
        resetSlot (i);
    slotGain.fill (0.0f);
    wasOn.fill (false);
    freePhase = 0.0;
}

void FxRack::resetSlot (int slot)
{
    switch (slot)
    {
        case harm:
            for (auto& s : harmState)
                s = HarmState();
            break;
        case dist:
            for (auto& s : distState)
                s = DistState();
            crushCounter = 0.0f;
            break;
        case filter:
            for (auto& s : filterState)
                s = FilterState();
            filterPos = 0.0f;
            break;
        case eq:
            eqCut1 = eqCut2 = eqLow = eqMid = eqHigh = Biquad();
            eqValid = false;
            break;
        case hyper:
            for (auto& l : hyperLine)
                l.clear();
            for (auto& h : hyperHp)
                h = HpState();
            for (int v = 0; v < 7; ++v)
                hyperPhase[v] = v * 0.137;
            break;
        case mod:
            for (auto& l : modLine)
                l.clear();
            modFeedback[0] = modFeedback[1] = 0.0f;
            for (auto& ch : phaserState)
                for (auto& s : ch)
                    s = 0.0f;
            break;
        case grain:
            for (auto& l : grainLine)
                l.clear();
            grainEngaged = false;
            grainWet = 0.0f;
            break;
        case shift:
            for (auto& h : hilbert)
                h = HilbertState();
            shiftPhase[0] = shiftPhase[1] = 0.0;
            break;
        case delay:
            for (auto& l : delayLine)
                l.clear();
            for (int ch = 0; ch < 2; ++ch)
                delayHp[ch] = delayLp[ch] = Svf();
            delaySamples = -1.0f;
            delayEnv = 0.0f;
            break;
        case reverb:
            for (auto& l : fdn)
                l.clear();
            for (auto& l : predelay)
                l.clear();
            for (auto& l : diffuser)
                l.clear();
            for (auto& d : fdnDamp)
                d = 0.0f;
            for (auto& ch : reverbCut)
                for (auto& h : ch)
                    h = HpState();
            reverbEnv = 0.0f;
            break;
        default:
            break;
    }
}

bool FxRack::isOn (const Settings& s, int slot)
{
    switch (slot)
    {
        case harm: return s.harm.on;
        case dist: return s.dist.on;
        case filter: return s.filter.on;
        case eq: return s.eq.on;
        case hyper: return s.hyper.on;
        case mod: return s.mod.on;
        case grain: return s.grain.on;
        case shift: return s.shift.on;
        case delay: return s.delay.on;
        case reverb: return s.reverb.on;
        default: return false;
    }
}

bool FxRack::active (const Settings& s) const
{
    for (int i = 0; i < numSlots; ++i)
        if (isOn (s, i) || slotGain[(size_t) i] > 0.0f)
            return true;
    return false;
}

void FxRack::process (float* left, float* right, int numSamples, const Settings& s, const Transport& t)
{
    Context c;
    c.sampleRate = sampleRate;
    c.bpm = t.bpm > 0.0 ? t.bpm : 140.0;
    c.hasPosition = t.hasPosition;
    const double ppqPerSample = c.bpm / 60.0 / sampleRate;
    const double ppqStart = t.hasPosition ? t.ppq : freePhase;
    const float rampStep = 1.0f / (float) (0.010 * sampleRate);   // 10 ms pour allumer / éteindre

    for (int start = 0; start < numSamples; start += chunk)
    {
        const int n = std::min (chunk, numSamples - start);
        c.ppq = ppqStart + start * ppqPerSample;
        float* l = left + start;
        float* r = right + start;

        for (int i = 0; i < numSlots; ++i)
        {
            const int slot = std::clamp (s.order[(size_t) i], 0, numSlots - 1);
            const bool on = isOn (s, slot);
            float& gain = slotGain[(size_t) slot];
            if (on && ! wasOn[(size_t) slot] && gain <= 0.0f)
                resetSlot (slot);   // rallumé : pas de vieux échos qui ressortent
            wasOn[(size_t) slot] = on;
            if (! on && gain <= 0.0f)
                continue;

            std::copy (l, l + n, dryL.begin());
            std::copy (r, r + n, dryR.begin());

            switch (slot)
            {
                case harm: runHarm (l, r, n, s.harm); break;
                case dist: runDist (l, r, n, s.dist); break;
                case filter: runFilter (l, r, n, s.filter, c); break;
                case eq: runEq (l, r, n, s.eq); break;
                case hyper: runHyper (l, r, n, s.hyper); break;
                case mod: runMod (l, r, n, s.mod, c); break;
                case grain: runGrain (l, r, n, s.grain, c); break;
                case shift: runShift (l, r, n, s.shift); break;
                case delay: runDelay (l, r, n, s.delay, c); break;
                case reverb: runReverb (l, r, n, s.reverb); break;
                default: break;
            }

            if (on && gain >= 1.0f)
                continue;

            const float target = on ? 1.0f : 0.0f;
            for (int k = 0; k < n; ++k)
            {
                gain = target > gain ? std::min (target, gain + rampStep) : std::max (target, gain - rampStep);
                l[k] = dryL[(size_t) k] + gain * (l[k] - dryL[(size_t) k]);
                r[k] = dryR[(size_t) k] + gain * (r[k] - dryR[(size_t) k]);
            }
        }
    }

    if (! t.hasPosition)
        freePhase += numSamples * ppqPerSample;
}

// ---------------------------------------------------------------------------
// HARM : harmoniques choisies, nées dans une zone du spectre
// ---------------------------------------------------------------------------
void FxRack::runHarm (float* l, float* r, int n, const Harm& s)
{
    // La zone choisie est isolée par un passe-bande, ramenée à une amplitude
    // de 1, puis passée dans des polynômes de Tchebychev : T_k(cos x) = cos(kx),
    // donc chaque polynôme fabrique exactement l'harmonique k.
    const float w = std::max (0.1f, s.widthOct);
    const float ratio = std::pow (2.0f, w);
    const float k = (ratio - 1.0f) / std::sqrt (ratio);    // 1 / Q
    const float g = tptG (s.freqHz, sampleRate);
    const float gSub = tptG (s.freqHz * 0.6f, sampleRate);
    const float gTone = tptG (s.toneHz, sampleRate);

    float weights[9] {};
    const int h = std::clamp (s.harmonic, 2, 8);
    float total = 0.0f;
    for (int i = 2; i <= 8; ++i)
    {
        bool used = false;
        switch (s.spread)
        {
            case 1: used = (i % 2 == 1) && i <= std::max (h, 3); break;   // impaires
            case 2: used = (i % 2 == 0) && i <= h; break;                 // paires
            case 3: used = i <= h; break;                                 // toutes
            default: used = i == h; break;                                // seule
        }
        if (used)
        {
            weights[i] = 1.0f / std::sqrt ((float) (i - 1));
            total += weights[i];
        }
    }
    for (auto& v : weights)
        v /= std::max (total, 1.0e-6f);

    const float att = smoothing (0.001, sampleRate);
    const float rel = smoothing (0.040, sampleRate);
    float* chans[2] = { l, r };

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& st = harmState[ch];
        float* x = chans[ch];
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            st.band.tick (in, g, k);
            const float b = k * st.band.bp;
            const float a = std::abs (b);
            st.env += (a > st.env ? att : rel) * (a - st.env);
            const float xn = std::clamp (b / (st.env + 1.0e-5f), -1.0f, 1.0f);

            float t0 = 1.0f, t1 = xn, gen = 0.0f;
            for (int kk = 2; kk <= 8; ++kk)
            {
                const float t2 = 2.0f * xn * t1 - t0;
                gen += weights[kk] * t2;
                t0 = t1;
                t1 = t2;
            }
            gen *= st.env;

            const float dc = gen - st.dcIn + 0.995f * st.dcOut;
            st.dcIn = gen;
            st.dcOut = dc;
            st.tone.tick (dc, gTone, 1.414f);
            gen = st.tone.lp;

            // Sous-octave : bascule à chaque cycle de la zone isolée.
            if (st.armed && b > st.env * 0.2f)
            {
                st.flip = ! st.flip;
                st.armed = false;
            }
            else if (b < -st.env * 0.2f)
                st.armed = true;
            st.sub1.tick ((st.flip ? 1.0f : -1.0f) * st.env, gSub, 1.414f);
            st.sub2.tick (st.sub1.lp, gSub, 1.414f);

            const float wet = in + s.amount * 2.0f * gen + s.sub * 1.5f * st.sub2.lp;
            x[i] = in + s.mix * (wet - in);
        }
    }
}

// ---------------------------------------------------------------------------
// DIST
// ---------------------------------------------------------------------------
void FxRack::runDist (float* l, float* r, int n, const Dist& s)
{
    const float driveGain = dbToGain (s.drive * 36.0f);
    const float bias = s.bias * 0.5f;
    const float gFilter = tptG (s.filterHz, sampleRate);
    const float gTone = tptG (s.toneHz, sampleRate);
    const float outGain = dbToGain (s.outDb);
    const float bits = 12.0f - s.drive * 10.0f;
    const float levels = std::pow (2.0f, bits);
    const float holdLength = 1.0f + s.drive * s.drive * 24.0f;
    float* chans[2] = { l, r };

    for (int i = 0; i < n; ++i)
    {
        bool takeSample = true;
        if (s.type == 5)
        {
            crushCounter += 1.0f;
            takeSample = crushCounter >= holdLength;
            if (takeSample)
                crushCounter -= holdLength;
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            auto& st = distState[ch];
            const float in = chans[ch][i];
            float x = in;
            if (s.filter == 1 || s.filter == 2)
            {
                st.pre.tick (x, gFilter, 1.2f);
                x = s.filter == 1 ? st.pre.hp : st.pre.lp;
            }

            float y = 0.0f;
            const float v = x * driveGain + bias;
            switch (s.type)
            {
                case 1: y = std::clamp (v, -1.0f, 1.0f); break;                                 // clip
                case 2: y = std::sin (v * 1.5707963f); break;                                   // fold
                case 3: y = v >= 0.0f ? 1.0f - std::exp (-v) : 0.4f * (std::exp (std::max (v, -20.0f)) - 1.0f); break; // diode
                case 4: y = fastTanh (std::abs (v)); break;                                     // rect : octave au-dessus
                case 5:                                                                         // crush
                    if (takeSample)
                        st.hold = std::round (std::clamp (x + bias, -1.0f, 1.0f) * levels) / levels;
                    y = st.hold;
                    break;
                default: y = v >= 0.0f ? fastTanh (v) : 0.7f * fastTanh (v / 0.7f); break;     // tube
            }

            const float dc = y - st.dcIn + 0.995f * st.dcOut;
            st.dcIn = y;
            st.dcOut = dc;
            st.tone.tick (dc, gTone, 1.414f);
            y = st.tone.lp;

            if (s.filter == 3 || s.filter == 4)
            {
                st.post.tick (y, gFilter, 1.2f);
                y = s.filter == 3 ? st.post.hp : st.post.lp;
            }

            y *= outGain;
            chans[ch][i] = in + s.mix * (y - in);
        }
    }
}

// ---------------------------------------------------------------------------
// FILTER : filtre DJ sur un seul potard
// ---------------------------------------------------------------------------
void FxRack::runFilter (float* l, float* r, int n, const Filter& s, const Context& c)
{
    float lfo = 0.0f;
    if (s.lfo > 0)
    {
        const double beats = syncBeats[std::clamp (s.lfo - 1, 0, 5)];
        const double phase = c.ppq / beats;
        lfo = lfoShape (phase, s.shape);
    }

    const float target = std::clamp (s.pos + lfo * s.depth * 0.5f, -1.0f, 1.0f);
    const float a = smoothing (0.015, sampleRate);
    const float driveIn = 1.0f + s.drive * 4.0f;
    const float driveOut = 1.0f / (1.0f + s.drive);

    for (int i = 0; i < n; ++i)
    {
        filterPos += a * (target - filterPos);
        const float p = filterPos;
        const bool high = p > 0.0f;
        const float hz = high ? 20.0f * std::pow (2.0f, p * 10.0f) : 20000.0f * std::pow (2.0f, p * 10.0f);
        const float g = tptG (hz, sampleRate);
        // Pas de bosse de résonance quand le filtre est ouvert (au centre).
        const float k = 2.0f - 1.9f * s.reso * std::min (1.0f, std::abs (p) * 8.0f);

        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = ch == 0 ? l : r;
            const float in = x[i];
            float v = s.drive > 0.0f ? fastTanh (in * driveIn) * driveOut : in;
            auto& st = filterState[ch];
            if (s.slope == 1)
            {
                st.a.tick (v, g, 1.414f);
                v = high ? st.a.hp : st.a.lp;
            }
            st.b.tick (v, g, k);
            v = high ? st.b.hp : st.b.lp;
            x[i] = in + s.mix * (v - in);
        }
    }
}

// ---------------------------------------------------------------------------
// EQ
// ---------------------------------------------------------------------------
void FxRack::runEq (float* l, float* r, int n, const Eq& s)
{
    const bool changed = ! eqValid || s.lowCutHz != eqCached.lowCutHz || s.lowDb != eqCached.lowDb || s.midDb != eqCached.midDb
                      || s.highDb != eqCached.highDb || s.midHz != eqCached.midHz || s.midQ != eqCached.midQ;
    if (changed)
    {
        auto set = [] (Biquad& q, double b0, double b1, double b2, double a0, double a1, double a2)
        {
            q.b0 = (float) (b0 / a0);
            q.b1 = (float) (b1 / a0);
            q.b2 = (float) (b2 / a0);
            q.a1 = (float) (a1 / a0);
            q.a2 = (float) (a2 / a0);
        };
        const double sr = sampleRate;
        auto clampHz = [sr] (double f) { return std::clamp (f, 10.0, sr * 0.45); };

        {
            const double w0 = 2.0 * pi * clampHz (s.lowCutHz) / sr, cs = std::cos (w0), alpha = std::sin (w0) / (2.0 * 0.7071);
            set (eqCut1, (1 + cs) / 2, -(1 + cs), (1 + cs) / 2, 1 + alpha, -2 * cs, 1 - alpha);
            eqCut2.b0 = eqCut1.b0; eqCut2.b1 = eqCut1.b1; eqCut2.b2 = eqCut1.b2; eqCut2.a1 = eqCut1.a1; eqCut2.a2 = eqCut1.a2;
        }
        {
            const double A = std::pow (10.0, s.lowDb / 40.0), w0 = 2.0 * pi * clampHz (100.0) / sr, cs = std::cos (w0);
            const double alpha = std::sin (w0) / 2.0 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * alpha;
            set (eqLow, A * ((A + 1) - (A - 1) * cs + sa), 2 * A * ((A - 1) - (A + 1) * cs), A * ((A + 1) - (A - 1) * cs - sa),
                 (A + 1) + (A - 1) * cs + sa, -2 * ((A - 1) + (A + 1) * cs), (A + 1) + (A - 1) * cs - sa);
        }
        {
            const double A = std::pow (10.0, s.midDb / 40.0), w0 = 2.0 * pi * clampHz (s.midHz) / sr, cs = std::cos (w0);
            const double alpha = std::sin (w0) / (2.0 * std::max (0.1f, s.midQ));
            set (eqMid, 1 + alpha * A, -2 * cs, 1 - alpha * A, 1 + alpha / A, -2 * cs, 1 - alpha / A);
        }
        {
            const double A = std::pow (10.0, s.highDb / 40.0), w0 = 2.0 * pi * clampHz (8000.0) / sr, cs = std::cos (w0);
            const double alpha = std::sin (w0) / 2.0 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * alpha;
            set (eqHigh, A * ((A + 1) + (A - 1) * cs + sa), -2 * A * ((A - 1) + (A + 1) * cs), A * ((A + 1) + (A - 1) * cs - sa),
                 (A + 1) - (A - 1) * cs + sa, 2 * ((A - 1) - (A + 1) * cs), (A + 1) - (A - 1) * cs - sa);
        }
        eqCached = s;
        eqValid = true;
    }

    const bool cut = s.lowCutHz > 20.5f;
    const float out = dbToGain (s.outDb);
    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = ch == 0 ? l : r;
            float v = x[i];
            if (cut)
                v = eqCut2.run (eqCut1.run (v, ch), ch);
            if (s.lowDb != 0.0f)
                v = eqLow.run (v, ch);
            if (s.midDb != 0.0f)
                v = eqMid.run (v, ch);
            if (s.highDb != 0.0f)
                v = eqHigh.run (v, ch);
            x[i] = v * out;
        }
    }
}

// ---------------------------------------------------------------------------
// HYPER : copies désaccordées étalées en stéréo, le bas reste mono
// ---------------------------------------------------------------------------
void FxRack::runHyper (float* l, float* r, int n, const Hyper& s)
{
    const int voices = std::clamp (s.voices, 2, 7);
    const float depthMs = 0.3f + s.detune * 3.0f;
    const float aMono = hpCoeff (s.monoHz, sampleRate);
    const float norm = 1.0f / std::sqrt ((float) voices);
    float pansL[7], pansR[7], baseMs[7];
    double rates[7];
    for (int v = 0; v < voices; ++v)
    {
        const float pos = (float) v / (float) (voices - 1);   // 0..1
        const float pan = (pos * 2.0f - 1.0f) * s.width;       // -1..1
        const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
        pansL[v] = std::cos (angle);
        pansR[v] = std::sin (angle);
        baseMs[v] = 6.0f + 16.0f * (float) ((v * 5) % voices) / (float) voices;
        rates[v] = (0.11 + 0.23 * v / voices + 0.31 * s.detune) / sampleRate;
    }

    for (int i = 0; i < n; ++i)
    {
        const float dl = l[i], dr = r[i];
        hyperLine[0].push (0.5f * (dl + dr));
        float wl = 0.0f, wr = 0.0f;
        for (int v = 0; v < voices; ++v)
        {
            hyperPhase[v] += rates[v];
            if (hyperPhase[v] >= 1.0)
                hyperPhase[v] -= 1.0;
            const float ms = baseMs[v] + depthMs * 0.5f * (1.0f + std::sin (twoPiF * (float) hyperPhase[v]));
            const float sample = hyperLine[0].read (ms * 0.001f * (float) sampleRate);
            wl += sample * pansL[v];
            wr += sample * pansR[v];
        }
        wl *= norm;
        wr *= norm;

        // Bas du spectre : on garde le son sec, en mono ; au-dessus, les copies.
        const float wetMid = 0.5f * (wl + wr), wetSide = 0.5f * (wl - wr);
        const float dryMid = 0.5f * (dl + dr);
        const float highMid = hyperHp[3].run (hyperHp[2].run (wetMid, aMono), aMono);
        const float highSide = hyperHp[1].run (hyperHp[0].run (wetSide, aMono), aMono);
        const float dryHigh = hyperHp[5].run (hyperHp[4].run (dryMid, aMono), aMono);
        const float lowMid = dryMid - dryHigh;
        const float outL = lowMid + highMid + highSide;
        const float outR = lowMid + highMid - highSide;

        l[i] = dl + s.mix * (outL - dl);
        r[i] = dr + s.mix * (outR - dr);
    }
}

// ---------------------------------------------------------------------------
// MOD : chorus, flanger, phaser
// ---------------------------------------------------------------------------
void FxRack::runMod (float* l, float* r, int n, const Mod& s, const Context& c)
{
    double phase0, inc;
    if (s.sync > 0)
    {
        const double beats = syncBeats[std::clamp (s.sync - 1, 0, 5)];
        phase0 = c.ppq / beats;
        inc = c.bpm / 60.0 / sampleRate / beats;
        modFree = phase0;
    }
    else
    {
        phase0 = modFree;
        inc = s.rateHz / sampleRate;
    }
    modFree = phase0 + inc * n;

    const float spread = s.spread * 0.5f;
    const float fbAmount = s.mode == 0 ? s.feedback * 0.3f : s.feedback * 0.92f;

    for (int i = 0; i < n; ++i)
    {
        const double phase = phase0 + inc * i;
        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = ch == 0 ? l : r;
            const float in = x[i];
            const float lfo = 0.5f * (1.0f + lfoShape (phase + (ch == 1 ? spread : 0.0f), 0));
            float wet;
            if (s.mode == 2)
            {
                // Phaser : 6 passe-tout dont la fréquence glisse de 200 Hz à ~4 kHz.
                const float hz = 200.0f * std::pow (2.0f, s.depth * 4.3f * lfo);
                const float t = (float) std::tan (pi * std::min (0.45 * sampleRate, (double) hz) / sampleRate);
                const float a = (t - 1.0f) / (t + 1.0f);
                float v = in + fbAmount * modFeedback[ch];
                for (auto& st : phaserState[ch])
                {
                    const float y = a * v + st;
                    st = v - a * y;
                    v = y;
                }
                modFeedback[ch] = v;
                wet = v;
            }
            else
            {
                const float ms = s.mode == 0 ? 10.0f + s.depth * 8.0f * lfo : 0.25f + s.depth * 4.5f * lfo;
                wet = modLine[ch].read (ms * 0.001f * (float) sampleRate);
                modLine[ch].push (in + fbAmount * fastTanh (wet));
            }
            x[i] = in + s.mix * (wet - in);
        }
    }
}

// ---------------------------------------------------------------------------
// GRAIN : beat repeat, reverse, tape stop
// ---------------------------------------------------------------------------
void FxRack::runGrain (float* l, float* r, int n, const Grain& s, const Context& c)
{
    const double beatSamples = 60.0 / c.bpm * sampleRate;
    const int maxSegment = grainLine[0].size() / 3;
    const int segment = std::clamp ((int) std::lround (grainBeats[std::clamp (s.size, 0, 3)] * beatSamples), 32, maxSegment);
    const double stopLength = std::max (32.0, stopBeats[std::clamp (s.stop, 0, 4)] * beatSamples);

    bool autoOn = false;
    if (s.autoBars > 0 && c.hasPosition)
    {
        const double period = autoBars[std::clamp (s.autoBars - 1, 0, 3)] * 4.0;
        const double inPeriod = c.ppq - std::floor (c.ppq / period) * period;
        autoOn = inPeriod >= period - 1.0;   // le dernier temps de la période
    }
    const bool want = s.hold || autoOn;
    const double ratio = std::pow (2.0, s.pitchSt / 12.0);
    const float fade = (float) (0.003 * sampleRate);
    const float wetStep = 1.0f / (float) (0.005 * sampleRate);
    const int mode = std::clamp (s.mode, 0, 2);

    auto readAt = [this] (int ch, double absolute)
    {
        const double f = std::floor (absolute);
        const int i0 = (int) f;
        const float frac = (float) (absolute - f);
        const float a = grainLine[ch].at (i0), b = grainLine[ch].at (i0 + 1);
        return a + frac * (b - a);
    };

    for (int i = 0; i < n; ++i)
    {
        const float xl = l[i], xr = r[i];

        if (want && ! grainEngaged)
        {
            grainEngaged = true;
            grainStart = grainLine[0].write;
            grainPos = 0.0;
            grainPass = 0;
            grainLevel = 1.0f;
            grainSpeed = 1.0;
            grainSegment = segment;
        }

        grainWet = want ? std::min (1.0f, grainWet + wetStep) : std::max (0.0f, grainWet - wetStep);
        if (! want && grainWet <= 0.0f)
            grainEngaged = false;

        // On n'écrit plus pendant qu'un morceau capturé se répète.
        const bool writing = ! grainEngaged || mode == 2 || (mode == 0 && grainPass == 0);
        if (writing)
        {
            grainLine[0].push (xl);
            grainLine[1].push (xr);
        }

        float gl = xl, gr = xr;
        if (grainEngaged)
        {
            const double seg = (double) grainSegment;
            if (mode == 2)
            {
                // Tape stop : la lecture ralentit jusqu'à l'arrêt.
                const double at = (double) grainStart - 1.0 + grainPos;
                const float level = (float) std::min (1.0, grainSpeed * 6.0);
                gl = readAt (0, at) * level;
                gr = readAt (1, at) * level;
                grainPos += grainSpeed;
                grainSpeed = std::max (0.0, grainSpeed - 1.0 / stopLength);
            }
            else if (mode == 0 && grainPass == 0)
            {
                // Premier passage : on enregistre le morceau en le laissant passer.
                grainPos += 1.0;
                if (grainPos >= seg)
                {
                    grainPos = 0.0;
                    grainPass = 1;
                }
            }
            else
            {
                const float window = std::min ({ 1.0f, (float) grainPos / fade, (float) (seg - grainPos) / fade });
                const double at = mode == 0 ? (double) grainStart + grainPos : (double) grainStart - 1.0 - grainPos;
                gl = readAt (0, at) * window * grainLevel;
                gr = readAt (1, at) * window * grainLevel;
                grainPos += ratio;
                if (grainPos >= seg)
                {
                    grainPos -= seg;
                    ++grainPass;
                    grainLevel *= 1.0f - s.decay;
                }
            }
        }

        const float w = grainWet * s.mix;
        l[i] = xl + w * (gl - xl);
        r[i] = xr + w * (gr - xr);
    }
}

// ---------------------------------------------------------------------------
// SHIFT : décalage de fréquence (Hilbert) ou modulation en anneau
// ---------------------------------------------------------------------------
void FxRack::runShift (float* l, float* r, int n, const Shift& s)
{
    auto allpass = [] (Allpass& st, float coeff, float x)
    {
        const float y = coeff * coeff * (x + st.y2) - st.x2;
        st.x2 = st.x1;
        st.x1 = x;
        st.y2 = st.y1;
        st.y1 = y;
        return y;
    };

    const float fb = s.feedback * 0.9f;
    for (int ch = 0; ch < 2; ++ch)
    {
        float* x = ch == 0 ? l : r;
        auto& st = hilbert[ch];
        const double hz = s.freqHz + (ch == 0 ? -0.5 : 0.5) * s.spreadHz;
        const double inc = 2.0 * pi * hz / sampleRate;
        double& phase = shiftPhase[ch];
        for (int i = 0; i < n; ++i)
        {
            const float in = x[i];
            float y;
            if (s.mode == 1)
                y = in * (float) std::sin (phase);
            else
            {
                const float v = in + fb * st.feedback;
                float a = v, b = v;
                for (int k = 0; k < 4; ++k)
                {
                    a = allpass (st.a[k], hilbertA[k], a);
                    b = allpass (st.b[k], hilbertB[k], b);
                }
                const float re = st.delayed;
                st.delayed = a;
                y = re * (float) std::cos (phase) + b * (float) std::sin (phase);
                st.feedback = fastTanh (y);
            }
            phase += inc;
            if (phase > pi)
                phase -= 2.0 * pi;
            else if (phase < -pi)
                phase += 2.0 * pi;
            x[i] = in + s.mix * (y - in);
        }
    }
}

// ---------------------------------------------------------------------------
// DELAY : dub, ping-pong, filtré et saturé dans la boucle
// ---------------------------------------------------------------------------
void FxRack::runDelay (float* l, float* r, int n, const Delay& s, const Context& c)
{
    const double beats = delayBeats[std::clamp (s.time, 0, 7)];
    const float target = (float) std::clamp (beats * 60.0 / c.bpm * sampleRate, 8.0, (double) delayLine[0].size() - 8.0);
    if (delaySamples < 0.0f)
        delaySamples = target;
    const float glide = smoothing (0.12, sampleRate);   // changement de temps : glissé façon bande
    const float gHp = tptG (s.hpHz, sampleRate), gLp = tptG (s.lpHz, sampleRate);
    const float att = smoothing (0.005, sampleRate), rel = smoothing (0.200, sampleRate);
    float dryGain, wetGain;
    sendLaw (s.mix, dryGain, wetGain);
    const float fb = std::clamp (s.feedback, 0.0f, 1.1f);

    auto loop = [&] (int ch, float v)
    {
        v *= fb;
        delayHp[ch].tick (v, gHp, 1.414f);
        delayLp[ch].tick (delayHp[ch].hp, gLp, 1.414f);
        v = delayLp[ch].lp;
        v = (1.0f - s.sat) * v + s.sat * fastTanh (v * 2.0f) * 0.6f;
        return 1.5f * fastTanh (v / 1.5f);   // garde-fou : l'auto-oscillation reste tenue
    };

    for (int i = 0; i < n; ++i)
    {
        delaySamples += glide * (target - delaySamples);
        const float xl = l[i], xr = r[i];
        const float level = std::max (std::abs (xl), std::abs (xr));
        delayEnv += (level > delayEnv ? att : rel) * (level - delayEnv);

        float dl = delayLine[0].read (delaySamples);
        float dr = delayLine[1].read (delaySamples);
        const float vl = loop (0, dl), vr = loop (1, dr);

        switch (s.mode)
        {
            case 0:   // stéréo
                delayLine[0].push (xl + vl);
                delayLine[1].push (xr + vr);
                break;
            case 2:   // mono
            {
                const float m = 0.5f * (xl + xr) + vl;
                delayLine[0].push (m);
                delayLine[1].push (m);
                dr = dl;
                break;
            }
            default:  // ping-pong : l'entrée part à gauche et rebondit
                delayLine[0].push (0.5f * (xl + xr) + vr);
                delayLine[1].push (vl);
                break;
        }

        const float duck = 1.0f - s.duck * std::min (1.0f, delayEnv * 3.0f);
        l[i] = xl * dryGain + dl * wetGain * duck;
        r[i] = xr * dryGain + dr * wetGain * duck;
    }
}

// ---------------------------------------------------------------------------
// REVERB : réseau de 8 lignes à retard, sombre et modulé
// ---------------------------------------------------------------------------
void FxRack::runReverb (float* l, float* r, int n, const Reverb& s)
{
    const float scale = 0.4f + std::clamp (s.size, 0.0f, 1.0f) * (maxReverbScale - 0.4f);
    float lengths[fdnSize], gains[fdnSize];
    const float decay = std::max (0.1f, s.decayS);
    for (int i = 0; i < fdnSize; ++i)
    {
        lengths[i] = fdnMs[i] * 0.001f * scale * (float) sampleRate;
        gains[i] = std::pow (10.0f, -3.0f * lengths[i] / (decay * (float) sampleRate));
    }
    const float dampA = 0.05f + s.damp * 0.85f;
    const float modSamples = s.mod * 0.0012f * (float) sampleRate;
    const float pre = std::max (1.0f, s.predelayMs * 0.001f * (float) sampleRate);
    const float aCut = hpCoeff (s.lowCutHz, sampleRate);
    float diffLen[4];
    for (int i = 0; i < 4; ++i)
        diffLen[i] = std::max (1.0f, diffuserMs[i] * 0.001f * (float) sampleRate);
    const float att = smoothing (0.005, sampleRate), rel = smoothing (0.300, sampleRate);
    float dryGain, wetGain;
    sendLaw (s.mix, dryGain, wetGain);
    const double lfoInc = 1.0 / sampleRate;

    for (int i = 0; i < n; ++i)
    {
        const float xl = l[i], xr = r[i];
        const float level = std::max (std::abs (xl), std::abs (xr));
        reverbEnv += (level > reverbEnv ? att : rel) * (level - reverbEnv);

        predelay[0].push (0.5f * (xl + xr));
        float in = predelay[0].read (pre);
        in = reverbCut[0][1].run (reverbCut[0][0].run (in, aCut), aCut);
        for (int d = 0; d < 4; ++d)
        {
            const float delayed = diffuser[d].read (diffLen[d]);
            const float y = -0.62f * in + delayed;
            diffuser[d].push (in + 0.62f * y);
            in = y;
        }

        reverbLfo += lfoInc;
        if (reverbLfo > 1000.0)
            reverbLfo -= 1000.0;

        float outs[fdnSize];
        float sum = 0.0f;
        for (int k = 0; k < fdnSize; ++k)
        {
            const float m = modSamples * std::sin (twoPiF * (float) reverbLfo * (0.13f + 0.071f * (float) k) + (float) k);
            const float o = fdn[k].read (lengths[k] + m + modSamples + 1.0f);
            fdnDamp[k] += (1.0f - dampA) * (o - fdnDamp[k]);
            outs[k] = fdnDamp[k] * gains[k];
            sum += outs[k];
        }
        const float house = sum * (2.0f / (float) fdnSize);
        for (int k = 0; k < fdnSize; ++k)
            fdn[k].push (outs[k] - house + in * ((k & 1) ? -0.35f : 0.35f));

        const float wl = 0.5f * (outs[0] - outs[2] + outs[4] - outs[6]);
        const float wr = 0.5f * (outs[1] - outs[3] + outs[5] - outs[7]);
        const float duck = 1.0f - s.duck * std::min (1.0f, reverbEnv * 3.0f);
        l[i] = xl * dryGain + wl * wetGain * duck;
        r[i] = xr * dryGain + wr * wetGain * duck;
    }
}
} // namespace cmdr::dsp
