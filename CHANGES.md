# OpenAM-01 – changes

The newest first. To release a new version: raise the number in VERSION, put its notes here under
"## <the new number>", and push a tag `v<the new number>` to run the GitHub release workflow.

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
