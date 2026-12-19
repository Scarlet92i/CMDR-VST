# CMDR

A VST3 for **tekno mental / tribe**, driven by typing commands like in a terminal.
Type `/kick` and the panel opens in ASCII art; type `/kick drive 80` and the setting changes.

> Current version: **v0.8 — /fx**. The plugin loads in Ableton with its command prompt, settings,
> level meter and undo, `/kick` (fat distorted kick + step sequencer), `/bass` (rolling bass locked to the kick),
> `/perc` (metal, ring, tom and clap with their own lanes), `/arp` (hypnotic acid arpeggio)
> and `/sherm` (screaming filters and saturation), the `/fx` rack (ten effects in the order you choose, Serum style),
> plus the `/monit` window (spectrum, scope, stereo meters).
> **CMDR FX** is the audio effect version: put it after any instrument or sample to run that sound through `/sherm` and `/fx`.
> The next modules (`/pad`…) arrive one by one.

## Install (Windows)

1. Open the repository's **Actions** tab, open the latest successful build and download the
   `CMDR-windows-…` package (or, for a published version, the **Releases** page).
2. Follow `INSTALLATION.txt`: copy `CMDR.vst3` and `CMDR FX.vst3` to `C:\Program Files\Common Files\VST3`, then rescan in Ableton.

## Install (macOS)

Download the `CMDR-macos-…` package from the same build (VST3, AU and standalone app, Apple Silicon and Intel)
and follow `INSTALLATION-mac.txt`. It is a test build without an Apple certificate, so one Terminal line
is needed to let macOS open it.

Every command is listed in `COMMANDS.txt`.

## Basic commands

| Command | Effect |
| --- | --- |
| `/help` | List all commands |
| `/kick` | Open the module's panel |
| `/kick level -6db` | Set a parameter (units: `hz`, `khz`, `ms`, `s`, `db`, `st`, `%`) |
| `/kick decay +50` | Relative change |
| `/kick dist fold; /out gain -3` | Several commands at once |
| `/kick seq X...x...x..xx...` | Kick pattern (`x` hit, `X` accent, `.` rest), plays when Ableton plays |
| `/kick drive 90; /kick dist fold` | Dirtier kick |
| `/bass notes 0 0 7 0 12 0 3 0` | Pitch of each bass step, in semitones from the key |
| `/bass key g; /bass wave square` | Change the bass key and waveform |
| `/seq clear` / `/seq reset` | Empty every sequence / restore the default ones |
| `/perc seq tom x..x..x.` | Pattern of one percussion voice |
| `/fx delay on; /fx reverb on` | Switch effects of the rack on |
| `/fx delay time 1/8` | Set an effect (or `/fx time 1/8` when the delay is shown) |
| `/fx move reverb first` | Change the order of the chain |
| `/perc tom; /perc dirt 70` | Show the tom's knobs, then dirty it |
| `/arp seq xxXx.xX` | 7-step arpeggio loop that shifts against the bar |
| `/arp notes 0 3 7 12 10` | Arpeggiate your own notes |
| `/monit` | Open the monitor window (spectrum, scope, meters) |
| `/monit scope bar bass` | Scope of the bass alone, one bar long |
| `/sherm in kick` | Only the kick goes through `/sherm` (`all` = everything) |
| `/sherm reso 1 95; /sherm env 70` | Make filter 1 scream on every note |
| `/sherm lfo 60; /sherm sync 1/16` | Filter wobble locked to the tempo |
| `/stop`, `/play` | Pause CMDR while Ableton keeps playing, then resume |
| `/undo`, `/redo` | Undo, redo |
| `/theme amber`, `/zoom 150`, `/name KICK-1` | Look and instance name |
| `/art truck` | Show an ASCII drawing (see `ascii/`) |
| Esc | Back to the home screen |

The `/` is added for you as soon as you type. Tab completes, Up recalls the previous command. With the mouse: drag a knob, Shift for fine control,
double-click for the default value, mouse wheel.

## Repository layout

```
ascii/      ASCII drawings (.txt), built into the plugin
docs/       spec, decisions, notes
presets/    factory presets (coming)
scripts/    .cmdr command scripts (coming)
resources/  DejaVu Sans Mono font and its licence
src/core/   command engine, settings, ASCII screen (no JUCE, reusable)
src/plugin/ audio processing and DAW link (JUCE)
src/ui/     plugin window
tests/      automated tests
tools/      development tool (screenshots, audio previews)
```

## Building

Requires CMake 3.22+ and a C++17 compiler (Visual Studio on Windows). JUCE 8 is downloaded automatically.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target CMDR_VST3 CMDR_FX_VST3
ctest --test-dir build          # automated tests
```

On Linux, install JUCE's dependencies first:
`libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libfreetype-dev libfontconfig1-dev libgl1-mesa-dev`.

Development tool (screenshots and audio previews without a DAW):

```
cmdr_devtool screenshot preview.png "/kick" "/kick level -6db"
cmdr_devtool render preview.wav nomidi bpm:180 "/kick drive 90"
cmdr_devtool monit monit.png nomidi bpm:180 "/monit spectrum"
```

## Versions

See [CHANGELOG.md](CHANGELOG.md). Every version tagged `vX.Y.Z` automatically publishes its `.vst3` under Releases.
An Ableton project saved with an older version opens in later ones.
