# Historique des versions

## v0.1.0 — Fondations

Première version : le squelette du plugin, sans les vrais modules sonores.

- Plugin VST3 instrument (Windows) et version autonome `CMDR.exe`.
- Invite de commande : `/module réglage valeur`, unités (`hz`, `ms`, `db`…), valeurs relatives (`+3`),
  plusieurs commandes avec `;`, autocomplétion (Tab), historique (flèche haut), suggestions en cas de faute.
- Écran ASCII : accueil avec logo, panneaux de modules avec potards, aide, vumètre de sortie 0 à -60 dB avec pic maintenu.
- Potards à la souris : glisser, Maj pour le réglage fin, double-clic pour la valeur de départ, molette.
- `/undo` et `/redo` sur les commandes et les gestes à la souris.
- Tous les réglages sont automatisables dans Ableton et sauvegardés dans le projet.
- Module de test `/tone` (petit synthé polyphonique) et sortie `/out` avec limiteur de sécurité à -0,3 dB.
- Interface en anglais.
- Thèmes green et amber (`/theme`), zoom 100 à 200 % (`/zoom`), nom d'instance (`/name`).
- Dessins ASCII : dossier `ascii/` intégré, dossier perso `Documents\CMDR\ascii`, `/art`, animations.
- Quelques commandes Linux cachées.
- Tests automatiques du moteur de commandes et compilation Windows automatique sur GitHub.
