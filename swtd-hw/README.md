# SWTD HARDWARE LINK (swtd-hw)

A librarian and live link for the real synth a plugin is modelled on. First in FAKE5 (Sequential Take 5); meant for
every swtdr34mz synth plugin whose original speaks SysEx (the Sequential and Roland clones next).

- The plugin opens the synth's MIDI ports itself: a VST3 host passes no SysEx to a plugin. A port another program
  holds (on Windows only one program can use a port) is reported with what to do.
- GET: the sound being played, a program, a bank, all. Requests go one at a time (a 4 KB dump takes 1.5 s over DIN
  MIDI), each with a time-out and one retry; a dump the synth sends by itself is kept too.
- The library: a folder of `.syx` files, one sound each, kept exactly as the synth sent it.
- Back to the synth: its edit buffer (it plays it), or written into a program place (after asking).
- FOLLOW: the plugin's sound as NRPN, only the bytes that changed (a new preset: one whole dump).
- Program numbers: synths count them from 0 or from 1 (documentation is not always sure). The link asks for program
  number 0 and for one past the last: the one answered tells. The panel can set it by hand.

## Files

    SwtdHw.h, SwtdHw.cpp      the module (JUCE: juce_audio_devices, juce_gui_basics)
    synths/<id>.json          what a synth is ("swtd-synth/1"), as binary data in the plugin; shared with 0MN1

## In a plugin

    swtd::hw::Session hw{"FAKE5"};                                   // in the processor
    hw.setProfile (swtd::hw::Profile::fromJson (json, err));
    hw.hooks.load    = [&] (const Dump& d) { ... d.raw -> the plugin's sound ... };
    hw.hooks.current = [&] (const Dump* base, Bytes& raw) { ... the plugin's sound -> raw, over base->raw ... };
    hw.hooks.extras  = [&] (auto& v) { v = {{nrpn, value}, ...}; };  // FOLLOW: what no dump byte holds
    hwButton = hw.makeButton ("HW LINK");                              // in the editor

Only the hooks know the plugin; the rest comes from the description.

## The description: swtd-synth/1

    sysex.inquiry / inquiryReply / inquiryVersionAt    device inquiry and the reply's start ("??": any byte)
    sysex.requestEdit / requestProgram                 templates: hex bytes, {bank}, {prog}
    sysex.editDump / programDump                       templates with {data}
    sysex.packing                                      "msbit7" (Sequential: 7 bytes in 8, top bits first)
    sysex.dataBytes, banks, programs, programBase      sizes; programs counted from 0 or 1 (a guess, see above)
    sysex.nameAt, nameLength                           the name in the unpacked data
    sysex.verify                                       what the documentation leaves open
    nrpn.params[]                                      n, name, min, max; dump (+ dumpHigh, dumpDiv): the byte(s)
                                                       in the unpacked data; count: a run (Mod 1-16); verify
    cc[]                                               [number, name]

Tests: `tests/hw_tests.cpp` (a pretend Take 5 answering as its MIDI implementation says).
