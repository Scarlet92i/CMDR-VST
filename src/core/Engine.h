// Moteur de commandes de CMDR.
// Il comprend « /module réglage valeur », garde l'historique pour /undo,
// et décrit l'écran ASCII à afficher. Il ne dépend pas de JUCE : la même
// classe servira pour le plugin, l'appli autonome et la version en ligne
// de commande.
#pragma once

#include "Monitor.h"
#include "Params.h"
#include "Pattern.h"

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace cmdr
{
// Ce que le DAW nous dit, pour l'en-tête.
struct HostInfo
{
    double bpm = 0.0;     // 0 = inconnu
    bool playing = false;
    float cpuPercent = 0.0f;
    int kickStep = -1;    // pas joué par le séquenceur de /kick, -1 = arrêté
    int bassStep = -1;
    int percStep = -1;
    int arpStep = -1;
    bool paused = false;  // CMDR en pause (/stop)
};

// Niveaux pour le vumètre, en dB.
struct MeterState
{
    float rmsDb[2] { -100.0f, -100.0f };
    float peakHoldDb[2] { -100.0f, -100.0f };
    bool clip = false;
};

// Zone cliquable de l'écran : un potard ou un sélecteur.
struct Hotspot
{
    int row = 0;
    int col = 0;
    int width = 0;
    int height = 1;
    std::string paramId;
};

struct Screen
{
    static constexpr int innerWidth = 72;
    std::vector<std::string> lines;  // UTF-8, une ligne = une rangée de caractères
    std::vector<Hotspot> hotspots;
    int promptRow = 0;               // ligne où se trouve l'invite
    int promptCol = 0;               // colonne où commence la saisie
};

class Engine
{
public:
    struct Settings
    {
        std::string theme = "green"; // "green" ou "amber"
        int zoom = 100;              // 100 à 200 %
        std::string name = "CMDR-1";
        bool fxOnly = false;         // version CMDR FX : traite l'audio de la piste, sans générateurs
    };

    explicit Engine (ParamStore& store);

    // Exécute une ligne tapée (plusieurs commandes possibles, séparées par ';').
    void execute (const std::string& line);

    // Propose les complétions pour la ligne en cours (touche Tab).
    std::vector<std::string> complete (const std::string& line) const;

    // Revient à l'écran d'accueil (touche Échap).
    void goHome();

    // Édition à la souris : début, valeur, fin (une entrée d'annulation par geste).
    void beginEdit (const std::string& paramId);
    void setFromUi (const std::string& paramId, float value);
    void endEdit (const std::string& paramId);
    void resetToDefault (const std::string& paramId);

    // La commande équivalente à un réglage, affichée au survol d'un potard.
    std::string commandFor (const std::string& paramId) const;

    Screen render (const HostInfo& host, const MeterState& meter, const std::string& hoverParamId, double timeMs) const;

    Settings settings;

    // Dessins ASCII : le plugin fournit les fichiers (intégrés ou du dossier perso).
    std::function<std::optional<std::string> (const std::string& name)> artLookup;
    std::function<std::vector<std::string>()> artNames;

    // /stop met CMDR en pause (plus de nouveaux sons, Ableton continue), /play relance.
    std::atomic<bool> paused { false };

    // /monit : fenêtre de contrôle du signal (ouverte ou non, vue, source…).
    bool monitOpen = false;
    MonitorView monit;

    // Motifs des séquenceurs (lus par le traitement du son).
    StepPattern kickPattern;
    StepPattern bassPattern;
    // /perc : une ligne par voix (metal, ring, tom, clap).
    static constexpr int percLanes = 4;
    static const char* const percLaneNames[percLanes];
    std::array<StepPattern, percLanes> percPatterns;
    static int percLaneIndex (const std::string& name); // -1 si inconnu
    // /arp : motif (1 à 16 pas) et liste de notes tapée avec /arp notes.
    StepPattern arpPattern;
    std::array<std::atomic<int>, 16> arpNotes;
    std::atomic<int> arpNoteCount { 0 };
    std::string arpNotesText() const;
    // Hauteur de chaque pas de /bass, en demi-tons par rapport à la tonalité.
    std::array<std::atomic<int>, StepPattern::maxSteps> bassNotes;

    // /fx : ordre des dix emplacements du rack (indices dans fxSlotNames).
    static constexpr int fxSlots = 10;
    static const char* const fxSlotNames[fxSlots];
    static int fxSlotIndex (const std::string& name); // -1 si inconnu
    std::array<std::atomic<int>, fxSlots> fxOrder;
    void resetFxOrder();
    std::string fxOrderText() const;
    bool parseFxOrder (const std::string& text);
    void moveFxSlot (int slot, int newPosition);
    int fxPosition (int slot) const;
    std::string fxSelected() const;

    // Clic sur une zone d'action du panneau /fx ("fx.pick.delay", "fx.up.delay", "fx.down.delay").
    static bool isActionId (const std::string& id);
    void clickAction (const std::string& id);

    // Vrai si le module est disponible dans cette version (CMDR ou CMDR FX).
    bool moduleAvailable (const ModuleSpec& module) const;

    // Remet un motif (ou tous, module vide) à son état d'origine.
    void resetPattern (const std::string& module);
    std::string bassNotesText (int steps) const;
    bool parseBassNotes (const std::vector<std::string>& values);
    StepPattern* patternFor (const std::string& module);
    const StepPattern* patternFor (const std::string& module) const;

    // Clic sur un pas du séquenceur (identifiant "kick.step.N") : silence -> joué -> accent.
    void toggleStep (const std::string& stepId);
    static bool isStepId (const std::string& id);

    // Fait défiler un texte trop long pour l'écran (aide d'un gros module…).
    void scroll (int lines);

    const std::vector<std::string>& messages() const { return messageLines; }
    std::string currentView() const;

private:
    enum class View { home, module, text, art };

    struct Change
    {
        std::string id;
        float before = 0.0f;
        float after = 0.0f;
    };

    void executeOne (const std::string& command, std::vector<Change>& changes);
    void runModuleCommand (const ModuleSpec& module, const std::vector<std::string>& tokens, std::vector<Change>& changes);
    void runLinuxCommand (const std::vector<std::string>& tokens);
    bool runBuiltin (const std::vector<std::string>& tokens, std::vector<Change>& changes);
    void setValue (const ParamSpec& spec, float value, std::vector<Change>& changes);
    void runMonit (const std::vector<std::string>& tokens);
    void showText (std::vector<std::string> lines);
    void say (const std::string& line);
    void unknown (const std::string& word);
    std::vector<std::string> commandWords() const;

    std::vector<std::string> renderBody (std::vector<Hotspot>& hotspots, int firstRow, int rows, const HostInfo& host, double timeMs) const;
    bool followsKick (const ModuleSpec& module) const;
    void runPatternCommand (const ModuleSpec& module, StepPattern& pattern, const std::vector<std::string>& tokens, std::vector<Change>& changes,
                            const std::string& lane = {});
    bool runPercCommand (const ModuleSpec& module, std::vector<std::string>& tokens, std::vector<Change>& changes);
    bool runFxCommand (const ModuleSpec& module, std::vector<std::string>& tokens, std::vector<Change>& changes);
    void renderFx (std::vector<std::string>& body, std::vector<Hotspot>& hotspots, int firstRow) const;
    std::vector<const ParamSpec*> visibleParams (const ModuleSpec& module) const;

    ParamStore& store;
    View view = View::home;
    std::string viewModule;
    std::vector<std::string> textLines;
    int textScroll = 0;
    std::string artName;
    std::vector<std::string> messageLines;

    std::vector<std::vector<Change>> undoStack, redoStack;
    std::optional<Change> pendingEdit;

    std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
};

// Barre de vumètre : 30 cases de 2 dB, de -60 à 0 dB.
std::string renderMeterBar (float rmsDb, float peakHoldDb);

// Potard ASCII, ex. "( o/)", selon la position 0..1.
std::string renderKnob (float normalised);

// Images d'un dessin ASCII (séparées par une ligne "---").
std::vector<std::vector<std::string>> splitArtFrames (const std::string& art);

extern const char* const versionString;
} // namespace cmdr
