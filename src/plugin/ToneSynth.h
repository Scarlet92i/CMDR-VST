// Son de test des fondations : petit synthé polyphonique (sinus, dent de
// scie, carré) qui vérifie que le MIDI entre et que le son sort.
// Il sera remplacé par les vrais modules.
#pragma once

#include <array>
#include <juce_audio_basics/juce_audio_basics.h>

namespace cmdr
{
class ToneSynth
{
public:
    struct Settings
    {
        int wave = 1;          // 0 sinus, 1 dent de scie, 2 carré
        float levelDb = -12.0f;
        float attackMs = 5.0f;
        float releaseMs = 200.0f;
        float tuneSemitones = 0.0f;
    };

    void prepare (double sampleRate);
    void reset();

    // Ajoute le son des notes à `buffer` (qui doit être à zéro avant).
    void render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, const Settings& settings);

private:
    struct Voice
    {
        int note = -1;
        float velocity = 0.0f;
        double phase = 0.0;
        float env = 0.0f;
        bool releasing = false;
        bool active = false;
        uint64_t age = 0;
    };

    void noteOn (int note, float velocity);
    void noteOff (int note);
    void renderVoices (juce::AudioBuffer<float>& buffer, int start, int count, const Settings& settings);

    std::array<Voice, 8> voices {};
    double sampleRate = 44100.0;
    uint64_t counter = 0;
};
} // namespace cmdr
