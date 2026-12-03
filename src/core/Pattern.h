// Motif de séquenceur pas à pas (8 à 64 pas) partagé entre l'interface
// et le traitement du son : chaque pas est lu et écrit de façon atomique.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace cmdr
{
struct StepPattern
{
    static constexpr int maxSteps = 64;
    enum Cell : std::uint8_t { off = 0, on = 1, accent = 2 };

    StepPattern() { clear(); }

    Cell get (int step) const { return (Cell) cells[(size_t) (step & (maxSteps - 1))].load (std::memory_order_relaxed); }
    void set (int step, Cell c) { cells[(size_t) (step & (maxSteps - 1))].store (c, std::memory_order_relaxed); }
    void clear() { for (auto& c : cells) c.store (off, std::memory_order_relaxed); }

    // "x...X..." : x = pas joué, X = pas accentué, . ou - = silence.
    // Les espaces et | sont ignorés. Le motif est répété sur les 64 pas.
    // Renvoie le nombre de pas lus (0 si le texte est invalide).
    int parse (const std::string& text);
    std::string toString (int steps) const;

    void fourOnTheFloor();
    void randomise (std::uint32_t seed);

private:
    std::array<std::atomic<std::uint8_t>, maxSteps> cells;
};
} // namespace cmdr
