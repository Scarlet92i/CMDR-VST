// Tests automatiques du moteur de commandes (sans JUCE).
// Lancer : ctest --test-dir build   (ou ./build/cmdr_tests)
#include "../src/core/Engine.h"
#include "../src/core/Params.h"
#include "../src/core/Text.h"
#include "../src/dsp/Sherm.h"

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

    e.execute ("/tnoe");
    CHECK (contains (lastMessage (e), "/tone"));

    e.execute ("tone");
    CHECK (contains (lastMessage (e), "/tone"));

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

    auto c = e.complete ("/to");
    CHECK (c.size() == 1 && c[0] == "/tone ");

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
} // namespace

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
    };

    for (const auto& [name, fn] : suites)
    {
        std::printf ("• %s\n", name);
        fn();
    }

    std::printf ("\n%d vérifications, %d échec(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
