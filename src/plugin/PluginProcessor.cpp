#include "PluginProcessor.h"
#include "../core/ArpNotes.h"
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
    : AudioProcessor (CMDR_FX_BUILD ? BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                    : BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "CMDR", createLayout())
{
    for (const auto& module : allModules())
        for (const auto& spec : module.params)
            rawValues[spec.id] = state.getRawParameterValue (spec.id);

    engine.settings.fxOnly = CMDR_FX_BUILD != 0;
    if (CMDR_FX_BUILD)
        engine.settings.name = "CMDR-FX";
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
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
   #if CMDR_FX_BUILD
    const auto in = layouts.getMainInputChannelSet();
    return in == out || (in == juce::AudioChannelSet::mono() && out == juce::AudioChannelSet::stereo());
   #else
    return true;
   #endif
}

void CmdrProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    tone.prepare (sampleRate);
    sherm.prepare (sampleRate);
    fxRack.prepare (sampleRate);
    fxLeft.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    fxRight.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    kick.prepare (sampleRate);
    scratch.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    kickBuffer.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    bassBuffer.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    bass.prepare (sampleRate);
    perc.prepare (sampleRate);
    arp.prepare (sampleRate);
    arpLeft.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    arpRight.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    scratchRight.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    heldNotes.fill (false);
    percLeft.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
    percRight.assign ((size_t) std::max (1, samplesPerBlock), 0.0f);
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

#if CMDR_FX_BUILD
    // CMDR FX : l'audio de la piste entre, passe dans /sherm puis dans le rack /fx.
    processEffect (buffer, midi, transport);
    return;
#endif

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

    // Séquenceurs internes : pas de 1/16 calés sur la position d'Ableton.
    static constexpr std::array<int, 4> stepCounts { 8, 16, 32, 64 };
    auto stepsOf = [this] (const char* id) { return stepCounts[(size_t) juce::jlimit (0, 3, (int) std::lround (value (id)))]; };
    const int kickSteps = stepsOf ("kick.steps");
    const int bassSteps = stepsOf ("bass.steps");
    const int percSteps = stepsOf ("perc.steps");
    const int percMode = (int) std::lround (value ("perc.play"));
    const double swing = value ("perc.swing") * 0.01 * 0.5; // retard des pas impairs, en fraction de pas
    const int kickMode = (int) std::lround (value ("kick.play")); // 0 int, 1 ext, 2 mix
    const int bassMode = (int) std::lround (value ("bass.play"));
    const bool bassFollows = value ("bass.follow") > 0.5f;
    const double bpm = transport.bpm > 0.0 ? transport.bpm : 140.0;
    const double samplesPerStep = getSampleRate() * 60.0 / bpm * 0.25;
    const int bassRoot = 12 * ((int) std::lround (value ("bass.oct")) + 1) + (int) std::lround (value ("bass.key"));
    const int bassGate = std::max (1, (int) (samplesPerStep * value ("bass.length") * 0.01));

    dsp::Kick::Hit hits[80];
    int numHits = 0;
    dsp::Bass::Note bassNotes[80];
    int numBassNotes = 0;
    int currentKickStep = -1, currentBassStep = -1, currentPercStep = -1;
    dsp::Perc::Hit percHits[160];
    int numPercHits = 0;

    if (! paused && transport.hasPosition && transport.bpm > 0.0)
    {
        const double startStep = transport.ppq * 4.0;
        const double endStep = startStep + (double) n / samplesPerStep;
        const auto first = (long long) std::floor (startStep);
        currentKickStep = (int) (((first % kickSteps) + kickSteps) % kickSteps);
        currentBassStep = (int) (((first % bassSteps) + bassSteps) % bassSteps);
        currentPercStep = (int) (((first % percSteps) + percSteps) % percSteps);

        // /perc : le swing décale les pas impairs, qui peuvent tomber dans le bloc suivant.
        if (percMode != 1)
        {
            for (auto k = (long long) std::floor (startStep) - 1; (double) k < endStep; ++k)
            {
                const double at = (double) k + ((k & 1) != 0 ? swing : 0.0);
                if (at < startStep || at >= endStep)
                    continue;
                const int offset = juce::jlimit (0, n - 1, (int) std::lround ((at - startStep) * samplesPerStep));
                const int ps = (int) (((k % percSteps) + percSteps) % percSteps);
                for (int lane = 0; lane < Engine::percLanes && numPercHits < 150; ++lane)
                {
                    const auto cell = engine.percPatterns[(size_t) lane].get (ps);
                    if (cell != StepPattern::off)
                        percHits[numPercHits++] = { offset, lane, cell == StepPattern::accent ? 1.0f : 0.75f };
                }
            }
        }

        for (auto k = (long long) std::ceil (startStep - 1.0e-9); (double) k < endStep && numHits < 64; ++k)
        {
            const int offset = juce::jlimit (0, n - 1, (int) std::lround (((double) k - startStep) * samplesPerStep));
            const int ks = (int) (((k % kickSteps) + kickSteps) % kickSteps);
            const int bs = (int) (((k % bassSteps) + bassSteps) % bassSteps);
            const auto kickCell = engine.kickPattern.get (ks);

            if (kickMode != 1 && kickCell != StepPattern::off)
                hits[numHits++] = { offset, kickCell == StepPattern::accent ? 1.0f : 0.8f };

            if (bassMode != 1)
            {
                // « follow » : la basse joue partout où le kick ne joue pas.
                const auto bassCell = bassFollows ? (kickCell == StepPattern::off ? StepPattern::on : StepPattern::off)
                                                  : engine.bassPattern.get (bs);
                if (bassCell != StepPattern::off)
                    bassNotes[numBassNotes++] = { offset, (float) (bassRoot + engine.bassNotes[(size_t) bs].load()),
                                                  bassCell == StepPattern::accent ? 1.0f : 0.8f, bassGate };
            }
        }
    }
    kickStep.store (currentKickStep);
    bassStep.store (currentBassStep);
    percStep.store (currentPercStep);

    for (const auto metadata : midi)
    {
        const auto& msg = metadata.getMessage();
        if (! msg.isNoteOn())
            continue;
        if (kickMode != 0 && numHits < 80)
            hits[numHits++] = { metadata.samplePosition, msg.getFloatVelocity() };
        if (bassMode != 0 && numBassNotes < 80)
            bassNotes[numBassNotes++] = { metadata.samplePosition, (float) msg.getNoteNumber(), msg.getFloatVelocity(), bassGate };
        // /perc en MIDI : C, C#, D, D# (toutes octaves) = metal, ring, tom, clap.
        if (percMode != 0 && numPercHits < 160 && msg.getNoteNumber() % 12 < 4)
            percHits[numPercHits++] = { metadata.samplePosition, msg.getNoteNumber() % 12, msg.getFloatVelocity() };
    }
    std::sort (hits, hits + numHits, [] (const auto& a, const auto& b) { return a.offset < b.offset; });
    std::sort (bassNotes, bassNotes + numBassNotes, [] (const auto& a, const auto& b) { return a.offset < b.offset; });
    std::sort (percHits, percHits + numPercHits, [] (const auto& a, const auto& b) { return a.offset < b.offset; });

    // Notes MIDI tenues (pour /arp ext et mix).
    for (const auto metadata : midi)
    {
        const auto& msg = metadata.getMessage();
        if (msg.isNoteOn())
            heldNotes[(size_t) msg.getNoteNumber()] = true;
        else if (msg.isNoteOff())
            heldNotes[(size_t) msg.getNoteNumber()] = false;
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            heldNotes.fill (false);
    }

    // /arp : pas calés sur Ableton, longueur libre (1 à 16) → le motif se décale
    // sur la mesure. Les notes viennent de l'accord, de /arp notes ou des notes tenues.
    dsp::Arp::Note arpNotesBuf[64];
    int numArpNotes = 0;
    int currentArpStep = -1;
    const int arpMode = (int) std::lround (value ("arp.play")); // 0 int, 1 ext, 2 mix
    if (! paused && transport.hasPosition && transport.bpm > 0.0)
    {
        const int spb = arp::stepsPerBeat ((int) std::lround (value ("arp.rate")));
        const double arpStepSamples = getSampleRate() * 60.0 / bpm / spb;
        const int len = juce::jlimit (1, 16, (int) std::lround (value ("arp.len")) + 1);
        bool played[16];
        for (int i = 0; i < len; ++i)
            played[i] = engine.arpPattern.get (i) != StepPattern::off;

        int lowestHeld = -1, intervals[16], count = 0;
        for (int note = 0; note < 128; ++note)
            if (heldNotes[(size_t) note])
            {
                if (lowestHeld < 0)
                    lowestHeld = note;
                if (count < 16)
                    intervals[count++] = note - lowestHeld;
            }

        const int keyChoice = (int) std::lround (value ("arp.key"));
        const int key = keyChoice == 0 ? (int) std::lround (value ("bass.key")) : keyChoice - 1;
        int root = 12 * ((int) std::lround (value ("arp.oct")) + 2) + key;
        const int chord = (int) std::lround (value ("arp.chord"));
        if (arpMode == 1)
            root = lowestHeld; // ext : on arpège les notes tenues
        else
        {
            if (arpMode == 2 && lowestHeld >= 0)
                root = lowestHeld; // mix : la note tenue transpose l'accord
            if (chord >= 6)
            {
                count = juce::jlimit (1, 16, engine.arpNoteCount.load());
                for (int i = 0; i < count; ++i)
                    intervals[i] = engine.arpNotes[(size_t) i].load();
            }
            else
                count = arp::chordIntervals (chord, intervals);
        }

        const auto dir = (arp::Direction) juce::jlimit (0, 3, (int) std::lround (value ("arp.dir")));
        int seq[arp::maxSequence];
        const int seqLength = arp::sequence (intervals, count, (int) std::lround (value ("arp.range")) + 1, dir, seq);
        const int gate = std::max (1, (int) (arpStepSamples * value ("arp.gate") * 0.01));

        const double startStep = transport.ppq * spb;
        const double endStep = startStep + (double) n / arpStepSamples;
        const auto first = (long long) std::floor (startStep);
        currentArpStep = (int) (((first % len) + len) % len);
        if (root >= 0)
        {
            for (auto k = (long long) std::ceil (startStep - 1.0e-9); (double) k < endStep && numArpNotes < 64; ++k)
            {
                const int cellIndex = (int) (((k % len) + len) % len);
                const auto cell = engine.arpPattern.get (cellIndex);
                if (cell == StepPattern::off)
                    continue;
                const int offset = juce::jlimit (0, n - 1, (int) std::lround (((double) k - startStep) * arpStepSamples));
                const int note = root + arp::noteAt (seq, seqLength, arp::playedBefore (k, played, len), dir);
                arpNotesBuf[numArpNotes++] = { offset, (float) juce::jlimit (0, 127, note),
                                               cell == StepPattern::accent ? 1.0f : 0.8f, gate };
            }
        }
    }
    arpStep.store (currentArpStep);

    // /kick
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

    auto prepareMono = [n] (std::vector<float>& v)
    {
        if ((int) v.size() < n)
            v.resize ((size_t) n);
        std::fill (v.begin(), v.begin() + n, 0.0f);
    };
    prepareMono (kickBuffer);
    kick.render (kickBuffer.data(), n, ks, hits, numHits);

    // /monit : le son choisi part vers la fenêtre (seulement si elle est ouverte).
    const bool monitOn = monitorTap.enabled.load();
    const int monitSource = monitorTap.source.load();
    auto monitPush = [&] (const float* l, const float* r)
    {
        monitorTap.push (l, r, n, getSampleRate(), transport.hasPosition && transport.bpm > 0.0,
                         transport.ppq, getSampleRate() * 60.0 / bpm);
    };
    if (monitOn && monitSource == 1)
        monitPush (kickBuffer.data(), kickBuffer.data());

    // /bass : s'efface sous chaque coup de kick.
    dsp::Bass::Settings bset;
    bset.wave = (dsp::Bass::Wave) juce::jlimit (0, 2, (int) std::lround (value ("bass.wave")));
    bset.cutoffHz = value ("bass.cut");
    bset.reso = value ("bass.reso") * 0.01f;
    bset.envAmount = value ("bass.env") * 0.01f;
    bset.decayMs = value ("bass.decay");
    bset.drive = value ("bass.drive") * 0.01f;
    bset.glideMs = value ("bass.glide");
    bset.duck = value ("bass.duck") * 0.01f;
    bset.levelDb = value ("bass.level");
    int duckOffsets[80];
    for (int h = 0; h < numHits; ++h)
        duckOffsets[h] = hits[h].offset;
    prepareMono (bassBuffer);
    bass.render (bassBuffer.data(), n, bset, bassNotes, numBassNotes, duckOffsets, numHits);
    if (monitOn && monitSource == 2)
        monitPush (bassBuffer.data(), bassBuffer.data());

    // /perc (stéréo).
    static const char* const laneIds[] = { "metal", "ring", "tom", "clap" };
    for (int v = 0; v < dsp::Perc::numVoices; ++v)
    {
        const std::string id = std::string ("perc.") + laneIds[v];
        auto& vs = percSettings.voices[(size_t) v];
        vs.tuneHz = value (id + ".tune");
        vs.decayMs = value (id + ".decay");
        vs.color = value (id + ".color") * 0.01f;
        vs.dirt = value (id + ".dirt") * 0.01f;
        vs.levelDb = value (id + ".level");
        vs.pan = value (id + ".pan") * 0.01f;
    }
    percSettings.drive = value ("perc.drive") * 0.01f;
    percSettings.crush = value ("perc.crush") * 0.01f;
    prepareMono (percLeft);
    prepareMono (percRight);
    perc.render (percLeft.data(), percRight.data(), n, percSettings, percHits, numPercHits);
    if (monitOn && monitSource == 3)
        monitPush (percLeft.data(), percRight.data());

    // /arp (stéréo).
    dsp::Arp::Settings as;
    as.wave = (dsp::Arp::Wave) juce::jlimit (0, 2, (int) std::lround (value ("arp.wave")));
    as.cutoffHz = value ("arp.cut");
    as.reso = value ("arp.reso") * 0.01f;
    as.envAmount = value ("arp.env") * 0.01f;
    as.decayMs = value ("arp.decay");
    as.drive = value ("arp.drive") * 0.01f;
    as.glideMs = value ("arp.glide");
    as.width = value ("arp.width") * 0.01f;
    as.levelDb = value ("arp.level");
    if (transport.hasPosition)
    {
        // sweep : le filtre respire sur 1 à 16 mesures, calé sur le tempo.
        static constexpr double barChoices[] = { 1.0, 2.0, 4.0, 8.0, 16.0 };
        const double bars = barChoices[juce::jlimit (0, 4, (int) std::lround (value ("arp.bars")))];
        as.cutoffOctaves = value ("arp.sweep") * 0.03f
                         * (float) std::sin (juce::MathConstants<double>::twoPi * transport.ppq / (bars * 4.0));
    }
    prepareMono (arpLeft);
    prepareMono (arpRight);
    arp.render (arpLeft.data(), arpRight.data(), n, as, arpNotesBuf, numArpNotes);
    if (monitOn && monitSource == 4)
        monitPush (arpLeft.data(), arpRight.data());

    // /sherm in : all (0), kick (1), tone = notes MIDI (2), bass (3), perc (4), arp (5).
    // /fx in : all (0), kick (1), bass (2), perc (3), arp (4).
    // Ce qui ne passe ni dans /sherm ni dans /fx est ajouté sans traitement.
    const int shermInput = juce::jlimit (0, 5, (int) std::lround (value ("sherm.in")));
    struct Source { const float* left; const float* right; };
    const Source sources[] = { { kickBuffer.data(), kickBuffer.data() }, { bassBuffer.data(), bassBuffer.data() },
                               { percLeft.data(), percRight.data() }, { arpLeft.data(), arpRight.data() } };
    const int single = shermInput == 1 ? 0 : shermInput == 3 ? 1 : shermInput == 4 ? 2 : shermInput == 5 ? 3 : -1;
    const int fxSingle = juce::jlimit (0, 4, (int) std::lround (value ("fx.in"))) - 1;   // -1 = tout
    auto addSource = [&] (int i)
    {
        buffer.addFrom (0, 0, sources[i].left, n);
        if (buffer.getNumChannels() > 1)
            buffer.addFrom (1, 0, sources[i].right, n);
    };
    auto addSourcesExcept = [&] (int a, int b)
    {
        for (int i = 0; i < 4; ++i)
            if (i != a && i != b)
                addSource (i);
    };

    // Enveloppe de /sherm relancée par les déclenchements de ce qui y passe.
    int triggers[256];
    int numTriggers = 0;
    auto addTrigger = [&] (int offset)
    {
        if (numTriggers < 256)
            triggers[numTriggers++] = offset;
    };
    if (shermInput == 0 || shermInput == 2)
        for (const auto metadata : midi)
            if (metadata.getMessage().isNoteOn())
                addTrigger (metadata.samplePosition);
    if (shermInput == 0 || shermInput == 1)
        for (int h = 0; h < numHits; ++h)
            addTrigger (hits[h].offset);
    if (shermInput == 0 || shermInput == 3)
        for (int b = 0; b < numBassNotes; ++b)
            addTrigger (bassNotes[b].offset);
    if (shermInput == 4)
        for (int h = 0; h < numPercHits; ++h)
            addTrigger (percHits[h].offset);
    if (shermInput == 5)
        for (int a = 0; a < numArpNotes; ++a)
            addTrigger (arpNotesBuf[a].offset);
    std::sort (triggers, triggers + numTriggers);

    const auto sh = shermSettings();
    for (auto* v : { &scratch, &scratchRight, &fxLeft, &fxRight })
        if ((int) v->size() < n)
            v->resize ((size_t) n);

    // La source qui passe seule dans /fx est mise à part.
    if (fxSingle >= 0)
    {
        std::copy (sources[fxSingle].left, sources[fxSingle].left + n, fxLeft.begin());
        std::copy (sources[fxSingle].right, sources[fxSingle].right + n, fxRight.begin());
    }

    if (single >= 0)
    {
        if (single == fxSingle)
        {
            // La même source passe dans /sherm puis dans /fx.
            sherm.process (fxLeft.data(), fxRight.data(), n, sh, transport, triggers, numTriggers);
        }
        else
        {
            // Une seule source passe dans /sherm, puis rejoint le reste.
            std::copy (sources[single].left, sources[single].left + n, scratch.begin());
            std::copy (sources[single].right, sources[single].right + n, scratchRight.begin());
            sherm.process (scratch.data(), scratchRight.data(), n, sh, transport, triggers, numTriggers);
            buffer.addFrom (0, 0, scratch.data(), n);
            if (buffer.getNumChannels() > 1)
                buffer.addFrom (1, 0, scratchRight.data(), n);
        }
        addSourcesExcept (single, fxSingle);
    }
    else
    {
        // Tout (ou seulement les notes MIDI de /tone) passe dans /sherm.
        if (shermInput == 0)
            addSourcesExcept (fxSingle, -1);
        float* left = buffer.getWritePointer (0);
        float* right = scratch.data();
        if (buffer.getNumChannels() > 1)
            right = buffer.getWritePointer (1);
        else
            std::copy (left, left + n, scratch.begin());
        sherm.process (left, right, n, sh, transport, triggers, numTriggers);
        if (shermInput == 2)
            addSourcesExcept (fxSingle, -1);
    }

    // /fx : le rack d'effets, sur tout le son ou sur la source choisie.
    const auto fs = fxSettings();
    const dsp::FxRack::Transport fxTransport { transport.bpm, transport.ppq, transport.hasPosition };
    const bool fxOn = fxRack.active (fs);
    if (fxSingle >= 0)
    {
        if (fxOn)
            fxRack.process (fxLeft.data(), fxRight.data(), n, fs, fxTransport);
        buffer.addFrom (0, 0, fxLeft.data(), n);
        if (buffer.getNumChannels() > 1)
            buffer.addFrom (1, 0, fxRight.data(), n);
    }
    else if (fxOn)
        processRack (buffer, fs, fxTransport);
    finishBlock (buffer, transport, paused);
}

void CmdrProcessor::processRack (juce::AudioBuffer<float>& buffer, const dsp::FxRack::Settings& fs, const dsp::FxRack::Transport& t)
{
    const int n = buffer.getNumSamples();
    float* left = buffer.getWritePointer (0);
    if (buffer.getNumChannels() > 1)
    {
        fxRack.process (left, buffer.getWritePointer (1), n, fs, t);
        return;
    }
    if ((int) fxRight.size() < n)
        fxRight.resize ((size_t) n);
    std::copy (left, left + n, fxRight.begin());
    fxRack.process (left, fxRight.data(), n, fs, t);
    for (int i = 0; i < n; ++i)
        left[i] = 0.5f * (left[i] + fxRight[(size_t) i]);
}

dsp::FxRack::Settings CmdrProcessor::fxSettings() const
{
    dsp::FxRack::Settings s;
    auto on = [this] (const char* slot) { return value (std::string ("fx.") + slot + ".on") > 0.5f; };
    auto pc = [this] (const char* id) { return value (id) * 0.01f; };
    auto ch = [this] (const char* id) { return (int) std::lround (value (id)); };

    s.harm.on = on ("harm");
    s.harm.freqHz = value ("fx.harm.freq");
    s.harm.widthOct = value ("fx.harm.width");
    s.harm.harmonic = ch ("fx.harm.harm") + 2;
    s.harm.spread = ch ("fx.harm.spread");
    s.harm.amount = pc ("fx.harm.amount");
    s.harm.sub = pc ("fx.harm.sub");
    s.harm.toneHz = value ("fx.harm.tone");
    s.harm.mix = pc ("fx.harm.mix");

    s.dist.on = on ("dist");
    s.dist.type = ch ("fx.dist.type");
    s.dist.drive = pc ("fx.dist.drive");
    s.dist.bias = pc ("fx.dist.bias");
    s.dist.toneHz = value ("fx.dist.tone");
    s.dist.filter = ch ("fx.dist.filter");
    s.dist.filterHz = value ("fx.dist.freq");
    s.dist.mix = pc ("fx.dist.mix");
    s.dist.outDb = value ("fx.dist.out");

    s.filter.on = on ("filter");
    s.filter.pos = pc ("fx.filter.pos");
    s.filter.reso = pc ("fx.filter.reso");
    s.filter.drive = pc ("fx.filter.drive");
    s.filter.slope = ch ("fx.filter.slope");
    s.filter.lfo = ch ("fx.filter.lfo");
    s.filter.depth = pc ("fx.filter.depth");
    s.filter.shape = ch ("fx.filter.shape");
    s.filter.mix = pc ("fx.filter.mix");

    s.eq.on = on ("eq");
    s.eq.lowCutHz = value ("fx.eq.lowcut");
    s.eq.lowDb = value ("fx.eq.low");
    s.eq.midDb = value ("fx.eq.mid");
    s.eq.midHz = value ("fx.eq.mfreq");
    s.eq.midQ = value ("fx.eq.q");
    s.eq.highDb = value ("fx.eq.high");
    s.eq.outDb = value ("fx.eq.out");

    s.hyper.on = on ("hyper");
    s.hyper.voices = ch ("fx.hyper.voices") + 2;
    s.hyper.detune = pc ("fx.hyper.detune");
    s.hyper.width = pc ("fx.hyper.width");
    s.hyper.monoHz = value ("fx.hyper.mono");
    s.hyper.mix = pc ("fx.hyper.mix");

    s.mod.on = on ("mod");
    s.mod.mode = ch ("fx.mod.mode");
    s.mod.rateHz = value ("fx.mod.rate");
    s.mod.sync = ch ("fx.mod.sync");
    s.mod.depth = pc ("fx.mod.depth");
    s.mod.feedback = pc ("fx.mod.fdbk");
    s.mod.spread = pc ("fx.mod.spread");
    s.mod.mix = pc ("fx.mod.mix");

    s.grain.on = on ("grain");
    s.grain.mode = ch ("fx.grain.mode");
    s.grain.size = ch ("fx.grain.size");
    s.grain.decay = pc ("fx.grain.decay");
    s.grain.pitchSt = value ("fx.grain.pitch");
    s.grain.stop = ch ("fx.grain.stop");
    s.grain.hold = value ("fx.grain.hold") > 0.5f;
    s.grain.autoBars = ch ("fx.grain.auto");
    s.grain.mix = pc ("fx.grain.mix");

    s.shift.on = on ("shift");
    s.shift.mode = ch ("fx.shift.mode");
    s.shift.freqHz = value ("fx.shift.freq");
    s.shift.spreadHz = value ("fx.shift.spread");
    s.shift.feedback = pc ("fx.shift.fdbk");
    s.shift.mix = pc ("fx.shift.mix");

    s.delay.on = on ("delay");
    s.delay.time = ch ("fx.delay.time");
    s.delay.mode = ch ("fx.delay.mode");
    s.delay.feedback = pc ("fx.delay.fdbk");
    s.delay.hpHz = value ("fx.delay.hp");
    s.delay.lpHz = value ("fx.delay.lp");
    s.delay.sat = pc ("fx.delay.sat");
    s.delay.duck = pc ("fx.delay.duck");
    s.delay.mix = pc ("fx.delay.mix");

    s.reverb.on = on ("reverb");
    s.reverb.size = pc ("fx.reverb.size");
    s.reverb.decayS = value ("fx.reverb.decay") * 0.001f;
    s.reverb.predelayMs = value ("fx.reverb.pre");
    s.reverb.damp = pc ("fx.reverb.damp");
    s.reverb.lowCutHz = value ("fx.reverb.lowcut");
    s.reverb.mod = pc ("fx.reverb.mod");
    s.reverb.duck = pc ("fx.reverb.duck");
    s.reverb.mix = pc ("fx.reverb.mix");

    for (int i = 0; i < dsp::FxRack::numSlots; ++i)
        s.order[(size_t) i] = juce::jlimit (0, dsp::FxRack::numSlots - 1, engine.fxOrder[(size_t) i].load());
    return s;
}

void CmdrProcessor::processEffect (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi, const dsp::Sherm::Transport& transport)
{
    // CMDR FX : pas de générateurs. L'audio de la piste passe dans /sherm
    // (enveloppe relancée par le niveau d'entrée, ou par des notes MIDI s'il y en a),
    // puis dans le rack /fx, le gain et le limiteur.
    const int n = buffer.getNumSamples();
    for (int ch = getTotalNumInputChannels(); ch < buffer.getNumChannels(); ++ch)
        buffer.copyFrom (ch, 0, buffer, 0, 0, n);   // entrée mono : on double

    int triggers[256];
    int numTriggers = 0;
    for (const auto metadata : midi)
        if (metadata.getMessage().isNoteOn() && numTriggers < 256)
            triggers[numTriggers++] = metadata.samplePosition;

    auto sh = shermSettings();
    if (numTriggers == 0)
        sh.trigger = dsp::Sherm::Trigger::input;

    if (value ("sherm.mix") > 0.0f)
    {
        if ((int) scratch.size() < n)
            scratch.resize ((size_t) n);
        float* left = buffer.getWritePointer (0);
        float* right = scratch.data();
        if (buffer.getNumChannels() > 1)
            right = buffer.getWritePointer (1);
        else
            std::copy (left, left + n, scratch.begin());
        sherm.process (left, right, n, sh, transport, triggers, numTriggers);
    }

    const auto fs = fxSettings();
    if (fxRack.active (fs))
        processRack (buffer, fs, { transport.bpm, transport.ppq, transport.hasPosition });

    finishBlock (buffer, transport, false);
}

dsp::Sherm::Settings CmdrProcessor::shermSettings() const
{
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
    return sh;
}

void CmdrProcessor::finishBlock (juce::AudioBuffer<float>& buffer, const dsp::Sherm::Transport& transport, bool paused)
{
    const int n = buffer.getNumSamples();
    const double bpm = transport.bpm > 0.0 ? transport.bpm : 140.0;
    const bool monitOn = monitorTap.enabled.load();
    const int monitSource = monitorTap.source.load();
    auto monitPush = [&] (const float* l, const float* r)
    {
        monitorTap.push (l, r, n, getSampleRate(), transport.hasPosition && transport.bpm > 0.0,
                         transport.ppq, getSampleRate() * 60.0 / bpm);
    };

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

    if (monitOn && monitSource == 0)
        monitPush (buffer.getReadPointer (0), buffer.getReadPointer (std::min (1, buffer.getNumChannels() - 1)));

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
    info.bassStep = bassStep.load();
    info.percStep = percStep.load();
    info.arpStep = arpStep.load();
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
    tree.setProperty ("monitOpen", engine.monitOpen, nullptr);
    tree.setProperty ("monitMode", (int) engine.monit.mode, nullptr);
    tree.setProperty ("monitLength", (int) engine.monit.length, nullptr);
    tree.setProperty ("monitSource", engine.monit.source, nullptr);
    tree.setProperty ("kickPattern", juce::String (engine.kickPattern.toString (StepPattern::maxSteps)), nullptr);
    tree.setProperty ("bassPattern", juce::String (engine.bassPattern.toString (StepPattern::maxSteps)), nullptr);
    for (int lane = 0; lane < Engine::percLanes; ++lane)
        tree.setProperty (juce::String ("perc_") + Engine::percLaneNames[lane],
                          juce::String (engine.percPatterns[(size_t) lane].toString (StepPattern::maxSteps)), nullptr);
    tree.setProperty ("arpPattern", juce::String (engine.arpPattern.toString (16)), nullptr);
    tree.setProperty ("arpNotes", juce::String (engine.arpNotesText()), nullptr);
    tree.setProperty ("bassNotes", juce::String (engine.bassNotesText (StepPattern::maxSteps)), nullptr);
    tree.setProperty ("fxOrder", juce::String (engine.fxOrderText()), nullptr);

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
    engine.settings.name = tree.getProperty ("name", CMDR_FX_BUILD ? "CMDR-FX" : "CMDR-1").toString().toStdString();
    engine.monitOpen = (bool) tree.getProperty ("monitOpen", false);
    engine.monit.mode = (MonitorView::Mode) juce::jlimit (0, 2, (int) tree.getProperty ("monitMode", 0));
    engine.monit.length = (MonitorAnalyzer::ScopeLength) juce::jlimit (0, 2, (int) tree.getProperty ("monitLength", 0));
    engine.monit.source = juce::jlimit (0, 4, (int) tree.getProperty ("monitSource", 0));
    if (tree.hasProperty ("kickPattern"))
        engine.kickPattern.parse (tree.getProperty ("kickPattern").toString().toStdString());
    for (int lane = 0; lane < Engine::percLanes; ++lane)
        if (const auto key = juce::Identifier (juce::String ("perc_") + Engine::percLaneNames[lane]); tree.hasProperty (key))
            engine.percPatterns[(size_t) lane].parse (tree.getProperty (key).toString().toStdString());
    if (tree.hasProperty ("arpPattern"))
        engine.arpPattern.parse (tree.getProperty ("arpPattern").toString().toStdString());
    if (tree.hasProperty ("arpNotes"))
    {
        int count = 0;
        for (const auto& v : juce::StringArray::fromTokens (tree.getProperty ("arpNotes").toString(), " ", {}))
            if (count < 16 && v.isNotEmpty())
                engine.arpNotes[(size_t) count++].store (v.getIntValue());
        if (count > 0)
            engine.arpNoteCount.store (count);
    }
    engine.resetFxOrder();
    if (tree.hasProperty ("fxOrder"))
        engine.parseFxOrder (tree.getProperty ("fxOrder").toString().toStdString());
    if (tree.hasProperty ("bassPattern"))
        engine.bassPattern.parse (tree.getProperty ("bassPattern").toString().toStdString());
    if (tree.hasProperty ("bassNotes"))
    {
        std::vector<std::string> values;
        for (const auto& v : juce::StringArray::fromTokens (tree.getProperty ("bassNotes").toString(), " ", {}))
            values.push_back (v.toStdString());
        engine.parseBassNotes (values);
    }
}
} // namespace cmdr

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new cmdr::CmdrProcessor();
}
