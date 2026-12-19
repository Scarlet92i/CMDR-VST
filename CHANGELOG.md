# Changelog

## v0.8.0 — /fx and CMDR FX

A rack of ten effects, laid out like the FX page of a synth: the chain on the left, the chosen effect on the right.
It sits after `/sherm`, before `/out` and the safety limiter. Every effect starts off.

- `harm`: makes harmonics in a band you choose (`freq`, `width` in octaves), `harm` picks which one
  (2 = octave, 3 = fifth above… up to 8), `spread` single/odd/even/all, `sub` adds the octave below, `tone`, `amount`.
- `dist`: tube, clip, fold, diode, rect (octave up), crush; `bias`, `tone`, high/low-pass before or after.
- `filter`: DJ filter on one knob (`pos` left = low-pass, right = high-pass), resonance, drive, 12/24 dB,
  LFO locked to the tempo (1/4 to 8 bars).
- `eq`: low cut (24 dB), low shelf, mid bell, high shelf.
- `hyper`: 2 to 7 detuned copies spread in stereo, mono below `mono`.
- `mod`: chorus, flanger or phaser, free or synced.
- `grain`: beat repeat (with pitch and decay), reverse, tape stop; `hold` for a live gesture, or `auto` on the
  last beat of every 1, 2, 4 or 8 bars.
- `shift`: frequency shifter (±2 kHz, left/right spread, feedback) or ring modulator.
- `delay`: tempo delay 1/16 to 1 bar, stereo/ping-pong/mono, feedback up to 110 % held by saturation,
  high/low-pass in the loop, ducking.
- `reverb`: dark 8-line reverb up to 20 s, pre-delay, damping, low cut, slow modulation, ducking.
- Commands: `/fx delay` shows it, `/fx delay on|off`, `/fx time 1/8` sets the effect shown,
  `/fx move reverb up|down|first|last|1-10`, `/fx order dist filter delay`, `/fx in kick|bass|perc|arp`.
  Click a slot to show it, `[x]` to switch it, the arrows to move it. The order is saved in the project.
- Switching an effect on or off fades over 10 ms, and an effect switched back on starts clean (no old echoes).
- **CMDR FX**: a second plugin, the audio effect version. Put it after any instrument, sample or group:
  the sound goes through `/sherm` (envelope following the input) and `/fx`. Windows VST3, macOS VST3 + AU.
- `/space` is replaced by the rack's delay and reverb.

## v0.7.0 — /arp

Hypnotic acid arpeggio. It plays before `/sherm`.

- Sound: two slightly detuned oscillators (`wave` saw/square/pulse, `width` = detune and stereo width),
  resonant low-pass that snaps on every note (`cut`, `reso`, `env`, `decay`), `drive`, `glide`, `level`.
- Notes: `key` (default `bass` = same key as /bass), `oct`, `chord` minor/min7/5th/sus/dim/phryg, `range` 1–3 octaves,
  `dir` up/down/updown/random (random repeats the same sequence each time). `/arp notes 0 3 7 12 10` plays your own notes.
- Rhythm: `rate` 1/8, 1/16, 1/16T, 1/32; free pattern length 1–16 steps (`len`, or the length of the pattern you type),
  so a 7-step loop shifts against the bar. Accents `X`, `gate` length. Clickable steps.
- `sweep` + `bars`: the filter breathes slowly over 1 to 16 bars, locked to the tempo.
- `play`: `int` (chord or notes), `ext` (arpeggiates the MIDI notes you hold), `mix` (the held note transposes the chord).
- `/sherm in arp`, `/monit arp`; `/seq clear|reset` and `/reset` include the arp; saved in the project.
- Fix: choices written in capitals (`/bass key G`, `/arp rate 1/16T`) are now accepted in lower case too.

## v0.6.0 — /perc

Four cold, metallic percussion voices with one sequencer lane each. They play before `/sherm`.

- `metal`: inharmonic FM, from a dry hi-hat to a clanging bell. `ring`: struck string or pipe (Karplus-Strong).
  `tom`: tribal tom with a pitch drop. `clap`: filtered noise in several quick claps.
- Per voice: `tune`, `decay`, `color` (its own meaning per voice), `dirt` (saturation then wavefolding), `level`, `pan`.
- On all of /perc: `swing` (0–75 %, delays every other step), `drive`, `crush` (bit and sample rate reduction),
  `steps` 8/16/32/64, `play` int/ext/mix (MIDI C, C#, D, D# = metal, ring, tom, clap).
- The panel shows the shared knobs and one voice at a time: `/perc tom` shows the tom, then `/perc tune 120`
  sets it. `/perc metal decay 30` sets a voice directly.
- Four lanes in the panel, clickable. Beyond 16 steps the grid shows the page being played.
  `/perc seq tom x..x..x.`, `/perc step clap 5 X`, `/perc seq clear|reset|random` for every lane at once.
- Default patterns: metal on the off-beats, a sparse tom roll, one ring hit, one clap.
- `/sherm in perc` and `/monit perc`. `/seq clear|reset` and `/reset` include the perc lanes, saved in the project.

## v0.5.0 — /monit

A separate monitor window to see the sound, in the same ASCII style, opened next to the CMDR window.

- `/monit` opens it, `/monit close` (or the window's close button) closes it. It stays on top of Ableton,
  hides when you switch to another app (Alt+Tab), closes with the plugin window and comes back when you reopen it.
- Spectrum: 20 Hz to 20 kHz, 0 to -72 dB, with a +3 dB/octave slope so a balanced mix looks roughly flat,
  and orange peak-hold markers that fall after 1.5 s.
- Scope: the waveform of the last full beat or bar, locked to Ableton's tempo (`beat`, `bar`), or free-running (`free`).
- Meters: peak (held) and RMS per channel, crest factor, stereo correlation (-1 to +1) and width.
- Views: `/monit all` (spectrum + scope), `/monit spectrum`, `/monit scope`.
- Source: `/monit out` (what leaves CMDR), `/monit kick` or `/monit bass` (the module alone, before `/sherm`).
- `/monit freeze` holds the picture, again to resume. Words can be combined: `/monit scope bar bass`.
- Costs nothing when the window is closed.
- macOS build: VST3, Audio Unit and standalone app (Apple Silicon and Intel), with `INSTALLATION-mac.txt`.
- `COMMANDS.txt`: every command and setting on one page, included in both packages.

## v0.4.0 — /bass

Rolling mono bass, locked to the kick. It plays before `/sherm`, ducked under every kick hit.

- Sound: `wave` saw/square/sub, low-pass filter (`cut`, `reso`) snapped open on every note (`env`, `decay`),
  saturation (`drive`), portamento (`glide`), note `length`, sidechain-style `duck` under the kick, `level`.
- Default: key F, octave 2, plays the three sixteenths between each kick (`follow on`), the classic rolling bass.
- `key` C..B and `oct` set the root; `/bass notes 0 0 7 0 12 0 3 0` sets the pitch of each step in semitones
  (`/bass notes clear` puts them back to the root).
- `follow on`: the bass fills every step where the kick rests, even when you change the kick pattern.
  Writing a pattern (`/bass seq x.xx...`) or clicking a step switches to `follow off` and keeps the grid as shown.
- `play`: internal sequencer (`int`), MIDI notes from Ableton (`ext`, the note pitch is used) or both (`mix`).
- Reset: `/bass seq clear` empties the bass pattern, `/bass reset` restores the bass settings and pattern,
  `/seq clear` and `/seq reset` act on every sequence at once, `/reset` restores the whole plugin.
- `/sherm in bass`: only the bass goes through `/sherm`.

## v0.3.1 — Pause and automatic slash

- `/stop` pauses CMDR: the sequencer and MIDI notes stop triggering sounds and the output fades to silence
  in 20 ms, while Ableton keeps playing. `/play` resumes. The header shows `‖ PAUSE`.
- The prompt adds the `/` by itself as soon as you start typing.
- Commands also work without the slash (`kick drive 80`, `undo`), and the hidden Linux commands work with it (`/ls`).

## v0.3.0 — /kick

Fat, distorted tekno kick with its own step sequencer. It plays before `/sherm`, so it can go through the filters.

- Sound: sine body with a pitch drop (`pitch`, `sweep`, `bend`), a body that holds then falls (`decay`),
  attack click (`click`, `tone`), distortion (`drive`, `dist` soft/hard/fold), final low-pass (`low`), `level`.
- Sequencer: 8/16/32/64 sixteenth steps (`steps`) locked to Ableton's position, runs while Ableton plays.
  `x` = hit, `X` = accent, `.` = rest. Type `/kick seq x...X...`, use `/kick seq 4|clear|random`,
  `/kick step N [x|X|.]`, or click the steps in the panel; the playing step shows as `< >`.
- `play`: internal sequencer (`int`), MIDI notes from Ableton (`ext`) or both (`mix`).
- Kick hits also retrigger the `/sherm` envelope. The pattern is saved in the Ableton project.
- `/sherm in all|kick|tone`: choose what goes through `/sherm`; the rest is mixed in untouched.
- `/tone` (the test synth) is now a secret module: hidden from the home screen, help and completion,
  still playable by typing it. `ls -a` reveals it.

## v0.2.0 — /sherm

First real sound module: a filterbank-style block of filters and saturation, placed after the test tone.

- Two resonant filters (`f1`/`f2`, `reso1`/`reso2`, `mode1`/`mode2`: off, lp, bp, hp) in series or parallel (`route`).
  At 100 % resonance they self-oscillate and sing on their own, kept under control by soft saturation.
- Character: `drive` (slightly asymmetric saturation), `fold` (wavefolder), `ring` (ring mod at filter 1 pitch),
  `crush` (bits + sample rate), `feedback` (output fed back to the input).
- Modulation: envelope (`env` ±6 octaves, `trig` notes or input level, `attack`, `decay`) and LFO
  (`lfo` depth, `rate`, `sync` 1/1 to 1/16 locked to Ableton's tempo, `shape` sine/tri/saw/square/random).
- `mix` and `out`.
- Big modules get a compact 6-column panel; long help pages scroll with the mouse wheel or PgUp/PgDn.
- Automated tests for stability at extreme settings, self-oscillation and CPU use (about 1.5 % of a core).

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
