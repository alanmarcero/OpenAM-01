# F1VE (until 1.6 FAKE5) – changes

The newest first. To release a new version: raise the number in VERSION and put its notes here under
"## <the new number>". After the merge into main the release is made by itself (auto-release.yml), the
downloads are built into it, and the website and the Discord post follow.

## 1.7.0
<!-- no-announce -->
- New name: FAKE5 is now F1VE. Old projects load as before; your programs and hardware library move from Documents/FAKE5 to Documents/F1VE by themselves. Delete the old FAKE5 plugin file after installing.
- New look: a night-blue panel, copper plates, a teal cutoff ring and a new logo; the synthesis plates now sit on top, the controls under them.
- The hardware link keeps its sounds in Documents/F1VE/Hardware Library (your old library comes along by itself).

## 1.6.3
<!-- no-announce -->
- Some presets have new names (same sounds): Profi Brass, Sommer Keys, Fett-ish Lead. The hardware link button is now called HW LINK.

## 1.6.2
- Larger print on the panel: all the legends are easier to read, also on a 1080p screen.

## 1.6.1
<!-- no-announce -->
Fix: the phone remote connects at once - a phone browser's spare connections no longer hold it up, so no more scanning the QR code twice. The PHONE panel now says that Windows and the phone each ask once about network access.

## 1.6.0
New: HARDWARE LINK for your real Take 5. Click TAKE 5 (bottom, left of ?), choose its MIDI ports and CONNECT. GET the sound being played, a program, a bank or all of them: they go into a library (Documents/FAKE5/Take 5 Library, one .syx per sound, kept exactly as the Take 5 sent it). LOAD a sound into FAKE5, PLAY it on the Take 5, or WRITE it into one of its programs. RENAME, DELETE, IMPORT .SYX.
New: FOLLOW - turn a knob in FAKE5 and the Take 5 turns with it (NRPN). Switching it on sends the sound first; choosing another preset sends the whole new sound.
FAKE5's sound sent to the Take 5 keeps everything of a Take 5 sound that FAKE5 does not know, as it was on the Take 5.
FIND reads the Take 5's MIDI channel from its answer, so FOLLOW talks on the right channel by itself.
If the MIDI port is in use (on Windows only one program can use a port), FAKE5 says so and what to do.

## 1.5.0
New: TOOLTIPS. Hold the mouse over any knob, fader or button: its name and one line on what it does (the same words as in the new manual). New: the ? button: it opens the manual, and switches the tooltips off and on again (for all swtdr34mz plugins at once).

## 1.4.0
New: PHONE REMOTE. Click PHONE in SETTINGS (under PROGRAM), switch it on and scan the QR code with your phone (same Wi-Fi). The phone gets the filter, both envelopes, the effect and the reverb, Arp / Seq / Unison / Glide, HOLD, PANIC and the programs - nothing to install. Windows may ask once about network access: allow it for private networks.
New: your own phone page: tap EDIT on the phone to choose what is on it - hide controls, add any other control of the plugin, move and rename them, pick knob, fader or list and make your own tabs. Saved on this computer; DEFAULT brings the original page back.

## 1.3.0
- New: SAVE SYX. Your sound as a Take 5 SysEx file: open the program list and choose "Save this sound as Take 5 SysEx (.syx)" (or Save as Take 5 SysEx on the GLOBAL page). Send the file to your Take 5 with SysEx Librarian, MIDI-OX or your DAW: the Take 5 plays the sound, and WRITE on the Take 5 stores it. Nothing on the Take 5 is overwritten just by sending it. (Request from GerenM, thanks!)
- FAKE5's own extras (chord memory, envelope delay, more than five notes on a sequencer step) have no place on the Take 5 and are left out.

## 1.2.1
<!-- no-announce -->
New: a Mac installer (.pkg). Double-click it and the VST3, the AU and the standalone app go into the right folders - no copying and no Terminal (xattr) step any more. The first time, macOS asks once: System Settings -> Privacy & Security -> Open Anyway. Under Customize you can leave parts out.
Based on the installer Adrian Dantas (github.com/adriandantas) built for HYDRATE - thank you!

## 1.2.0
New: section zoom. Click a section's name (MIXER or ARPEGGIATOR; a small magnifier shows under the mouse) and that section fills the window, sharp and fully playable - handy on small screens and laptops. The X, ESC, a click beside it or on its name again brings back the whole panel. (The MPC version stays as it is.)

## 1.1.0
Sharing sounds made easy: the WRITE window has two new buttons.
- **Folder** opens the folder with your own programs in Explorer, Finder or the file manager.
- **Import...** takes in programs from someone else: pick one or more `.fake5` files, or a `.zip` of them. They show up in the list right away; a program you already have is not replaced.

## 1.0.11
The VOLUME knob turns again (it stayed where it was when dragged or scrolled).

## 1.0.10
After saving a sound of your own, the plugin now stays on it (before, Cubase, FL Studio and other VST3 hosts switched to another patch, so the new one had to be loaded again).

## 1.0.9
New: FAKE5 for Linux - VST3, LV2 and a standalone app (64-bit, built on Ubuntu 22.04). Checked with pluginval like the Windows version.

## 1.0.8
The window opens as large as you left it - also after closing and reopening the DAW (before, it came back at the smallest size). A new instance starts at the size you used last.
Saving your own sounds fixed: the save window now opens inside the plugin (before, it could open hidden behind the DAW's plugin window, so nothing got saved). If Windows keeps apps out of the Documents folder, your sounds are saved in AppData instead. A failed save now says so.

## 1.0.7
(see the release page on GitHub)
