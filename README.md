# OpenAM-01

Clean-room polysynth plugin modeled on the SH-01A (SH-101 architecture) mounted on a rack faceplate with an amber backlit dot-matrix LCD. It comes pre-loaded with Alan Marcero's 64-patch SH-01A bank, requires no proprietary firmware or ROM files, and loads and writes native SH-01A `.PRM` patch files.

![OpenAM-01 front panel](docs/screenshots/preview.png)

[Download the latest release](https://github.com/alanmarcero/OpenAM-01/releases/latest) | [Install with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

## Beta status

All plugins in this collection are in beta. The Windows build is the main release target for now; macOS and Linux builds may lag behind. Behavior and layout can change between releases as the engine improves.

## Features

- SH-01A voice architecture per note: VCO (RANGE 64' to 2', LFO MOD, PULSE WIDTH manual or swept by LFO or envelope), Source Mixer (pulse, sawtooth, sub-oscillator 1 or 2 octaves down or narrow pulse 2 octaves down, noise), self-oscillating 4-pole VCF (FREQ, RES, ENV, MOD, KYBD), per-voice 12 dB/oct Butterworth high-pass filter (HPF slider in VCF, 20 Hz to 4 kHz), VCA on envelope or gate with smooth exponential release tapered continuously through the BA662 sub-threshold rail to silence, and single ADSR triggered by GATE+TRIG, GATE (respecting legato), or LFO cycle.
- Six-waveform LFO (sawtooth, reverse sawtooth, triangle, square, random, noise) with live rate LED.
- Optical bloom on the LEDs, the LCD, and the bank digits. The panel paint stays matte.
- Assign modes: MONO, UNISON, POLY (4 to 24 voices in steps of 4 via MENU), and CHORD (up to 4 voice offsets).
- Dedicated UNISON panel section with front-panel `POLY` and `ANALOG` buttons/LEDs, variable voice count (2 to 24 voices, default 4), live detune (0 to 50 cents), MONO/POLY unison toggle (up to 96 pooled voices with HOLD/sustain support), and constant-power stereo pan spread (0 to 100%).
- Front-panel **`ANALOG`** unison key (and **Extended Settings → Tuning & Voice → Unison Model**): left-click cycles **Analog (60% detune)** (the default for new instances) → **Analog (full detune)** → **Classic**, and right-click/Alt-click opens quick presets for **Unison Model**, **Unison Body** (steadying the fundamental and sub without narrowing the stack), and **Unison Vintage** (per-card oscillator, filter, envelope, and amplifier tolerances). Existing DAW sessions without an explicit `unisonModel` recall **Classic** cleanly.
- Portamento (off, auto/legato, on), bender VCO and VCF depths, mod-wheel LFO depth, and a 32-key onscreen keyboard (F2-C5) with a spring-return PITCH wheel and a latching MOD wheel, TRANSPOSE L/M/H, KEY TRANSPOSE, and master TUNE.
- Arpeggiator (up, up/down, down, 1 or 2 octaves, scale) and 100-step sequencer (LOAD from keys, REST, LEGATO, PLAY), both synced to DAW host tempo or internal TEMPO.
- Grey, red, and blue panel color options in MENU (matching the three SH-01A editions).
- Right-click or Alt-click any control for Lock Param, CC Assignment (saved per DAW project without touching host automation), and Value submenus.

## Screenshots

Illuminated panel with arpeggio, hold, poly mode, and touched VCF FREQ on the dot-matrix LCD:

![OpenAM-01 illuminated front panel](docs/screenshots/lit.png)

See [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md) for deterministic snapshot generation instructions.

## Formats and installation

Install automatically with [OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest), or download an archive from [Releases](https://github.com/alanmarcero/OpenAM-01/releases/latest) and copy the plugin bundle to your system folder:

| Platform | Formats | Standard plugin location |
|---|---|---|
| Windows | VST3, CLAP | `C:\Program Files\Common Files\VST3\` and `C:\Program Files\Common Files\CLAP\` |

macOS and Linux archives are not published yet.

User `.PRM` patches save to and load from `Documents/OpenAM-01/Patches`.

## Patches and `.PRM` files

- The factory bank embeds Alan Marcero's 64 patches from `patches/` (`SH01A_PATCH1_01.PRM` through `SH01A_PATCH8_08.PRM`), numbered 1-1 through 8-8. `tools/make_factory.py` generates `dsp/FactoryPatches.inc` from those files.
- WRITE saves the current sound as a native SH-01A `.PRM` file in `Documents/OpenAM-01/Patches`.
- IMPORT accepts `.PRM` files or a `.zip` of an SH-01A BACKUP folder (mounted as its own bank).
- PREV and NEXT step across all banks (wrapping and repeating while held), as do VALUE and mouse-wheel scrolling over the LCD. BANK - / BANK + and keys 1-8 select directly, and clicking the LCD opens the full patch list.
- MIDI program change 0-63 selects factory patches 1-1 through 8-8, with user patches starting at 64 and bank select (CC 0 and CC 32) reaching past 127. Program changes apply immediately so simultaneous notes play the new patch.

## Building from source

Requires CMake 3.22+ and a C11/C++17 compiler. Formats default to VST3, CLAP and Standalone, plus AU on macOS and LV2 on Linux (`-DOPENAM_BUILD_CLAP=OFF` skips CLAP). JUCE 8.0.9 is fetched from GitHub unless `-DOPENAM01_JUCE_DIR=/path/to/JUCE` is set.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Standalone DSP unit tests (no JUCE required):

```bash
cmake -S tests -B build-tests -DCMAKE_BUILD_TYPE=Release
cmake --build build-tests
./build-tests/engine_tests
```

Headless UI snapshot and host verification tool (`-DOPENAM01_SNAPSHOT=ON`):

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DOPENAM01_SNAPSHOT=ON
cmake --build build --config Release --target OpenAm01Shot
./build/OpenAm01Shot_artefacts/Release/OpenAm01Shot docs/screenshots/preview.png 1 0
```

## Documentation

- [docs/SCREENSHOTS.md](docs/SCREENSHOTS.md): panel captures and `OpenAm01Shot` usage
- [CHANGES.md](CHANGES.md): version history

## License

Distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Bundled UI fonts under `fonts/` are licensed under the SIL Open Font License 1.1 (`fonts/OFL-*.txt`).
