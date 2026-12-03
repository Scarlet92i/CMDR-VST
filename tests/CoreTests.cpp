// Tests automatiques du moteur de commandes (sans JUCE).
// Lancer : ctest --test-dir build   (ou ./build/cmdr_tests)
#include "../src/core/Engine.h"
#include "../src/core/Params.h"
#include "../src/core/Text.h"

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

    e.execute ("/theme ambre");
    CHECK (e.settings.theme == "ambre");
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
    CHECK (lastMessage (e) == "teufeur");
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
    };

    for (const auto& [name, fn] : suites)
    {
        std::printf ("• %s\n", name);
        fn();
    }

    std::printf ("\n%d vérifications, %d échec(s)\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
