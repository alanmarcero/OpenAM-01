# OpenAM-01 – changes

The newest first. To release a new version: raise the number in VERSION, put its notes here under
"## <the new number>", and push a tag `v<the new number>` to run the GitHub release workflow.

## 0.7.12
- Add top-level MIDI Learn / MIDI Unlearn items to every parameter right-click menu, an in-editor MIDI Learn status and confirmation banner (Esc or click to cancel), and friendly parameter names in the hover info bar while learning.
- Allow CC 0 and CC 32 to be learned or mapped (bypassing Bank Select when consumed) while ignoring Channel Mode Messages (CC 120-127) during MIDI Learn.

## 0.7.11
- Hardware-calibrated SH-01A fast LFO and dynamic IR3109 ladder physics: per-sample sub-sample LFO integration across all six waveforms (ORIGINAL up to 35.86 Hz and ADVANCED audio-rate up to 143.33 Hz with 2-pole CV-bus smoothing, unattenuated ADVANCED RANDOM steps, and ~950 Hz audio-rate NOISE LFO), per-sample exponential V/Oct VCO FM and triangle-bus LFO PWM, 0.75 ms BA662 VCA gate attack, near-Hopf self-oscillation startup bloom, oversampled IR3109 cutoff substep interpolation, and 2-octave (+2400 cents) BENDER VCO calibration.

## 0.7.10
- Package Standalone alongside VST3/AU across Windows, macOS Universal, and Linux release archives.

## 0.7.9
- Show the plugin version in the bottom-right corner of the hover info bar, clear of hover readouts and the window resize grip.

## 0.7.8
- Prevent Python plugin hosts (`python`, `python3*`, `pythonw`) from overwriting `last-state-plugin.bin` while keeping the 24-voice polyphony default.
- Brand the embedded patch bank as `ALAN M` in the LCD patch menu and `Alan M SH-01A` in the Patch Browser, hide the `USER PATCHES` menu section when empty, and tighten the WRITE dialog prompt.

## 0.7.7
- Direct value entry pre-fills the formatted display string and parses unitless dB, percentage, note and bipolar values accurately (`0` on Volume sets `0.0 dB`).
- Popup menus anchor to their target controls, right-click and Alt-click no longer trigger toolbar or browser buttons, and resetting to default clears active MIDI CC overrides.
- Removed duplicate `(64)` patch count suffixes in the Patch Browser, wired live tooltip toggling and on-screen keyboard toggle, and added tempo meta events to Drag MIDI exports.

## 0.7.6
- Extended Settings Realtime Quality and Offline Render Quality offer Auto (Panel Quality) alongside 1x, 2x and 4x overrides, defaulting to Auto and migrating saved version 1 sessions so the panel QUALITY switch stays live while 2x Standard forces 2x oversampling.

## 0.7.5
- Right-click and Alt-click on a toolbar button or the master volume do nothing. Before, they ran the button, moved the volume to the pointer or reset it to 0 dB.

## 0.7.4
- MENU lists MIDI CC MAPPING..., which opens Lock Param, CC Assignment and Value for any parameter. NOISE MODE, LFO MODE, POLY VOICES, HOST SYNC and QUALITY have no panel control, so they had no such menu.

## 0.7.3
- MONO with ENV TRIG set to LFO plays the lowest held key, as GATE does (owner's manual p. 29).
- PORTAMENTO AUTO no longer glides between arpeggio steps (owner's manual p. 32).
- BENDER VCO at full slider bends one octave, not two (owner's manual p. 31).
- A custom tuning no longer adds the Extended Settings master tune twice.
- The SoftClip safety limiter passes audio below 0.70 x the ceiling unchanged.
- The patch browser export button reads "Exp .PRM", the format it writes.
- A dropped .kbm file now maps the loaded .scl tuning, as the Settings "Load Keyboard Map" button does.
- The LIM button colour follows the limiter mode after a click or a state load.
- Scala files with an empty description line load.
- Extended Settings hides the controls that OpenAM-01 does not use.
- Standalone crash recovery reads the settings file the app writes.
- pluginval, auval and the VST3 test host no longer write the last-session file.
- The Settings Guide lists the file types that drag and drop imports, and the README lists CLAP among the default formats.
- The envelope reaches SUSTAIN and portamento reaches its note at the longest DECAY and PORTA TIME settings. At 192 kHz the longest decay stopped 0.35 dB high with the cutoff 1.9 semitones high, and the longest glide stopped 7 cents short.
- The plugin reports a tail that covers the longest release through the Post-FX echoes (up to 136 s; it reported 10 s), so offline bounces keep the whole tail.
- Keys released while the host bypasses the plugin go dark on the on-screen keyboard.
- The toolbar fits at the minimum editor width and the 50% zoom step. At 800 px the volume slider shrank to 0 or 1 px and the LIM button was cut.
- The LCD glow lines up with its dots at 100% and 125% zoom. It drew a ghost copy of the LCD text.
- The Copy A/B button is wide enough for its "A>B" label in the Windows font.

## 0.7.2
- Default Unison Model to `Analog (60% detune)` for new instances, add front-panel `ANALOG` button/LED and quick Unison Body / Vintage presets, and remove manufacturer brand names across UI and docs.
- Taper BA662 VCA release rail smoothly through sub-threshold to silence without abrupt cutoff.

## 0.7.0
- Commercial suite upgrade: lock-free RT queues, MIDI fixes, shared suite toolbar/browser/settings, and CLAP format.
- Fix LastSessionState restore scope, preserve locked master section and locked params on state restore/paste, fix WAV overwrite and Linux standalone config path, use keyboardState.reset() on panic, and add CLAP to macOS .pkg.

## 0.6.0
- Add SH-101-inspired lower keyboard deck (2000 x 1020) with 32-key onscreen keyboard (F2-C5) and `BENDER / MOD` section featuring orange-striped spring-return PITCH wheel and green-striped latching MOD wheel synced with the upper touch ribbons, incoming MIDI, and grey/red/blue panel color modes.

## 0.5.1
- Unify parameter locking across every parameter under a single Right/Alt-click `Lock Param` menu item.
- Add CC Assignment and Value submenus to control right-click menus.

## 0.5.0
- Unison stereo pan spread (SPREAD knob in UNISON, 0–100%, default 0%): spreads unison voices symmetrically left and
  right with alternating detune pairs and constant-power panning, updating live while notes are held.
- High-pass filter (HPF slider in VCF, 0–255, default 0): 12 dB/oct Butterworth high-pass (20 Hz to 4 kHz), bypassed at
  0 and reset to 0 on preset load while saved with DAW projects.

## 0.4.0
- Variable unison voice count from 2 to 24 voices (VOICES knob in the new UNISON panel section; defaults to 4).
- Adjustable unison detune from 0 to 50 cents (DETUNE knob; defaults to 11 cents, updates live while notes are held).
- Poly unison mode (POLY key in UNISON): play chords with full unison voice stacks per note (up to 96 pooled voices,
  respecting POLY VOICES and HOLD/sustain), while keeping mono unison as the default.
- The LCD shows the active unison voice count and MONO/POLY mode at rest when ASSIGN is UNISON.

## 0.3.0
- The panel's lower half is easier to read: ASSIGN and CHORD VOICE have their own section at the top right, the
  patch keys 1-8 sit over the keys that select patches on the SH-01A (1 over LOAD to 7 over KEY TRANSPOSE), BANK
  shows 01 to 08, and PREV and NEXT sit by the LCD. VOLUME sits next to TEMPO.
- PANEL COLOUR in MENU: grey, red or blue, as the SH-01A was sold.
- The LCD has glass and amber dots. The ears are the face's own metal. The pulse and envelope symbols match the
  SH-01A's.

## 0.2.0
A new panel, drawn after the SH-01A itself: its olive face across the rack, the ruled section titles, striped
slider caps on shared scales, smooth black knobs, silver keys with red LEDs, the square-dot logo, the ribbons with
their light pipes, and an LED over LFO RATE that follows the LFO. The LCD is an orange dot matrix on black.

## 0.1.0
First version, from FAKE5 (swtdr34mz): the SH-01A's voice, LFO, assign modes, arpeggio and sequencer on a rack front
with a backlit LCD; the SH-01A's .PRM patch files (64 in the factory bank, WRITE, IMPORT); 24 voices (4 to 24 in
fours); MIDI CC mapping as in the Open plugins; PREV and NEXT keys that step through every patch; MIDI program change (with bank select) picks a patch.
