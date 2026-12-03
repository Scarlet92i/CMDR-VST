# Documentation

- **Cahier des charges complet** (document de travail) : https://claude.ai/artifact/JLbpX9czcaQQxaSrjjVXBP
- **Présentation pour les producteurs** : https://claude.ai/artifact/M1WjfbZz7nLgJvGiNFhnBj
- **Suivi des tests** : https://claude.ai/artifact/89a4X6ro5VXV8PJBrq8yZn

Ces liens sont privés tant qu'ils ne sont pas partagés depuis leur page.

## Architecture

1. `src/core` : moteur sonore et moteur de commandes, sans interface. Réutilisable pour l'appli autonome et la future
   version en ligne de commande.
2. `src/core/Engine` : comprend `/module réglage valeur`, l'historique, et décrit l'écran ASCII.
3. `src/ui` : dessine l'écran et gère la souris et le clavier.
4. `src/plugin` : enveloppe VST3, paramètres Ableton, sauvegarde.

Un module = une entrée dans `src/core/Params.cpp` (ses réglages) + son traitement du son dans `src/plugin`.
Ses réglages deviennent automatiquement des commandes, des potards et des paramètres automatisables.

## Ordre de construction

0. Fondations (v0.1)
1. /sherm · 2. /kick · 3. /bass · 4. /perc · 5. /arp · 6. /pad · 7. /space · 8. /mod · 9. /master
10. Multi-instance et hub, /randomchaos, /evolve, presets, finitions
