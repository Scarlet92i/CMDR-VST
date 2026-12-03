# CMDR

Plugin VST3 pour la **tekno mental / tribe**, qu'on pilote en tapant des commandes comme dans un terminal.
Tu tapes `/tone`, le panneau s'ouvre en ASCII art ; tu tapes `/tone level -6db`, le réglage change.

> Version actuelle : **v0.1 — fondations**. Le plugin se charge dans Ableton, l'invite de commande, les réglages,
> le vumètre et l'annulation fonctionnent, avec un petit son de test (`/tone`). Les vrais modules
> (`/sherm`, `/kick`, `/bass`…) arrivent un par un dans les versions suivantes.

## Installer (Windows)

1. Va dans l'onglet **Actions** du dépôt, ouvre la dernière compilation réussie et télécharge le paquet
   `CMDR-windows-…` (ou, pour une version publiée, la page **Releases**).
2. Suis `INSTALLATION.txt` : copier `CMDR.vst3` dans `C:\Program Files\Common Files\VST3`, puis rescanner dans Ableton.

## Commandes de base

| Commande | Effet |
| --- | --- |
| `/help` | Toutes les commandes |
| `/tone` | Ouvre le panneau du module |
| `/tone level -6db` | Règle un paramètre (unités : `hz`, `khz`, `ms`, `s`, `db`, `st`, `%`) |
| `/tone level +3` | Règle en relatif |
| `/tone wave saw; /out gain -3` | Plusieurs commandes d'un coup |
| `/undo`, `/redo` | Annule, rétablit |
| `/theme amber`, `/zoom 150`, `/name KICK-1` | Apparence et nom de l'instance |
| `/art camion` | Affiche un dessin ASCII (voir `ascii/`) |
| Échap | Retour à l'accueil |

Tab complète, flèche haut rappelle la commande précédente. À la souris : glisser un potard, Maj pour le réglage fin,
double-clic pour la valeur de départ, molette.

## Organisation du dépôt

```
ascii/      dessins ASCII (.txt), intégrés à la compilation
docs/       cahier des charges, décisions, notes
presets/    presets d'usine (à venir)
scripts/    scripts de commandes .cmdr (à venir)
resources/  police DejaVu Sans Mono et sa licence
src/core/   moteur de commandes, réglages, écran ASCII (sans JUCE, réutilisable)
src/plugin/ traitement du son et lien avec le DAW (JUCE)
src/ui/     fenêtre du plugin
tests/      tests automatiques
tools/      outil de développement (captures d'écran, extraits audio)
```

## Compiler soi-même

Il faut CMake 3.22+ et un compilateur C++17 (Visual Studio 2022 sous Windows). JUCE 8 est téléchargé automatiquement.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target CMDR_VST3
ctest --test-dir build          # tests automatiques
```

Sous Linux, installer d'abord les dépendances de JUCE :
`libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev`.

Outil de développement (captures et extraits audio sans DAW) :

```
cmdr_devtool screenshot apercu.png "/tone" "/tone level -6db"
cmdr_devtool render extrait.wav "/tone wave square"
```

## Versions

Voir [CHANGELOG.md](CHANGELOG.md). Chaque version taguée `vX.Y.Z` publie automatiquement son `.vst3` dans les Releases.
Un projet Ableton enregistré avec une ancienne version s'ouvre dans les suivantes.
