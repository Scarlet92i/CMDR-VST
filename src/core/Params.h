// Description des modules et de leurs réglages.
// C'est la source unique : le plugin en tire ses paramètres automatisables,
// le moteur de commandes ses noms, et l'interface ses potards.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace cmdr
{
enum class Unit
{
    none,
    percent,
    hertz,
    milliseconds,
    decibels,
    semitones,
    choice
};

struct ParamSpec
{
    std::string id;     // identifiant stable pour la sauvegarde et l'automation, ex. "tone.level"
    std::string key;    // nom tapé dans l'invite, ex. "level"
    std::string label;  // libellé affiché dans le panneau, ex. "NIVEAU"
    std::string help;   // une phrase d'aide
    Unit unit = Unit::none;
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    bool logarithmic = false;          // pour les fréquences et les durées
    std::vector<std::string> choices;  // pour Unit::choice

    bool isChoice() const { return unit == Unit::choice; }
    bool isBipolar() const { return min < 0.0f && max > 0.0f; }

    // Position 0..1 du potard pour une valeur, et l'inverse.
    float toNormalised (float value) const;
    float fromNormalised (float normalised) const;
    float clamp (float value) const;
};

struct ModuleSpec
{
    std::string name;   // ex. "tone", tapé "/tone"
    std::string title;  // ex. "Son de test"
    std::string help;
    std::vector<ParamSpec> params;
    bool hidden = false; // absent de l'accueil, de l'aide et de la complétion

    const ParamSpec* find (const std::string& key) const;
};

// Tous les modules disponibles dans cette version.
const std::vector<ModuleSpec>& allModules();
const ModuleSpec* findModule (const std::string& name);
const ParamSpec* findParam (const std::string& id);

// Interface de lecture / écriture des réglages, en unités réelles
// (dB, Hz, ms…). Le plugin la branche sur Ableton, les tests sur une simple table.
class ParamStore
{
public:
    virtual ~ParamStore() = default;
    virtual float get (const std::string& id) const = 0;
    virtual void set (const std::string& id, float value) = 0;
};

// Valeur lisible, ex. "-12.0 dB", "420 Hz", "saw".
std::string formatValue (const ParamSpec& spec, float value);

// Lit une valeur tapée : "420hz", "1.2khz", "90%", "35ms", "-6db", "saw",
// ou relative : "+10", et "-10" sur un réglage qui ne descend pas sous zéro.
struct ParsedValue
{
    bool ok = false;
    float value = 0.0f;
    std::string error;
};
ParsedValue parseValue (const ParamSpec& spec, const std::string& token, float current);
} // namespace cmdr
