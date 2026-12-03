# Documentation

- **Full spec** (working document, in French): https://claude.ai/artifact/JLbpX9czcaQQxaSrjjVXBP
- **Presentation for producers**: https://claude.ai/artifact/M1WjfbZz7nLgJvGiNFhnBj
- **Test tracker**: https://claude.ai/artifact/89a4X6ro5VXV8PJBrq8yZn

These links stay private until they are shared from their page.

## Architecture

1. `src/core`: sound and command engines, no user interface. Reusable for the standalone app and the future
   command-line version.
2. `src/core/Engine`: understands `/module key value`, keeps the history, and describes the ASCII screen.
3. `src/ui`: draws the screen and handles mouse and keyboard.
4. `src/plugin`: VST3 wrapper, Ableton parameters, saving.

A module = one entry in `src/core/Params.cpp` (its settings) + its audio processing in `src/plugin`.
Its settings automatically become commands, knobs and automatable parameters.

## Build order

0. Foundations (v0.1)
1. /sherm · 2. /kick · 3. /bass · 4. /perc · 5. /arp · 6. /pad · 7. /space · 8. /mod · 9. /master
10. Multi-instance and hub, /randomchaos, /evolve, presets, finishing touches
