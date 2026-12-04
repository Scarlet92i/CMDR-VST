// /monit : fenêtre de contrôle du signal (spectre, scope, niveaux).
// MonitorTap garde les dernières secondes du son (écrit par le traitement
// du son, lu par l'interface) ; MonitorAnalyzer en tire le spectre, la forme
// d'onde et les mesures ; renderMonitor dessine le tout en ASCII.
// Sans JUCE.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cmdr
{
// Côté son : anneau des derniers échantillons de la source choisie.
class MonitorTap
{
public:
    static constexpr int capacity = 1 << 17; // ~2,7 s à 48 kHz

    MonitorTap();

    // Ajoute un bloc. ppq = position Ableton au début du bloc (en noires),
    // samplesPerBeat = durée d'une noire ; playing = faux si arrêté.
    void push (const float* left, const float* right, int numSamples, double sampleRate,
               bool playing, double ppq, double samplesPerBeat);

    // Copie les `count` échantillons qui finissent à `endPosition` (exclu).
    // Renvoie faux si ils ne sont plus (ou pas encore) dans l'anneau.
    bool read (std::int64_t endPosition, int count, float* left, float* right) const;

    std::int64_t writePosition() const { return written.load (std::memory_order_acquire); }
    double sampleRate() const { return rate.load(); }
    double samplesPerBeat() const { return beatLength.load(); }
    // Début (en position absolue) du dernier temps et de la dernière mesure 4/4 vus, -1 si inconnu.
    std::int64_t lastBeat() const { return beatStart.load(); }
    std::int64_t lastBar() const { return barStart.load(); }

    // Réglages lus par le traitement du son.
    std::atomic<bool> enabled { false };  // la fenêtre est ouverte
    std::atomic<int> source { 0 };        // 0 out, 1 kick, 2 bass, 3 perc

private:
    std::unique_ptr<std::atomic<float>[]> left, right;
    std::atomic<std::int64_t> written { 0 };
    std::atomic<double> rate { 48000.0 };
    std::atomic<double> beatLength { 0.0 };
    std::atomic<std::int64_t> beatStart { -1 }, barStart { -1 };
};

// Côté interface : calcule ce que la fenêtre affiche.
class MonitorAnalyzer
{
public:
    static constexpr int fftOrder = 12;
    static constexpr int fftSize = 1 << fftOrder; // 4096 points
    static constexpr int spectrumColumns = 64;
    static constexpr float floorDb = -72.0f;

    enum class ScopeLength { beat, bar, free };

    MonitorAnalyzer();

    // Lit le dernier son et met tout à jour. nowMs : horloge en millisecondes.
    void update (const MonitorTap& tap, double nowMs, ScopeLength length);

    // Spectre : niveau (dB, pente +3 dB/oct autour de 1 kHz) par colonne, et crêtes maintenues.
    std::array<float, spectrumColumns> spectrumDb {};
    std::array<float, spectrumColumns> peakDb {};
    // Fréquence au centre de chaque colonne (20 Hz..20 kHz, échelle log).
    static float columnFrequency (int column);

    // Scope : min/max par colonne sur la durée choisie.
    std::vector<float> scopeMin, scopeMax;
    int scopeColumns = 66;
    bool scopeSynced = false; // calé sur le temps d'Ableton

    // Mesures (dB), sur 300 ms.
    float peakHoldDb[2] { -100.0f, -100.0f };
    float rmsDb[2] { -100.0f, -100.0f };
    float correlation = 1.0f; // -1..+1
    float widthPercent = 0.0f; // côté / milieu
    bool hasSignal = false;

    // Pour les tests : spectre brut d'un bloc de fftSize échantillons (dB par case FFT).
    static std::vector<float> magnitudesDb (const float* mono);

private:
    std::vector<float> fftL, fftR, windowed, scopeL, scopeR;
    double lastUpdateMs = 0.0;
    double peakHoldTime[2] { 0.0, 0.0 };
    std::array<double, spectrumColumns> peakTime {};
};

// Ce qu'affiche la fenêtre.
struct MonitorView
{
    enum class Mode { all, spectrum, scope };
    Mode mode = Mode::all;
    MonitorAnalyzer::ScopeLength length = MonitorAnalyzer::ScopeLength::beat;
    int source = 0;      // 0 out, 1 kick, 2 bass, 3 perc
    bool frozen = false;
    double bpm = 0.0;
};

// Lignes de la fenêtre /monit (même largeur que l'écran principal).
std::vector<std::string> renderMonitor (const MonitorAnalyzer& analyzer, const MonitorView& view);

const char* monitorSourceName (int source);
} // namespace cmdr
