#include "ToneSynth.h"

#include <cmath>

namespace cmdr
{
namespace
{
    // Correction PolyBLEP : retire l'essentiel du repliement (aliasing) des
    // formes d'onde à angles vifs, pour presque rien en calcul.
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
} // namespace

void ToneSynth::prepare (double newSampleRate)
{
    sampleRate = newSampleRate;
    reset();
}

void ToneSynth::reset()
{
    for (auto& v : voices)
        v = Voice {};
}

void ToneSynth::noteOn (int note, float velocity)
{
    // Réutilise la voix de la même note, sinon une libre, sinon la plus ancienne.
    Voice* target = nullptr;
    for (auto& v : voices)
        if (v.active && v.note == note)
            target = &v;

    if (target == nullptr)
        for (auto& v : voices)
            if (! v.active)
            {
                target = &v;
                break;
            }

    if (target == nullptr)
    {
        target = &voices[0];
        for (auto& v : voices)
            if (v.age < target->age)
                target = &v;
    }

    const bool sameNote = target->active && target->note == note;
    target->note = note;
    target->velocity = velocity;
    target->releasing = false;
    target->active = true;
    target->age = ++counter;
    if (! sameNote)
    {
        target->phase = 0.0;
        target->env = 0.0f;
    }
}

void ToneSynth::noteOff (int note)
{
    for (auto& v : voices)
        if (v.active && v.note == note)
            v.releasing = true;
}

void ToneSynth::render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const Settings& settings)
{
    int position = 0;
    const int total = buffer.getNumSamples();

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();
        const int when = juce::jlimit (0, total, metadata.samplePosition);

        renderVoices (buffer, position, when - position, settings);
        position = when;

        if (message.isNoteOn())
            noteOn (message.getNoteNumber(), message.getFloatVelocity());
        else if (message.isNoteOff())
            noteOff (message.getNoteNumber());
        else if (message.isAllNotesOff() || message.isAllSoundOff())
            reset();
    }

    renderVoices (buffer, position, total - position, settings);
}

void ToneSynth::renderVoices (juce::AudioBuffer<float>& buffer, int start, int count, const Settings& settings)
{
    if (count <= 0)
        return;

    const float gain = juce::Decibels::decibelsToGain (settings.levelDb, -60.0f);
    const float attackStep = 1.0f / (float) std::max (1.0, settings.attackMs * 0.001 * sampleRate);
    const float releaseCoeff = (float) std::exp (-1.0 / std::max (1.0, settings.releaseMs * 0.001 * sampleRate / 4.6));
    const int channels = buffer.getNumChannels();

    for (auto& v : voices)
    {
        if (! v.active)
            continue;

        const double freq = 440.0 * std::pow (2.0, (v.note - 69 + settings.tuneSemitones) / 12.0);
        const double dt = std::min (0.45, freq / sampleRate);

        for (int i = start; i < start + count; ++i)
        {
            if (v.releasing)
            {
                v.env *= releaseCoeff;
                if (v.env < 1.0e-4f)
                {
                    v.active = false;
                    break;
                }
            }
            else if (v.env < 1.0f)
            {
                v.env = std::min (1.0f, v.env + attackStep);
            }

            float sample = 0.0f;
            switch (settings.wave)
            {
                case 0: sample = (float) std::sin (v.phase * juce::MathConstants<double>::twoPi); break;
                case 2:
                {
                    sample = v.phase < 0.5 ? 1.0f : -1.0f;
                    sample += polyBlep (v.phase, dt);
                    sample -= polyBlep (std::fmod (v.phase + 0.5, 1.0), dt);
                    sample *= 0.7f;
                    break;
                }
                default:
                    sample = (float) (2.0 * v.phase - 1.0) - polyBlep (v.phase, dt);
                    sample *= 0.7f;
                    break;
            }

            v.phase += dt;
            if (v.phase >= 1.0)
                v.phase -= 1.0;

            const float out = sample * v.env * v.velocity * gain;
            for (int ch = 0; ch < channels; ++ch)
                buffer.addSample (ch, i, out);
        }
    }
}
} // namespace cmdr
