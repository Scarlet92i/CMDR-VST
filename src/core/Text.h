// Petites fonctions texte partagées par le moteur de commandes et l'affichage.
// Aucune dépendance à JUCE : ce code resservira pour l'appli autonome et la
// future version en ligne de commande.
#pragma once

#include <string>
#include <vector>

namespace cmdr::text
{
std::string trim (const std::string& s);
std::string lower (const std::string& s);
bool startsWith (const std::string& s, const std::string& prefix);

// Découpe sur les espaces, en gardant ensemble ce qui est entre guillemets.
std::vector<std::string> tokenize (const std::string& line);

// Découpe une ligne en plusieurs commandes séparées par ';' (hors guillemets).
std::vector<std::string> splitCommands (const std::string& line);

// Distance d'édition, pour proposer « tu voulais dire … ? ».
int editDistance (const std::string& a, const std::string& b);

// Nombre de caractères affichés (UTF-8), pour aligner l'ASCII art.
int displayLength (const std::string& utf8);

// Complète à droite avec des espaces jusqu'à `width` caractères affichés.
std::string padRight (const std::string& utf8, int width);

// Centre dans `width` caractères affichés.
std::string centre (const std::string& utf8, int width);

// Répète une chaîne UTF-8 `count` fois.
std::string repeat (const std::string& utf8, int count);

std::vector<std::string> splitLines (const std::string& s);
} // namespace cmdr::text
