// Le plugin vu par Ableton : réglages automatisables, traitement du son,
// sauvegarde dans le projet.
#pragma once

#include "../core/Engine.h"
#include "ToneSynth.h"
#include "../dsp/Arp.h"
#include "../dsp/Bass.h"
#include "../dsp/FxRack.h"
#include "../dsp/Kick.h"
#include "../dsp/Perc.h"
#include "../dsp/Sherm.h"
#include "../ui/AsciiArt.h"

#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include <unordered_map>
#include <vector>

// 1 pour la version effet audio « CMDR FX » (même code, cible CMake à part).
#ifndef CMDR_FX_BUILD
 #define CMDR_FX_BUILD 0
#endif

namespace cmdr
{
class CmdrProcessor : public juce::AudioProcessor
{
public:
    CmdrProcessor();
    ~CmdrProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return CMDR_FX_BUILD ? "CMDR FX" : "CMDR"; }
    bool acceptsMidi() const override { return ! CMDR_FX_BUILD; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    Engine& getEngine() { return engine; }
    AsciiArtLibrary& getArt() { return art; }
    juce::AudioProcessorValueTreeState& getState() { return state; }

    // Niveaux de sortie du dernier bloc, lus par l'interface.
    struct Levels
    {
        std::atomic<float> peak[2] { 0.0f, 0.0f };
        std::atomic<float> rms[2] { 0.0f, 0.0f };
    };
    Levels levels;

    // Son envoyé à la fenêtre /monit.
    MonitorTap monitorTap;

    HostInfo getHostInfo() const;

private:
    // Relie le moteur de commandes aux paramètres d'Ableton.
    class Store : public ParamStore
    {
    public:
        explicit Store (CmdrProcessor& p) : owner (p) {}
        float get (const std::string& id) const override;
        void set (const std::string& id, float value) override;

    private:
        CmdrProcessor& owner;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    dsp::Sherm::Settings shermSettings() const;
    dsp::FxRack::Settings fxSettings() const;
    void processRack (juce::AudioBuffer<float>& buffer, const dsp::FxRack::Settings& settings, const dsp::FxRack::Transport& transport);
    void processEffect (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const dsp::Sherm::Transport& transport);
    void finishBlock (juce::AudioBuffer<float>& buffer, const dsp::Sherm::Transport& transport, bool paused);
    float value (const std::string& id) const;

    juce::AudioProcessorValueTreeState state;
    AsciiArtLibrary art;
    Store store { *this };
    Engine engine { store };

    std::unordered_map<std::string, std::atomic<float>*> rawValues;
    ToneSynth tone;
    dsp::Kick kick;
    std::vector<float> kickBuffer, bassBuffer;
    dsp::Bass bass;
    std::atomic<int> bassStep { -1 };
    dsp::Perc perc;
    dsp::Perc::Settings percSettings;
    std::vector<float> percLeft, percRight;
    std::atomic<int> percStep { -1 };
    dsp::Arp arp;
    std::vector<float> arpLeft, arpRight, scratchRight;
    std::atomic<int> arpStep { -1 };
    std::array<bool, 128> heldNotes {};   // notes MIDI tenues (pour /arp ext|mix)
    std::atomic<int> kickStep { -1 };
    dsp::Sherm sherm;
    dsp::FxRack fxRack;
    std::vector<float> fxLeft, fxRight;
    std::vector<float> scratch;
    float limiterEnvelope = 0.0f;
    float pauseGain = 1.0f;
    float limiterRelease = 0.999f;

    juce::AudioProcessLoadMeasurer loadMeasurer;
    std::atomic<double> hostBpm { 0.0 };
    std::atomic<bool> hostPlaying { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CmdrProcessor)
};
} // namespace cmdr
