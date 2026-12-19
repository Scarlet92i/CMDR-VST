// Tests automatiques du moteur de commandes (sans JUCE).
// Lancer : ctest --test-dir build   (ou ./build/cmdr_tests)
#include "../src/core/ArpNotes.h"
#include "../src/core/Engine.h"
#include "../src/core/Params.h"
#include "../src/core/Text.h"
#include "../src/dsp/Arp.h"
#include "../src/dsp/Bass.h"
#include "../src/dsp/FxRack.h"
#include "../src/dsp/Kick.h"
#include "../src/dsp/Perc.h"
#include "../src/dsp/Sherm.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace
{
int failures = 0;
int checks = 0;

#define CHECK(cond)                                                              \
    do                                                                           \
    {                                                                            \
        ++checks;                                                                \
        if (! (cond))                                                            \
        {                                                                        \
            ++failures;                                                          \
            std::printf ("  ÉCHEC %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                        \
    } while (false)

#define CHECK_NEAR(a, b) CHECK (std::fabs ((double) (a) - (double) (b)) < 1.0e-3)

struct MapStore : cmdr::ParamStore
{
    std::map<std::string, float> values;

    MapStore()
    {
        for (const auto& m : cmdr::allModules())
            for (const auto& p : m.params)
                values[p.id] = p.def;
    }

    float get (const std::string& id) const override { return values.at (id); }
    void set (const std::string& id, float v) override { values[id] = v; }
};

bool contains (const std::string& haystack, const std::string& needle)
{
    return haystack.find (needle) != std::string::npos;
}

std::string lastMessage (const cmdr::Engine& e)
{
    return e.messages().empty() ? std::string() : e.messages().back();
}

void testText()
{
    using namespace cmdr::text;
    CHECK ((tokenize ("/tone  level -6db") == std::vector<std::string> { "/tone", "level", "-6db" }));
    CHECK ((tokenize ("/name \"mon kick\"") == std::vector<std::string> { "/name", "mon kick" }));
    CHECK ((splitCommands ("/tone wave saw; /out gain -3 ;") == std::vector<std::string> { "/tone wave saw", "/out gain -3" }));
    CHECK (editDistance ("/tnoe", "/tone") == 2);
    CHECK (displayLength ("╔═é") == 3);
    CHECK (displayLength (padRight ("é", 4)) == 4);
}

void testValues()
{
    const auto* level = cmdr::findParam ("tone.level");
    const auto* attack = cmdr::findParam ("tone.attack");
    const auto* tune = cmdr::findParam ("tone.tune");
    const auto* wave = cmdr::findParam ("tone.wave");
    CHECK (level && attack && tune && wave);

    CHECK_NEAR (cmdr::parseValue (*level, "-6db", -12).value, -6.0f);
    CHECK_NEAR (cmdr::parseValue (*level, "-6", -12).value, -6.0f);       // bipolaire/négatif : absolu
    CHECK_NEAR (cmdr::parseValue (*level, "+3", -12).value, -9.0f);       // relatif
    CHECK_NEAR (cmdr::parseValue (*level, "+30", -12).value, 0.0f);       // borné
    CHECK (! cmdr::parseValue (*level, "4hz", -12).ok);                   // mauvaise unité
    CHECK_NEAR (cmdr::parseValue (*attack, "1.5s", 5).value, 1500.0f);
    CHECK_NEAR (cmdr::parseValue (*attack, "1,5s", 5).value, 1500.0f);    // virgule
    CHECK_NEAR (cmdr::parseValue (*attack, "-10", 50).value, 40.0f);      // relatif sur un réglage positif
    CHECK_NEAR (cmdr::parseValue (*attack, "=20", 50).value, 20.0f);
    CHECK_NEAR (cmdr::parseValue (*tune, "-12st", 0).value, -12.0f);
    CHECK_NEAR (cmdr::parseValue (*wave, "square", 0).value, 2.0f);
    CHECK_NEAR (cmdr::parseValue (*wave, "1", 2).value, 0.0f);
    CHECK (! cmdr::parseValue (*wave, "triangle", 0).ok);

    // Aller-retour potard : la position 0..1 redonne la même valeur.
    for (float v : { 1.0f, 5.0f, 100.0f, 2000.0f })
        CHECK_NEAR (attack->fromNormalised (attack->toNormalised (v)) / v, 1.0f);

    CHECK (cmdr::formatValue (*level, -12.0f) == "-12.0 dB");
    CHECK (cmdr::formatValue (*attack, 1500.0f) == "1.50 s");
    CHECK (cmdr::formatValue (*wave, 1.0f) == "saw");
}

void testCommands()
{
    MapStore store;
    cmdr::Engine e (store);

    e.execute ("/tone level -6db");
    CHECK_NEAR (store.values["tone.level"], -6.0f);
    CHECK (e.currentView() == "/tone");
    CHECK (contains (lastMessage (e), "-6.0 dB"));

    e.execute ("/tone wave square; /out gain -3");
    CHECK_NEAR (store.values["tone.wave"], 2.0f);
    CHECK_NEAR (store.values["out.gain"], -3.0f);

    e.execute ("/undo");
    CHECK_NEAR (store.values["tone.wave"], 1.0f);
    CHECK_NEAR (store.values["out.gain"], 0.0f);
    CHECK_NEAR (store.values["tone.level"], -6.0f);

    e.execute ("/redo");
    CHECK_NEAR (store.values["out.gain"], -3.0f);

    e.execute ("/tone levl 3");
    CHECK (contains (lastMessage (e), "level"));

    e.execute ("/kcik");
    CHECK (contains (lastMessage (e), "/kick"));

    // /tone est secret : absent de ls, visible avec ls -a, mais toujours utilisable.
    e.execute ("ls");
    CHECK (! contains (lastMessage (e), "tone"));
    e.execute ("ls -a");
    CHECK (contains (lastMessage (e), ".tone.mod"));

    // Sans « / », un module ou une commande marchent quand même.
    e.execute ("tone");
    CHECK (e.currentView() == "/tone");
    e.execute ("kick drive 80");
    CHECK_NEAR (store.values["kick.drive"], 80.0f);
    e.execute ("home");
    CHECK (e.currentView() == "home");

    // Avec « / » ajouté d'office par l'invite, les commandes Linux marchent aussi.
    e.execute ("/whoami");
    CHECK (lastMessage (e) == "raver");

    // /stop met en pause, /play relance.
    e.execute ("/stop");
    CHECK (e.paused.load());
    CHECK (contains (e.render ({}, {}, {}, 0.0).lines[1], "PAUSE"));
    e.execute ("play");
    CHECK (! e.paused.load());

    e.execute ("/tone level");
    CHECK (contains (lastMessage (e), "-6.0 dB"));

    e.execute ("/tone reset");
    CHECK_NEAR (store.values["tone.level"], -12.0f);

    e.execute ("/theme amber");
    CHECK (e.settings.theme == "amber");
    e.execute ("/zoom 300");
    CHECK (e.settings.zoom == 100);
    e.execute ("/name kick-1");
    CHECK (e.settings.name == "KICK-1");

    e.execute ("/help tone");
    CHECK (e.currentView() == "text");
    e.goHome();
    CHECK (e.currentView() == "home");

    e.execute ("cd tone");
    CHECK (e.currentView() == "/tone");
    e.execute ("whoami");
    CHECK (lastMessage (e) == "raver");
}

void testMouseEdits()
{
    MapStore store;
    cmdr::Engine e (store);

    e.beginEdit ("tone.level");
    e.setFromUi ("tone.level", -20.0f);
    e.setFromUi ("tone.level", -30.0f);
    e.endEdit ("tone.level");
    CHECK_NEAR (store.values["tone.level"], -30.0f);
    CHECK (e.commandFor ("tone.level") == "/tone level -30db");

    e.execute ("/undo");
    CHECK_NEAR (store.values["tone.level"], -12.0f); // un geste = une annulation

    e.resetToDefault ("tone.attack");
    CHECK_NEAR (store.values["tone.attack"], 5.0f);
}

void testCompletion()
{
    MapStore store;
    cmdr::Engine e (store);

    auto c = e.complete ("/ki");
    CHECK (c.size() == 1 && c[0] == "/kick ");
    CHECK (e.complete ("/to").empty());

    c = e.complete ("/tone le");
    CHECK (c.size() == 1 && c[0] == "/tone level");

    c = e.complete ("/tone wave s");
    CHECK ((c == std::vector<std::string> { "/tone wave saw", "/tone wave sine", "/tone wave square" }));

    c = e.complete ("/tone level -6; /out g");
    CHECK (c.size() == 1 && c[0] == "/tone level -6; /out gain");
}

void testScreen()
{
    MapStore store;
    cmdr::Engine e (store);
    e.artLookup = [] (const std::string& name) -> std::optional<std::string>
    {
        if (name == "anim")
            return std::string ("A\n---\nB\n");
        return std::nullopt;
    };

    cmdr::HostInfo host { 174.0, true, 12.0f };
    cmdr::MeterState meter;
    meter.rmsDb[0] = -12.0f;
    meter.peakHoldDb[0] = -6.0f;

    for (const auto* cmd : { "/home", "/tone", "/help", "/help tone", "/art anim" })
    {
        e.execute (cmd);
        const auto screen = e.render (host, meter, {}, 0.0);
        // Toutes les lignes ont la même largeur : la boîte reste droite.
        for (const auto& line : screen.lines)
            CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        CHECK (screen.promptRow > 0 && screen.promptRow < (int) screen.lines.size());
    }

    e.execute ("/tone");
    const auto screen = e.render (host, meter, "tone.level", 0.0);
    CHECK (screen.hotspots.size() == cmdr::findModule ("tone")->params.size());
    CHECK (contains (screen.lines[(size_t) screen.promptRow - 7], "/tone level -12db"));

    e.execute ("/art anim");
    CHECK (contains (e.render (host, meter, {}, 0.0).lines[3], "A"));
    CHECK (contains (e.render (host, meter, {}, 160.0).lines[3], "B"));

    CHECK (cmdr::text::displayLength (cmdr::renderMeterBar (-12.0f, -6.0f)) == 32);
    CHECK (cmdr::renderKnob (0.0f) == "(/o )");
    CHECK (cmdr::renderKnob (0.5f) == "( | )");
    CHECK (cmdr::renderKnob (1.0f) == "( o\\)");
}

// ---------------------------------------------------------------------------
// /sherm : le son doit rester stable quels que soient les réglages.
// ---------------------------------------------------------------------------
struct ShermRun
{
    float peak = 0.0f;
    float rms = 0.0f;
    bool finite = true;
};

// Fait passer une scie (ou du silence) dans /sherm et mesure la sortie
// sur la dernière seconde.
ShermRun runSherm (const cmdr::dsp::Sherm::Settings& s, float inputHz, float seconds = 2.0f, float amplitude = 0.25f)
{
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    cmdr::dsp::Sherm sherm;
    sherm.prepare (sr);

    std::vector<float> l (block), r (block);
    double phase = 0.0;
    ShermRun out;
    double sum = 0.0;
    long counted = 0;
    const int blocks = (int) (seconds * sr / block);
    const int measureFrom = blocks - (int) (sr / block);
    cmdr::dsp::Sherm::Transport transport { 174.0, 0.0, true };

    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < block; ++i)
        {
            l[(size_t) i] = r[(size_t) i] = inputHz > 0.0f ? amplitude * (float) (2.0 * phase - 1.0) : 0.0f;
            phase += inputHz / sr;
            phase -= std::floor (phase);
        }
        const int trigger = 0;
        sherm.process (l.data(), r.data(), block, s, transport, &trigger, b % 32 == 0 ? 1 : 0);
        transport.ppq += block * 174.0 / 60.0 / sr;

        for (int i = 0; i < block; ++i)
        {
            for (float v : { l[(size_t) i], r[(size_t) i] })
            {
                if (! std::isfinite (v))
                    out.finite = false;
                if (b >= measureFrom)
                {
                    out.peak = std::max (out.peak, std::abs (v));
                    sum += (double) v * v;
                    ++counted;
                }
            }
        }
    }
    out.rms = counted > 0 ? (float) std::sqrt (sum / (double) counted) : 0.0f;
    return out;
}

void testSherm()
{
    using S = cmdr::dsp::Sherm;

    // Réglages de départ : du son, stable.
    {
        const auto r = runSherm (S::Settings(), 110.0f);
        CHECK (r.finite);
        CHECK (r.rms > 0.01f);
        CHECK (r.peak < 4.0f);
    }

    // Passe-bas grave contre passe-haut aigu sur une scie à 3 kHz.
    {
        S::Settings lp;
        lp.drive = 0.0f; lp.envAmount = 0.0f; lp.reso1 = 0.0f; lp.freq1 = 150.0f;
        S::Settings hp = lp;
        hp.mode1 = S::Mode::highpass;
        const auto low = runSherm (lp, 3000.0f);
        const auto high = runSherm (hp, 3000.0f);
        CHECK (low.rms < high.rms * 0.1f);
    }

    // Résonance à 100 % : le filtre chante tout seul, sans entrée, sans exploser.
    {
        S::Settings s;
        s.reso1 = 1.0f; s.envAmount = 0.0f; s.freq1 = 440.0f;
        const auto r = runSherm (s, 0.0f, 3.0f);
        CHECK (r.finite);
        CHECK (r.rms > 0.05f);
        CHECK (r.peak < 8.0f);
    }

    // Tout à fond : doit rester fini et borné.
    {
        S::Settings s;
        s.drive = 1.0f; s.fold = 1.0f; s.ring = 1.0f; s.crush = 1.0f; s.feedback = 1.0f;
        s.reso1 = 1.0f; s.reso2 = 1.0f; s.mode2 = S::Mode::bandpass; s.parallel = true;
        s.envAmount = 1.0f; s.lfoDepth = 1.0f; s.lfoRateHz = 30.0f; s.lfoShape = S::Shape::random;
        s.outDb = 12.0f;
        const auto r = runSherm (s, 55.0f, 3.0f, 1.0f);
        CHECK (r.finite);
        CHECK (r.peak < 40.0f);
    }

    // LFO calé sur le tempo, enveloppe qui suit l'entrée, valeurs extrêmes.
    for (int sync = 0; sync <= 5; ++sync)
    {
        S::Settings s;
        s.lfoDepth = 1.0f; s.lfoSync = sync; s.lfoShape = (S::Shape) (sync % 5);
        s.trigger = S::Trigger::input; s.envAmount = -1.0f; s.attackMs = 0.5f; s.decayMs = 5000.0f;
        s.freq1 = 20000.0f; s.freq2 = 20.0f; s.mode2 = S::Mode::highpass; s.reso2 = 1.0f;
        const auto r = runSherm (s, 220.0f, 1.5f);
        CHECK (r.finite);
        CHECK (r.peak < 20.0f);
    }

    // Mix à 0 : le son passe sans changement.
    {
        S::Settings s;
        s.mix = 0.0f;
        const auto r = runSherm (s, 110.0f);
        CHECK (std::abs (r.peak - 0.25f) < 0.01f);
    }

    // Budget CPU : 10 s de son stéréo avec tout activé doivent se calculer
    // bien plus vite que le temps réel (marge large pour les machines lentes).
    {
        S::Settings s;
        s.fold = 0.5f; s.ring = 0.3f; s.crush = 0.2f; s.feedback = 0.3f;
        s.mode2 = S::Mode::bandpass; s.lfoDepth = 0.5f;
        const auto t0 = std::chrono::steady_clock::now();
        runSherm (s, 110.0f, 10.0f);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  /sherm : 10 s de son calculées en %.0f ms (%.2f %% d'un cœur)\n", seconds * 1000.0, seconds * 10.0);
        CHECK (seconds < 1.0);
    }
}

void testShermCommands()
{
    MapStore store;
    cmdr::Engine e (store);
    e.execute ("/sherm reso 1 90");
    CHECK_NEAR (store.values["sherm.reso1"], 90.0f);
    e.execute ("/sherm f1 2khz");
    CHECK_NEAR (store.values["sherm.f1"], 2000.0f);
    e.execute ("/sherm mode2 bp; /sherm route parallel");
    CHECK_NEAR (store.values["sherm.mode2"], 2.0f);
    CHECK_NEAR (store.values["sherm.route"], 1.0f);
    e.execute ("/sherm env -50");
    CHECK_NEAR (store.values["sherm.env"], -50.0f);
    e.execute ("/sherm sync 1/8");
    CHECK_NEAR (store.values["sherm.sync"], 4.0f);
    e.execute ("/sherm rate 0.25hz");
    CHECK_NEAR (store.values["sherm.rate"], 0.25f);
    e.execute ("/sherm in kick");
    CHECK_NEAR (store.values["sherm.in"], 1.0f);

    // Le panneau tient sur un écran, avec un potard cliquable par réglage.
    e.execute ("/sherm");
    const auto screen = e.render ({}, {}, {}, 0.0);
    CHECK (screen.hotspots.size() == cmdr::findModule ("sherm")->params.size());
    bool overflow = false;
    for (const auto& line : screen.lines)
        if (line.find ("more line") != std::string::npos)
            overflow = true;
    CHECK (! overflow);
    for (const auto& line : screen.lines)
        CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);

    // L'aide de /sherm est plus longue que l'écran : elle défile.
    e.execute ("/help sherm");
    auto help = e.render ({}, {}, {}, 0.0);
    bool hasMore = false;
    for (const auto& line : help.lines)
        if (line.find ("PgDn") != std::string::npos)
            hasMore = true;
    CHECK (hasMore);
    e.scroll (100);
    help = e.render ({}, {}, {}, 0.0);
    bool showsExample = false;
    for (const auto& line : help.lines)
        if (line.find ("Example") != std::string::npos)
            showsExample = true;
    CHECK (showsExample);
}

// ---------------------------------------------------------------------------
// /kick : son, séquenceur et commandes.
// ---------------------------------------------------------------------------
void testKick()
{
    using K = cmdr::dsp::Kick;
    constexpr double sr = 48000.0;

    auto renderHits = [] (const K::Settings& s, std::vector<K::Hit> hits, int samples)
    {
        K kick;
        kick.prepare (sr);
        std::vector<float> out ((size_t) samples, 0.0f);
        constexpr int block = 256;
        for (int start = 0; start < samples; start += block)
        {
            const int n = std::min (block, samples - start);
            std::vector<K::Hit> inBlock;
            for (const auto& h : hits)
                if (h.offset >= start && h.offset < start + n)
                    inBlock.push_back ({ h.offset - start, h.velocity });
            kick.render (out.data() + start, n, s, inBlock.data(), (int) inBlock.size());
        }
        return out;
    };

    auto rmsBetween = [] (const std::vector<float>& x, double fromS, double toS)
    {
        double sum = 0.0;
        const auto a = (size_t) (fromS * sr), b = std::min (x.size(), (size_t) (toS * sr));
        for (size_t i = a; i < b; ++i)
            sum += (double) x[i] * x[i];
        return b > a ? std::sqrt (sum / (double) (b - a)) : 0.0;
    };

    // Un coup : du son au début, silence après la fin du corps.
    {
        K::Settings s;
        const auto out = renderHits (s, { { 0, 1.0f } }, (int) sr);
        bool finite = true;
        float peak = 0.0f;
        for (float v : out)
        {
            finite = finite && std::isfinite (v);
            peak = std::max (peak, std::abs (v));
        }
        CHECK (finite);
        CHECK (peak > 0.2f && peak <= 1.0f);
        CHECK (rmsBetween (out, 0.0, 0.2) > 0.1);
        CHECK (rmsBetween (out, 0.7, 1.0) < 0.001);
    }

    // decay plus long = corps plus long.
    {
        K::Settings shortKick, longKick;
        shortKick.decayMs = 150.0f;
        longKick.decayMs = 800.0f;
        const auto a = renderHits (shortKick, { { 0, 1.0f } }, (int) sr);
        const auto b = renderHits (longKick, { { 0, 1.0f } }, (int) sr);
        CHECK (rmsBetween (b, 0.3, 0.5) > 10.0 * rmsBetween (a, 0.3, 0.5) + 1.0e-4);
    }

    // Relance pendant un coup : pas de saut brutal (le coup précédent s'efface).
    {
        K::Settings s;
        s.drive = 0.0f; s.dist = K::Dist::soft; s.click = 0.0f;
        const auto out = renderHits (s, { { 0, 1.0f }, { 4800, 1.0f } }, 9600);
        float maxJump = 0.0f;
        for (size_t i = 4790; i < 4810; ++i)
            maxJump = std::max (maxJump, std::abs (out[i + 1] - out[i]));
        CHECK (maxJump < 0.35f);
    }

    // Réglages extrêmes, coups très rapprochés : fini et borné.
    for (int d = 0; d < 3; ++d)
    {
        K::Settings s;
        s.dist = (K::Dist) d; s.drive = 1.0f; s.click = 1.0f; s.tone = 1.0f; s.sweepSt = 60.0f;
        s.bendMs = 2.0f; s.decayMs = 2000.0f; s.lowHz = 20000.0f; s.levelDb = 6.0f; s.pitchHz = 120.0f;
        std::vector<K::Hit> hits;
        for (int i = 0; i < 200; ++i)
            hits.push_back ({ i * 240, 1.0f });
        const auto out = renderHits (s, hits, (int) sr);
        bool ok = true;
        for (float v : out)
            ok = ok && std::isfinite (v) && std::abs (v) < 4.0f;
        CHECK (ok);
    }

    // CPU : 10 s à 190 BPM en doubles croches.
    {
        K::Settings s;
        std::vector<K::Hit> hits;
        const int stepSamples = (int) (sr * 60.0 / 190.0 / 4.0);
        for (int i = 0; i * stepSamples < (int) sr * 10; ++i)
            hits.push_back ({ i * stepSamples, 1.0f });
        const auto t0 = std::chrono::steady_clock::now();
        renderHits (s, hits, (int) sr * 10);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  /kick : 10 s de doubles croches en %.0f ms (%.2f %% d'un cœur)\n", seconds * 1000.0, seconds * 10.0);
        CHECK (seconds < 0.5);
    }
}

void testPattern()
{
    cmdr::StepPattern p;
    CHECK (p.parse ("x...X... x.x.| ..x.") == 16);
    CHECK (p.toString (16) == "x...X...x.x...x.");
    CHECK (p.toString (32) == "x...X...x.x...x.x...X...x.x...x.");
    CHECK (p.parse ("xyz") == 0);
    CHECK (p.toString (4) == "x...");
    p.fourOnTheFloor();
    CHECK (p.toString (16) == "X...x...x...x...");
    p.randomise (42);
    CHECK (p.get (0) != cmdr::StepPattern::off || p.get (4) != cmdr::StepPattern::off);
    p.clear();
    CHECK (p.toString (8) == "........");

    MapStore store;
    cmdr::Engine e (store);
    CHECK (e.kickPattern.toString (16) == "X...x...x...x...");

    e.execute ("/kick seq x.x.X.x.");
    CHECK (e.kickPattern.toString (8) == "x.x.X.x.");
    CHECK_NEAR (store.values["kick.steps"], 0.0f);   // 8 pas
    e.execute ("/kick steps 32");
    CHECK_NEAR (store.values["kick.steps"], 2.0f);
    e.execute ("/kick step 2 X");
    CHECK (e.kickPattern.get (1) == cmdr::StepPattern::accent);
    e.execute ("/kick step 2");
    CHECK (e.kickPattern.get (1) == cmdr::StepPattern::off);
    e.execute ("/kick step 99");
    CHECK (contains (lastMessage (e), "step"));
    e.execute ("/kick seq nimporte");
    CHECK (contains (lastMessage (e), "Pattern"));
    e.execute ("/kick seq 4");
    CHECK (e.kickPattern.toString (16) == "X...x...x...x...");
    e.execute ("/kick seq clear");
    CHECK (e.kickPattern.toString (16) == "................");

    // Clic sur un pas : silence -> joué -> accent -> silence.
    e.toggleStep ("kick.step.3");
    CHECK (e.kickPattern.get (3) == cmdr::StepPattern::on);
    e.toggleStep ("kick.step.3");
    CHECK (e.kickPattern.get (3) == cmdr::StepPattern::accent);
    CHECK (e.commandFor ("kick.step.3") == "/kick step 4 X");
    e.toggleStep ("kick.step.3");
    CHECK (e.kickPattern.get (3) == cmdr::StepPattern::off);

    // Le panneau : 12 potards + 32 pas cliquables, tout tient sur l'écran.
    e.execute ("/kick");
    cmdr::HostInfo host;
    host.kickStep = 5;
    const auto screen = e.render (host, {}, {}, 0.0);
    CHECK (screen.hotspots.size() == 12 + 32);
    bool playhead = false;
    for (const auto& line : screen.lines)
    {
        CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        if (line.find ("< >") != std::string::npos)
            playhead = true;
    }
    CHECK (playhead);

    // 64 pas : 4 lignes de grille, toujours sans débordement.
    e.execute ("/kick steps 64");
    const auto big = e.render (host, {}, {}, 0.0);
    CHECK (big.hotspots.size() == 12 + 64);
    for (const auto& line : big.lines)
        CHECK (line.find ("more line") == std::string::npos);

    // Complétion.
    const auto c = e.complete ("/kick se");
    CHECK (std::find (c.begin(), c.end(), "/kick seq") != c.end());
}
void testBass()
{
    using B = cmdr::dsp::Bass;
    constexpr double sr = 48000.0;
    const int step = (int) (sr * 60.0 / 180.0 / 4.0);

    auto renderNotes = [] (const B::Settings& s, std::vector<B::Note> notes, std::vector<int> ducks, int samples)
    {
        B bass;
        bass.prepare (sr);
        std::vector<float> out ((size_t) samples, 0.0f);
        constexpr int block = 256;
        for (int start = 0; start < samples; start += block)
        {
            const int n = std::min (block, samples - start);
            std::vector<B::Note> inBlock;
            for (auto note : notes)
                if (note.offset >= start && note.offset < start + n)
                {
                    note.offset -= start;
                    inBlock.push_back (note);
                }
            std::vector<int> d;
            for (int o : ducks)
                if (o >= start && o < start + n)
                    d.push_back (o - start);
            bass.render (out.data() + start, n, s, inBlock.data(), (int) inBlock.size(), d.data(), (int) d.size());
        }
        return out;
    };

    auto rms = [] (const std::vector<float>& x, int a, int b)
    {
        double sum = 0.0;
        b = std::min (b, (int) x.size());
        for (int i = a; i < b; ++i)
            sum += (double) x[(size_t) i] * x[(size_t) i];
        return b > a ? std::sqrt (sum / (double) (b - a)) : 0.0;
    };

    // Une note : du son pendant la gate, silence après.
    {
        B::Settings s;
        const auto out = renderNotes (s, { { 0, 41.0f, 1.0f, step } }, {}, step * 4);
        bool finite = true;
        float peak = 0.0f;
        for (float v : out)
        {
            finite = finite && std::isfinite (v);
            peak = std::max (peak, std::abs (v));
        }
        CHECK (finite);
        CHECK (peak > 0.1f && peak <= 1.0f);
        CHECK (rms (out, step / 4, step) > 0.03);
        CHECK (rms (out, step * 2, step * 4) < 1.0e-4);
    }

    // Duck : la basse baisse juste après un coup de kick.
    {
        B::Settings s;
        s.duck = 1.0f;
        const auto free = renderNotes (s, { { 0, 41.0f, 1.0f, step * 4 } }, {}, step * 4);
        const auto ducked = renderNotes (s, { { 0, 41.0f, 1.0f, step * 4 } }, { step }, step * 4);
        CHECK (rms (ducked, step + 200, step + 2000) < 0.5 * rms (free, step + 200, step + 2000));
    }

    // Formes d'onde et réglages extrêmes, notes enchaînées : fini et borné.
    for (int w = 0; w < 3; ++w)
    {
        B::Settings s;
        s.wave = (B::Wave) w; s.reso = 1.0f; s.envAmount = 1.0f; s.cutoffHz = 8000.0f; s.drive = 1.0f;
        s.decayMs = 10.0f; s.glideMs = 300.0f; s.levelDb = 6.0f; s.duck = 1.0f;
        std::vector<B::Note> notes;
        std::vector<int> ducks;
        for (int i = 0; i < 200; ++i)
        {
            notes.push_back ({ i * 240, 24.0f + (float) ((i * 7) % 60), 1.0f, 200 });
            ducks.push_back (i * 480);
        }
        const auto out = renderNotes (s, notes, ducks, (int) sr);
        bool ok = true;
        for (float v : out)
            ok = ok && std::isfinite (v) && std::abs (v) < 4.0f;
        CHECK (ok);
    }

    // CPU : 10 s de doubles croches à 180 BPM.
    {
        B::Settings s;
        std::vector<B::Note> notes;
        for (int i = 0; i * step < (int) sr * 10; ++i)
            notes.push_back ({ i * step, 41.0f, 1.0f, step / 2 });
        const auto t0 = std::chrono::steady_clock::now();
        renderNotes (s, notes, {}, (int) sr * 10);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  /bass : 10 s de doubles croches en %.0f ms (%.2f %% d'un cœur)\n", seconds * 1000.0, seconds * 10.0);
        CHECK (seconds < 0.5);
    }
}

void testBassCommands()
{
    MapStore store;
    cmdr::Engine e (store);

    // Par défaut : tonalité F, octave 2, calée sur les trous du kick.
    CHECK_NEAR (store.values["bass.key"], 5.0f);
    CHECK_NEAR (store.values["bass.follow"], 1.0f);
    CHECK (e.bassPattern.toString (4) == ".xxx");

    // Notes.
    e.execute ("/bass notes 0 0 7 0 12 0 3 0");
    CHECK (e.bassNotes[2].load() == 7);
    CHECK (e.bassNotes[4].load() == 12);
    e.execute ("/bass notes 99");
    CHECK (contains (lastMessage (e), "-24"));
    e.execute ("/bass notes clear");
    CHECK (e.bassNotes[2].load() == 0);

    // Écrire une séquence sort du mode follow.
    e.execute ("/bass seq x.x.x.x.");
    CHECK_NEAR (store.values["bass.follow"], 0.0f);
    CHECK (e.bassPattern.toString (8) == "x.x.x.x.");

    // /bass seq clear, /bass reset.
    e.execute ("/bass seq clear");
    CHECK (e.bassPattern.toString (8) == "........");
    e.execute ("/bass cut 2000");
    e.execute ("/bass notes 5 5");
    e.execute ("/bass reset");
    CHECK_NEAR (store.values["bass.cut"], 300.0f);
    CHECK_NEAR (store.values["bass.follow"], 1.0f);
    CHECK (e.bassNotes[0].load() == 0);
    CHECK (e.bassPattern.toString (4) == ".xxx");

    // /seq clear vide tout, /seq reset remet tout.
    e.execute ("/seq clear");
    CHECK (e.kickPattern.toString (16) == "................");
    CHECK (e.bassPattern.toString (16) == "................");
    e.execute ("/seq reset");
    CHECK (e.kickPattern.toString (16) == "X...x...x...x...");
    CHECK (e.bassPattern.toString (4) == ".xxx");

    // Clic sur un pas en mode follow : la grille calculée devient éditable.
    e.toggleStep ("bass.step.0");
    CHECK_NEAR (store.values["bass.follow"], 0.0f);
    CHECK (e.bassPattern.get (0) == cmdr::StepPattern::on);
    CHECK (e.bassPattern.get (1) == cmdr::StepPattern::on);
    CHECK (e.bassPattern.get (4) == cmdr::StepPattern::off);

    // Panneau : 15 potards + 64 pas, tout tient sur l'écran.
    e.execute ("/bass steps 64");
    e.execute ("/bass");
    cmdr::HostInfo host;
    host.bassStep = 3;
    const auto screen = e.render (host, {}, {}, 0.0);
    CHECK (screen.hotspots.size() == 15 + 64);
    for (const auto& line : screen.lines)
    {
        CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        CHECK (line.find ("more line") == std::string::npos);
    }

    // /reset remet tout le plugin.
    e.execute ("/kick seq x.x.");
    e.execute ("/reset");
    CHECK (e.kickPattern.toString (16) == "X...x...x...x...");
    CHECK_NEAR (store.values["bass.steps"], 1.0f);
}
void testMonit()
{
    constexpr double sr = 48000.0;
    constexpr double pi = 3.14159265358979323846;

    // L'anneau garde le dernier son et repère les temps.
    {
        cmdr::MonitorTap tap;
        std::vector<float> l (512), r (512);
        for (int i = 0; i < 512; ++i)
        {
            l[(size_t) i] = (float) i;
            r[(size_t) i] = (float) -i;
        }
        const double beat = 1000.0;
        tap.push (l.data(), r.data(), 512, sr, true, 0.9, beat);   // le temps 1 tombe à 100 échantillons
        CHECK (tap.writePosition() == 512);
        CHECK (tap.lastBeat() == 100);
        CHECK (tap.lastBar() == -1);
        float a[4], b[4];
        CHECK (tap.read (512, 4, a, b));
        CHECK_NEAR (a[3], 511.0f);
        CHECK_NEAR (b[0], -508.0f);
        CHECK (! tap.read (600, 4, a, b));   // pas encore écrit
        tap.push (l.data(), r.data(), 512, sr, true, 3.9, beat);   // temps 4 = début de mesure
        CHECK (tap.lastBar() == 512 + 100);
        tap.push (l.data(), r.data(), 512, sr, false, 0.0, beat);
        CHECK (tap.lastBeat() == -1);
    }

    auto feed = [&] (cmdr::MonitorTap& tap, auto&& fn, double seconds)
    {
        std::vector<float> l (256), r (256);
        long long t = 0;
        for (int blocks = 0; blocks < (int) (seconds * sr / 256); ++blocks)
        {
            for (int i = 0; i < 256; ++i, ++t)
                fn (t, l[(size_t) i], r[(size_t) i]);
            tap.push (l.data(), r.data(), 256, sr, true, (double) (t - 256) / 24000.0, 24000.0);
        }
    };

    // Sinus 1 kHz pleine échelle : le spectre culmine vers 1 kHz, autour de 0 dB.
    {
        cmdr::MonitorTap tap;
        feed (tap, [&] (long long t, float& l, float& r) { l = r = (float) std::sin (2.0 * pi * 1000.0 * (double) t / sr); }, 1.0);
        cmdr::MonitorAnalyzer a;
        a.update (tap, 1000.0, cmdr::MonitorAnalyzer::ScopeLength::beat);
        int best = 0;
        for (int c = 1; c < cmdr::MonitorAnalyzer::spectrumColumns; ++c)
            if (a.spectrumDb[(size_t) c] > a.spectrumDb[(size_t) best])
                best = c;
        const float f = cmdr::MonitorAnalyzer::columnFrequency (best);
        CHECK (f > 850.0f && f < 1180.0f);
        CHECK (std::abs (a.spectrumDb[(size_t) best]) < 2.0f);
        CHECK (a.spectrumDb[5] < -50.0f);                // rien vers 30 Hz
        CHECK (std::abs (a.peakHoldDb[0]) < 0.1f);      // crête 0 dB
        CHECK (std::abs (a.rmsDb[0] + 3.01f) < 0.1f);   // RMS -3 dB
        CHECK (a.correlation > 0.99f);
        CHECK (a.widthPercent < 1.0f);
        CHECK (a.scopeSynced);
        float top = -1.0f;
        for (float v : a.scopeMax)
            top = std::max (top, v);
        CHECK (top > 0.9f);
    }

    // Opposition de phase : corrélation -1. Bruit indépendant : vers 0, large.
    {
        cmdr::MonitorTap tap;
        feed (tap, [&] (long long t, float& l, float& r) { l = 0.5f * (float) std::sin (0.01 * (double) t); r = -l; }, 0.5);
        cmdr::MonitorAnalyzer a;
        a.update (tap, 1000.0, cmdr::MonitorAnalyzer::ScopeLength::free);
        CHECK (a.correlation < -0.99f);
        CHECK (a.widthPercent > 900.0f);

        cmdr::MonitorTap noisy;
        unsigned seed = 1;
        auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 16777216.0f - 0.5f; };
        feed (noisy, [&] (long long, float& l, float& r) { l = rnd(); r = rnd(); }, 0.5);
        cmdr::MonitorAnalyzer b;
        b.update (noisy, 1000.0, cmdr::MonitorAnalyzer::ScopeLength::bar);
        CHECK (std::abs (b.correlation) < 0.1f);
        CHECK (b.widthPercent > 80.0f && b.widthPercent < 120.0f);
    }

    // Silence : rien ne casse, rien ne s'affiche de travers.
    {
        cmdr::MonitorTap tap;
        cmdr::MonitorAnalyzer a;
        a.update (tap, 1000.0, cmdr::MonitorAnalyzer::ScopeLength::beat);
        CHECK (! a.hasSignal);
        cmdr::MonitorView view;
        for (int m = 0; m < 3; ++m)
        {
            view.mode = (cmdr::MonitorView::Mode) m;
            view.frozen = m == 2;
            const auto lines = cmdr::renderMonitor (a, view);
            CHECK (lines.size() == 31);
            for (const auto& line : lines)
                CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        }
    }

    // Commandes.
    MapStore store;
    cmdr::Engine e (store);
    CHECK (! e.monitOpen);
    e.execute ("/monit");
    CHECK (e.monitOpen);
    e.execute ("/monit scope bar kick");
    CHECK (e.monit.mode == cmdr::MonitorView::Mode::scope);
    CHECK (e.monit.length == cmdr::MonitorAnalyzer::ScopeLength::bar);
    CHECK (e.monit.source == 1);
    e.execute ("/monit freeze");
    CHECK (e.monit.frozen);
    e.execute ("/monit freeze");
    CHECK (! e.monit.frozen);
    e.execute ("/monit spectrum");
    CHECK (e.monit.mode == cmdr::MonitorView::Mode::spectrum);
    e.execute ("/monit banana");
    CHECK (contains (lastMessage (e), "/monit all|spectrum"));
    e.execute ("/monit close");
    CHECK (! e.monitOpen);
    e.execute ("monit out");
    CHECK (e.monitOpen);
    CHECK (e.monit.source == 0);
    const auto c = e.complete ("/monit sp");
    CHECK (std::find (c.begin(), c.end(), "/monit spectrum") != c.end());
}
void testPerc()
{
    using P = cmdr::dsp::Perc;
    constexpr double sr = 48000.0;

    auto render = [] (const P::Settings& s, std::vector<P::Hit> hits, int samples)
    {
        P perc;
        perc.prepare (sr);
        std::vector<float> l ((size_t) samples, 0.0f), r ((size_t) samples, 0.0f);
        for (int start = 0; start < samples; start += 256)
        {
            const int n = std::min (256, samples - start);
            std::vector<P::Hit> in;
            for (auto h : hits)
                if (h.offset >= start && h.offset < start + n)
                {
                    h.offset -= start;
                    in.push_back (h);
                }
            perc.render (l.data() + start, r.data() + start, n, s, in.data(), (int) in.size());
        }
        return std::make_pair (l, r);
    };
    auto rms = [] (const std::vector<float>& x, int a, int b)
    {
        double sum = 0.0;
        for (int i = a; i < b; ++i)
            sum += (double) x[(size_t) i] * x[(size_t) i];
        return std::sqrt (sum / std::max (1, b - a));
    };

    // Silence tant qu'aucun coup n'est joué.
    {
        P::Settings s;
        const auto [l, r] = render (s, {}, 4800);
        CHECK (rms (l, 0, 4800) < 1.0e-6 && rms (r, 0, 4800) < 1.0e-6);
    }

    // Chaque voix : du son au coup, presque rien une seconde après, et le pan respecté.
    for (int v = 0; v < P::numVoices; ++v)
    {
        P::Settings s;
        s.voices[(size_t) v].pan = -1.0f;
        const auto [l, r] = render (s, { { 0, v, 1.0f } }, (int) sr * 2);
        bool finite = true;
        for (float x : l)
            finite = finite && std::isfinite (x);
        CHECK (finite);
        CHECK (rms (l, 0, 2400) > 0.005);
        CHECK (rms (r, 0, 2400) < 1.0e-4);                 // tout à gauche
        CHECK (rms (l, (int) sr + 48000 / 2, (int) sr * 2) < 0.1 * rms (l, 0, 2400) + 1.0e-5);
    }

    // decay plus long = son plus long (tom).
    {
        P::Settings a, b;
        a.voices[P::tom].decayMs = 80.0f;
        b.voices[P::tom].decayMs = 900.0f;
        const auto ra = render (a, { { 0, P::tom, 1.0f } }, 24000);
        const auto rb = render (b, { { 0, P::tom, 1.0f } }, 24000);
        CHECK (rms (rb.first, 9600, 14400) > 10.0 * rms (ra.first, 9600, 14400) + 1.0e-5);
    }

    // Tout à fond, coups très serrés : fini et borné.
    {
        P::Settings s;
        for (auto& v : s.voices)
        {
            v.dirt = 1.0f; v.color = 1.0f; v.levelDb = 6.0f; v.decayMs = 5000.0f;
        }
        s.voices[P::ring].tuneHz = 2000.0f;
        s.drive = 1.0f;
        s.crush = 1.0f;
        std::vector<P::Hit> hits;
        for (int i = 0; i < 400; ++i)
            hits.push_back ({ i * 120, i % 4, 1.0f });
        const auto [l, r] = render (s, hits, (int) sr);
        bool ok = true;
        for (size_t i = 0; i < l.size(); ++i)
            ok = ok && std::isfinite (l[i]) && std::isfinite (r[i]) && std::abs (l[i]) < 8.0f && std::abs (r[i]) < 8.0f;
        CHECK (ok);
    }

    // CPU : 10 s, les 4 voix sur chaque double croche à 180 BPM.
    {
        P::Settings s;
        std::vector<P::Hit> hits;
        const int step = (int) (sr * 60.0 / 180.0 / 4.0);
        for (int i = 0; i * step < (int) sr * 10; ++i)
            for (int v = 0; v < 4; ++v)
                hits.push_back ({ i * step, v, 1.0f });
        const auto t0 = std::chrono::steady_clock::now();
        render (s, hits, (int) sr * 10);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  /perc : 10 s, 4 voix sur chaque pas, en %.0f ms (%.2f %% d'un cœur)\n", seconds * 1000.0, seconds * 10.0);
        CHECK (seconds < 0.8);
    }
}

void testPercCommands()
{
    MapStore store;
    cmdr::Engine e (store);
    CHECK (e.percPatterns[0].toString (16) == "..x...x...x...x.");

    // Choix de la voix affichée, puis réglage court.
    e.execute ("/perc tom");
    CHECK_NEAR (store.values["perc.voice"], 2.0f);
    e.execute ("/perc tune 150");
    CHECK_NEAR (store.values["perc.tom.tune"], 150.0f);
    e.execute ("/perc metal decay 200");
    CHECK_NEAR (store.values["perc.metal.decay"], 200.0f);
    CHECK_NEAR (store.values["perc.voice"], 2.0f);      // l'affichage ne change pas
    e.execute ("/perc clap dirt 80");
    CHECK_NEAR (store.values["perc.clap.dirt"], 80.0f);
    e.execute ("/perc swing 30; /perc crush 20");
    CHECK_NEAR (store.values["perc.swing"], 30.0f);
    CHECK_NEAR (store.values["perc.crush"], 20.0f);
    e.execute ("/perc tom.level -3");
    CHECK_NEAR (store.values["perc.tom.level"], -3.0f);
    e.execute ("/undo");
    CHECK_NEAR (store.values["perc.tom.level"], -9.0f);

    // Séquences par voix, dans les deux ordres.
    e.execute ("/perc seq tom x.x.");
    CHECK (e.percPatterns[2].toString (4) == "x.x.");
    e.execute ("/perc clap seq X...");
    CHECK (e.percPatterns[3].get (0) == cmdr::StepPattern::accent);
    e.execute ("/perc step ring 2 X");
    CHECK (e.percPatterns[1].get (1) == cmdr::StepPattern::accent);
    e.execute ("/perc step 2 X");
    CHECK (contains (lastMessage (e), "Name the voice"));
    e.execute ("/perc seq metal reset");
    CHECK (e.percPatterns[0].toString (16) == "..x...x...x...x.");
    e.execute ("/perc seq clear");
    for (const auto& p : e.percPatterns)
        CHECK (p.toString (16) == "................");
    e.execute ("/perc seq reset");
    CHECK (e.percPatterns[2].toString (16) == "......x...x..x..");
    e.execute ("/seq clear");
    CHECK (e.percPatterns[0].toString (16) == "................");
    e.execute ("/seq reset");
    CHECK (e.percPatterns[0].toString (16) == "..x...x...x...x.");

    // Clic sur un pas d'une ligne.
    e.toggleStep ("perc.clap.step.5");
    CHECK (e.percPatterns[3].get (5) == cmdr::StepPattern::on);
    CHECK (e.commandFor ("perc.clap.step.5") == "/perc step clap 6 x");

    // Panneau : 6 réglages communs + 6 de la voix, 4 lignes de 16 pas, rien ne déborde.
    e.execute ("/perc steps 64");
    e.execute ("/perc ring");
    cmdr::HostInfo host;
    host.percStep = 37;   // page 33-48
    const auto screen = e.render (host, {}, {}, 0.0);
    CHECK (screen.hotspots.size() == 12 + 4 * 16);
    bool page = false, ringKnobs = false;
    for (const auto& line : screen.lines)
    {
        CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        CHECK (line.find ("more line") == std::string::npos);
        page = page || line.find ("Steps 33-48 of 64") != std::string::npos;
        ringKnobs = ringKnobs || line.find ("knobs: ring") != std::string::npos;
    }
    CHECK (page);
    CHECK (ringKnobs);
    bool hasStep37 = false;
    for (const auto& h : screen.hotspots)
        hasStep37 = hasStep37 || h.paramId == "perc.tom.step.37";
    CHECK (hasStep37);

    // /perc reset, /sherm in perc, /monit perc, complétion.
    e.execute ("/perc reset");
    CHECK_NEAR (store.values["perc.swing"], 0.0f);
    CHECK (e.percPatterns[3].get (5) == cmdr::StepPattern::off);
    e.execute ("/sherm in perc");
    CHECK_NEAR (store.values["sherm.in"], 4.0f);
    e.execute ("/monit perc");
    CHECK (e.monit.source == 3);
    const auto c = e.complete ("/perc t");
    CHECK (std::find (c.begin(), c.end(), "/perc tom") != c.end());
    CHECK (std::find (c.begin(), c.end(), "/perc tune") != c.end());
    const auto c2 = e.complete ("/perc seq c");
    CHECK (std::find (c2.begin(), c2.end(), "/perc seq clap") != c2.end());
}
void testArpNotes()
{
    using namespace cmdr::arp;
    int iv[16], seq[maxSequence];

    const int minor = chordIntervals (0, iv);
    CHECK (minor == 3 && iv[1] == 3 && iv[2] == 7);
    int n = sequence (iv, minor, 2, Direction::up, seq);
    CHECK (n == 6 && seq[0] == 0 && seq[3] == 12 && seq[5] == 19);
    n = sequence (iv, minor, 2, Direction::down, seq);
    CHECK (n == 6 && seq[0] == 19 && seq[5] == 0);
    n = sequence (iv, minor, 1, Direction::updown, seq);
    CHECK (n == 4 && seq[0] == 0 && seq[1] == 3 && seq[2] == 7 && seq[3] == 3);   // 0 3 7 3, sans répéter les bouts
    CHECK (noteAt (seq, n, 5, Direction::updown) == 3);
    CHECK (noteAt (seq, n, -1, Direction::updown) == 3);

    // Random : toujours la même suite, et toutes les notes finissent par sortir.
    n = sequence (iv, minor, 3, Direction::random, seq);
    CHECK (n == 9);
    bool seen[40] {};
    for (long long i = 0; i < 200; ++i)
    {
        CHECK (noteAt (seq, n, i, Direction::random) == noteAt (seq, n, i, Direction::random));
        seen[noteAt (seq, n, i, Direction::random)] = true;
    }
    CHECK (seen[0] && seen[31] && seen[19]);

    // Notes jouées avant un pas, motif de 5 pas dont 3 jouent.
    const bool played[5] = { true, false, true, true, false };
    CHECK (playedBefore (0, played, 5) == 0);
    CHECK (playedBefore (3, played, 5) == 2);
    CHECK (playedBefore (5, played, 5) == 3);
    CHECK (playedBefore (12, played, 5) == 6 + 1);
    CHECK (playedBefore (-5, played, 5) == -3);
    CHECK (stepsPerBeat (2) == 6);
}

void testArpSound()
{
    using A = cmdr::dsp::Arp;
    constexpr double sr = 48000.0;
    auto render = [] (const A::Settings& s, std::vector<A::Note> notes, int samples)
    {
        A a;
        a.prepare (sr);
        std::vector<float> l ((size_t) samples, 0.0f), r ((size_t) samples, 0.0f);
        for (int start = 0; start < samples; start += 256)
        {
            const int n = std::min (256, samples - start);
            std::vector<A::Note> in;
            for (auto note : notes)
                if (note.offset >= start && note.offset < start + n)
                {
                    note.offset -= start;
                    in.push_back (note);
                }
            a.render (l.data() + start, r.data() + start, n, s, in.data(), (int) in.size());
        }
        return std::make_pair (l, r);
    };
    auto rms = [] (const std::vector<float>& x, int a, int b)
    {
        double sum = 0.0;
        for (int i = a; i < b; ++i)
            sum += (double) x[(size_t) i] * x[(size_t) i];
        return std::sqrt (sum / std::max (1, b - a));
    };

    {
        A::Settings s;
        const auto [l, r] = render (s, { { 0, 57.0f, 1.0f, 4000 } }, 24000);
        CHECK (rms (l, 200, 4000) > 0.02);
        CHECK (rms (l, 12000, 24000) < 1.0e-4);           // silence après la note
        // width : gauche et droite différentes, width 0 : identiques.
        double diff = 0.0;
        for (int i = 0; i < 4000; ++i)
            diff += std::abs (l[(size_t) i] - r[(size_t) i]);
        CHECK (diff > 1.0);
        A::Settings mono;
        mono.width = 0.0f;
        const auto m = render (mono, { { 0, 57.0f, 1.0f, 4000 } }, 4800);
        double monoDiff = 0.0;
        for (int i = 0; i < 4000; ++i)
            monoDiff += std::abs (m.first[(size_t) i] - m.second[(size_t) i]);
        CHECK (monoDiff < 1.0e-3);
    }

    // Tout à fond, notes serrées, sweep extrême : fini et borné.
    for (int w = 0; w < 3; ++w)
    {
        A::Settings s;
        s.wave = (A::Wave) w; s.reso = 1.0f; s.envAmount = 1.0f; s.drive = 1.0f; s.cutoffHz = 12000.0f;
        s.cutoffOctaves = 3.0f; s.glideMs = 300.0f; s.width = 1.0f; s.levelDb = 6.0f; s.decayMs = 10.0f;
        std::vector<A::Note> notes;
        for (int i = 0; i < 300; ++i)
            notes.push_back ({ i * 160, 30.0f + (float) ((i * 5) % 70), 1.0f, 100 });
        const auto [l, r] = render (s, notes, (int) sr);
        bool ok = true;
        for (size_t i = 0; i < l.size(); ++i)
            ok = ok && std::isfinite (l[i]) && std::isfinite (r[i]) && std::abs (l[i]) < 4.0f && std::abs (r[i]) < 4.0f;
        CHECK (ok);
    }

    // CPU : 10 s de doubles croches à 180 BPM.
    {
        A::Settings s;
        std::vector<A::Note> notes;
        const int step = (int) (sr * 60.0 / 180.0 / 4.0);
        for (int i = 0; i * step < (int) sr * 10; ++i)
            notes.push_back ({ i * step, 53.0f + (float) (i % 4) * 3.0f, 0.8f, step / 2 });
        const auto t0 = std::chrono::steady_clock::now();
        render (s, notes, (int) sr * 10);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("  /arp : 10 s de doubles croches en %.0f ms (%.2f %% d'un cœur)\n", seconds * 1000.0, seconds * 10.0);
        CHECK (seconds < 0.5);
    }
}

void testArpCommands()
{
    MapStore store;
    cmdr::Engine e (store);
    CHECK (e.arpPattern.toString (16) == "xxXxxxXxxxXxxxXx");
    CHECK_NEAR (store.values["arp.key"], 0.0f);     // suit /bass
    CHECK_NEAR (store.values["arp.len"], 15.0f);    // 16 pas

    // Un motif de 7 pas règle la longueur à 7.
    e.execute ("/arp seq x.xX.xx");
    CHECK_NEAR (store.values["arp.len"], 6.0f);
    CHECK (e.arpPattern.toString (7) == "x.xX.xx");
    e.execute ("/arp len 12");
    CHECK_NEAR (store.values["arp.len"], 11.0f);

    // Notes perso : passent l'accord sur "notes".
    e.execute ("/arp notes 0 3 7 12 10");
    CHECK (e.arpNoteCount.load() == 5);
    CHECK (e.arpNotes[4].load() == 10);
    CHECK_NEAR (store.values["arp.chord"], 6.0f);
    e.execute ("/arp notes 0 x");
    CHECK (contains (lastMessage (e), "Notes:"));
    CHECK (e.arpNoteCount.load() == 5);
    e.execute ("/arp chord min7; /arp dir updown; /arp rate 1/16T; /arp key g");
    CHECK_NEAR (store.values["arp.chord"], 1.0f);
    CHECK_NEAR (store.values["arp.dir"], 2.0f);
    CHECK_NEAR (store.values["arp.rate"], 2.0f);
    CHECK_NEAR (store.values["arp.key"], 8.0f);
    e.execute ("/bass key g#");   // choix en majuscules tapés en minuscules
    CHECK_NEAR (store.values["bass.key"], 8.0f);

    // Panneau : 20 réglages + 12 pas cliquables, tout tient sans débordement.
    e.execute ("/arp");
    cmdr::HostInfo host;
    host.arpStep = 4;
    const auto screen = e.render (host, {}, {}, 0.0);
    CHECK (screen.hotspots.size() == 20 + 12);
    bool playhead = false;
    for (const auto& line : screen.lines)
    {
        CHECK (cmdr::text::displayLength (line) == cmdr::Screen::innerWidth + 2);
        CHECK (line.find ("more line") == std::string::npos);
        playhead = playhead || line.find ("<") != std::string::npos;
    }
    CHECK (playhead);

    // Remises à zéro, /sherm in arp, /monit arp.
    e.execute ("/seq clear");
    CHECK (e.arpPattern.toString (8) == "........");
    e.execute ("/arp reset");
    CHECK (e.arpPattern.toString (16) == "xxXxxxXxxxXxxxXx");
    CHECK (e.arpNoteCount.load() == 5);
    CHECK_NEAR (store.values["arp.chord"], 0.0f);
    e.execute ("/sherm in arp");
    CHECK_NEAR (store.values["sherm.in"], 5.0f);
    e.execute ("/monit arp");
    CHECK (e.monit.source == 4);
    const auto c = e.complete ("/arp no");
    CHECK (std::find (c.begin(), c.end(), "/arp notes") != c.end());
}
} // namespace

// ---------------------------------------------------------------------------
// /fx
// ---------------------------------------------------------------------------
struct FxResult
{
    bool finite = true;
    float rms = 0.0f, peak = 0.0f;
    std::vector<float> left, right;
};

// Signal d'essai : un kick court toutes les 0,5 s, ou un sinus.
FxResult runFx (cmdr::dsp::FxRack::Settings s, float sineHz, float seconds = 2.0f, bool kicks = false, double bpm = 140.0)
{
    constexpr double sr = 48000.0;
    cmdr::dsp::FxRack fx;
    fx.prepare (sr);
    const int total = (int) (seconds * sr);
    FxResult r;
    r.left.resize ((size_t) total);
    r.right.resize ((size_t) total);
    for (int i = 0; i < total; ++i)
    {
        const double t = i / sr;
        float x = sineHz > 0.0f ? 0.5f * (float) std::sin (2.0 * 3.14159265358979 * sineHz * t) : 0.0f;
        if (kicks)
        {
            const double k = std::fmod (t, 0.5);
            x += (float) (0.8 * std::exp (-k * 18.0) * std::sin (2.0 * 3.14159265358979 * (50.0 + 200.0 * std::exp (-k * 40.0)) * k));
        }
        r.left[(size_t) i] = x;
        r.right[(size_t) i] = x;
    }
    cmdr::dsp::FxRack::Transport t { bpm, 0.0, true };
    for (int pos = 0; pos < total; pos += 256)
    {
        const int n = std::min (256, total - pos);
        t.ppq = pos / sr * bpm / 60.0;
        fx.process (r.left.data() + pos, r.right.data() + pos, n, s, t);
    }
    double sum = 0.0;
    for (int i = 0; i < total; ++i)
    {
        const float l = r.left[(size_t) i], rr = r.right[(size_t) i];
        r.finite = r.finite && std::isfinite (l) && std::isfinite (rr);
        r.peak = std::max ({ r.peak, std::abs (l), std::abs (rr) });
        sum += (double) l * l;
    }
    r.rms = (float) std::sqrt (sum / std::max (1, total));
    return r;
}

// Énergie d'une fréquence (corrélation avec un sinus), sur la 2e moitié du signal.
float toneLevel (const std::vector<float>& x, float hz)
{
    constexpr double sr = 48000.0;
    double re = 0.0, im = 0.0;
    const size_t from = x.size() / 2;
    for (size_t i = from; i < x.size(); ++i)
    {
        const double ph = 2.0 * 3.14159265358979 * hz * (double) i / sr;
        re += x[i] * std::cos (ph);
        im += x[i] * std::sin (ph);
    }
    return (float) (2.0 * std::sqrt (re * re + im * im) / (double) (x.size() - from));
}

void testFxSound()
{
    using F = cmdr::dsp::FxRack;

    // Tout éteint : le son passe intact.
    {
        F::Settings s;
        const auto r = runFx (s, 440.0f, 0.5f);
        CHECK (r.finite);
        CHECK (std::abs (r.peak - 0.5f) < 0.01f);
    }

    // HARM : la 3e harmonique d'un sinus à 200 Hz apparaît (600 Hz), pas la 2e.
    {
        F::Settings s;
        s.harm.on = true; s.harm.freqHz = 200.0f; s.harm.harmonic = 3; s.harm.amount = 1.0f;
        const auto r = runFx (s, 200.0f, 1.0f);
        CHECK (r.finite);
        CHECK (toneLevel (r.left, 600.0f) > 0.1f);
        CHECK (toneLevel (r.left, 400.0f) < toneLevel (r.left, 600.0f) * 0.2f);
        // Harmonique 2 choisie : l'octave apparaît.
        s.harm.harmonic = 2;
        const auto o = runFx (s, 200.0f, 1.0f);
        CHECK (toneLevel (o.left, 400.0f) > 0.1f);
        // SUB : l'octave en dessous (100 Hz).
        s.harm.amount = 0.0f; s.harm.sub = 1.0f;
        const auto sub = runFx (s, 200.0f, 1.0f);
        CHECK (toneLevel (sub.left, 100.0f) > 0.05f);
    }

    // DIST : chaque type reste fini et borné, et ajoute des harmoniques.
    for (int type = 0; type < 6; ++type)
    {
        F::Settings s;
        s.dist.on = true; s.dist.type = type; s.dist.drive = 0.8f; s.dist.bias = 0.3f; s.dist.filter = type % 5;
        const auto r = runFx (s, 110.0f, 0.5f);
        CHECK (r.finite);
        CHECK (r.peak < 2.5f);
        CHECK (r.rms > 0.02f);
    }

    // FILTER : à gauche le passe-bas coupe les aigus, à droite le passe-haut coupe les graves.
    {
        F::Settings s;
        s.filter.on = true; s.filter.pos = -0.7f; s.filter.reso = 0.0f;
        const auto lp = runFx (s, 5000.0f, 0.5f);
        s.filter.pos = 0.7f;
        const auto hp = runFx (s, 60.0f, 0.5f);
        s.filter.pos = 0.0f; s.filter.reso = 1.0f;
        const auto open = runFx (s, 60.0f, 0.5f);
        CHECK (lp.rms < 0.05f);
        CHECK (hp.rms < 0.05f);
        CHECK (std::abs (open.rms - 0.3536f) < 0.05f);   // au centre : transparent, même résonance à fond
        s.filter.lfo = 3; s.filter.depth = 1.0f; s.filter.drive = 1.0f; s.filter.reso = 0.9f;
        CHECK (runFx (s, 300.0f, 1.0f).finite);
    }

    // EQ : coupe-bas à 500 Hz sur 60 Hz, +12 dB de grave.
    {
        F::Settings s;
        s.eq.on = true; s.eq.lowCutHz = 500.0f;
        CHECK (toneLevel (runFx (s, 60.0f, 0.5f).left, 60.0f) < 0.005f);
        s.eq.lowCutHz = 20.0f; s.eq.lowDb = 12.0f;
        CHECK (runFx (s, 50.0f, 0.5f).rms > 0.35f * 3.0f);
    }

    // HYPER : stéréo au-dessus de MONO, mono en dessous.
    {
        F::Settings s;
        s.hyper.on = true; s.hyper.mix = 1.0f; s.hyper.width = 1.0f; s.hyper.monoHz = 200.0f;
        const auto hi = runFx (s, 2000.0f, 1.0f);
        const auto lo = runFx (s, 50.0f, 1.0f);
        double sideHi = 0.0, sideLo = 0.0;
        for (size_t i = hi.left.size() / 2; i < hi.left.size(); ++i)
        {
            sideHi += std::abs (hi.left[i] - hi.right[i]);
            sideLo += std::abs (lo.left[i] - lo.right[i]);
        }
        CHECK (hi.finite && lo.finite);
        CHECK (sideHi > sideLo * 5.0);
    }

    // MOD : les trois modes, feedback à fond.
    for (int mode = 0; mode < 3; ++mode)
    {
        F::Settings s;
        s.mod.on = true; s.mod.mode = mode; s.mod.feedback = 1.0f; s.mod.depth = 1.0f; s.mod.sync = mode;
        const auto r = runFx (s, 300.0f, 1.0f);
        CHECK (r.finite);
        CHECK (r.peak < 3.0f);
    }

    // GRAIN : tape stop jusqu'au silence ; repeat et reverse restent finis.
    {
        F::Settings s;
        s.grain.on = true; s.grain.hold = true; s.grain.mode = 2; s.grain.stop = 0;   // 1/4 de temps
        const auto r = runFx (s, 440.0f, 1.0f);
        CHECK (r.finite);
        double tail = 0.0;
        for (size_t i = r.left.size() - 4800; i < r.left.size(); ++i)
            tail += std::abs (r.left[i]);
        CHECK (tail / 4800.0 < 0.01);
        for (int mode = 0; mode < 2; ++mode)
        {
            s.grain.mode = mode; s.grain.pitchSt = -12.0f; s.grain.decay = 0.2f;
            const auto g = runFx (s, 0.0f, 2.0f, true);
            CHECK (g.finite);
            CHECK (g.rms > 0.01f);
        }
        // Repeat sans décroissance : la tranche se répète à l'identique.
        s.grain.mode = 0; s.grain.pitchSt = 0.0f; s.grain.decay = 0.0f; s.grain.size = 2;   // 1/16 à 140 BPM
        const auto rep = runFx (s, 0.0f, 2.0f, true);
        const int seg = (int) std::lround (0.25 * 60.0 / 140.0 * 48000.0);
        const size_t a = (size_t) (seg * 2 + 500), b = a + (size_t) seg;
        CHECK (std::abs (rep.left[a] - rep.left[b]) < 1.0e-3f);
    }

    // SHIFT : un sinus à 1000 Hz décalé de +100 Hz sort à 1100 Hz.
    {
        F::Settings s;
        s.shift.on = true; s.shift.freqHz = 100.0f; s.shift.mix = 1.0f;
        const auto r = runFx (s, 1000.0f, 1.0f);
        CHECK (toneLevel (r.left, 1100.0f) > 0.3f);
        CHECK (toneLevel (r.left, 900.0f) < 0.05f);
        s.shift.mode = 1; s.shift.feedback = 1.0f;
        const auto ring = runFx (s, 1000.0f, 1.0f);
        CHECK (toneLevel (ring.left, 900.0f) > 0.1f);
        CHECK (toneLevel (ring.left, 1100.0f) > 0.1f);
    }

    // DELAY : l'écho arrive après 3/16 ; feedback 110 % reste borné.
    {
        F::Settings s;
        s.delay.on = true; s.delay.mode = 0; s.delay.mix = 0.5f; s.delay.feedback = 0.0f; s.delay.hpHz = 20.0f; s.delay.lpHz = 20000.0f;
        constexpr double sr = 48000.0;
        cmdr::dsp::FxRack fx;
        fx.prepare (sr);
        std::vector<float> l (48000, 0.0f), r (48000, 0.0f);
        l[0] = r[0] = 1.0f;
        cmdr::dsp::FxRack::Transport t { 120.0, 0.0, true };
        for (int pos = 0; pos < 48000; pos += 256)
            fx.process (l.data() + pos, r.data() + pos, 256, s, t);
        const int expected = (int) std::lround (0.75 * 0.5 * sr);   // 3/16 à 120 BPM = 375 ms
        int best = 0;
        for (int i = 1000; i < 48000; ++i)
            if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) best]) || best == 0)
                best = i;
        CHECK (std::abs (best - expected) < 3);

        s.delay.feedback = 1.1f; s.delay.mode = 1; s.delay.sat = 1.0f;
        const auto loud = runFx (s, 0.0f, 4.0f, true);
        CHECK (loud.finite);
        CHECK (loud.peak < 5.0f);
    }

    // REVERB : une queue après la fin du son ; duck sous le son sec.
    {
        F::Settings s;
        s.reverb.on = true; s.reverb.mix = 0.5f; s.reverb.decayS = 4.0f; s.reverb.lowCutHz = 20.0f;
        constexpr double sr = 48000.0;
        cmdr::dsp::FxRack fx;
        fx.prepare (sr);
        std::vector<float> l (96000, 0.0f), r (96000, 0.0f);
        for (int i = 0; i < 4800; ++i)
            l[(size_t) i] = r[(size_t) i] = 0.5f * (float) std::sin (i * 0.05);
        cmdr::dsp::FxRack::Transport t { 120.0, 0.0, true };
        for (int pos = 0; pos < 96000; pos += 256)
            fx.process (l.data() + pos, r.data() + pos, 256, s, t);
        double tail = 0.0;
        bool finite = true;
        for (size_t i = 24000; i < 48000; ++i)
        {
            tail += std::abs (l[i]);
            finite = finite && std::isfinite (l[i]);
        }
        CHECK (finite);
        CHECK (tail / 24000.0 > 0.001);
        s.reverb.decayS = 20.0f; s.reverb.size = 1.0f; s.reverb.mod = 1.0f; s.reverb.damp = 0.0f;
        const auto big = runFx (s, 0.0f, 4.0f, true);
        CHECK (big.finite);
        CHECK (big.peak < 4.0f);
    }

    // Tout allumé, dans le désordre : fini et borné.
    {
        F::Settings s;
        s.harm.on = s.dist.on = s.filter.on = s.eq.on = s.hyper.on = s.mod.on = s.shift.on = s.delay.on = s.reverb.on = true;
        s.grain.on = true; s.grain.autoBars = 1;
        s.order = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0 };
        const auto r = runFx (s, 0.0f, 4.0f, true);
        CHECK (r.finite);
        CHECK (r.peak < 10.0f);
    }

    // Allumer en cours de route : pas de clic (montée en 10 ms).
    {
        constexpr double sr = 48000.0;
        cmdr::dsp::FxRack fx;
        fx.prepare (sr);
        F::Settings s;
        s.dist.on = true; s.dist.type = 1; s.dist.drive = 1.0f;
        std::vector<float> l (512, 0.3f), r (512, 0.3f);
        fx.process (l.data(), r.data(), 512, s, { 120.0, 0.0, true });
        CHECK (std::abs (l[0] - 0.3f) < 0.05f);   // premier échantillon presque sec
    }
}

void testFxCommands()
{
    MapStore store;
    cmdr::Engine e (store);

    e.execute ("/fx");
    CHECK (e.currentView() == "/fx");
    e.execute ("/fx delay");
    CHECK_NEAR (store.values["fx.slot"], 8.0f);
    e.execute ("/fx on");
    CHECK_NEAR (store.values["fx.delay.on"], 1.0f);
    e.execute ("/fx time 1/8");
    CHECK_NEAR (store.values["fx.delay.time"], 2.0f);
    e.execute ("/fx reverb decay 8s");
    CHECK_NEAR (store.values["fx.reverb.decay"], 8000.0f);
    CHECK_NEAR (store.values["fx.slot"], 9.0f);
    e.execute ("/fx reverb on; /fx harm harm 5; /fx harm freq 80hz");
    CHECK_NEAR (store.values["fx.reverb.on"], 1.0f);
    CHECK_NEAR (store.values["fx.harm.harm"], 3.0f);   // "5" = 4e option
    CHECK_NEAR (store.values["fx.harm.freq"], 80.0f);
    e.execute ("/fx shift freq -200");
    CHECK_NEAR (store.values["fx.shift.freq"], -200.0f);
    e.execute ("/fx grain auto 4");
    CHECK_NEAR (store.values["fx.grain.auto"], 3.0f);  // 4bars
    e.execute ("/fx delay off");
    CHECK_NEAR (store.values["fx.delay.on"], 0.0f);
    e.execute ("/fx in kick");
    CHECK_NEAR (store.values["fx.in"], 1.0f);

    // Ordre de la chaîne.
    CHECK (e.fxOrderText() == "harm dist filter eq hyper mod grain shift delay reverb");
    e.execute ("/fx move reverb first");
    CHECK (e.fxOrderText() == "reverb harm dist filter eq hyper mod grain shift delay");
    e.execute ("/fx move harm down");
    CHECK (e.fxOrderText() == "reverb dist harm filter eq hyper mod grain shift delay");
    e.execute ("/fx order delay dist");
    CHECK (e.fxOrderText() == "delay dist reverb harm filter eq hyper mod grain shift");
    e.execute ("/fx order nope");
    CHECK (e.fxOrderText() == "delay dist reverb harm filter eq hyper mod grain shift");
    CHECK (e.parseFxOrder ("shift grain"));
    CHECK (e.fxOrderText() == "shift grain delay dist reverb harm filter eq hyper mod");
    e.execute ("/fx order reset");
    CHECK (e.fxOrderText() == "harm dist filter eq hyper mod grain shift delay reverb");

    // Clics : choisir, monter, descendre.
    CHECK (cmdr::Engine::isActionId ("fx.pick.eq"));
    CHECK (! cmdr::Engine::isActionId ("fx.eq.on"));
    e.clickAction ("fx.pick.eq");
    CHECK_NEAR (store.values["fx.slot"], 3.0f);
    e.clickAction ("fx.up.eq");
    CHECK (e.fxOrderText() == "harm dist eq filter hyper mod grain shift delay reverb");
    e.clickAction ("fx.down.reverb");   // déjà en bas : rien ne bouge
    CHECK (e.fxOrderText() == "harm dist eq filter hyper mod grain shift delay reverb");
    CHECK (contains (e.commandFor ("fx.up.eq"), "/fx move eq up"));
    CHECK (e.commandFor ("fx.delay.time") == "/fx delay time 1/8");

    // Écran : la chaîne et l'effet choisi, sans débordement, avec les zones cliquables.
    e.execute ("/fx delay");
    const auto screen = e.render ({}, {}, {}, 0.0);
    std::string all;
    for (const auto& l : screen.lines)
    {
        all += l + "\n";
        CHECK (cmdr::text::displayLength (l) == cmdr::Screen::innerWidth + 2);
    }
    CHECK (contains (all, "FX RACK"));
    CHECK (contains (all, "DUB DELAY"));
    CHECK (contains (all, "LIMIT"));
    CHECK (! contains (all, "more line"));
    bool knob = false, pick = false, toggle = false;
    for (const auto& h : screen.hotspots)
    {
        knob = knob || h.paramId == "fx.delay.fdbk";
        pick = pick || h.paramId == "fx.pick.reverb";
        toggle = toggle || h.paramId == "fx.harm.on";
    }
    CHECK (knob && pick && toggle);
    for (const auto* slot : cmdr::Engine::fxSlotNames)
    {
        e.execute (std::string ("/fx ") + slot);
        const auto s = e.render ({}, {}, {}, 0.0);
        std::string text;
        for (const auto& l : s.lines)
            text += l;
        CHECK (! contains (text, "more line"));
    }

    // Complétion.
    const auto c = e.complete ("/fx del");
    CHECK (std::find (c.begin(), c.end(), "/fx delay") != c.end());
    const auto c2 = e.complete ("/fx delay fd");
    CHECK (std::find (c2.begin(), c2.end(), "/fx delay fdbk") != c2.end());

    // /fx reset et /reset remettent l'ordre.
    e.execute ("/fx move delay first");
    e.execute ("/fx reset");
    CHECK (e.fxOrderText() == "harm dist filter eq hyper mod grain shift delay reverb");
    CHECK_NEAR (store.values["fx.reverb.on"], 0.0f);

    // /undo d'un réglage /fx.
    e.execute ("/fx delay mix 60");
    e.execute ("/undo");
    CHECK_NEAR (store.values["fx.delay.mix"], 25.0f);

    // /seq reset ne touche pas à l'ordre du rack.
    e.execute ("/fx move delay first");
    e.execute ("/seq reset");
    CHECK (cmdr::text::startsWith (e.fxOrderText(), "delay"));
}

void testFxOnly()
{
    MapStore store;
    cmdr::Engine e (store);
    e.settings.fxOnly = true;
    e.execute ("/kick drive 90");
    CHECK_NEAR (store.values["kick.drive"], 65.0f);
    CHECK (contains (lastMessage (e), "CMDR FX"));
    e.execute ("/fx dist on");
    CHECK_NEAR (store.values["fx.dist.on"], 1.0f);
    e.execute ("/sherm drive 50");
    CHECK_NEAR (store.values["sherm.drive"], 50.0f);
    e.goHome();
    std::string all;
    for (const auto& l : e.render ({}, {}, {}, 0.0).lines)
        all += l;
    CHECK (contains (all, "/fx"));
    CHECK (! contains (all, "/kick"));
    const auto c = e.complete ("/k");
    CHECK (std::find (c.begin(), c.end(), "/kick ") == c.end());
}

int main()
{
    const std::pair<const char*, std::function<void()>> suites[] = {
        { "texte", testText },
        { "valeurs", testValues },
        { "commandes", testCommands },
        { "souris", testMouseEdits },
        { "complétion", testCompletion },
        { "écran", testScreen },
        { "sherm (son)", testSherm },
        { "sherm (commandes)", testShermCommands },
        { "kick (son)", testKick },
        { "kick (séquenceur)", testPattern },
        { "bass (son)", testBass },
        { "bass (commandes)", testBassCommands },
        { "perc (son)", testPerc },
        { "perc (commandes)", testPercCommands },
        { "arp (notes)", testArpNotes },
        { "arp (son)", testArpSound },
        { "arp (commandes)", testArpCommands },
        { "monit", testMonit },
        { "fx (son)", testFxSound },
        { "fx (commandes)", testFxCommands },
        { "fx (CMDR FX)", testFxOnly },
    };

    for (const auto& [name, fn] : suites)
    {
        std::printf ("• %s\n", name);
        fn();
    }

    std::printf ("\n%d vérifications, %d échec(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
