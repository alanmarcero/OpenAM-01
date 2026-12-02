# OpenAM-01

A polysynth in the spirit of the Roland SH-01A, the Boutique SH-101, mounted on a rack front with a backlit LCD. It
loads the SH-01A's own patch files (.PRM) and comes with 64 of them.

![OpenAM-01 editor](docs/screenshots/preview.png)

[Download the latest release](https://github.com/alanmarcero/OpenAM01/releases/latest) · [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest)

## Beta

All of these plugins are in beta. The macOS and Linux builds are not up to date, so the Windows build is the one to use for now. A plugin can change dramatically from one release to the next, but the goal is for each one to keep getting better.

Unofficial: not made, endorsed or supported by Roland. Built on [FAKE5](https://github.com/swtdr34mz-afk/FAKE5) by
swtdr34mz (its band-limited oscillator, OTA filter, oversampling, patch folder and build pipeline).

[See the illuminated panel capture and snapshot instructions.](docs/SCREENSHOTS.md)

## What it has

- The SH-01A's voice, one per note: a VCO (RANGE 64' to 2', MOD from the LFO, PULSE WIDTH by hand or swept by the LFO
  or the envelope), the SOURCE MIXER (pulse, sawtooth, SUB OSC one or two octaves down or the narrow pulse two down,
  noise), a self-oscillating 4-pole VCF (FREQ, RES, ENV, MOD, KYBD), the VCA on the envelope or the gate, and one ADSR
  that strikes with GATE+TRIG, GATE (not on legato notes) or every LFO cycle.
- The LFO: sawtooth, reverse sawtooth, triangle, square, random and noise.
- The assign modes: MONO, UNISON (four voices on one note), POLY and CHORD (up to four voices, each shifted). POLY has
  24 voices; MENU sets 4 to 24 in fours (the SH-01A has 4).
- PORTAMENTO (off, auto: legato only, on), the BENDER's VCO and VCF depths, the MOD depth for the C2 ribbon or the mod
  wheel, the two ribbons on the panel, TRANSPOSE L / M / H, KEY TRANSPOSE, TUNE.
- The ARPEGGIO (up, up and down, down; one or two octaves; its SCALE) and the 100-step SEQUENCER (LOAD from the keys,
  REST, LEGATO; PLAY). Both follow the DAW's tempo with HOST SYNC on, else TEMPO.
- MIDI CC mapping as in the Open plugins: right-click any control and pick a controller. It moves the sound without
  touching the host's automation, and the mapping is saved with the project.
- PANEL COLOUR in MENU: grey, red or blue, the colours the SH-01A was sold in. The choice applies to every instance.

## Patches

- The factory bank is the 64 patches in `patches/` (SH01A_PATCH1_01.PRM to SH01A_PATCH8_08.PRM), named as the SH-01A
  shows them: 1-1 to 8-8. `tools/make_factory.py` turns them into `dsp/FactoryPatches.inc`.
- WRITE saves the sound as an SH-01A .PRM file in `Documents/OpenAM-01/Patches`.
- IMPORT takes .PRM files, or a zip of an SH-01A BACKUP folder (it lands as a bank of its own).
- PREV and NEXT under the LCD step through every patch, across the banks and round from the last to 1-1; held, they
  run on. The wheel over the LCD and VALUE do the same. BANK - / BANK + and the keys 1-8 work as on the SH-01A, and a
  click on the LCD lists every patch.
- MIDI program change picks a patch: 0-63 are 1-1 to 8-8, your own patches follow from 64. Bank select (CC 0 and 32)
  reaches past 128. The new sound starts at the program change itself, so a note sent with it already plays it.

## Building

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
JUCE 8.0.9 comes from GitHub (or `-DOPENAM01_JUCE_DIR=/path/to/JUCE`).

- Engine tests (no JUCE): `cmake -S tests -B build-tests && cmake --build build-tests && build-tests/engine_tests`
- The panel as a picture, and the plugin driven as a host would: `-DOPENAM01_SNAPSHOT=ON`, then
  `build/OpenAm01Shot_artefacts/Release/OpenAm01Shot docs/screenshots/preview.png`

## Licence

MPL-2.0 (LICENSE), as FAKE5. Fonts: Fira Sans and Public Sans, SIL Open Font License (fonts/).
