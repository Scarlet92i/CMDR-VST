#include "Engine.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>

#ifndef CMDR_VERSION
 #define CMDR_VERSION "0.0.0"
#endif

namespace cmdr
{
const char* const versionString = CMDR_VERSION;

namespace
{
    const std::vector<std::string> builtinCommands {
        "/help", "/home", "/undo", "/redo", "/reset", "/theme", "/zoom", "/name", "/art", "/clear", "/stop", "/play", "/seq", "/monit",
    };

    const std::vector<std::string> linuxCommands {
        "ls", "whoami", "uptime", "clear", "exit", "help", "cd", "sudo", "pwd",
    };

    std::string formatPlain (float v)
    {
        char buf[32];
        if (std::fabs (v - std::round (v)) < 0.05f)
            std::snprintf (buf, sizeof (buf), "%d", (int) std::lround (v));
        else
            std::snprintf (buf, sizeof (buf), "%.1f", (double) v);
        return buf;
    }

    std::string unitSuffix (Unit u)
    {
        switch (u)
        {
            case Unit::percent: return "%";
            case Unit::hertz: return "hz";
            case Unit::milliseconds: return "ms";
            case Unit::decibels: return "db";
            case Unit::semitones: return "st";
            case Unit::choice:
            case Unit::none: break;
        }
        return {};
    }

    std::string boxLine (const std::string& content)
    {
        return "║" + text::padRight (content, Screen::innerWidth) + "║";
    }

    std::string rule (const char* left, const char* fill, const char* right)
    {
        return std::string (left) + text::repeat (fill, Screen::innerWidth) + right;
    }

    // Coupe une ligne UTF-8 à `width` caractères affichés.
    std::string clip (const std::string& utf8, int width)
    {
        std::string out;
        int count = 0;
        for (size_t i = 0; i < utf8.size(); ++i)
        {
            const auto c = (unsigned char) utf8[i];
            if ((c & 0xC0) != 0x80)
            {
                if (count == width)
                    break;
                ++count;
            }
            out += utf8[i];
        }
        return out;
    }
} // namespace

std::string renderMeterBar (float rmsDb, float peakHoldDb)
{
    constexpr int cells = 30;
    const int filled = std::clamp ((int) std::floor ((rmsDb + 60.0f) / 2.0f + 0.5f), 0, cells);
    const int hold = peakHoldDb > -60.0f ? std::clamp ((int) std::ceil ((peakHoldDb + 60.0f) / 2.0f) - 1, 0, cells - 1) : -1;

    std::string bar = "▕";
    for (int i = 0; i < cells; ++i)
    {
        if (i == hold && i >= filled)
            bar += "│";
        else if (i < filled)
            bar += i < 24 ? "█" : (i < 27 ? "▓" : "▒");
        else
            bar += "░";
    }
    bar += "▏";
    return bar;
}

std::string renderKnob (float normalised)
{
    static const char* const states[] = { "(/o )", "(-o )", "(\\o )", "( | )", "( o/)", "( o-)", "( o\\)" };
    const int index = std::clamp ((int) std::lround (normalised * 6.0f), 0, 6);
    return states[index];
}

std::vector<std::vector<std::string>> splitArtFrames (const std::string& art)
{
    std::vector<std::vector<std::string>> frames (1);
    for (const auto& line : text::splitLines (art))
    {
        if (text::trim (line) == "---")
        {
            frames.emplace_back();
            continue;
        }
        frames.back().push_back (line);
    }
    frames.erase (std::remove_if (frames.begin(), frames.end(), [] (const auto& f) { return f.empty(); }), frames.end());
    return frames;
}

const char* const Engine::percLaneNames[Engine::percLanes] = { "metal", "ring", "tom", "clap" };

int Engine::percLaneIndex (const std::string& name)
{
    for (int i = 0; i < percLanes; ++i)
        if (text::lower (name) == percLaneNames[i])
            return i;
    return -1;
}


// ---------------------------------------------------------------------------
// /fx : rack d'effets
// ---------------------------------------------------------------------------
const char* const Engine::fxSlotNames[Engine::fxSlots] = { "harm", "dist", "filter", "eq", "hyper", "mod", "grain", "shift", "delay", "reverb" };

namespace
{
    struct FxInfo { const char* full; const char* desc; };
    const FxInfo fxInfo[Engine::fxSlots] = {
        { "HARMONICS", "Adds chosen harmonics in a band of the spectrum." },
        { "DISTORTION", "Tube, clip, fold, diode, rectifier or crush." },
        { "DJ FILTER", "Left = low-pass, right = high-pass. Synced LFO." },
        { "EQ", "Low cut, low shelf, mid bell, high shelf." },
        { "HYPER / WIDTH", "Detuned copies spread wide, lows stay mono." },
        { "CHORUS·FLANGER·PHASER", "Sweeping modulation, free or tempo-locked." },
        { "STUTTER · TAPE STOP", "Live: /fx grain hold on, or set auto." },
        { "FREQ SHIFT · RING", "Cold, metallic, off-key. Feedback sweeps." },
        { "DUB DELAY", "Tempo echoes, filtered and saturated in the loop." },
        { "ABYSS REVERB", "Dark, huge space. Duck keeps the lows clean." },
    };

    std::string upper (std::string s)
    {
        for (auto& c : s)
            c = (char) std::toupper ((unsigned char) c);
        return s;
    }
} // namespace

int Engine::fxSlotIndex (const std::string& name)
{
    const auto n = text::lower (name);
    for (int i = 0; i < fxSlots; ++i)
        if (n == fxSlotNames[i])
            return i;
    return -1;
}

void Engine::resetFxOrder()
{
    for (int i = 0; i < fxSlots; ++i)
        fxOrder[(size_t) i].store (i);
}

std::string Engine::fxOrderText() const
{
    std::string out;
    for (const auto& o : fxOrder)
        out += (out.empty() ? "" : " ") + std::string (fxSlotNames[std::clamp (o.load(), 0, fxSlots - 1)]);
    return out;
}

bool Engine::parseFxOrder (const std::string& orderText)
{
    // Les emplacements nommés passent en tête, dans cet ordre ; les autres suivent.
    std::vector<int> named;
    for (const auto& word : text::tokenize (orderText))
    {
        const int slot = fxSlotIndex (word);
        if (slot < 0)
            return false;
        if (std::find (named.begin(), named.end(), slot) == named.end())
            named.push_back (slot);
    }
    if (named.empty())
        return false;
    std::vector<int> order = named;
    for (const auto& o : fxOrder)
        if (std::find (order.begin(), order.end(), o.load()) == order.end())
            order.push_back (o.load());
    for (int i = 0; i < fxSlots && i < (int) order.size(); ++i)
        fxOrder[(size_t) i].store (order[(size_t) i]);
    return true;
}

int Engine::fxPosition (int slot) const
{
    for (int i = 0; i < fxSlots; ++i)
        if (fxOrder[(size_t) i].load() == slot)
            return i;
    return -1;
}

void Engine::moveFxSlot (int slot, int newPosition)
{
    const int from = fxPosition (slot);
    if (from < 0)
        return;
    newPosition = std::clamp (newPosition, 0, fxSlots - 1);
    std::vector<int> order;
    for (const auto& o : fxOrder)
        order.push_back (o.load());
    order.erase (order.begin() + from);
    order.insert (order.begin() + newPosition, slot);
    for (int i = 0; i < fxSlots; ++i)
        fxOrder[(size_t) i].store (order[(size_t) i]);
}

std::string Engine::fxSelected() const
{
    const auto* spec = findParam ("fx.slot");
    return fxSlotNames[std::clamp ((int) std::lround (store.get (spec->id)), 0, fxSlots - 1)];
}

bool Engine::isActionId (const std::string& id)
{
    return text::startsWith (id, "fx.pick.") || text::startsWith (id, "fx.up.") || text::startsWith (id, "fx.down.");
}

void Engine::clickAction (const std::string& id)
{
    const int slot = fxSlotIndex (id.substr (id.rfind ('.') + 1));
    if (slot < 0)
        return;
    std::vector<Change> changes;
    if (text::startsWith (id, "fx.pick."))
        setValue (*findParam ("fx.slot"), (float) slot, changes);
    else
        moveFxSlot (slot, fxPosition (slot) + (text::startsWith (id, "fx.up.") ? -1 : 1));
    if (! changes.empty())
    {
        undoStack.push_back (changes);
        redoStack.clear();
    }
    messageLines = { commandFor (id) };
}

bool Engine::moduleAvailable (const ModuleSpec& module) const
{
    if (! settings.fxOnly)
        return true;
    return module.name == "sherm" || module.name == "fx" || module.name == "out";
}

bool Engine::runFxCommand (const ModuleSpec& module, std::vector<std::string>& tokens, std::vector<Change>& changes)
{
    // /fx delay              → affiche le delay
    // /fx delay on|off       → allume / éteint
    // /fx delay time 3/16    → règle (comme /fx time 3/16 quand le delay est affiché)
    // /fx on|off             → l'effet affiché
    // /fx move delay up|down|1-10   /fx order harm dist …   /fx order reset
    view = View::module;
    viewModule = module.name;
    const auto key = text::lower (tokens[1]);

    if (key == "move")
    {
        const int slot = tokens.size() >= 3 ? fxSlotIndex (tokens[2]) : -1;
        if (slot < 0 || tokens.size() < 4)
        {
            say ("Usage: /fx move delay up|down|first|last|1-10");
            return true;
        }
        const auto where = text::lower (tokens[3]);
        const int pos = fxPosition (slot);
        if (where == "up") moveFxSlot (slot, pos - 1);
        else if (where == "down") moveFxSlot (slot, pos + 1);
        else if (where == "first") moveFxSlot (slot, 0);
        else if (where == "last") moveFxSlot (slot, fxSlots - 1);
        else if (const int n = std::atoi (where.c_str()); n >= 1 && n <= fxSlots) moveFxSlot (slot, n - 1);
        else
        {
            say ("Usage: /fx move delay up|down|first|last|1-10");
            return true;
        }
        setValue (*module.find ("slot"), (float) slot, changes);
        say ("/fx order: " + fxOrderText());
        return true;
    }

    if (key == "order")
    {
        std::string rest;
        for (size_t i = 2; i < tokens.size(); ++i)
            rest += tokens[i] + " ";
        if (text::lower (text::trim (rest)) == "reset")
            resetFxOrder();
        else if (! rest.empty() && ! parseFxOrder (rest))
        {
            say ("Name the effects in order, e.g. /fx order dist filter delay reverb (or /fx order reset).");
            return true;
        }
        say ("/fx order: " + fxOrderText());
        return true;
    }

    std::string selected = fxSelected();
    if (const int slot = fxSlotIndex (key); slot >= 0)
    {
        setValue (*module.find ("slot"), (float) slot, changes);
        selected = fxSlotNames[slot];
        if (tokens.size() == 2)
        {
            const bool isOn = store.get ("fx." + selected + ".on") > 0.5f;
            say (upper (selected) + (isOn ? " is on. " : " is off: /fx on to hear it. ") + "Set it with /fx <setting> <value>.");
            return true;
        }
        tokens.erase (tokens.begin() + 1);   // /fx delay time 3/16 → /fx time 3/16
    }

    auto word = text::lower (tokens[1]);
    if (word == "on" || word == "off")
    {
        setValue (*module.find (selected + ".on"), word == "on" ? 1.0f : 0.0f, changes);
        say ("/fx " + selected + " " + word);
        return true;
    }

    // Réglage de l'effet affiché : « time » → « delay.time ».
    if (module.find (word) == nullptr && word != "reset" && word != "help")
        if (module.find (selected + "." + word) != nullptr)
            tokens[1] = selected + "." + word;
    return false;
}

void Engine::renderFx (std::vector<std::string>& body, std::vector<Hotspot>& hotspots, int firstRow) const
{
    const auto* module = findModule ("fx");
    const auto selected = fxSelected();
    const int selectedSlot = fxSlotIndex (selected);
    auto valueOf = [this] (const std::string& id) { return store.get (id); };
    auto choiceText = [this] (const std::string& id) { const auto* p = findParam (id); return formatValue (*p, store.get (id)); };

    const auto input = choiceText ("fx.in");
    body.push_back (" /fx — FX RACK   input: " + input + "   click a slot · [x] on/off · ▲▼ order");
    hotspots.push_back ({ firstRow, 1 + 24, (int) input.size(), 1, "fx.in" });

    constexpr int leftWidth = 21;
    std::vector<std::string> left, right;

    left.push_back (" CHAIN (top first)");
    for (int i = 0; i < fxSlots; ++i)
    {
        const int slot = std::clamp (fxOrder[(size_t) i].load(), 0, fxSlots - 1);
        const std::string name = fxSlotNames[slot];
        const bool on = valueOf ("fx." + name + ".on") > 0.5f;
        char pos[4];
        std::snprintf (pos, sizeof (pos), "%2d", i + 1);
        left.push_back (std::string (slot == selectedSlot ? ">" : " ") + (on ? "[x] " : "[ ] ") + pos + " " + text::padRight (upper (name), 7) + " ▲ ▼");
        const int row = firstRow + 1 + (int) left.size() - 1;
        hotspots.push_back ({ row, 2, 3, 1, "fx." + name + ".on" });
        hotspots.push_back ({ row, 6, 10, 1, "fx.pick." + name });
        hotspots.push_back ({ row, 17, 2, 1, "fx.up." + name });
        hotspots.push_back ({ row, 19, 2, 1, "fx.down." + name });
    }
    const bool limit = valueOf ("out.limit") > 0.5f;
    left.push_back (std::string (" ") + (limit ? "[x]" : "[ ]") + " LIMIT  (last)");
    hotspots.push_back ({ firstRow + 1 + (int) left.size() - 1, 2, 3, 1, "out.limit" });
    left.emplace_back();
    left.push_back (" /fx move delay up");

    // Colonne de droite : l'effet choisi.
    const auto& info = fxInfo[selectedSlot];
    const bool on = valueOf ("fx." + selected + ".on") > 0.5f;
    const std::string state = on ? "[ ON ]" : "[OFF ]";
    const std::string heading = " " + upper (selected) + " — " + info.full;
    right.push_back (text::padRight (heading, 48 - (int) state.size()) + state);
    hotspots.push_back ({ firstRow + 1, 1 + leftWidth + 1 + 48 - (int) state.size(), (int) state.size(), 1, "fx." + selected + ".on" });
    right.push_back (std::string (" ") + info.desc);
    right.emplace_back();

    std::vector<const ParamSpec*> shown;
    for (const auto& p : module->params)
        if (text::startsWith (p.key, selected + ".") && p.key != selected + ".on")
            shown.push_back (&p);

    constexpr int columnWidth = 12;
    for (size_t start = 0; start < shown.size(); start += 4)
    {
        std::string labels, knobs, values;
        const int labelRow = firstRow + 1 + (int) right.size();
        for (size_t i = start; i < std::min (shown.size(), start + 4); ++i)
        {
            const auto& p = *shown[i];
            const float v = store.get (p.id);
            labels += text::centre (p.label, columnWidth);
            knobs += text::centre (p.isChoice() ? "[" + formatValue (p, v) + "]" : renderKnob (p.toNormalised (v)), columnWidth);
            values += text::centre (p.isChoice() ? std::string() : formatValue (p, v), columnWidth);
            hotspots.push_back ({ labelRow, 1 + leftWidth + 1 + (int) (i - start) * columnWidth, columnWidth, 3, p.id });
        }
        right.push_back (labels);
        right.push_back (knobs);
        right.push_back (values);
        right.emplace_back();
    }
    while (right.size() < 11)
        right.emplace_back();
    right.resize (11);

    // Petit dessin de l'effet, d'après ses réglages.
    std::string art;
    const std::string id = "fx." + selected + ".";
    if (selected == "filter")
    {
        const float pos = valueOf (id + "pos") / 100.0f;
        const int width = 25;
        const int at = std::clamp ((int) std::lround ((pos + 1.0f) * 0.5f * (width - 1)), 0, width - 1);
        std::string bar;
        for (int i = 0; i < width; ++i)
            bar += i == at ? "●" : (i == width / 2 ? "┼" : "─");
        art = " LP ├" + bar + "┤ HP";
    }
    else if (selected == "delay")
    {
        static const char* const shades[] = { "█", "▓", "▒", "░", "·" };
        float level = 1.0f;
        const float fb = valueOf (id + "fdbk") / 100.0f;
        const bool pingpong = std::lround (valueOf (id + "mode")) == 1;
        art = " ";
        for (int i = 0; i < 9; ++i)
        {
            const int shade = level > 0.7f ? 0 : level > 0.45f ? 1 : level > 0.25f ? 2 : level > 0.08f ? 3 : 4;
            art += std::string (shades[shade]) + (pingpong ? (i % 2 == 0 ? "L " : "R ") : "  ");
            level *= std::min (fb, 1.0f);
        }
        art += " " + choiceText (id + "time");
    }
    else if (selected == "reverb")
    {
        static const char* const ramp[] = { "█", "▇", "▆", "▅", "▄", "▃", "▂", "▁", " " };
        const float seconds = valueOf (id + "decay") / 1000.0f;
        art = " ";
        for (int i = 0; i < 30; ++i)
        {
            const float t = (float) i / 30.0f * 8.0f;   // 8 s d'écran
            const float level = std::pow (10.0f, -3.0f * t / std::max (0.3f, seconds));
            art += ramp[std::clamp ((int) std::lround ((1.0f - std::pow (level, 0.35f)) * 8.0f), 0, 8)];
        }
        art += "  " + formatValue (*findParam (id + "decay"), valueOf (id + "decay"));
    }
    else if (selected == "harm")
    {
        const int h = (int) std::lround (valueOf (id + "harm")) + 2;
        const int spread = (int) std::lround (valueOf (id + "spread"));
        art = " ";
        for (int k = 1; k <= 8; ++k)
        {
            bool used = k == 1;
            if (k >= 2)
                used = spread == 0 ? k == h : spread == 1 ? (k % 2 == 1 && k <= std::max (h, 3)) : spread == 2 ? (k % 2 == 0 && k <= h) : k <= h;
            art += std::to_string (k) + (used ? "█ " : "· ");
        }
        if (valueOf (id + "sub") > 0.5f)
            art += " +sub";
    }
    else if (selected == "hyper")
    {
        const int voices = (int) std::lround (valueOf (id + "voices")) + 2;
        const int spread = (int) std::lround (valueOf (id + "width") / 100.0f * 10.0f);
        std::string row (23, ' ');
        for (int v = 0; v < voices; ++v)
        {
            const int at = 11 + (int) std::lround (((float) v / (float) (voices - 1) * 2.0f - 1.0f) * (float) spread);
            row[(size_t) std::clamp (at, 0, 22)] = '|';
        }
        art = " L [" + row + "] R   " + std::to_string (voices) + " voices";
    }
    else if (selected == "grain")
    {
        const bool hold = valueOf (id + "hold") > 0.5f;
        art = std::string (" ") + (hold ? "▌▌▌▌ ▌▌ ▌ ▌  HOLD ON" : "▌    ready") + "   auto: " + choiceText (id + "auto");
    }
    else if (selected == "shift")
        art = " ∿∿∿ ⟋ " + formatValue (*findParam (id + "freq"), valueOf (id + "freq")) + " ⟋ ∿∿∿   " + choiceText (id + "mode");
    else if (selected == "mod")
        art = " ∿∿∿∿∿∿∿∿∿∿∿∿ " + choiceText (id + "mode") + "  " + (std::lround (valueOf (id + "sync")) > 0 ? choiceText (id + "sync") : formatValue (*findParam (id + "rate"), valueOf (id + "rate")));
    else if (selected == "dist")
        art = " IN ─▶ ╱╲╱ " + choiceText (id + "type") + " ─▶ OUT   filter " + choiceText (id + "filter");
    else if (selected == "eq")
        art = " ─╮  ╭──╮  ╭───  cut " + formatValue (*findParam (id + "lowcut"), valueOf (id + "lowcut"));
    right.push_back (art);
    right.push_back (" type: /fx " + selected + " <setting> <value>");

    const size_t rows = std::max (left.size(), right.size());
    for (size_t i = 0; i < rows; ++i)
    {
        const std::string l = i < left.size() ? left[i] : std::string();
        const std::string r = i < right.size() ? right[i] : std::string();
        body.push_back (text::padRight (l, leftWidth) + "│" + r);
    }
}

Engine::Engine (ParamStore& s) : store (s)
{
    resetPattern ({});
    resetFxOrder();
}

void Engine::resetPattern (const std::string& module)
{
    // Au premier lancement : /kick tape les 4 temps, /bass roule entre les kicks.
    if (module.empty() || module == "kick")
        kickPattern.fourOnTheFloor();
    if (module.empty() || module == "bass")
    {
        bassPattern.parse (".xxx");
        for (auto& n : bassNotes)
            n.store (0);
    }
    if (module.empty() || module == "arp")
    {
        arpPattern.parse ("xxXxxxXxxxXxxxXx");
        static constexpr int notes[] = { 0, 3, 7, 10, 12 };
        for (size_t i = 0; i < arpNotes.size(); ++i)
            arpNotes[i].store (i < 5 ? notes[i] : 0);
        arpNoteCount.store (5);
    }
    // /perc : métal sur les contretemps, roulement de tom clairsemé, une tôle, un clap.
    static const char* const percDefaults[percLanes] = { "..x...x...x...x.", "...x.......x....", "......x...x..x..", "............x..." };
    for (int i = 0; i < percLanes; ++i)
        if (module.empty() || module == "perc" || module == std::string ("perc.") + percLaneNames[i])
            percPatterns[(size_t) i].parse (percDefaults[i]);
}

std::string Engine::arpNotesText() const
{
    std::string s;
    for (int i = 0; i < arpNoteCount.load(); ++i)
    {
        const int n = arpNotes[(size_t) i].load();
        s += (i > 0 ? " " : "") + std::string (n > 0 ? "+" : "") + std::to_string (n);
    }
    return s;
}

std::string Engine::bassNotesText (int steps) const
{
    std::string s;
    for (int i = 0; i < steps && i < StepPattern::maxSteps; ++i)
    {
        const int n = bassNotes[(size_t) i].load();
        s += (i > 0 ? " " : "") + std::string (n > 0 ? "+" : "") + std::to_string (n);
    }
    return s;
}

bool Engine::parseBassNotes (const std::vector<std::string>& values)
{
    std::vector<int> read;
    for (const auto& v : values)
    {
        char* end = nullptr;
        const long n = std::strtol (v.c_str(), &end, 10);
        if (end == v.c_str() || *end != '\0' || n < -24 || n > 24)
            return false;
        read.push_back ((int) n);
    }
    if (read.empty() || read.size() > (size_t) StepPattern::maxSteps)
        return false;
    for (size_t i = 0; i < (size_t) StepPattern::maxSteps; ++i)
        bassNotes[i].store (read[i % read.size()]);
    return true;
}

std::string Engine::currentView() const
{
    switch (view)
    {
        case View::home: return "home";
        case View::module: return "/" + viewModule;
        case View::text: return "text";
        case View::art: return "art:" + artName;
    }
    return "home";
}

void Engine::say (const std::string& line)
{
    messageLines.push_back (line);
}

void Engine::scroll (int lines)
{
    if (view != View::text)
        return;
    textScroll = std::clamp (textScroll + lines, 0, std::max (0, (int) textLines.size() - 1));
}

void Engine::showText (std::vector<std::string> lines)
{
    textScroll = 0;
    textLines = std::move (lines);
    view = View::text;
}

void Engine::goHome()
{
    view = View::home;
    messageLines.clear();
}

std::vector<std::string> Engine::commandWords() const
{
    std::vector<std::string> words = builtinCommands;
    for (const auto& m : allModules())
        if (! m.hidden && moduleAvailable (m))
            words.push_back ("/" + m.name);
    for (const auto& c : linuxCommands)
        words.push_back (c);
    return words;
}

void Engine::runMonit (const std::vector<std::string>& tokens)
{
    // /monit [all|spectrum|scope] [out|kick|bass|perc|arp] [beat|bar|free] [freeze] — plusieurs mots possibles.
    const std::string usage = "/monit all|spectrum|scope out|kick|bass|perc|arp beat|bar|free freeze";
    if (tokens.size() == 1)
    {
        monitOpen = true;
        say ("Monitor open: all|spectrum|scope, source out|kick|bass|perc|arp.");
        say ("Scope length: beat|bar|free. /monit freeze holds, /monit close.");
        return;
    }

    for (size_t i = 1; i < tokens.size(); ++i)
    {
        const auto word = text::lower (tokens[i]);
        if (word == "close" || word == "off" || word == "hide")
        {
            monitOpen = false;
            say ("Monitor window closed.");
            return;
        }
        if (word == "open" || word == "on" || word == "show")
            continue;
        if (word == "all" || word == "both")
            monit.mode = MonitorView::Mode::all;
        else if (word == "spectrum" || word == "eq" || word == "fft")
            monit.mode = MonitorView::Mode::spectrum;
        else if (word == "scope" || word == "wave" || word == "waveform")
            monit.mode = MonitorView::Mode::scope;
        else if (word == "out" || word == "master")
            monit.source = 0;
        else if (word == "kick" || word == "/kick")
            monit.source = 1;
        else if (word == "bass" || word == "/bass")
            monit.source = 2;
        else if (word == "perc" || word == "/perc")
            monit.source = 3;
        else if (word == "arp" || word == "/arp")
            monit.source = 4;
        else if (word == "beat")
            monit.length = MonitorAnalyzer::ScopeLength::beat;
        else if (word == "bar")
            monit.length = MonitorAnalyzer::ScopeLength::bar;
        else if (word == "free")
            monit.length = MonitorAnalyzer::ScopeLength::free;
        else if (word == "freeze" || word == "hold")
            monit.frozen = ! monit.frozen;
        else
        {
            say ("Unknown /monit option: " + tokens[i] + ".");
            say (usage);
            return;
        }
    }

    monitOpen = true;
    const char* modeName = monit.mode == MonitorView::Mode::all ? "spectrum + scope"
                         : monit.mode == MonitorView::Mode::spectrum ? "spectrum" : "scope";
    say ("Monitor: " + std::string (modeName) + ", source " + monitorSourceName (monit.source)
         + (monit.frozen ? ", frozen (/monit freeze to resume)." : "."));
}

void Engine::unknown (const std::string& word)
{
    std::string best;
    int bestDistance = 3;
    for (const auto& candidate : commandWords())
    {
        const int d = text::editDistance (text::lower (word), candidate);
        if (d < bestDistance)
        {
            bestDistance = d;
            best = candidate;
        }
    }

    if (best.empty())
        say ("Unknown command: " + word + ". Type /help for the list.");
    else
        say ("Unknown command: " + word + ". Did you mean " + best + "?");
}

void Engine::execute (const std::string& line)
{
    messageLines.clear();

    std::vector<Change> changes;
    for (const auto& command : text::splitCommands (line))
        executeOne (command, changes);

    if (! changes.empty())
    {
        undoStack.push_back (changes);
        redoStack.clear();
        if (undoStack.size() > 200)
            undoStack.erase (undoStack.begin());
    }
}

void Engine::executeOne (const std::string& command, std::vector<Change>& changes)
{
    const auto tokens = text::tokenize (command);
    if (tokens.empty())
        return;

    const auto head = text::lower (tokens[0]);

    if (head[0] == '/')
    {
        if (const auto* module = findModule (head.substr (1)))
        {
            if (! moduleAvailable (*module))
            {
                say ("CMDR FX treats the audio of its track: /sherm, /fx, /out, /monit. Load CMDR for /" + module->name + ".");
                return;
            }
            runModuleCommand (*module, tokens, changes);
            return;
        }

        if (runBuiltin (tokens, changes))
            return;

        // L'invite met un « / » d'office : « /ls » lance aussi la commande Linux.
        if (std::find (linuxCommands.begin(), linuxCommands.end(), head.substr (1)) != linuxCommands.end())
        {
            auto plain = tokens;
            plain[0] = plain[0].substr (1);
            runLinuxCommand (plain);
            return;
        }

        unknown (tokens[0]);
        return;
    }

    if (std::find (linuxCommands.begin(), linuxCommands.end(), head) != linuxCommands.end())
    {
        runLinuxCommand (tokens);
        return;
    }

    // Un module ou une commande tapés sans « / » marchent aussi (« kick drive 80 »).
    if (findModule (head) != nullptr
        || std::find (builtinCommands.begin(), builtinCommands.end(), "/" + head) != builtinCommands.end())
    {
        executeOne ("/" + command, changes);
        return;
    }

    unknown (tokens[0]);
}

void Engine::setValue (const ParamSpec& spec, float value, std::vector<Change>& changes)
{
    const float before = store.get (spec.id);
    value = spec.clamp (value);
    store.set (spec.id, value);
    changes.push_back ({ spec.id, before, value });
}

StepPattern* Engine::patternFor (const std::string& module)
{
    return const_cast<StepPattern*> (static_cast<const Engine&> (*this).patternFor (module));
}

const StepPattern* Engine::patternFor (const std::string& module) const
{
    // "kick", "bass", ou une ligne de /perc : "perc.metal"…
    if (module == "kick")
        return &kickPattern;
    if (module == "bass")
        return &bassPattern;
    if (module == "arp")
        return &arpPattern;
    if (text::startsWith (module, "perc."))
        if (const int lane = percLaneIndex (module.substr (5)); lane >= 0)
            return &percPatterns[(size_t) lane];
    return nullptr;
}

bool Engine::followsKick (const ModuleSpec& module) const
{
    const auto* spec = module.find ("follow");
    return spec != nullptr && store.get (spec->id) > 0.5f;
}

bool Engine::isStepId (const std::string& id)
{
    return id.find (".step.") != std::string::npos;
}

namespace
{
    int stepsFor (const ModuleSpec& module, const ParamStore& store)
    {
        if (const auto* len = module.find ("len")) // /arp : longueur libre 1..16
            return std::clamp ((int) std::lround (store.get (len->id)) + 1, 1, 16);
        static constexpr int counts[] = { 8, 16, 32, 64 };
        if (const auto* spec = module.find ("steps"))
            return counts[std::clamp ((int) std::lround (store.get (spec->id)), 0, 3)];
        return 16;
    }

    char cellChar (StepPattern::Cell c)
    {
        return c == StepPattern::accent ? 'X' : (c == StepPattern::on ? 'x' : '.');
    }
} // namespace

void Engine::toggleStep (const std::string& stepId)
{
    if (! isStepId (stepId))
        return;
    const auto module = stepId.substr (0, stepId.find ('.'));
    auto* pattern = patternFor (stepId.substr (0, stepId.find (".step.")));
    if (pattern == nullptr)
        return;

    const int step = std::atoi (stepId.substr (stepId.rfind ('.') + 1).c_str());

    // Toucher un pas de /bass en mode « follow » : on garde ce qui joue et on passe en manuel.
    if (const auto* m = findModule (module); m != nullptr && followsKick (*m))
    {
        for (int i = 0; i < StepPattern::maxSteps; ++i)
            pattern->set (i, kickPattern.get (i) == StepPattern::off ? StepPattern::on : StepPattern::off);
        std::vector<Change> changes;
        setValue (*m->find ("follow"), 0.0f, changes);
        undoStack.push_back (changes);
        redoStack.clear();
    }

    const auto c = pattern->get (step);
    pattern->set (step, c == StepPattern::off ? StepPattern::on : (c == StepPattern::on ? StepPattern::accent : StepPattern::off));
    messageLines = { commandFor (stepId) };
}

void Engine::runPatternCommand (const ModuleSpec& module, StepPattern& pattern, const std::vector<std::string>& tokens, std::vector<Change>& changes,
                                const std::string& lane)
{
    // lane : ligne de /perc ("metal"…), vide pour /kick et /bass.
    const auto key = text::lower (tokens[1]);
    const std::string prefix = "/" + module.name + " ";
    const std::string lanePart = lane.empty() ? std::string() : lane + " ";
    const std::string idBase = module.name + (lane.empty() ? std::string() : "." + lane);
    view = View::module;
    viewModule = module.name;

    if (key == "notes" && module.name == "arp")
    {
        // /arp notes 0 3 7 12 10 : la liste jouée, en demi-tons depuis la tonique.
        if (tokens.size() >= 3)
        {
            std::vector<int> read;
            bool ok = tokens.size() - 2 <= arpNotes.size();
            for (size_t i = 2; i < tokens.size() && ok; ++i)
            {
                char* end = nullptr;
                const long n = std::strtol (tokens[i].c_str(), &end, 10);
                ok = end != tokens[i].c_str() && *end == '\0' && n >= -24 && n <= 36;
                read.push_back ((int) n);
            }
            if (! ok)
            {
                say ("Notes: 1 to 16 values, semitones from the root (-24..+36), e.g. " + prefix + "notes 0 3 7 12 10");
                return;
            }
            for (size_t i = 0; i < read.size(); ++i)
                arpNotes[i].store (read[i]);
            arpNoteCount.store ((int) read.size());
            if (const auto* chord = module.find ("chord"))
                setValue (*chord, chord->max, changes); // accord "notes"
        }
        say (prefix + "notes " + arpNotesText() + "   (chord: notes)");
        return;
    }

    if (key == "notes")
    {
        const int steps = stepsFor (module, store);
        if (tokens.size() < 3)
        {
            say (prefix + "notes " + bassNotesText (std::min (steps, 16)));
            return;
        }
        if (text::lower (tokens[2]) == "clear" || text::lower (tokens[2]) == "reset")
        {
            for (auto& n : bassNotes)
                n.store (0);
        }
        else if (! parseBassNotes ({ tokens.begin() + 2, tokens.end() }))
        {
            say ("Notes: semitones from the key, -24 to +24, e.g. " + prefix + "notes 0 0 7 0 12 0 3 0");
            return;
        }
        say (prefix + "notes → " + bassNotesText (std::min (steps, 16)));
        return;
    }

    // Écrire un motif à la main sort du mode « follow ».
    if (followsKick (module) && tokens.size() >= 3 && ! (key == "seq" && tokens.size() < 3))
    {
        for (int i = 0; i < StepPattern::maxSteps; ++i)
            pattern.set (i, kickPattern.get (i) == StepPattern::off ? StepPattern::on : StepPattern::off);
        setValue (*module.find ("follow"), 0.0f, changes);
    }

    if (key == "step")
    {
        const int n = tokens.size() >= 3 ? std::atoi (tokens[2].c_str()) : 0;
        const int steps = stepsFor (module, store);
        if (n < 1 || n > steps)
        {
            say (prefix + "step: give a step number from 1 to " + std::to_string (steps) + ", e.g. " + prefix + "step " + lanePart + "5 X");
            return;
        }
        const std::string id = idBase + ".step." + std::to_string (n - 1);
        if (tokens.size() >= 4)
        {
            const auto& v = tokens[3];
            const auto c = v == "X" || v == "2" ? StepPattern::accent : (v == "x" || v == "1" || v == "on" ? StepPattern::on : StepPattern::off);
            pattern.set (n - 1, c);
            messageLines.push_back (commandFor (id));
        }
        else
        {
            toggleStep (id);
        }
        return;
    }

    // /kick seq …
    const int steps = stepsFor (module, store);
    if (tokens.size() < 3)
    {
        say (prefix + "seq " + lanePart + pattern.toString (steps));
        return;
    }

    std::string arg;
    for (size_t i = 2; i < tokens.size(); ++i)
        arg += tokens[i];
    const auto lowered = text::lower (arg);

    if (lowered == "4" || lowered == "four")
        pattern.fourOnTheFloor();
    else if (lowered == "reset")
    {
        resetPattern (idBase);
        if (const auto* spec = module.find ("follow"))
            setValue (*spec, spec->def, changes);
    }
    else if (lowered == "clear" || lowered == "off")
        pattern.clear();
    else if (lowered == "random")
        pattern.randomise ((std::uint32_t) std::chrono::steady_clock::now().time_since_epoch().count());
    else
    {
        const int read = pattern.parse (arg);
        if (read == 0)
        {
            say ("Pattern: x = hit, X = accent, . = rest, e.g. " + prefix + "seq " + lanePart + "x...x...x...X...");
            return;
        }
        // Un motif de 8, 16, 32 ou 64 pas règle aussi la longueur.
        if (const auto* spec = module.find ("steps"); spec != nullptr && (read == 8 || read == 16 || read == 32 || read == 64))
            setValue (*spec, (float) (read == 8 ? 0 : read == 16 ? 1 : read == 32 ? 2 : 3), changes);
        // /arp : la longueur du motif tapé devient la longueur (1 à 16 pas).
        if (const auto* len = module.find ("len"); len != nullptr && read <= 16)
            setValue (*len, (float) (read - 1), changes);
    }

    say (prefix + "seq " + lanePart + "→ " + pattern.toString (stepsFor (module, store)));
}

bool Engine::runPercCommand (const ModuleSpec& module, std::vector<std::string>& tokens, std::vector<Change>& changes)
{
    // /perc tom            → affiche les réglages du tom
    // /perc tom tune 120   → règle le tom (comme /perc tune 120 quand le tom est affiché)
    // /perc seq tom x..x   /perc step tom 5 X   /perc tom seq x..x
    // /perc seq clear|reset|random → toutes les lignes
    const auto* voiceSpec = module.find ("voice");
    const int selected = std::clamp ((int) std::lround (store.get (voiceSpec->id)), 0, percLanes - 1);
    view = View::module;
    viewModule = module.name;

    if (const int lane = percLaneIndex (tokens[1]); lane >= 0)
    {
        if (tokens.size() == 2)
        {
            setValue (*voiceSpec, (float) lane, changes);
            say ("Knobs of the " + std::string (percLaneNames[lane]) + ". /perc tune, /perc decay… now set it.");
            return true;
        }
        const auto next = text::lower (tokens[2]);
        if (next == "seq" || next == "step")
            std::swap (tokens[1], tokens[2]);   // /perc tom seq … → /perc seq tom …
        else
        {
            tokens[1] = std::string (percLaneNames[lane]) + "." + next;   // /perc tom tune 120
            tokens.erase (tokens.begin() + 2);
            return false;
        }
    }

    const auto key = text::lower (tokens[1]);
    if (key == "seq" || key == "step")
    {
        const int lane = tokens.size() >= 3 ? percLaneIndex (tokens[2]) : -1;
        if (lane >= 0)
        {
            tokens.erase (tokens.begin() + 2);
            runPatternCommand (module, percPatterns[(size_t) lane], tokens, changes, percLaneNames[lane]);
            return true;
        }

        const int steps = stepsFor (module, store);
        const auto arg = tokens.size() >= 3 ? text::lower (tokens[2]) : std::string();
        if (key == "seq" && arg.empty())
        {
            for (int i = 0; i < percLanes; ++i)
                say ("/perc seq " + text::padRight (percLaneNames[i], 6) + percPatterns[(size_t) i].toString (std::min (steps, 32)));
            return true;
        }
        if (key == "seq" && (arg == "clear" || arg == "off" || arg == "reset" || arg == "random"))
        {
            auto seed = (std::uint32_t) std::chrono::steady_clock::now().time_since_epoch().count();
            for (auto& p : percPatterns)
            {
                if (arg == "random")
                    p.randomise (seed += 7919u);
                else
                    p.clear();
            }
            if (arg == "reset")
                resetPattern ("perc");
            say (arg == "random" ? "/perc: every lane randomised." : (arg == "reset" ? "/perc: original patterns back." : "/perc: every lane cleared."));
            return true;
        }
        say ("Name the voice (metal, ring, tom, clap), e.g. /perc " + key + (key == "seq" ? " metal ..x...x." : " tom 5 X"));
        return true;
    }

    // /perc tune 120 → réglage de la voix affichée.
    if (module.find (key) == nullptr && key != "reset" && key != "help")
        if (module.find (std::string (percLaneNames[selected]) + "." + key) != nullptr)
            tokens[1] = std::string (percLaneNames[selected]) + "." + key;
    return false;
}

std::vector<const ParamSpec*> Engine::visibleParams (const ModuleSpec& module) const
{
    // /perc : réglages communs, puis ceux de la voix choisie.
    std::vector<const ParamSpec*> out;
    std::string voice;
    if (module.name == "perc")
        if (const auto* v = module.find ("voice"))
            voice = percLaneNames[std::clamp ((int) std::lround (store.get (v->id)), 0, percLanes - 1)];
    if (module.name == "fx")
        voice = fxSelected();
    for (const auto& p : module.params)
        if (voice.empty() || p.key.find ('.') == std::string::npos || text::startsWith (p.key, voice + "."))
            out.push_back (&p);
    return out;
}

void Engine::runModuleCommand (const ModuleSpec& module, const std::vector<std::string>& tokens, std::vector<Change>& changes)
{
    if (tokens.size() == 1)
    {
        view = View::module;
        viewModule = module.name;
        return;
    }

    // Copie modifiable : /perc réécrit certains mots (/perc tom tune 120 → /perc tom.tune 120).
    std::vector<std::string> args = tokens;
    if (module.name == "perc" && runPercCommand (module, args, changes))
        return;
    if (module.name == "fx" && runFxCommand (module, args, changes))
        return;

    auto key = text::lower (args[1]);
    size_t valueIndex = 2;

    if (key == "help")
    {
        executeOne ("/help " + module.name, changes);
        return;
    }

    if (key == "seq" || key == "step" || (key == "notes" && (module.name == "bass" || module.name == "arp")))
    {
        if (auto* pattern = patternFor (module.name))
        {
            runPatternCommand (module, *pattern, args, changes);
            return;
        }
    }

    if (key == "reset")
    {
        for (const auto& p : module.params)
            setValue (p, p.def, changes);
        resetPattern (module.name);
        if (module.name == "fx")
            resetFxOrder();
        say ("/" + module.name + " reset to defaults.");
        return;
    }

    const ParamSpec* spec = module.find (key);

    // "/sherm reso 2 90" : le numéro colle au nom du réglage (reso2).
    if (spec == nullptr && args.size() >= 3)
    {
        if (const auto* joined = module.find (key + text::lower (args[2])))
        {
            spec = joined;
            key += text::lower (args[2]);
            valueIndex = 3;
        }
    }

    if (spec == nullptr)
    {
        std::string best;
        int bestDistance = 3;
        for (const auto& p : module.params)
        {
            const int d = text::editDistance (key, p.key);
            if (d < bestDistance)
            {
                bestDistance = d;
                best = p.key;
            }
        }

        if (best.empty())
            say ("/" + module.name + " has no setting '" + key + "'. Type /help " + module.name + ".");
        else
            say ("/" + module.name + " has no setting '" + key + "'. Did you mean " + best + "?");
        return;
    }

    if (args.size() <= valueIndex)
    {
        say ("/" + module.name + " " + spec->key + " = " + formatValue (*spec, store.get (spec->id)) + "   (" + spec->help + ")");
        return;
    }

    const auto parsed = parseValue (*spec, args[valueIndex], store.get (spec->id));
    if (! parsed.ok)
    {
        say ("/" + module.name + " " + spec->key + " : " + parsed.error + ".");
        return;
    }

    setValue (*spec, parsed.value, changes);
    say ("/" + module.name + " " + spec->key + " → " + formatValue (*spec, parsed.value));

    if (view != View::module || viewModule != module.name)
    {
        view = View::module;
        viewModule = module.name;
    }
}

bool Engine::runBuiltin (const std::vector<std::string>& tokens, std::vector<Change>& changes)
{
    const auto head = text::lower (tokens[0]);
    const auto arg = tokens.size() > 1 ? text::lower (tokens[1]) : std::string();

    if (head == "/help")
    {
        if (! arg.empty())
        {
            const auto* module = findModule (text::startsWith (arg, "/") ? arg.substr (1) : arg);
            if (module == nullptr)
            {
                say ("No help for '" + arg + "'.");
                return true;
            }

            std::vector<std::string> lines { "/" + module->name + " — " + module->title, module->help, "" };
            for (const auto& p : module->params)
            {
                std::string range;
                if (p.isChoice())
                {
                    for (const auto& c : p.choices)
                        range += (range.empty() ? "" : "|") + c;
                }
                else
                {
                    range = formatValue (p, p.min) + " … " + formatValue (p, p.max);
                }
                lines.push_back (text::padRight ("  " + p.key, 12) + text::padRight (range, 24) + p.help);
            }
            if (module->name == "perc")
            {
                lines.push_back (text::padRight ("  metal…", 12) + text::padRight ("metal|ring|tom|clap", 24) + "Show that voice's knobs.");
                lines.push_back (text::padRight ("  tom tune", 12) + text::padRight ("120hz", 24) + "Set one voice (or /perc tune 120).");
                lines.push_back (text::padRight ("  seq tom", 12) + text::padRight ("x...X...", 24) + "Pattern of one voice.");
                lines.push_back (text::padRight ("  seq", 12) + text::padRight ("clear|reset|random", 24) + "Every lane at once.");
                lines.push_back (text::padRight ("  step tom", 12) + text::padRight ("N [x|X|.]", 24) + "Set or toggle one step.");
                lines.push_back (text::padRight ("  MIDI", 12) + text::padRight ("C C# D D#", 24) + "metal ring tom clap (play ext).");
            }
            if (patternFor (module->name) != nullptr)
            {
                lines.push_back (text::padRight ("  seq", 12) + text::padRight ("x...X...", 24) + "Pattern: x hit, X accent, . rest.");
                lines.push_back (text::padRight ("  seq", 12) + text::padRight ("4|clear|random", 24) + "Ready-made patterns.");
                lines.push_back (text::padRight ("  step", 12) + text::padRight ("N [x|X|.]", 24) + "Set or toggle one step.");
                if (module->name == "bass")
                    lines.push_back (text::padRight ("  notes", 12) + text::padRight ("0 0 7 0 12 …", 24) + "Pitch of each step, semitones.");
                if (module->name == "arp")
                {
                    lines.push_back (text::padRight ("  notes", 12) + text::padRight ("0 3 7 12 10", 24) + "Your own notes (sets chord notes).");
                    lines.push_back (text::padRight ("  MIDI", 12) + text::padRight ("play ext|mix", 24) + "ext: held notes, mix: transpose.");
                }
            }
            lines.push_back ("");
            lines.push_back ("Example: /" + module->name + " " + module->params.front().key + " "
                             + (module->params.front().isChoice() ? module->params.front().choices.back()
                                                                   : formatPlain (module->params.front().def) + unitSuffix (module->params.front().unit)));
            showText (lines);
            return true;
        }

        std::vector<std::string> lines {
            "COMMANDS",
            "",
        };
        for (const auto& m : allModules())
            if (! m.hidden && moduleAvailable (m))
                lines.push_back (text::padRight ("  /" + m.name, 22) + m.help);
        lines.insert (lines.end(), {
            text::padRight ("  /module key value", 22) + "set directly, e.g. /tone level -6db",
            text::padRight ("  /help module", 22) + "settings of a module",
            text::padRight ("  /undo  /redo", 22) + "undo or redo",
            text::padRight ("  /theme green|amber", 22) + "screen colour",
            text::padRight ("  /zoom 100…200", 22) + "interface size",
            text::padRight ("  /name NAME", 22) + "name of this instance",
            text::padRight ("  /art [name]", 22) + "show an ASCII drawing",
            text::padRight ("  /home  (Esc)", 22) + "home screen",
            text::padRight ("  /stop  /play", 22) + "pause CMDR, then resume",
            text::padRight ("  /seq clear|reset", 22) + "empty or restore all sequences",
            text::padRight ("  /monit", 22) + "signal monitor window (spectrum, scope)",
            "",
            "Tab completes, Up recalls, ';' chains several commands.",
        });
        showText (lines);
        return true;
    }

    if (head == "/seq")
    {
        if (arg == "clear")
        {
            kickPattern.clear();
            bassPattern.clear();
            for (auto& lane : percPatterns)
                lane.clear();
            arpPattern.clear();
            for (const auto* name : { "bass" })
                if (const auto* m = findModule (name); m != nullptr && followsKick (*m))
                    setValue (*m->find ("follow"), 0.0f, changes);
            say ("All sequences cleared.");
        }
        else if (arg == "reset")
        {
            resetPattern ({});
            for (const auto* name : { "bass" })
                if (const auto* m = findModule (name))
                    setValue (*m->find ("follow"), m->find ("follow")->def, changes);
            say ("All sequences back to the original patterns.");
        }
        else
        {
            say ("/seq clear empties every sequence, /seq reset brings back the original patterns.");
        }
        return true;
    }

    if (head == "/monit" || head == "/monitor")
    {
        runMonit (tokens);
        return true;
    }

    if (head == "/stop" || head == "/pause")
    {
        paused.store (true);
        say ("Paused: CMDR stays silent while Ableton plays. Type /play to resume.");
        return true;
    }

    if (head == "/play")
    {
        paused.store (false);
        say ("Playing again.");
        return true;
    }

    if (head == "/home")
    {
        goHome();
        return true;
    }

    if (head == "/clear")
    {
        messageLines.clear();
        if (view == View::text)
            view = View::home;
        return true;
    }

    if (head == "/undo" || head == "/redo")
    {
        auto& from = head == "/undo" ? undoStack : redoStack;
        auto& to = head == "/undo" ? redoStack : undoStack;
        if (from.empty())
        {
            say (head == "/undo" ? "Nothing to undo." : "Nothing to redo.");
            return true;
        }

        auto group = from.back();
        from.pop_back();

        if (head == "/undo")
            for (auto it = group.rbegin(); it != group.rend(); ++it)
                store.set (it->id, it->before);
        else
            for (const auto& c : group)
                store.set (c.id, c.after);

        to.push_back (group);
        say (head == "/undo" ? "Undone (" + std::to_string (group.size()) + " setting(s))." : "Redone.");
        return true;
    }

    if (head == "/reset")
    {
        if (arg.empty())
        {
            for (const auto& m : allModules())
                for (const auto& p : m.params)
                    setValue (p, p.def, changes);
            resetPattern ({});
            resetFxOrder();
            say ("All settings and patterns are back to their defaults.");
            return true;
        }
        if (const auto* module = findModule (text::startsWith (arg, "/") ? arg.substr (1) : arg))
        {
            for (const auto& p : module->params)
                setValue (p, p.def, changes);
            resetPattern (module->name);
            if (module->name == "fx")
                resetFxOrder();
            say ("/" + module->name + " reset to defaults.");
            return true;
        }
        say ("Unknown module: " + arg + ".");
        return true;
    }

    if (head == "/theme")
    {
        if (arg == "green" || arg == "amber")
        {
            settings.theme = arg;
            say ("Theme " + arg + ".");
        }
        else
        {
            say ("Themes: green, amber.");
        }
        return true;
    }

    if (head == "/zoom")
    {
        const int z = std::atoi (arg.c_str());
        if (z >= 100 && z <= 200)
        {
            settings.zoom = z;
            say ("Zoom " + std::to_string (z) + " %.");
        }
        else
        {
            say ("Zoom between 100 and 200, e.g. /zoom 150.");
        }
        return true;
    }

    if (head == "/name")
    {
        if (tokens.size() < 2)
        {
            say ("This instance is called " + settings.name + ".");
            return true;
        }
        std::string name = tokens[1];
        std::transform (name.begin(), name.end(), name.begin(), [] (unsigned char c) { return (char) std::toupper (c); });
        settings.name = name.substr (0, 16);
        say ("Instance renamed " + settings.name + ".");
        return true;
    }

    if (head == "/art")
    {
        if (arg.empty())
        {
            std::string list;
            if (artNames)
                for (const auto& n : artNames())
                    list += (list.empty() ? "" : "  ") + n;
            say (list.empty() ? "No drawings found." : "Drawings: " + list);
            return true;
        }

        if (! artLookup || ! artLookup (arg).has_value())
        {
            say ("No drawing '" + arg + "'. Type /art for the list.");
            return true;
        }

        artName = arg;
        view = View::art;
        return true;
    }

    return false;
}

void Engine::runLinuxCommand (const std::vector<std::string>& tokens)
{
    const auto head = text::lower (tokens[0]);

    if (head == "ls")
    {
        std::string line;
        const bool all = tokens.size() > 1 && tokens[1].size() > 1 && tokens[1][0] == '-' && tokens[1].find ('a') != std::string::npos;
        for (const auto& m : allModules())
            if (! m.hidden || all)
                line += (m.hidden ? "." : "") + m.name + ".mod  ";
        say (line);
    }
    else if (head == "whoami")
    {
        say ("raver");
    }
    else if (head == "pwd")
    {
        say ("/rave/" + text::lower (settings.name));
    }
    else if (head == "uptime")
    {
        const auto minutes = std::chrono::duration_cast<std::chrono::minutes> (std::chrono::steady_clock::now() - startTime).count();
        say ("Raving for " + std::to_string (minutes / 60) + "h" + (minutes % 60 < 10 ? "0" : "") + std::to_string (minutes % 60)
             + ", load average: 180 BPM");
    }
    else if (head == "clear")
    {
        messageLines.clear();
        if (view == View::text)
            view = View::home;
    }
    else if (head == "exit")
    {
        say ("Nobody leaves the rave before sunrise.");
    }
    else if (head == "help")
    {
        std::vector<Change> none;
        executeOne ("/help", none);
    }
    else if (head == "cd")
    {
        if (tokens.size() < 2 || tokens[1] == "~" || tokens[1] == "/" || tokens[1] == "..")
        {
            goHome();
        }
        else if (const auto* m = findModule (text::lower (tokens[1])))
        {
            view = View::module;
            viewModule = m->name;
        }
        else
        {
            say ("cd: " + tokens[1] + ": no such module");
        }
    }
    else if (head == "sudo")
    {
        std::string rest;
        for (size_t i = 1; i < tokens.size(); ++i)
            rest += (i > 1 ? " " : "") + tokens[i];

        if (rest == "rm -rf /" || rest == "rm -rf /*")
            showText ({ "rm: removing /rave/kick …", "rm: removing /rave/bass …", "rm: removing /rave/sound-system …",
                        "", "Cannot remove the tekno." });
        else
            say ("You are already root here.");
    }
}

std::vector<std::string> Engine::complete (const std::string& line) const
{
    std::vector<std::string> results;
    const bool endsWithSpace = ! line.empty() && line.back() == ' ';

    // On ne complète que la dernière commande d'une chaîne "a; b".
    const auto lastSep = line.rfind (';');
    const std::string prefixPart = lastSep == std::string::npos ? std::string() : line.substr (0, lastSep + 1) + " ";
    const std::string current = lastSep == std::string::npos ? line : text::trim (line.substr (lastSep + 1)) + (endsWithSpace ? " " : "");

    auto tokens = text::tokenize (current);
    if (endsWithSpace || tokens.empty())
        tokens.emplace_back();

    const auto& partial = tokens.back();
    std::string before;
    for (size_t i = 0; i + 1 < tokens.size(); ++i)
        before += tokens[i] + " ";

    std::vector<std::string> candidates;

    if (tokens.size() == 1)
    {
        candidates = commandWords();
    }
    else if (const auto* module = findModule (text::lower (tokens[0]).substr (tokens[0].empty() ? 0 : 1)); module != nullptr && text::startsWith (tokens[0], "/"))
    {
        if (tokens.size() == 2)
        {
            for (const auto* p : visibleParams (*module))
                candidates.push_back (p->key.substr (p->key.find ('.') + 1));
            candidates.push_back ("reset");
            candidates.push_back ("help");
            if (module->name == "perc")
                for (const auto* lane : percLaneNames)
                    candidates.push_back (lane);
            if (module->name == "fx")
            {
                for (const auto* slot : fxSlotNames)
                    candidates.push_back (slot);
                candidates.insert (candidates.end(), { "on", "off", "move", "order" });
            }
            if (patternFor (module->name) != nullptr || module->name == "perc")
            {
                candidates.push_back ("seq");
                candidates.push_back ("step");
                if (module->name == "bass" || module->name == "arp")
                    candidates.push_back ("notes");
            }
        }
        else if (tokens.size() == 3 && module->name == "perc" && (text::lower (tokens[1]) == "seq" || text::lower (tokens[1]) == "step"))
        {
            candidates = { "metal", "ring", "tom", "clap" };
            if (text::lower (tokens[1]) == "seq")
                candidates.insert (candidates.end(), { "clear", "random", "reset" });
        }
        else if (tokens.size() == 3 && module->name == "fx" && fxSlotIndex (tokens[1]) >= 0)
        {
            candidates = { "on", "off" };
            const auto prefix = text::lower (tokens[1]) + ".";
            for (const auto& p : module->params)
                if (text::startsWith (p.key, prefix) && p.key != prefix + "on")
                    candidates.push_back (p.key.substr (prefix.size()));
        }
        else if (tokens.size() == 3 && module->name == "fx" && (text::lower (tokens[1]) == "move" || text::lower (tokens[1]) == "order"))
        {
            candidates.assign (std::begin (fxSlotNames), std::end (fxSlotNames));
        }
        else if (tokens.size() == 3 && module->name == "perc" && percLaneIndex (tokens[1]) >= 0)
        {
            candidates = { "seq", "step", "tune", "decay", "color", "dirt", "level", "pan" };
        }
        else if (tokens.size() == 3 && text::lower (tokens[1]) == "seq" && patternFor (module->name) != nullptr)
        {
            candidates = { "4", "clear", "random", "reset" };
        }
        else if (tokens.size() == 3)
        {
            if (const auto* spec = module->find (text::lower (tokens[1])); spec != nullptr && spec->isChoice())
                candidates = spec->choices;
        }
    }
    else if (text::lower (tokens[0]) == "/help" || text::lower (tokens[0]) == "/reset" || text::lower (tokens[0]) == "cd")
    {
        for (const auto& m : allModules())
            if (! m.hidden && moduleAvailable (m))
                candidates.push_back (m.name);
    }
    else if (text::lower (tokens[0]) == "/monit" && tokens.size() == 2)
    {
        candidates = { "all", "spectrum", "scope", "out", "kick", "bass", "perc", "arp", "beat", "bar", "free", "freeze", "close" };
    }
    else if (text::lower (tokens[0]) == "/theme")
    {
        candidates = { "green", "amber" };
    }
    else if (text::lower (tokens[0]) == "/art" && artNames)
    {
        candidates = artNames();
    }

    for (const auto& c : candidates)
        if (text::startsWith (c, text::lower (partial)))
            results.push_back (prefixPart + before + c + (tokens.size() == 1 && c[0] == '/' ? " " : ""));

    std::sort (results.begin(), results.end());
    results.erase (std::unique (results.begin(), results.end()), results.end());
    return results;
}

void Engine::beginEdit (const std::string& paramId)
{
    pendingEdit = Change { paramId, store.get (paramId), store.get (paramId) };
}

void Engine::setFromUi (const std::string& paramId, float value)
{
    if (const auto* spec = findParam (paramId))
    {
        store.set (paramId, spec->clamp (value));
        messageLines = { commandFor (paramId) };
    }
}

void Engine::endEdit (const std::string& paramId)
{
    if (! pendingEdit.has_value() || pendingEdit->id != paramId)
        return;

    pendingEdit->after = store.get (paramId);
    if (pendingEdit->after != pendingEdit->before)
    {
        undoStack.push_back ({ *pendingEdit });
        redoStack.clear();
    }
    pendingEdit.reset();
}

void Engine::resetToDefault (const std::string& paramId)
{
    if (const auto* spec = findParam (paramId))
    {
        std::vector<Change> changes;
        setValue (*spec, spec->def, changes);
        undoStack.push_back (changes);
        redoStack.clear();
        messageLines = { commandFor (paramId) };
    }
}

std::string Engine::commandFor (const std::string& paramId) const
{
    if (isActionId (paramId))
    {
        const auto slot = paramId.substr (paramId.rfind ('.') + 1);
        if (text::startsWith (paramId, "fx.pick."))
            return "/fx " + slot;
        return "/fx move " + slot + (text::startsWith (paramId, "fx.up.") ? " up" : " down") + "   (order: " + fxOrderText() + ")";
    }

    if (isStepId (paramId))
    {
        const auto module = paramId.substr (0, paramId.find ('.'));
        const auto patternKey = paramId.substr (0, paramId.find (".step."));
        const int step = std::atoi (paramId.substr (paramId.rfind ('.') + 1).c_str());
        const auto* pattern = patternFor (patternKey);
        if (pattern == nullptr)
            return {};
        const std::string lane = patternKey.size() > module.size() ? patternKey.substr (module.size() + 1) + " " : std::string();
        std::string cmd = "/" + module + " step " + lane + std::to_string (step + 1) + " " + cellChar (pattern->get (step));
        if (module == "bass")
        {
            const int note = bassNotes[(size_t) (step & (StepPattern::maxSteps - 1))].load();
            cmd += "   (note " + std::string (note > 0 ? "+" : "") + std::to_string (note) + ")";
        }
        return cmd;
    }

    const auto* spec = findParam (paramId);
    if (spec == nullptr)
        return {};

    const auto module = paramId.substr (0, paramId.find ('.'));
    const float v = store.get (paramId);
    const std::string value = spec->isChoice() ? formatValue (*spec, v) : formatPlain (v) + unitSuffix (spec->unit);
    auto key = spec->key;
    if (module == "fx")
        std::replace (key.begin(), key.end(), '.', ' ');   // /fx delay time 3/16
    return "/" + module + " " + key + " " + value;
}

std::vector<std::string> Engine::renderBody (std::vector<Hotspot>& hotspots, int firstRow, int rows, const HostInfo& host, double timeMs) const
{
    std::vector<std::string> body;

    switch (view)
    {
        case View::home:
        {
            if (artLookup)
            {
                if (const auto logo = artLookup ("logo"))
                {
                    const auto frames = splitArtFrames (*logo);
                    if (! frames.empty() && (int) frames.front().size() <= 7)
                        for (const auto& l : frames.front())
                            body.push_back (" " + l);
                    body.emplace_back();
                }
            }

            body.push_back (" MODULE   DESCRIPTION");
            for (const auto& m : allModules())
                if (! m.hidden && moduleAvailable (m))
                    body.push_back (" " + text::padRight ("/" + m.name, 9) + m.help);
            body.emplace_back();
            body.push_back (settings.fxOnly ? " CMDR FX treats the audio of its track. Type /fx to open the rack."
                                            : " Type /kick to open a module, /help for all commands.");
            break;
        }

        case View::module:
        {
            const auto* module = findModule (viewModule);
            if (module == nullptr)
                break;

            if (module->name == "fx")
            {
                renderFx (body, hotspots, firstRow);
                break;
            }

            const auto shown = visibleParams (*module);
            std::string title = " /" + module->name + " — " + module->title;
            if (module->name == "perc")
                title += "  ·  knobs: " + text::lower (formatValue (*module->find ("voice"), store.get (module->find ("voice")->id)))
                         + "   (/perc metal|ring|tom|clap)";
            body.push_back (title);
            if (shown.size() <= 10)
                body.emplace_back();

            // Les gros modules (/sherm) passent en 6 colonnes serrées pour tenir
            // sur un seul écran.
            const bool compact = shown.size() > 10;
            const int columnWidth = compact ? 12 : 14;
            const size_t perRow = compact ? 6 : 5;
            for (size_t start = 0; start < shown.size(); start += perRow)
            {
                const std::string lead = compact ? "" : " ";
                std::string labels = lead, knobs = lead, values = lead;
                const int knobRow = firstRow + (int) body.size() + 1;

                for (size_t i = start; i < std::min (shown.size(), start + perRow); ++i)
                {
                    const auto& p = *shown[i];
                    const float v = store.get (p.id);
                    const int col = 1 + (int) lead.size() + (int) (i - start) * columnWidth; // bordure + marge

                    labels += text::centre (p.label, columnWidth);
                    const std::string choiceText = compact ? "[" + formatValue (p, v) + "]" : "[ " + formatValue (p, v) + " ]";
                    knobs += text::centre (p.isChoice() ? choiceText : renderKnob (p.toNormalised (v)), columnWidth);
                    values += text::centre (p.isChoice() ? std::string() : formatValue (p, v), columnWidth);

                    hotspots.push_back ({ knobRow - 1, col, columnWidth, 3, p.id });
                }

                body.push_back (labels);
                body.push_back (knobs);
                body.push_back (values);
                if (! compact)
                    body.emplace_back();
            }

            if (module->name == "perc")
            {
                // Une ligne par voix ; au-delà de 16 pas, la page du pas joué.
                const int steps = stepsFor (*module, store);
                const int playing = host.percStep;
                const int page = playing >= 0 ? playing / 16 : 0;
                const int from = std::min (page * 16, std::max (0, steps - 16));
                const int selected = std::clamp ((int) std::lround (store.get (module->find ("voice")->id)), 0, percLanes - 1);
                body.emplace_back();
                for (int lane = 0; lane < percLanes; ++lane)
                {
                    std::string line = std::string (lane == selected ? " >" : "  ") + text::padRight (percLaneNames[lane], 6);
                    for (int i = from; i < from + 16 && i < steps; ++i)
                    {
                        const char c = cellChar (percPatterns[(size_t) lane].get (i));
                        const bool here = i == playing;
                        line += std::string (here ? "<" : "[") + (c == '.' ? ' ' : c) + (here ? ">" : "]") + " ";
                        hotspots.push_back ({ firstRow + (int) body.size(), 1 + 8 + (i - from) * 4, 3, 1,
                                              "perc." + std::string (percLaneNames[lane]) + ".step." + std::to_string (i) });
                    }
                    body.push_back (line);
                }
                if ((int) body.size() < rows)
                    body.push_back (steps > 16 ? " Steps " + std::to_string (from + 1) + "-" + std::to_string (from + 16) + " of " + std::to_string (steps)
                                                     + " (follows the playhead).  /perc seq tom x...X..."
                                               : " Click a step: rest > hit > accent.  Type: /perc seq tom x...X...");
            }
            else if (const auto* pattern = patternFor (module->name))
            {
                // Grille du séquenceur : 16 pas par ligne, le pas joué entre < >.
                const int steps = stepsFor (*module, store);
                const int playing = module->name == "kick" ? host.kickStep
                                  : module->name == "bass" ? host.bassStep
                                  : module->name == "arp" ? host.arpStep : -1;
                const bool follow = followsKick (*module);
                const int kickSteps = stepsFor (*findModule ("kick"), store);
                body.emplace_back();
                for (int rowStart = 0; rowStart < steps; rowStart += 16)
                {
                    std::string line = " " + text::padRight (std::to_string (rowStart + 1), 3);
                    for (int i = rowStart; i < rowStart + 16 && i < steps; ++i)
                    {
                        const char c = follow ? (kickPattern.get (i % kickSteps) == StepPattern::off ? 'x' : '.')
                                              : cellChar (pattern->get (i));
                        const bool here = i == playing;
                        line += std::string (here ? "<" : "[") + (c == '.' ? ' ' : c) + (here ? ">" : "]") + " ";
                        hotspots.push_back ({ firstRow + (int) body.size(), 1 + 4 + (i - rowStart) * 4, 3, 1, module->name + ".step." + std::to_string (i) });
                    }
                    body.push_back (line);
                }
                if ((int) body.size() < rows)
                    body.push_back (follow ? " Follow: rolls between the kicks. Click a step to draw your own."
                                           : " Click a step: rest > hit > accent.  Type: /" + module->name + " seq x...X...");
            }
            else if (! compact)
                body.push_back (" Drag a knob with the mouse, double-click = default value.");
            break;
        }

        case View::text:
        {
            // Texte plus long que l'écran : on défile à la molette ou avec PgUp/PgDn.
            const int maxStart = std::max (0, (int) textLines.size() - rows);
            const int start = std::min (textScroll, maxStart);
            const bool more = start < maxStart;
            for (int i = start; i < (int) textLines.size() && (int) body.size() < (more ? rows - 1 : rows); ++i)
                body.push_back (" " + textLines[(size_t) i]);
            if (more)
                body.push_back (" … " + std::to_string ((int) textLines.size() - start - (rows - 1)) + " more line(s): mouse wheel or PgDn");
            break;
        }

        case View::art:
        {
            if (artLookup)
            {
                if (const auto art = artLookup (artName))
                {
                    const auto frames = splitArtFrames (*art);
                    if (! frames.empty())
                    {
                        const auto& frame = frames[(size_t) ((long long) (timeMs / 150.0) % (long long) frames.size())];
                        for (const auto& l : frame)
                            body.push_back (" " + l);
                    }
                }
            }
            break;
        }
    }

    if ((int) body.size() > rows)
    {
        const int hidden = (int) body.size() - rows + 1;
        body.resize ((size_t) (rows - 1));
        body.push_back (" … " + std::to_string (hidden) + " more line(s)");
    }

    while ((int) body.size() < rows)
        body.emplace_back();

    for (auto& l : body)
        l = clip (l, Screen::innerWidth);

    return body;
}

Screen Engine::render (const HostInfo& host, const MeterState& meter, const std::string& hoverParamId, double timeMs) const
{
    Screen screen;
    auto& out = screen.lines;

    out.push_back (rule ("╔", "═", "╗"));

    std::string left = " CMDR v" + std::string (versionString) + " · " + settings.name;
    char right[96];
    std::snprintf (right, sizeof (right), "%s   %s   CPU %2d%% ",
                   host.bpm > 0.0 ? (formatPlain ((float) host.bpm) + " BPM").c_str() : "--- BPM",
                   (host.paused || paused.load()) ? "‖ PAUSE" : (host.playing ? "▶ PLAY" : "■ STOP"),
                   (int) std::lround (host.cpuPercent));
    const int gap = Screen::innerWidth - text::displayLength (left) - text::displayLength (right);
    out.push_back ("║" + left + std::string ((size_t) std::max (1, gap), ' ') + right + "║");
    out.push_back (rule ("╠", "═", "╣"));

    constexpr int bodyRows = 15;
    std::vector<Hotspot> hotspots;
    for (const auto& l : renderBody (hotspots, (int) out.size(), bodyRows, host, timeMs))
        out.push_back (boxLine (l));
    screen.hotspots = hotspots;

    out.push_back (rule ("╟", "─", "╢"));

    // Deux lignes de messages : le retour de la dernière commande, ou au
    // survol d'un potard, la commande qui fait la même chose.
    std::vector<std::string> status = messageLines;
    if (! hoverParamId.empty())
        status = { "↳ " + commandFor (hoverParamId) };
    if (status.size() > 2)
        status.erase (status.begin(), status.end() - 2);
    while (status.size() < 2)
        status.emplace_back();
    for (const auto& s : status)
        out.push_back (boxLine (clip (" " + s, Screen::innerWidth)));

    out.push_back (rule ("╟", "─", "╢"));

    auto dbText = [] (float db)
    {
        char buf[16];
        if (db <= -99.0f)
            std::snprintf (buf, sizeof (buf), "  -∞ dB");
        else
            std::snprintf (buf, sizeof (buf), "%5.1f dB", (double) db);
        return std::string (buf);
    };

    const float peak = std::max (meter.peakHoldDb[0], meter.peakHoldDb[1]);
    out.push_back (boxLine (" OUT L " + renderMeterBar (meter.rmsDb[0], meter.peakHoldDb[0]) + " " + dbText (meter.rmsDb[0])
                            + (meter.clip ? "   CLIP" : "")));
    out.push_back (boxLine ("     R " + renderMeterBar (meter.rmsDb[1], meter.peakHoldDb[1]) + " " + dbText (meter.rmsDb[1])
                            + "   peak " + (peak <= -99.0f ? std::string ("-∞") : formatPlain (peak))));
    out.push_back (boxLine ("        -60   -48   -36   -24   -12    0 dB"));

    out.push_back (rule ("╠", "═", "╣"));
    screen.promptRow = (int) out.size();
    screen.promptCol = 1 + 7; // "║ cmdr> "
    out.push_back (boxLine (" cmdr> "));
    out.push_back (rule ("╚", "═", "╝"));

    return screen;
}
} // namespace cmdr
