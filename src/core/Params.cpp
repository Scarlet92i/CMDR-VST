#include "Params.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace cmdr
{
float ParamSpec::clamp (float value) const
{
    return std::clamp (value, min, max);
}

float ParamSpec::toNormalised (float value) const
{
    if (max <= min)
        return 0.0f;

    value = clamp (value);

    if (logarithmic && min > 0.0f)
        return std::log (value / min) / std::log (max / min);

    return (value - min) / (max - min);
}

float ParamSpec::fromNormalised (float normalised) const
{
    normalised = std::clamp (normalised, 0.0f, 1.0f);

    float value = (logarithmic && min > 0.0f) ? min * std::pow (max / min, normalised)
                                              : min + normalised * (max - min);

    if (isChoice())
        value = std::round (value);

    return clamp (value);
}

const ParamSpec* ModuleSpec::find (const std::string& key) const
{
    for (const auto& p : params)
        if (p.key == key)
            return &p;
    return nullptr;
}

namespace
{
    ParamSpec param (std::string module, std::string key, std::string label, std::string help, Unit unit, float min, float max, float def, bool log = false)
    {
        ParamSpec p;
        p.id = module + "." + key;
        p.key = std::move (key);
        p.label = std::move (label);
        p.help = std::move (help);
        p.unit = unit;
        p.min = min;
        p.max = max;
        p.def = def;
        p.logarithmic = log;
        return p;
    }

    ParamSpec choice (std::string module, std::string key, std::string label, std::string help, std::vector<std::string> choices, int def)
    {
        auto p = param (std::move (module), std::move (key), std::move (label), std::move (help), Unit::choice, 0.0f, (float) choices.size() - 1.0f, (float) def);
        p.choices = std::move (choices);
        return p;
    }

    std::vector<ModuleSpec> buildModules()
    {
        std::vector<ModuleSpec> modules;

        // Son de test des fondations : vérifie que le MIDI entre, que le son
        // sort, et que les commandes pilotent bien les réglages dans Ableton.
        // Il sera remplacé par les vrais modules (/sherm, /kick…).
        ModuleSpec tone;
        tone.name = "tone";
        tone.title = "TEST TONE";
        tone.help = "Test synth to check MIDI, audio and commands.";
        tone.hidden = true; // module secret : /tone marche toujours, « ls -a » le montre
        tone.params = {
            choice ("tone", "wave", "WAVE", "Waveform: sine, saw or square.", { "sine", "saw", "square" }, 1),
            param ("tone", "level", "LEVEL", "Test tone volume.", Unit::decibels, -60.0f, 0.0f, -12.0f),
            param ("tone", "attack", "ATTACK", "Note rise time.", Unit::milliseconds, 1.0f, 2000.0f, 5.0f, true),
            param ("tone", "release", "RELEASE", "Fade time after the note.", Unit::milliseconds, 5.0f, 5000.0f, 200.0f, true),
            param ("tone", "tune", "TUNE", "Transpose in semitones.", Unit::semitones, -24.0f, 24.0f, 0.0f),
        };
        modules.push_back (tone);

        // /kick : kick tekno synthétisé + séquenceur pas à pas.
        ModuleSpec kick;
        kick.name = "kick";
        kick.title = "KICK";
        kick.help = "Fat distorted kick with a step sequencer.";
        kick.params = {
            param ("kick", "pitch", "PITCH", "Final pitch of the body.", Unit::hertz, 30.0f, 120.0f, 48.0f, true),
            param ("kick", "sweep", "SWEEP", "Pitch drop at the start.", Unit::semitones, 0.0f, 60.0f, 36.0f),
            param ("kick", "bend", "BEND", "Speed of the pitch drop.", Unit::milliseconds, 2.0f, 200.0f, 35.0f, true),
            param ("kick", "decay", "DECAY", "Length of the body.", Unit::milliseconds, 50.0f, 2000.0f, 320.0f, true),
            param ("kick", "click", "CLICK", "Attack click level.", Unit::percent, 0.0f, 100.0f, 40.0f),
            param ("kick", "tone", "TONE", "Click colour, dull to bright.", Unit::percent, 0.0f, 100.0f, 50.0f),
            param ("kick", "drive", "DRIVE", "Distortion amount.", Unit::percent, 0.0f, 100.0f, 65.0f),
            choice ("kick", "dist", "DIST", "Distortion type.", { "soft", "hard", "fold" }, 1),
            param ("kick", "low", "LOW", "Final low-pass filter.", Unit::hertz, 200.0f, 20000.0f, 9000.0f, true),
            param ("kick", "level", "LEVEL", "Kick volume.", Unit::decibels, -60.0f, 6.0f, -9.0f),
            choice ("kick", "steps", "STEPS", "Sequencer length (1/16 steps).", { "8", "16", "32", "64" }, 1),
            choice ("kick", "play", "PLAY", "Internal sequencer, MIDI notes, or both.", { "int", "ext", "mix" }, 0),
        };
        modules.push_back (kick);

        // /bass : basse roulante mental, calée sur le kick.
        ModuleSpec bass;
        bass.name = "bass";
        bass.title = "ROLLING BASS";
        bass.help = "Rolling bass locked to the kick.";
        bass.params = {
            choice ("bass", "key", "KEY", "Key of the bass line.", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 5),
            choice ("bass", "oct", "OCTAVE", "Octave (2 = around 87 Hz in F).", { "0", "1", "2", "3", "4" }, 2),
            choice ("bass", "wave", "WAVE", "Saw, square or sine sub.", { "saw", "square", "sub" }, 0),
            param ("bass", "cut", "CUTOFF", "Low-pass filter cutoff.", Unit::hertz, 40.0f, 8000.0f, 300.0f, true),
            param ("bass", "reso", "RESO", "Filter resonance.", Unit::percent, 0.0f, 100.0f, 45.0f),
            param ("bass", "env", "ENV", "Filter snap on each note.", Unit::percent, 0.0f, 100.0f, 50.0f),
            param ("bass", "decay", "DECAY", "Length of the filter snap.", Unit::milliseconds, 10.0f, 1000.0f, 120.0f, true),
            param ("bass", "drive", "DRIVE", "Saturation.", Unit::percent, 0.0f, 100.0f, 40.0f),
            param ("bass", "glide", "GLIDE", "Slide between notes.", Unit::milliseconds, 0.0f, 300.0f, 0.0f),
            param ("bass", "length", "LENGTH", "Note length, % of a step.", Unit::percent, 10.0f, 100.0f, 60.0f),
            param ("bass", "duck", "DUCK", "Ducks under the kick.", Unit::percent, 0.0f, 100.0f, 50.0f),
            param ("bass", "level", "LEVEL", "Bass volume.", Unit::decibels, -60.0f, 6.0f, -8.0f),
            choice ("bass", "steps", "STEPS", "Sequencer length (1/16 steps).", { "8", "16", "32", "64" }, 1),
            choice ("bass", "follow", "FOLLOW", "Play wherever the kick does not.", { "off", "on" }, 1),
            choice ("bass", "play", "PLAY", "Internal sequencer, MIDI notes, or both.", { "int", "ext", "mix" }, 0),
        };
        modules.push_back (bass);

        // /perc : quatre percussions (metal FM, ring Karplus, tom, clap), une ligne de séquenceur chacune.
        // Le panneau montre les réglages communs, puis ceux de la voix choisie (« voice »).
        ModuleSpec perc;
        perc.name = "perc";
        perc.title = "PERCUSSION";
        perc.help = "Metal, ring, tom and clap, one sequencer lane each.";
        perc.params = {
            choice ("perc", "voice", "VOICE", "Voice shown in the panel.", { "metal", "ring", "tom", "clap" }, 0),
            param ("perc", "swing", "SWING", "Delays every other 1/16 step.", Unit::percent, 0.0f, 75.0f, 0.0f),
            param ("perc", "drive", "DRIVE", "Saturation on all the percussion.", Unit::percent, 0.0f, 100.0f, 0.0f),
            param ("perc", "crush", "CRUSH", "Bit and sample rate reduction.", Unit::percent, 0.0f, 100.0f, 0.0f),
            choice ("perc", "steps", "STEPS", "Sequencer length (1/16 steps).", { "8", "16", "32", "64" }, 1),
            choice ("perc", "play", "PLAY", "Internal sequencer, MIDI notes, or both.", { "int", "ext", "mix" }, 0),
        };
        struct VoiceDef { const char* name; const char* tuneHelp; float tuneMin, tuneMax, tuneDef, decayMin, decayMax, decayDef;
                          const char* colorHelp; float colorDef, dirtDef, levelDef, panDef; };
        const VoiceDef voices[] = {
            { "metal", "Base pitch of the metal.", 500.0f, 12000.0f, 3200.0f, 5.0f, 1500.0f, 60.0f,
              "Hi-hat (low) to clanging bell (high).", 60.0f, 0.0f, -14.0f, -30.0f },
            { "ring", "Pitch of the struck string or pipe.", 40.0f, 2000.0f, 330.0f, 50.0f, 5000.0f, 600.0f,
              "Dull wood (low) to bright metal (high).", 55.0f, 0.0f, -12.0f, 35.0f },
            { "tom", "Pitch of the tom.", 40.0f, 400.0f, 120.0f, 20.0f, 2000.0f, 260.0f,
              "Pitch drop at the start, 0 to 2 octaves.", 45.0f, 20.0f, -9.0f, -15.0f },
            { "clap", "Centre of the noise band.", 400.0f, 6000.0f, 1400.0f, 20.0f, 1000.0f, 180.0f,
              "Gap between the claps, tight to loose.", 50.0f, 0.0f, -14.0f, 10.0f },
        };
        for (const auto& v : voices)
        {
            const std::string n = v.name;
            perc.params.push_back (param ("perc", n + ".tune", "TUNE", v.tuneHelp, Unit::hertz, v.tuneMin, v.tuneMax, v.tuneDef, true));
            perc.params.push_back (param ("perc", n + ".decay", "DECAY", "Length of the " + n + ".", Unit::milliseconds, v.decayMin, v.decayMax, v.decayDef, true));
            perc.params.push_back (param ("perc", n + ".color", "COLOR", v.colorHelp, Unit::percent, 0.0f, 100.0f, v.colorDef));
            perc.params.push_back (param ("perc", n + ".dirt", "DIRT", "Saturation, then wavefolding.", Unit::percent, 0.0f, 100.0f, v.dirtDef));
            perc.params.push_back (param ("perc", n + ".level", "LEVEL", "Volume of the " + n + ".", Unit::decibels, -60.0f, 6.0f, v.levelDef));
            perc.params.push_back (param ("perc", n + ".pan", "PAN", "Left (-100) to right (+100).", Unit::percent, -100.0f, 100.0f, v.panDef));
        }
        modules.push_back (perc);

        // /arp : arpège hypnotique façon acid, tonalité calée sur /bass par défaut.
        ModuleSpec arp;
        arp.name = "arp";
        arp.title = "ARPEGGIO";
        arp.help = "Hypnotic acid arpeggio, free length 1-16 steps.";
        {
            std::vector<std::string> keys { "bass", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            std::vector<std::string> lengths;
            for (int i = 1; i <= 16; ++i)
                lengths.push_back (std::to_string (i));
            arp.params = {
                choice ("arp", "key", "KEY", "Key; bass = same key as /bass.", keys, 0),
                choice ("arp", "oct", "OCTAVE", "Octave of the root note.", { "1", "2", "3", "4", "5" }, 2),
                choice ("arp", "chord", "CHORD", "Chord, or notes = /arp notes list.", { "minor", "min7", "5th", "sus", "dim", "phryg", "notes" }, 0),
                choice ("arp", "range", "RANGE", "Octaves covered by the arpeggio.", { "1", "2", "3" }, 1),
                choice ("arp", "dir", "DIR", "Direction of the arpeggio.", { "up", "down", "updown", "random" }, 0),
                choice ("arp", "rate", "RATE", "Step length.", { "1/8", "1/16", "1/16T", "1/32" }, 1),
                choice ("arp", "len", "LENGTH", "Pattern length in steps (1-16).", lengths, 15),
                choice ("arp", "wave", "WAVE", "Saw, square or thin pulse.", { "saw", "square", "pulse" }, 0),
                param ("arp", "cut", "CUTOFF", "Low-pass filter cutoff.", Unit::hertz, 80.0f, 12000.0f, 900.0f, true),
                param ("arp", "reso", "RESO", "Filter resonance.", Unit::percent, 0.0f, 100.0f, 60.0f),
                param ("arp", "env", "ENV", "Filter snap on each note.", Unit::percent, 0.0f, 100.0f, 50.0f),
                param ("arp", "decay", "DECAY", "Length of the filter snap.", Unit::milliseconds, 10.0f, 1000.0f, 150.0f, true),
                param ("arp", "drive", "DRIVE", "Saturation.", Unit::percent, 0.0f, 100.0f, 30.0f),
                param ("arp", "glide", "GLIDE", "Slide between notes.", Unit::milliseconds, 0.0f, 300.0f, 0.0f),
                param ("arp", "width", "WIDTH", "Detune and stereo width.", Unit::percent, 0.0f, 100.0f, 40.0f),
                param ("arp", "gate", "GATE", "Note length, % of a step.", Unit::percent, 10.0f, 100.0f, 50.0f),
                param ("arp", "sweep", "SWEEP", "Slow filter movement, +/- 3 octaves.", Unit::percent, 0.0f, 100.0f, 0.0f),
                choice ("arp", "bars", "BARS", "Length of one sweep cycle in bars.", { "1", "2", "4", "8", "16" }, 2),
                param ("arp", "level", "LEVEL", "Arpeggio volume.", Unit::decibels, -60.0f, 6.0f, -10.0f),
                choice ("arp", "play", "PLAY", "Chord, held MIDI notes, or MIDI transposes.", { "int", "ext", "mix" }, 0),
            };
        }
        modules.push_back (arp);

        // /sherm : filtres + saturation façon filterbank analogique.
        // L'ordre des réglages suit le panneau : caractère, filtres, enveloppe, LFO.
        ModuleSpec sherm;
        sherm.name = "sherm";
        sherm.title = "FILTERBANK";
        sherm.help = "Screaming filters, drive, fold, ring, crush.";
        sherm.params = {
            param ("sherm", "drive", "DRIVE", "Input saturation.", Unit::percent, 0.0f, 100.0f, 25.0f),
            param ("sherm", "fold", "FOLD", "Wavefolder.", Unit::percent, 0.0f, 100.0f, 0.0f),
            param ("sherm", "ring", "RING", "Ring mod at filter 1 pitch.", Unit::percent, 0.0f, 100.0f, 0.0f),
            param ("sherm", "crush", "CRUSH", "Bits and sample rate reduction.", Unit::percent, 0.0f, 100.0f, 0.0f),
            param ("sherm", "feedback", "FEEDBACK", "Output fed back to the input.", Unit::percent, 0.0f, 100.0f, 0.0f),
            choice ("sherm", "route", "ROUTE", "Filters in series or parallel.", { "series", "parallel" }, 0),

            param ("sherm", "f1", "FREQ 1", "Filter 1 cutoff.", Unit::hertz, 20.0f, 20000.0f, 800.0f, true),
            param ("sherm", "reso1", "RESO 1", "Resonance 1, 100 = self-oscillation.", Unit::percent, 0.0f, 100.0f, 40.0f),
            choice ("sherm", "mode1", "MODE 1", "Filter 1 type.", { "off", "lp", "bp", "hp" }, 1),
            param ("sherm", "f2", "FREQ 2", "Filter 2 cutoff.", Unit::hertz, 20.0f, 20000.0f, 2000.0f, true),
            param ("sherm", "reso2", "RESO 2", "Resonance 2, 100 = self-oscillation.", Unit::percent, 0.0f, 100.0f, 20.0f),
            choice ("sherm", "mode2", "MODE 2", "Filter 2 type.", { "off", "lp", "bp", "hp" }, 0),

            param ("sherm", "env", "ENV", "Envelope to cutoffs, +/- 6 octaves.", Unit::percent, -100.0f, 100.0f, 40.0f),
            choice ("sherm", "trig", "TRIGGER", "Envelope from notes or input level.", { "notes", "input" }, 0),
            param ("sherm", "attack", "ATTACK", "Envelope attack.", Unit::milliseconds, 0.5f, 2000.0f, 2.0f, true),
            param ("sherm", "decay", "DECAY", "Envelope decay.", Unit::milliseconds, 5.0f, 5000.0f, 250.0f, true),
            param ("sherm", "mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 100.0f),
            param ("sherm", "out", "OUT", "Sherm output level.", Unit::decibels, -24.0f, 12.0f, 0.0f),

            param ("sherm", "lfo", "LFO", "LFO to cutoffs, +/- 4 octaves.", Unit::percent, 0.0f, 100.0f, 0.0f),
            param ("sherm", "rate", "RATE", "LFO speed when sync is off.", Unit::hertz, 0.05f, 30.0f, 1.0f, true),
            choice ("sherm", "sync", "SYNC", "LFO locked to the tempo.", { "off", "1/1", "1/2", "1/4", "1/8", "1/16" }, 0),
            choice ("sherm", "shape", "SHAPE", "LFO waveform.", { "sine", "tri", "saw", "square", "random" }, 0),
            // Ajouter les prochains modules à la fin de la liste (les projets enregistrés restent valides).
            choice ("sherm", "in", "INPUT", "What goes through sherm.", { "all", "kick", "tone", "bass", "perc", "arp" }, 0),
        };
        modules.push_back (sherm);

        // Sortie : niveau général et limiteur de sécurité.
        ModuleSpec out;
        out.name = "out";
        out.title = "OUTPUT";
        out.help = "Instance output level, before the safety limiter.";
        out.params = {
            param ("out", "gain", "GAIN", "Output gain.", Unit::decibels, -60.0f, 6.0f, 0.0f),
            choice ("out", "limit", "LIMITER", "Safety limiter at 0 dB: on or off.", { "off", "on" }, 1),
        };
        modules.push_back (out);

        // /fx : rack d'effets façon Serum. Dix emplacements, réglages « slot.réglage »
        // (fx.delay.time…) ; le panneau montre la chaîne et l'emplacement choisi.
        ModuleSpec fx;
        fx.name = "fx";
        fx.title = "FX RACK";
        fx.help = "Effect rack: harm dist filter eq hyper mod grain shift delay reverb.";
        {
            const std::vector<std::string> slots { "harm", "dist", "filter", "eq", "hyper", "mod", "grain", "shift", "delay", "reverb" };
            const std::vector<std::string> sync { "off", "1/4", "1/2", "1bar", "2bars", "4bars", "8bars" };
            fx.params = {
                choice ("fx", "slot", "SLOT", "Effect shown in the panel.", slots, 0),
                choice ("fx", "in", "INPUT", "What goes through the rack.", { "all", "kick", "bass", "perc", "arp" }, 0),
            };
            auto add = [&fx] (ParamSpec p) { fx.params.push_back (std::move (p)); };
            auto onOff = [&add] (const std::string& slot) { add (choice ("fx", slot + ".on", "ON", "Switch the " + slot + " on or off.", { "off", "on" }, 0)); };

            onOff ("harm");
            add (param ("fx", "harm.freq", "FREQ", "Centre of the band where harmonics are born.", Unit::hertz, 30.0f, 8000.0f, 120.0f, true));
            add (param ("fx", "harm.width", "WIDTH", "Width of that band, in octaves.", Unit::none, 0.2f, 4.0f, 1.0f));
            add (choice ("fx", "harm.harm", "HARM", "Harmonic made: 2 = octave, 3 = fifth above…", { "2", "3", "4", "5", "6", "7", "8" }, 1));
            add (choice ("fx", "harm.spread", "SPREAD", "Only that one, odd ones, even ones, or all up to it.", { "single", "odd", "even", "all" }, 0));
            add (param ("fx", "harm.amount", "AMOUNT", "Level of the new harmonics.", Unit::percent, 0.0f, 100.0f, 45.0f));
            add (param ("fx", "harm.sub", "SUB", "Adds the octave below.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "harm.tone", "TONE", "Low-pass on the new harmonics.", Unit::hertz, 500.0f, 16000.0f, 6000.0f, true));
            add (param ("fx", "harm.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 100.0f));

            onOff ("dist");
            add (choice ("fx", "dist.type", "TYPE", "Tube, hard clip, wavefold, diode, rectifier, bitcrush.", { "tube", "clip", "fold", "diode", "rect", "crush" }, 0));
            add (param ("fx", "dist.drive", "DRIVE", "Distortion amount.", Unit::percent, 0.0f, 100.0f, 50.0f));
            add (param ("fx", "dist.bias", "BIAS", "Asymmetry, adds even harmonics.", Unit::percent, -100.0f, 100.0f, 0.0f));
            add (param ("fx", "dist.tone", "TONE", "Low-pass after the distortion.", Unit::hertz, 500.0f, 20000.0f, 12000.0f, true));
            add (choice ("fx", "dist.filter", "FILTER", "Filter before or after: high-pass or low-pass.", { "off", "prehp", "prelp", "posthp", "postlp" }, 0));
            add (param ("fx", "dist.freq", "FREQ", "Frequency of that filter.", Unit::hertz, 20.0f, 20000.0f, 200.0f, true));
            add (param ("fx", "dist.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 100.0f));
            add (param ("fx", "dist.out", "OUT", "Output level.", Unit::decibels, -24.0f, 12.0f, 0.0f));

            onOff ("filter");
            add (param ("fx", "filter.pos", "POS", "One knob: left = low-pass, right = high-pass.", Unit::percent, -100.0f, 100.0f, 0.0f));
            add (param ("fx", "filter.reso", "RESO", "Resonance.", Unit::percent, 0.0f, 100.0f, 30.0f));
            add (param ("fx", "filter.drive", "DRIVE", "Saturation before the filter.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (choice ("fx", "filter.slope", "SLOPE", "12 or 24 dB per octave.", { "12db", "24db" }, 1));
            add (choice ("fx", "filter.lfo", "LFO", "LFO cycle length, locked to the tempo.", sync, 0));
            add (param ("fx", "filter.depth", "DEPTH", "How far the LFO moves POS.", Unit::percent, 0.0f, 100.0f, 30.0f));
            add (choice ("fx", "filter.shape", "SHAPE", "LFO waveform.", { "sine", "tri", "saw", "square" }, 0));
            add (param ("fx", "filter.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 100.0f));

            onOff ("eq");
            add (param ("fx", "eq.lowcut", "LOWCUT", "High-pass, 24 dB (20 Hz = off).", Unit::hertz, 20.0f, 1000.0f, 20.0f, true));
            add (param ("fx", "eq.low", "LOW", "Low shelf at 100 Hz.", Unit::decibels, -15.0f, 15.0f, 0.0f));
            add (param ("fx", "eq.mid", "MID", "Mid band gain.", Unit::decibels, -15.0f, 15.0f, 0.0f));
            add (param ("fx", "eq.mfreq", "M.FREQ", "Mid band frequency.", Unit::hertz, 100.0f, 10000.0f, 1000.0f, true));
            add (param ("fx", "eq.q", "M.Q", "Mid band width (high = narrow).", Unit::none, 0.3f, 8.0f, 1.0f, true));
            add (param ("fx", "eq.high", "HIGH", "High shelf at 8 kHz.", Unit::decibels, -15.0f, 15.0f, 0.0f));
            add (param ("fx", "eq.out", "OUT", "Output level.", Unit::decibels, -24.0f, 12.0f, 0.0f));

            onOff ("hyper");
            add (choice ("fx", "hyper.voices", "VOICES", "Number of detuned copies.", { "2", "3", "4", "5", "6", "7" }, 2));
            add (param ("fx", "hyper.detune", "DETUNE", "How far the copies drift apart.", Unit::percent, 0.0f, 100.0f, 25.0f));
            add (param ("fx", "hyper.width", "WIDTH", "Stereo spread of the copies.", Unit::percent, 0.0f, 100.0f, 80.0f));
            add (param ("fx", "hyper.mono", "MONO <", "Below this, the sound stays mono.", Unit::hertz, 20.0f, 1000.0f, 150.0f, true));
            add (param ("fx", "hyper.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 50.0f));

            onOff ("mod");
            add (choice ("fx", "mod.mode", "MODE", "Chorus, flanger or phaser.", { "chorus", "flanger", "phaser" }, 1));
            add (param ("fx", "mod.rate", "RATE", "LFO speed when sync is off.", Unit::hertz, 0.02f, 10.0f, 0.3f, true));
            add (choice ("fx", "mod.sync", "SYNC", "LFO cycle locked to the tempo.", sync, 0));
            add (param ("fx", "mod.depth", "DEPTH", "Modulation depth.", Unit::percent, 0.0f, 100.0f, 60.0f));
            add (param ("fx", "mod.fdbk", "FDBK", "Feedback (jet sound on the flanger).", Unit::percent, 0.0f, 100.0f, 50.0f));
            add (param ("fx", "mod.spread", "SPREAD", "Left / right offset, 0 to 180 degrees.", Unit::percent, 0.0f, 100.0f, 50.0f));
            add (param ("fx", "mod.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 50.0f));

            onOff ("grain");
            add (choice ("fx", "grain.mode", "MODE", "Beat repeat, reverse, or tape stop.", { "repeat", "reverse", "tapestop" }, 0));
            add (choice ("fx", "grain.size", "SIZE", "Length of the repeated slice.", { "1/4", "1/8", "1/16", "1/32" }, 2));
            add (param ("fx", "grain.decay", "DECAY", "Volume drop at each repeat.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "grain.pitch", "PITCH", "Pitch of the repeats.", Unit::semitones, -24.0f, 24.0f, 0.0f));
            add (choice ("fx", "grain.stop", "STOP", "Tape stop length in beats.", { "1/4", "1/2", "1", "2", "4" }, 2));
            add (choice ("fx", "grain.hold", "HOLD", "Live gesture: on = the effect plays.", { "off", "on" }, 0));
            add (choice ("fx", "grain.auto", "AUTO", "Fires on the last beat of every N bars.", { "off", "1bar", "2bars", "4bars", "8bars" }, 0));
            add (param ("fx", "grain.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 100.0f));

            onOff ("shift");
            add (choice ("fx", "shift.mode", "MODE", "Frequency shifter or ring modulator.", { "shift", "ring" }, 0));
            add (param ("fx", "shift.freq", "FREQ", "Shift in Hz (negative = down).", Unit::hertz, -2000.0f, 2000.0f, 35.0f));
            add (param ("fx", "shift.spread", "SPREAD", "Difference between left and right.", Unit::hertz, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "shift.fdbk", "FDBK", "Feedback: barber-pole sweep.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "shift.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 50.0f));

            onOff ("delay");
            add (choice ("fx", "delay.time", "TIME", "Delay time, locked to the tempo.", { "1/16", "1/8T", "1/8", "3/16", "1/4", "3/8", "1/2", "1bar" }, 3));
            add (choice ("fx", "delay.mode", "MODE", "Stereo, ping-pong or mono.", { "stereo", "pingpong", "mono" }, 1));
            add (param ("fx", "delay.fdbk", "FDBK", "Feedback, above 100 = self-oscillation.", Unit::percent, 0.0f, 110.0f, 50.0f));
            add (param ("fx", "delay.hp", "HP", "High-pass in the loop.", Unit::hertz, 20.0f, 2000.0f, 200.0f, true));
            add (param ("fx", "delay.lp", "LP", "Low-pass in the loop.", Unit::hertz, 500.0f, 20000.0f, 4000.0f, true));
            add (param ("fx", "delay.sat", "SAT", "Saturation in the loop.", Unit::percent, 0.0f, 100.0f, 20.0f));
            add (param ("fx", "delay.duck", "DUCK", "Echoes duck under the dry sound.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "delay.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 25.0f));

            onOff ("reverb");
            add (param ("fx", "reverb.size", "SIZE", "Size of the space.", Unit::percent, 0.0f, 100.0f, 80.0f));
            add (param ("fx", "reverb.decay", "DECAY", "Reverb time.", Unit::milliseconds, 300.0f, 20000.0f, 6000.0f, true));
            add (param ("fx", "reverb.pre", "PRE", "Pre-delay.", Unit::milliseconds, 0.0f, 250.0f, 20.0f));
            add (param ("fx", "reverb.damp", "DAMP", "Darkens the tail.", Unit::percent, 0.0f, 100.0f, 60.0f));
            add (param ("fx", "reverb.lowcut", "LOWCUT", "Keeps the low end out of the reverb.", Unit::hertz, 20.0f, 1000.0f, 200.0f, true));
            add (param ("fx", "reverb.mod", "MOD", "Slow movement in the tail.", Unit::percent, 0.0f, 100.0f, 30.0f));
            add (param ("fx", "reverb.duck", "DUCK", "Tail ducks under the dry sound.", Unit::percent, 0.0f, 100.0f, 0.0f));
            add (param ("fx", "reverb.mix", "MIX", "Dry / wet.", Unit::percent, 0.0f, 100.0f, 20.0f));
        }
        modules.push_back (fx);

        return modules;
    }

    bool endsWith (const std::string& s, const std::string& suffix)
    {
        return s.size() >= suffix.size() && s.compare (s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    std::string formatNumber (float v, int decimals)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%.*f", decimals, (double) v);
        return buf;
    }

    // Convertit un nombre suivi d'une unité vers l'unité du réglage.
    bool parseNumberWithUnit (const ParamSpec& spec, std::string token, float& result, std::string& error)
    {
        token = text::lower (token);

        float scale = 1.0f;
        std::optional<Unit> written;

        struct Suffix { const char* text; Unit unit; float scale; };
        static const Suffix suffixes[] = {
            { "khz", Unit::hertz, 1000.0f },
            { "hz", Unit::hertz, 1.0f },
            { "ms", Unit::milliseconds, 1.0f },
            { "s", Unit::milliseconds, 1000.0f },
            { "db", Unit::decibels, 1.0f },
            { "st", Unit::semitones, 1.0f },
            { "%", Unit::percent, 1.0f },
        };

        for (const auto& s : suffixes)
        {
            if (endsWith (token, s.text))
            {
                token = token.substr (0, token.size() - std::string (s.text).size());
                written = s.unit;
                scale = s.scale;
                break;
            }
        }

        if (written.has_value() && *written != spec.unit)
        {
            error = "unexpected unit for this setting";
            return false;
        }

        if (token.empty())
        {
            error = "missing value";
            return false;
        }

        // Virgule française acceptée : "1,5khz".
        std::replace (token.begin(), token.end(), ',', '.');

        char* end = nullptr;
        const double v = std::strtod (token.c_str(), &end);
        if (end == token.c_str() || *end != '\0')
        {
            error = "'" + token + "' is not a number";
            return false;
        }

        result = (float) v * scale;
        return true;
    }
} // namespace

const std::vector<ModuleSpec>& allModules()
{
    static const std::vector<ModuleSpec> modules = buildModules();
    return modules;
}

const ModuleSpec* findModule (const std::string& name)
{
    for (const auto& m : allModules())
        if (m.name == name)
            return &m;
    return nullptr;
}

const ParamSpec* findParam (const std::string& id)
{
    for (const auto& m : allModules())
        for (const auto& p : m.params)
            if (p.id == id)
                return &p;
    return nullptr;
}

std::string formatValue (const ParamSpec& spec, float value)
{
    switch (spec.unit)
    {
        case Unit::choice:
        {
            const auto index = (size_t) std::clamp ((int) std::lround (value), 0, (int) spec.choices.size() - 1);
            return spec.choices[index];
        }
        case Unit::percent: return formatNumber (value, 0) + "%";
        case Unit::hertz:
        {
            const float a = std::abs (value);
            if (a >= 1000.0f) return formatNumber (value / 1000.0f, 2) + " kHz";
            return formatNumber (value, a < 1.0f ? 2 : (a < 10.0f ? 1 : 0)) + " Hz";
        }
        case Unit::milliseconds:
            return value >= 1000.0f ? formatNumber (value / 1000.0f, 2) + " s" : formatNumber (value, value < 10.0f ? 1 : 0) + " ms";
        case Unit::decibels: return formatNumber (value, 1) + " dB";
        case Unit::semitones: return (value > 0.0f ? "+" : "") + formatNumber (value, 0) + " st";
        case Unit::none: break;
    }
    return formatNumber (value, 2);
}

ParsedValue parseValue (const ParamSpec& spec, const std::string& rawToken, float current)
{
    ParsedValue out;
    const auto token = text::trim (rawToken);

    if (token.empty())
    {
        out.error = "missing value";
        return out;
    }

    if (spec.isChoice())
    {
        const auto wanted = text::lower (token);
        for (size_t i = 0; i < spec.choices.size(); ++i)
        {
            if (text::lower (spec.choices[i]) == wanted)
            {
                out.ok = true;
                out.value = (float) i;
                return out;
            }
        }

        // « 4 » pour « 4bars », « 1 » pour « 1bar ».
        for (size_t i = 0; i < spec.choices.size(); ++i)
        {
            const auto c = text::lower (spec.choices[i]);
            if (c == wanted + "bar" || c == wanted + "bars")
            {
                out.ok = true;
                out.value = (float) i;
                return out;
            }
        }

        // Accepte aussi le numéro de l'option, à partir de 1.
        char* end = nullptr;
        const long n = std::strtol (wanted.c_str(), &end, 10);
        if (end != wanted.c_str() && *end == '\0' && n >= 1 && n <= (long) spec.choices.size())
        {
            out.ok = true;
            out.value = (float) (n - 1);
            return out;
        }

        std::string options;
        for (const auto& c : spec.choices)
            options += (options.empty() ? "" : ", ") + c;
        out.error = "options: " + options;
        return out;
    }

    // "+10" monte toujours de 10. "-10" descend de 10 sur un réglage qui ne
    // passe pas sous zéro ; sur un réglage bipolaire ou négatif (dB, accord),
    // "-10" est la valeur -10. "=-10" force toujours une valeur absolue.
    bool relative = false;
    std::string number = token;

    if (number[0] == '=')
    {
        number = number.substr (1);
    }
    else if (number[0] == '+')
    {
        relative = true;
        number = number.substr (1);
    }
    else if (number[0] == '-' && spec.min >= 0.0f)
    {
        relative = true;
    }

    float parsed = 0.0f;
    if (! parseNumberWithUnit (spec, number, parsed, out.error))
        return out;

    out.ok = true;
    out.value = spec.clamp (relative ? current + parsed : parsed);
    return out;
}
} // namespace cmdr
