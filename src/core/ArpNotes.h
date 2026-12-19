// /arp : quelles notes joue l'arpège. Logique pure (pas de son, aucune
// allocation : utilisable dans le traitement du son), partagée avec les tests.
// Sans JUCE.
#pragma once

#include <cstdint>

namespace cmdr::arp
{
// Le plus grand nombre de notes d'une suite : 16 notes × 3 octaves, aller-retour.
constexpr int maxSequence = 16 * 3 * 2;

// Accord n° chordIndex (minor, min7, 5th, sus, dim, phryg) en demi-tons ;
// renvoie le nombre de notes (au plus 4). Index inconnu : la tonique seule.
int chordIntervals (int chordIndex, int* out);

enum class Direction { up = 0, down = 1, updown = 2, random = 3 };

// Suite de notes (demi-tons depuis la tonique) sur `octaves` octaves, dans `out`
// (au moins maxSequence cases) ; renvoie sa longueur. updown fait l'aller-retour
// sans répéter les extrémités. count ≤ 16, octaves 1..3.
int sequence (const int* intervals, int count, int octaves, Direction dir, int* out);

// La n-ième note jouée. En random, une suite pseudo-aléatoire fixe (la même à
// chaque lecture, pour que le motif reste hypnotique).
int noteAt (const int* seq, int length, long long index, Direction dir);

// Nombre de notes jouées avant le pas absolu `step`, pour un motif de `length`
// pas dont played[i] dit si le pas i joue.
long long playedBefore (long long step, const bool* played, int length);

// Pas par noire pour chaque vitesse : 1/8, 1/16, 1/16T, 1/32.
int stepsPerBeat (int rateIndex);
} // namespace cmdr::arp
