# Changelog

## v0.1.0 — Foundations

First version: the plugin's skeleton, without the real sound modules yet.

- VST3 instrument plugin (Windows) and standalone `CMDR.exe`.
- Command prompt: `/module key value`, units (`hz`, `ms`, `db`…), relative values (`+3`),
  several commands with `;`, Tab completion, history (Up arrow), suggestions on typos.
- ASCII screen: home with logo, module panels with knobs, help, output meter 0 to -60 dB with peak hold.
- Mouse knobs: drag, Shift for fine control, double-click for the default value, mouse wheel.
- `/undo` and `/redo` for commands and mouse gestures.
- Every setting can be automated in Ableton and is saved in the project.
- `/tone` test module (small polyphonic synth) and `/out` output with a safety limiter at -0.3 dB.
- English interface.
- Lightweight screen drawing: only changed lines are redrawn, so typing stays smooth on a slow CPU.
- Green and amber themes (`/theme`), zoom 100 to 200 % (`/zoom`), instance name (`/name`).
- ASCII drawings: built-in `ascii/` folder, personal folder `Documents\CMDR\ascii`, `/art`, animations.
- A few hidden Linux commands.
- Automated tests of the command engine and automatic Windows build on GitHub.
