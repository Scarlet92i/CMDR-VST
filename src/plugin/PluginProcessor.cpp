#include "PluginProcessor.h"
#include "../ui/PluginEditor.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace cmdr
{
namespace
{
    // Version du format de sauvegarde : permet d'ouvrir les anciens projets
    // avec les versions suivantes du plugin.
    constexpr int stateFormatVersion = 1;

    juce::String unitLabel (Unit u)
    {
        switch (u)
        {
            case Unit::percent: return "%";
            case Unit::hertz: return "Hz";
            case Unit::milliseconds: return "ms";
            case Unit::decibels: return "dB";
            case Unit::semitones: return "st";
            case Unit::choice:
            case Unit::none: break;
        }
        return {};
    }
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout CmdrProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (const auto& module : allModules())
    {
        for (const auto& spec : module.params)
        {
            const juce::ParameterID id { spec.id, 1 };
            const auto name = "/" + module.name + " " + spec.key;

            if (spec.isChoice())
            {
                juce::StringArray choices;
                for (const auto& c : spec.choices)
                    choices.add (c);
                layout.add (std::make_unique<juce::AudioParameterChoice> (id, name, choices, (int) spec.def));
                continue;
            }

            // Même courbe que les potards ASCII : fréquences et durées en logarithmique.
            const auto copy = spec;
            juce::NormalisableRange<float> range (
                spec.min, spec.max,
                [copy] (float, float, float n) { return copy.fromNormalised (n); },
                [copy] (float, float, float v) { return copy.toNormalised (v); });

            layout.add (std::make_unique<juce::AudioParameterFloat> (
                id, name, range, spec.def,
                juce::AudioParameterFloatAttributes()
                    .withLabel (unitLabel (spec.unit))
                    .withStringFromValueFunction ([copy] (float v, int) { return juce::String (formatValue (copy, v)); })));
        }
    }

    return layout;
}

CmdrProcessor::CmdrProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "CMDR", createLayout())
{
    for (const auto& module : allModules())
        for (const auto& spec : module.params)
            rawValues[spec.id] = state.getRawParameterValue (spec.id);

    engine.artLookup = [this] (const std::string& name) { return art.find (name); };
    engine.artNames = [this] { return art.names(); };
}

float CmdrProcessor::value (const std::string& id) const
{
    return rawValues.at (id)->load();
}

float CmdrProcessor::Store::get (const std::string& id) const
{
    return owner.value (id);
}

void CmdrProcessor::Store::set (const std::string& id, float v)
{
    if (auto* param = owner.state.getParameter (id))
    {
        // Notifie Ableton pour que le changement s'enregistre en automation.
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 (v));
        param->endChangeGesture();
    }
}

bool CmdrProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void CmdrProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    tone.prepare (sampleRate);
    sherm.prepare (sampleRate);
    kick.prepare (sampleRate);
    scratch.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    kickBuffer.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    kickRight.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    limiterEnvelope = 0.0f;
    // Relâche du limiteur : environ 80 ms.
    limiterRelease = (float) std::exp (-1.0 / (0.080 * sampleRate));
    loadMeasurer.reset (sampleRate, samplesPerBlock);
}

void CmdrProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::AudioProcessLoadMeasurer::ScopedTimer timer (loadMeasurer, buffer.getNumSamples());

    dsp::Sherm::Transport transport;
    if (auto* head = getPlayHead())
    {
        if (const auto position = head->getPosition())
        {
            if (const auto bpm = position->getBpm())
            {
                hostBpm.store (*bpm);
                transport.bpm = *bpm;
            }
            if (const auto ppq = position->getPpqPosition())
            {
                transport.ppq = *ppq;
                transport.hasPosition = position->getIsPlaying();
            }
            hostPlaying.store (position->getIsPlaying());
        }
    }

    buffer.clear();

    // /stop : plus aucun nouveau son (séquenceur et notes MIDI ignorés),
    // les sons en cours finissent naturellement. /play relance.
    const bool paused = engine.paused.load();
    if (paused)
        midi.clear();

    ToneSynth::Settings toneSettings;
    toneSettings.wave = (int) std::lround (value ("tone.wave"));
    toneSettings.levelDb = value ("tone.level");
    toneSettings.attackMs = value ("tone.attack");
    toneSettings.releaseMs = value ("tone.release");
    toneSettings.tuneSemitones = value ("tone.tune");
    tone.render (buffer, midi, toneSettings);

    const int n = buffer.getNumSamples();

    // /kick : séquenceur interne (pas de 1/16 calés sur Ableton) et/ou notes MIDI.
    dsp::Kick::Hit hits[80];
    int numHits = 0;
    const int playMode = (int) std::lround (value ("kick.play")); // 0 int, 1 ext, 2 mix
    const int steps = std::array<int, 4> { 8, 16, 32, 64 }[(size_t) juce::jlimit (0, 3, (int) std::lround (value ("kick.steps")))];
    int currentStep = -1;

    if (! paused && playMode != 1 && transport.hasPosition && transport.bpm > 0.0)
    {
        const double samplesPerStep = getSampleRate() * 60.0 / transport.bpm * 0.25;
        const double startStep = transport.ppq * 4.0;
        const double endStep = startStep + (double) n / samplesPerStep;
        currentStep = (int) (((long long) std::floor (startStep)) % steps);

        for (auto k = (long long) std::ceil (startStep - 1.0e-9); (double) k < endStep && numHits < 64; ++k)
        {
            const int step = (int) (((k % steps) + steps) % steps);
            const auto cell = engine.kickPattern.get (step);
            if (cell == StepPattern::off)
                continue;
            const int offset = juce::jlimit (0, n - 1, (int) std::lround (((double) k - startStep) * samplesPerStep));
            hits[numHits++] = { offset, cell == StepPattern::accent ? 1.0f : 0.8f };
        }
    }
    kickStep.store (currentStep);

    if (playMode != 0)
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn() && numHits < 80)
                hits[numHits++] = { metadata.samplePosition, metadata.getMessage().getFloatVelocity() };

    std::sort (hits, hits + numHits, [] (const auto& a, const auto& b) { return a.offset < b.offset; });

    dsp::Kick::Settings ks;
    ks.pitchHz = value ("kick.pitch");
    ks.sweepSt = value ("kick.sweep");
    ks.bendMs = value ("kick.bend");
    ks.decayMs = value ("kick.decay");
    ks.click = value ("kick.click") * 0.01f;
    ks.tone = value ("kick.tone") * 0.01f;
    ks.drive = value ("kick.drive") * 0.01f;
    ks.dist = (dsp::Kick::Dist) juce::jlimit (0, 2, (int) std::lround (value ("kick.dist")));
    ks.lowHz = value ("kick.low");
    ks.levelDb = value ("kick.level");

    if ((int) kickBuffer.size() < n)
        kickBuffer.resize ((size_t) n);
    std::fill (kickBuffer.begin(), kickBuffer.begin() + n, 0.0f);
    kick.render (kickBuffer.data(), n, ks, hits, numHits);

    // /sherm in : all = tout passe dans /sherm, kick = seulement le kick,
    // tone = seulement le son joué au MIDI. Le reste est ajouté sans traitement.
    const int shermInput = juce::jlimit (0, 2, (int) std::lround (value ("sherm.in")));
    auto addKick = [&] { for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.addFrom (ch, 0, kickBuffer.data(), n); };
    if (shermInput == 0)
        addKick();

    // Enveloppe de /sherm relancée par les notes et/ou les coups de kick qui y passent.
    int triggers[96];
    int numTriggers = 0;
    if (shermInput != 1)
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn() && numTriggers < 96)
                triggers[numTriggers++] = metadata.samplePosition;
    if (shermInput != 2)
        for (int h = 0; h < numHits && numTriggers < 96; ++h)
            triggers[numTriggers++] = hits[h].offset;
    std::sort (triggers, triggers + numTriggers);

    const auto mode = [] (float v) { return (dsp::Sherm::Mode) juce::jlimit (0, 3, (int) std::lround (v)); };
    dsp::Sherm::Settings sh;
    sh.drive = value ("sherm.drive") * 0.01f;
    sh.fold = value ("sherm.fold") * 0.01f;
    sh.ring = value ("sherm.ring") * 0.01f;
    sh.crush = value ("sherm.crush") * 0.01f;
    sh.feedback = value ("sherm.feedback") * 0.01f;
    sh.parallel = value ("sherm.route") > 0.5f;
    sh.freq1 = value ("sherm.f1");
    sh.reso1 = value ("sherm.reso1") * 0.01f;
    sh.mode1 = mode (value ("sherm.mode1"));
    sh.freq2 = value ("sherm.f2");
    sh.reso2 = value ("sherm.reso2") * 0.01f;
    sh.mode2 = mode (value ("sherm.mode2"));
    sh.envAmount = value ("sherm.env") * 0.01f;
    sh.trigger = value ("sherm.trig") > 0.5f ? dsp::Sherm::Trigger::input : dsp::Sherm::Trigger::notes;
    sh.attackMs = value ("sherm.attack");
    sh.decayMs = value ("sherm.decay");
    sh.mix = value ("sherm.mix") * 0.01f;
    sh.outDb = value ("sherm.out");
    sh.lfoDepth = value ("sherm.lfo") * 0.01f;
    sh.lfoRateHz = value ("sherm.rate");
    sh.lfoSync = (int) std::lround (value ("sherm.sync"));
    sh.lfoShape = (dsp::Sherm::Shape) juce::jlimit (0, 4, (int) std::lround (value ("sherm.shape")));

    if ((int) scratch.size() < n)
        scratch.resize ((size_t) n);

    if (shermInput == 1)
    {
        // Le kick seul passe dans /sherm, puis rejoint le reste.
        if ((int) kickRight.size() < n)
            kickRight.resize ((size_t) n);
        std::copy (kickBuffer.begin(), kickBuffer.begin() + n, kickRight.begin());
        sherm.process (kickBuffer.data(), kickRight.data(), n, sh, transport, triggers, numTriggers);
        buffer.addFrom (0, 0, kickBuffer.data(), n);
        if (buffer.getNumChannels() > 1)
            buffer.addFrom (1, 0, kickRight.data(), n);
    }
    else
    {
        float* left = buffer.getWritePointer (0);
        float* right = scratch.data();
        if (buffer.getNumChannels() > 1)
            right = buffer.getWritePointer (1);
        else
            std::copy (left, left + n, scratch.begin());
        sherm.process (left, right, n, sh, transport, triggers, numTriggers);
        if (shermInput == 2)
            addKick();
    }

    buffer.applyGain (juce::Decibels::decibelsToGain (value ("out.gain"), -60.0f));

    // Pause : fondu de 20 ms vers le silence, et retour en douceur avec /play.
    const float pauseTarget = paused ? 0.0f : 1.0f;
    if (pauseGain != pauseTarget || pauseTarget == 0.0f)
    {
        const float step = 1.0f / (0.020f * (float) getSampleRate());
        for (int i = 0; i < n; ++i)
        {
            pauseGain = pauseTarget > pauseGain ? std::min (pauseTarget, pauseGain + step) : std::max (pauseTarget, pauseGain - step);
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * pauseGain);
        }
    }

    // Limiteur de sécurité : attaque instantanée, sans latence. Rien ne sort
    // au-dessus de -0,3 dB, pour protéger les oreilles et le système son.
    if (value ("out.limit") > 0.5f)
    {
        constexpr float ceiling = 0.966f;
        const int channels = buffer.getNumChannels();
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                peak = std::max (peak, std::abs (buffer.getSample (ch, i)));

            limiterEnvelope = std::max (peak, limiterEnvelope * limiterRelease);
            if (limiterEnvelope > ceiling)
            {
                const float g = ceiling / limiterEnvelope;
                for (int ch = 0; ch < channels; ++ch)
                    buffer.setSample (ch, i, buffer.getSample (ch, i) * g);
            }
        }
    }

    for (int ch = 0; ch < 2; ++ch)
    {
        const int source = std::min (ch, buffer.getNumChannels() - 1);
        levels.peak[ch].store (std::max (levels.peak[ch].load(), buffer.getMagnitude (source, 0, buffer.getNumSamples())));
        levels.rms[ch].store (buffer.getRMSLevel (source, 0, buffer.getNumSamples()));
    }
}

HostInfo CmdrProcessor::getHostInfo() const
{
    HostInfo info;
    info.bpm = hostBpm.load();
    info.playing = hostPlaying.load();
    info.cpuPercent = (float) (loadMeasurer.getLoadAsPercentage());
    info.kickStep = kickStep.load();
    info.paused = engine.paused.load();
    return info;
}

juce::AudioProcessorEditor* CmdrProcessor::createEditor()
{
    return new CmdrEditor (*this);
}

void CmdrProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    tree.setProperty ("formatVersion", stateFormatVersion, nullptr);
    tree.setProperty ("pluginVersion", juce::String (versionString), nullptr);
    tree.setProperty ("theme", juce::String (engine.settings.theme), nullptr);
    tree.setProperty ("zoom", engine.settings.zoom, nullptr);
    tree.setProperty ("name", juce::String (engine.settings.name), nullptr);
    tree.setProperty ("kickPattern", juce::String (engine.kickPattern.toString (StepPattern::maxSteps)), nullptr);

    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void CmdrProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()))
        return;

    auto tree = juce::ValueTree::fromXml (*xml);

    // Les réglages inconnus (retirés dans une version plus récente) sont
    // ignorés, les nouveaux gardent leur valeur de départ.
    state.replaceState (tree);

    // Les projets v0.1 enregistraient le thème en français.
    auto theme = tree.getProperty ("theme", "green").toString();
    if (theme == "vert") theme = "green";
    if (theme == "ambre") theme = "amber";
    engine.settings.theme = theme.toStdString();
    engine.settings.zoom = juce::jlimit (100, 200, (int) tree.getProperty ("zoom", 100));
    engine.settings.name = tree.getProperty ("name", "CMDR-1").toString().toStdString();
    if (tree.hasProperty ("kickPattern"))
        engine.kickPattern.parse (tree.getProperty ("kickPattern").toString().toStdString());
}
} // namespace cmdr

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new cmdr::CmdrProcessor();
}
