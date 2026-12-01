# F1VE

A 5-voice (or 10-voice) polysynth in the spirit of the Sequential **Take 5**, as a **VST3** for Windows and the Mac,
an **AU** for the Mac, a **standalone app** and a plugin for **Akai MPC** hardware. By **swtdr34mz**. Its sound is its
own: two oscillators with the Take 5's continuous SHAPE (sine → saw → square → narrow pulse), **linear FM 2>1**, a
4-pole ladder low-pass with DRIVE, OVERDRIVE, VINTAGE, an effect and a **plate reverb**, built on the band-limited
oscillators of [PROPHET 67](https://github.com/swtdr34mz-afk/PROPHET-67-VST) and [REEVES](https://github.com/swtdr34mz-afk/REEVES).

Unofficial: not made, endorsed or supported by Sequential.

Until version 1.6 it was called **FAKE5**. Old projects load as before, and your programs and hardware library move
to `Documents/F1VE` by themselves.

![F1VE](docs/screenshot.png)

## Download

[Actions](https://github.com/swtdr34mz-afk/FAKE5/actions) → the newest green run → **Artifacts** at the bottom:
`F1VE-Windows`, `F1VE-macOS` or `FAKE5-MPC` (a GitHub sign-in is needed for artifacts).

## Installieren (kurz auf Deutsch)

**Windows (Cubase):**
1. Zip entpacken.
2. Den Ordner `F1VE.vst3` nach `C:\Program Files\Common Files\VST3\` kopieren.
3. Cubase starten (oder *Studio → VST-PlugIn-Manager → Aktualisieren*). F1VE steht unter den Instrumenten,
   Hersteller swtdr34mz.
4. `F1VE.exe` ist die Standalone-App. Audio- und MIDI-Gerät stellt man unter *Options* ein.

Windows SmartScreen kann beim ersten Start der App warnen (sie ist nicht signiert): *Weitere Informationen →
Trotzdem ausführen*.

**Mac (Ableton, Logic, ...):** Am besten die `.tar.gz` nehmen (Doppelklick entpackt sie). `F1VE.vst3` nach
`~/Library/Audio/Plug-Ins/VST3/`, `F1VE.component` nach `~/Library/Audio/Plug-Ins/Components/`. Dann einmal im Terminal:
```
xattr -cr ~/Library/Audio/Plug-Ins/VST3/F1VE.vst3 ~/Library/Audio/Plug-Ins/Components/F1VE.component
```
Die Plugins laufen auf Apple Silicon und Intel-Macs (eine Datei für beide).

**MPC:** siehe [mpc/plugin/README.md](mpc/plugin/README.md).

**Linux (Bitwig, Reaper, Ardour, ...):** Die `.tar.gz` entpacken. `F1VE.vst3` nach `~/.vst3/` kopieren, `F1VE.lv2` nach `~/.lv2/`. Die App `F1VE` startet auch ohne DAW. 64 Bit, gebaut auf Ubuntu 22.04.

## What it has

- **5 or 10 voices** (VOICES on the panel).
- Per voice: **two oscillators** with continuous SHAPE, hard **SYNC 2>1**, per-oscillator key tracking, osc 1
  **sub octave**, pink/white **noise**, **FM 2>1** (linear, through-zero-free, osc 2's level sets the depth),
  a **4-pole ladder low-pass** with RESONANCE, DRIVE (a stage of its own before the filter: driven, the resonance
  keeps its bite and growls) and key tracking, two **DADSR** envelopes with the Take 5's
  **ENV ROUTING** (Filter/Amp, Aux/Filter+Amp, Aux/Filter+Gate) and envelope **repeat**.
- **LFO 1 (mono)** and **LFO 2 (poly)**: five shapes, clock sync, slew, key reset.
- **Modulation**: 16 slots of 19 sources and 57 destinations (the Take 5's lists), including audio-rate
  modulation from osc 2, noise and the filter output.
- **VOICE SPREAD**: its own knob (the Take 5 patches Voice Spread to Panning in the matrix): each voice its place in
  the stereo field, a hair of detune and colour of its own, the far side a fraction of a millisecond late.
- **VINTAGE** (per-voice tuning and envelope spread, drift), **GLIDE** (polyphonic, per-oscillator), **UNISON** with
  CHORD memory, **LOW SPLIT**, **TRANSPOSE**.
- **EFFECT** with 12 types (Delay Stereo, BBD, Tape 1 / 2, Chorus, Flanger, Phaser, HP Filter, Distortion, Ring Mod,
  Rotating Speaker, Lo-Fi) and a **plate REVERB** (MIX, DAMPING, PREDELAY, DECAY up to half a minute, TONE).
- **Arpeggiator** (modes, octaves, repeats, relatch) and a **64-step sequencer** (up to 10 notes a step, rests, ties,
  transpose while playing).
- **HOST SYNC**: clock, synced LFOs and delays follow the DAW.
- 64 factory programs of its own plus the Basic Program; WRITE keeps your own (Documents/F1VE/Programs).
- **LOAD SYX**: a Take 5's own sounds from a .syx file (its factory sets, your programs) become your programs. F1VE
  ships none of Sequential's sounds; it reads the files you have.
- **SAVE SYX** (program list or GLOBAL page): the sound as it is now as a Take 5 edit buffer dump (.syx). Send it to the
  Take 5 (SysEx Librarian, MIDI-OX, a DAW): the Take 5 plays it, and WRITE there keeps it. Nothing on the Take 5 is
  overwritten by sending it. F1VE's own extras (chord memory, the envelopes' delay, more than five notes on a step)
  have no place on the Take 5 and are left out.
- **QUALITY** (GLOBAL page): HIGH runs the oscillators and filter at 4x the sample rate, ECO at 2x (less CPU).

## The panel

The panel is F1VE's own: the synthesis plates on top, the controls under them (no keys: play it from a MIDI keyboard or the DAW). **program** and
**global** open the menus on the display, **select** picks a line, **value** sets it. **load syx** (under write)
reads a Take 5 SysEx file. In MOD: press **SRC ASSIGN**
and turn **select** for the source, then **DEST ASSIGN** and touch the knob you want to modulate.

A **right click** on a knob, a button or a row of LEDs opens the DAW's own menu for that parameter (MIDI learn,

- **Tooltips:** hold the mouse over a control: its name and one line on what it does. The **?** opens the manual and switches the tooltips off and on (for all swtdr34mz plugins).
automation, ...); it never changes the value.

**Section zoom:** click a section's name (MIXER or ARPEGGIATOR) and that section fills the window, sharp and fully playable. The X, ESC, a click beside it or on its name again brings the whole panel back.

## Hardware link (your real Take 5)

**HW LINK** (bottom, left of **?**) opens the hardware link. F1VE opens the Take 5's MIDI ports itself (a VST3 host
passes no SysEx to a plugin):

- **CONNECT** to the Take 5's MIDI IN and OUT (USB or DIN), **FIND** asks it who it is. On the Take 5: globals,
  MIDI SysEx **On** and its cable (USB or MIDI) as connected; for FOLLOW, MIDI Param Receive **NRPN**.
- **GET THE SOUND PLAYING**, a program, a **BANK** or **ALL**: into the library (`Documents/F1VE/Hardware Library`,
  one `.syx` per sound, exactly as the Take 5 sent it). A dump the Take 5 sends by itself lands there too.
- In the library: **LOAD INTO THE PLUGIN** (or a double-click), **PLAY ON SYNTH** (its edit buffer: nothing stored
  there), **WRITE INTO THE SYNTH** (a program place, after asking), **RENAME**, **DELETE**, **IMPORT .SYX**.
- **SEND THIS SOUND**: F1VE's sound to the Take 5. What a Take 5 sound holds that F1VE does not know stays as it
  came from the Take 5.
- **FOLLOW**: turn a knob in F1VE and the Take 5 turns with it (NRPN, only what changed; another preset: the whole
  sound at once).
- Windows lets only one program use a MIDI port: if the DAW holds it, F1VE says so (switch it off in the DAW's MIDI
  settings, or give the DAW the DIN port and F1VE the USB port).

The link is a building block for all swtdr34mz plugins (`swtd-hw/`); what a synth is (its SysEx, its NRPN numbers)
is a description in `swtd-hw/synths/`, shared with 0MN1.

## Phone remote

**PHONE** (under PROGRAM in SETTINGS, across from LOAD SYX): switch it on and scan the QR code with your phone (same Wi-Fi). The phone gets the filter, both envelopes, effect and reverb, vintage and volume, ARP / SEQ / UNISON / GLIDE, detune, glide rate, HOLD, PANIC and the programs (< >).
Nothing to install; *New link* makes old codes stop working. Windows may ask once about network access: allow it for
private networks.
**EDIT** on the phone makes it your own page: hide controls, add any other control of the plugin, move and rename them, pick knob / fader / list and make your own tabs (saved on this computer; **DEFAULT** brings the original back).

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
JUCE 8 comes from GitHub. The engine's tests: `cmake -S tests -B build-tests && cmake --build build-tests && build-tests/engine_tests`.

## Licence

MPL-2.0 (LICENSE). Fonts: Fira Sans and Anonymous Pro, SIL Open Font License (fonts/).
