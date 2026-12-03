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
        tone.title = "SON DE TEST";
        tone.help = "Petit synthé de test pour vérifier MIDI, son et commandes.";
        tone.params = {
            choice ("tone", "wave", "FORME", "Forme d'onde : sine, saw ou square.", { "sine", "saw", "square" }, 1),
            param ("tone", "level", "NIVEAU", "Volume du son de test.", Unit::decibels, -60.0f, 0.0f, -12.0f),
            param ("tone", "attack", "ATTAQUE", "Temps de montée de la note.", Unit::milliseconds, 1.0f, 2000.0f, 5.0f, true),
            param ("tone", "release", "RELÂCHE", "Temps de chute après la note.", Unit::milliseconds, 5.0f, 5000.0f, 200.0f, true),
            param ("tone", "tune", "ACCORD", "Transposition en demi-tons.", Unit::semitones, -24.0f, 24.0f, 0.0f),
        };
        modules.push_back (tone);

        // Sortie : niveau général et limiteur de sécurité.
        ModuleSpec out;
        out.name = "out";
        out.title = "SORTIE";
        out.help = "Niveau de sortie de l'instance, avant le limiteur de sécurité.";
        out.params = {
            param ("out", "gain", "GAIN", "Gain de sortie.", Unit::decibels, -60.0f, 6.0f, 0.0f),
            choice ("out", "limit", "LIMITEUR", "Limiteur de sécurité à 0 dB : on ou off.", { "off", "on" }, 1),
        };
        modules.push_back (out);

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
            error = "unité inattendue pour ce réglage";
            return false;
        }

        if (token.empty())
        {
            error = "valeur manquante";
            return false;
        }

        // Virgule française acceptée : "1,5khz".
        std::replace (token.begin(), token.end(), ',', '.');

        char* end = nullptr;
        const double v = std::strtod (token.c_str(), &end);
        if (end == token.c_str() || *end != '\0')
        {
            error = "« " + token + " » n'est pas un nombre";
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
            return value >= 1000.0f ? formatNumber (value / 1000.0f, 2) + " kHz" : formatNumber (value, 0) + " Hz";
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
        out.error = "valeur manquante";
        return out;
    }

    if (spec.isChoice())
    {
        const auto wanted = text::lower (token);
        for (size_t i = 0; i < spec.choices.size(); ++i)
        {
            if (spec.choices[i] == wanted)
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
        out.error = "choix possibles : " + options;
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
