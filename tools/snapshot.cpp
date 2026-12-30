/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), OpenAM-01 changes Alan Marcero */
/* The plugin driven as a host drives it, then a picture of the editor (a PNG) without a window:
 *   - notes through processBlock, the state out and back in;
 *   - a MIDI CC mapping (as the Open plugins'): CC 74 on VCF FREQ moves the sound and not the host's parameter, and
 *     the mapping comes back with the state;
 *   - a MIDI program change plays the new patch at once, and the host's program follows;
 *   - PREV and NEXT go round every patch and across the banks;
 *   - every fader dragged up with the left button moves its parameter.
 *   OpenAm01Shot out.png [scale] [program] [lit] [grey|red|blue]
 * scale: the editor is W x H times scale (0.75: the default window). The picture is 1:1.
 * lit: keys and LEDs lit, a touched control on the LCD, C2 held. The colour: grey when omitted; the saved choice
 * stays. */
#include "PanelColour.h"
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "WindowSize.h"

static int fails = 0;
static void check(bool ok, const char *what)
{
    std::printf("  [%s] %s\n", ok ? " ok " : "FAIL", what);
    fails += ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    /* the editor saves its size for the next window; the user's saved size comes back at the end */
    const juce::File sizeFile = winsize::file("OpenAM-01");
    const bool sizeSaved = sizeFile.existsAsFile();
    const juce::String savedSize = sizeFile.loadFileAsString();
    juce::String out = argc > 1 ? argv[1] : "shot.png";
    float scale = argc > 2 ? (float)std::atof(argv[2]) : 1.0f;
    int prog = argc > 3 ? std::atoi(argv[3]) : 0;
    const juce::StringArray words(argv + std::min(argc, 4), std::max(0, argc - 4));
    const bool lit = words.contains("lit", true);
    const bool shotOnly = words.contains("shot", true);
    const bool showBrowser = words.contains("browser", true);
    const bool showSettings = words.contains("settings", true);
    juce::String colourWord = "GREY";
    for (const auto &w : words)
        if (panelcolour::NAMES.contains(w, true))
            colourWord = w.toUpperCase();
    Am01Processor proc;
    proc.setCurrentProgram(prog);
    proc.uiScale = 1.0f;
    proc.setPlayConfigDetails(0, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    auto block = [&](juce::MidiBuffer m) {
        buf.clear();
        proc.processBlock(buf, m);
        return buf.getMagnitude(0, 512);
    };
    if (!shotOnly) {
    {
        float peak = 0.0f;
        for (int b = 0; b < 200; b++) {
            juce::MidiBuffer m;
            if (b == 2)
                for (int n : {48, 55, 60, 64})
                    m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)100), 10);
            if (b == 190)
                for (int n : {48, 55, 60, 64})
                    m.addEvent(juce::MidiMessage::noteOff(1, n), 0);
            peak = juce::jmax(peak, block(m));
        }
        check(peak > 0.01f && peak < 1.6f, "the patch sounds through processBlock");
        juce::MemoryBlock st;
        proc.getStateInformation(st);
        proc.setStateInformation(st.getData(), (int)st.getSize());
        check(proc.programName() == proc.getProgramName(prog), "the state brings the patch back");
    }
    {
        int host = proc.value(am::P_VCF_FREQ);
        proc.midiCc.assignCc("vcf_freq", 74);
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 0);
        block(m);
        auto *q = proc.param(am::P_VCF_FREQ);
        int hostNow = (int)std::lround(q->convertFrom0to1(q->getValue()));
        check(proc.value(am::P_VCF_FREQ) == 0 && hostNow == host, "CC 74 moves VCF FREQ, the host's value stays");
        juce::MemoryBlock st;
        proc.getStateInformation(st);
        proc.midiCc.assignCc("vcf_freq", -1);
        proc.setStateInformation(st.getData(), (int)st.getSize());
        check(proc.midiCc.assignment("vcf_freq") == 74, "the CC mapping comes back with the state");
    }
    {
        /* a program change: the new patch plays at once (the notes in the same block), the host follows */
        proc.setCurrentProgram(0);               /* 1-1: MONO */
        block({});
        int drain = 0;
        while (drain++ < 31)
            block({});
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::programChange(1, 40), 0);   /* 6-1: POLY */
        for (int n : {48, 52, 55, 59})
            m.addEvent(juce::MidiMessage::noteOn(1, n, (juce::uint8)100), 1);
        block(m);
        check(proc.voicesNow.load() == 4, "a program change plays at once (6-1, POLY: four voices)");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        check(proc.getCurrentProgram() == 40 && proc.programName() == "6-1", "the host's program follows the program change");
        juce::MidiBuffer off;
        for (int n : {48, 52, 55, 59})
            off.addEvent(juce::MidiMessage::noteOff(1, n), 0);
        off.addEvent(juce::MidiMessage::controllerEvent(1, 0, 0), 1);
        off.addEvent(juce::MidiMessage::controllerEvent(1, 32, 0), 2);
        off.addEvent(juce::MidiMessage::programChange(1, 63), 3);
        block(off);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(200);
        check(proc.programName() == "8-8", "bank select 0 and program change 63: 8-8");
    }
    {
        // Phase 0 regression: remapped CC 1 must NOT double-trigger built-in mod wheel; CC 121 clears performance
        proc.setCurrentProgram(0);
        const int hostVcf = proc.value(am::P_VCF_FREQ);
        proc.modWheelNow.store(0.0f);
        proc.midiCc.assignCc("vcf_freq", 1);
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::controllerEvent(1, 1, 0), 0);
        block(m);
        check(proc.modWheelNow.load() < 0.01f && proc.value(am::P_VCF_FREQ) == 0,
              "remapped CC 1 moves mapped param and does not double-trigger built-in mod wheel");
        m.clear();
        m.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);
        block(m);
        check(proc.pitchBendNow.load() > 0.5f, "pitch wheel moves bend");
        m.clear();
        m.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
        block(m);
        check(std::abs(proc.pitchBendNow.load()) < 0.01f && proc.value(am::P_VCF_FREQ) == hostVcf,
              "CC 121 resets pitch bend and clears MIDI CC performance overrides");
        proc.midiCc.assignCc("vcf_freq", -1);

        // CC 120 immediate silence vs CC 123 release + post-panic Note-On must NOT be killed by stale keyboardState NoteOff
        m.clear();
        m.addEvent(juce::MidiMessage::noteOn(1, 48, (juce::uint8)120), 0);
        block(m);
        m.clear();
        m.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
        const float afterPanic = block(m);
        check(afterPanic < 1e-4f, "CC 120 silences audio immediately via engine.panic()");
        m.clear();
        m.addEvent(juce::MidiMessage::noteOn(1, 48, (juce::uint8)120), 0);
        const float postPanicPeak = block(m);
        check(postPanicPeak > 0.01f, "Note-On immediately after CC 120 sounds cleanly (keyboardState.reset() fix)");
        m.clear();
        m.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
        block(m);

        // Ignore Program Change toggle & ExtendedSettings / A/B / Undo round-trip
        auto ext = proc.extendedSettings();
        ext.rt.ignoreProgramChange = true;
        ext.rt.vintageDrift = 0.0f;
        ext.rt.voiceSpread = 0.5f;
        proc.applyExtendedSettings(ext);
        proc.setCurrentProgram(0);
        m.clear();
        m.addEvent(juce::MidiMessage::programChange(1, 5), 0);
        block(m);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        check(proc.getCurrentProgram() == 0, "Ignore Program Change blocks incoming MIDI PC");

        proc.setValue(am::P_VCF_FREQ, 200);
        proc.copyAbSlot();
        proc.setValue(am::P_VCF_FREQ, 40);
        check(proc.undo() && proc.value(am::P_VCF_FREQ) == 200, "Undo restores previous VCF FREQ");
        check(proc.redo() && proc.value(am::P_VCF_FREQ) == 40, "Redo reapplies VCF FREQ");

        juce::MemoryBlock fullState;
        proc.getStateInformation(fullState);
        Am01Processor restored;
        restored.setStateInformation(fullState.getData(), (int)fullState.getSize());
        check(restored.extendedSettings().rt.ignoreProgramChange
                  && std::abs(restored.extendedSettings().rt.voiceSpread - 0.5f) < 0.01f,
              "ExtendedSettings round-trip through DAW state");
        restored.selectAbSlot(1);
        check(restored.value(am::P_VCF_FREQ) == 200, "A/B slot B survives DAW state round-trip");

        // Regression: lockMasterSection preserves master volume & limiter across setStateInformation()
        auto lockExt = restored.extendedSettings();
        lockExt.rt.lockMasterSection = true;
        lockExt.rt.masterVolumeDb = -4.5f;
        lockExt.rt.limiterMode = 2;
        restored.applyExtendedSettings(lockExt);
        if (auto *vp = restored.apvts.getParameter("volume"))
            vp->setValueNotifyingHost(0.42f);
        restored.setStateInformation(fullState.getData(), (int)fullState.getSize());
        const float lockedVol = restored.apvts.getParameter("volume") != nullptr
                                    ? restored.apvts.getParameter("volume")->getValue()
                                    : 0.0f;
        check(restored.extendedSettings().rt.lockMasterSection
                  && std::abs(restored.extendedSettings().rt.masterVolumeDb - (-4.5f)) < 0.01f
                  && restored.extendedSettings().rt.limiterMode == 2
                  && std::abs(lockedVol - 0.42f) < 0.01f,
              "lockMasterSection preserves master volume & limiter across setStateInformation()");

        // Regression: pastePatchClipboard preserves locked volume & locked parameters
        if (auto *vp = restored.apvts.getParameter("volume"))
            vp->setValueNotifyingHost(0.90f);
        restored.copyPatchClipboard();
        if (auto *vp = restored.apvts.getParameter("volume"))
            vp->setValueNotifyingHost(0.35f);
        restored.setValue(am::P_VCF_FREQ, 150);
        restored.midiCc.setLocked("vcf_freq", true);
        restored.pastePatchClipboard();
        const float pasteVol = restored.apvts.getParameter("volume") != nullptr
                                   ? restored.apvts.getParameter("volume")->getValue()
                                   : 0.0f;
        check(std::abs(pasteVol - 0.35f) < 0.01f && restored.value(am::P_VCF_FREQ) == 150,
              "pastePatchClipboard preserves locked master volume and locked parameters");
        restored.midiCc.setLocked("vcf_freq", false);

        // Regression: renderPreviewWav overwrites cleanly without growing or corrupting existing file
        const juce::File wav1 = proc.renderPreviewWav();
        const juce::int64 sz1 = wav1.getSize();
        const juce::File wav2 = proc.renderPreviewWav();
        check(wav1.existsAsFile() && wav2 == wav1 && sz1 > 44 && wav2.getSize() == sz1,
              "renderPreviewWav overwrites cleanly with identical file size");
        wav2.deleteFile();

        // Restore defaults for snapshot capture
        ext.rt.ignoreProgramChange = false;
        ext.rt.vintageDrift = 0.5f;
        ext.rt.voiceSpread = 0.0f;
        proc.applyExtendedSettings(ext);
    }
    {
        // Master tune A4 = 442 Hz: time the upward zero crossings of the init saw on A4.
        Am01Processor tp;
        tp.setPlayConfigDetails(0, 2, 48000.0, 512);
        tp.prepareToPlay(48000.0, 512);
        tp.initPatch();
        auto tuned = tp.extendedSettings();
        tuned.rt.masterTuneA4Hz = 442.0;
        tuned.rt.vintageDrift = 0.0f;
        tp.applyExtendedSettings(tuned);
        juce::AudioBuffer<float> tb(2, 512);
        int crossings = 0, firstCross = -1, lastCross = -1;
        float prev = 0.0f;
        for (int b = 0; b < 120; b++) {
            juce::MidiBuffer m;
            if (b == 0)
                m.addEvent(juce::MidiMessage::noteOn(1, 69, (juce::uint8)100), 0);
            tb.clear();
            tp.processBlock(tb, m);
            if (b < 20)
                continue; // skip the attack
            const float *x = tb.getReadPointer(0);
            for (int i = 0; i < 512; i++) {
                if (prev < 0.0f && x[i] >= 0.0f) {
                    lastCross = b * 512 + i;
                    firstCross = firstCross < 0 ? lastCross : firstCross;
                    crossings++;
                }
                prev = x[i];
            }
        }
        const double a4Hz = (crossings - 1) * 48000.0 / juce::jmax(1, lastCross - firstCross);
        check(std::abs(a4Hz - 442.0) < 0.1,
              ("master tune A4 = 442 Hz plays A4 at 442 Hz (" + juce::String(a4Hz, 2) + " Hz)").toRawUTF8());
    }
    {
        // The tail lasts until the release at R = 255 falls 60 dB, plus the echoes of a 1.2 s delay at 0.88 feedback.
        Am01Processor rp;
        rp.setPlayConfigDetails(0, 2, 48000.0, 512);
        rp.prepareToPlay(48000.0, 512);
        rp.initPatch();
        rp.setValue(am::P_ENV_R, 255);
        juce::AudioBuffer<float> rb(2, 512);
        float notePeak = 0.0f;
        int lastLoud = 0;
        for (int b = 0; b < 3000; b++) {
            juce::MidiBuffer m;
            if (b == 0)
                m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), 0);
            if (b == 10)
                m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            rb.clear();
            rp.processBlock(rb, m);
            const float peak = rb.getMagnitude(0, 0, 512);
            if (b < 10)
                notePeak = juce::jmax(notePeak, peak);
            else if (peak > 0.001f * notePeak)
                lastLoud = b;
        }
        const double releaseT60 = (lastLoud - 9) * 512 / 48000.0;
        check(rp.getTailLengthSeconds() >= releaseT60,
              ("the tail (" + juce::String(rp.getTailLengthSeconds(), 1) + " s) lasts until R = 255 falls 60 dB ("
               + juce::String(releaseT60, 1) + " s)").toRawUTF8());

        suite::PostFxRack fx;
        fx.prepare(48000.0);
        suite::PostFxRack::Params fp;
        fp.enabled = fp.delayOn = true;
        fp.delaySync = false;
        fp.delayMs = 1200.0f;
        fp.delayFeedback = 0.88f;
        fp.delayDamp = 0.0f;
        fp.delayMix = 1.0f;
        std::vector<float> l(4800), r(4800);
        int lastEcho = 0;
        for (int b = 0; b < 1000; b++) {
            std::fill(l.begin(), l.end(), 0.0f);
            std::fill(r.begin(), r.end(), 0.0f);
            l[0] = r[0] = b == 0 ? 1.0f : 0.0f;
            fx.process(l.data(), r.data(), (int)l.size(), fp, 120.0);
            for (size_t i = 0; i < l.size(); i++)
                if (std::abs(l[i]) > 0.001f || std::abs(r[i]) > 0.001f)
                    lastEcho = b;
        }
        const double delayT60 = (lastEcho + 1) * 0.1;
        auto ext = rp.extendedSettings();
        ext.rt.postFx = fp;
        rp.applyExtendedSettings(ext);
        juce::MidiBuffer none;
        rp.processBlock(rb, none);
        check(rp.getTailLengthSeconds() >= releaseT60 + delayT60,
              ("with the delay on, the tail (" + juce::String(rp.getTailLengthSeconds(), 1)
               + " s) also lasts until the echoes fall 60 dB (" + juce::String(delayT60, 1) + " s more)").toRawUTF8());
    }
    {
        // At the longest release, delay and reverb, the note falls below -60 dBFS by the reported tail, or to within
        // 1 dB of the same render with no note: a floor that is there without a note is a drone, not a tail.
        struct SlowTempo : juce::AudioPlayHead
        {
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo info;
                info.setBpm(30.0);
                return info;
            }
        } slowTempo;
        constexpr int bs = 512, offBlock = 48000 / bs;
        double tail = 0.0;
        const auto render = [&](bool withNote) {
            Am01Processor p;
            p.setPlayConfigDetails(0, 2, 48000.0, bs);
            p.setPlayHead(&slowTempo);
            p.prepareToPlay(48000.0, bs);
            p.initPatch();
            p.setValue(am::P_ENV_S, 255);
            p.setValue(am::P_ENV_R, 255);
            auto ext = p.extendedSettings();
            auto &fx = ext.rt.postFx;
            // Two beats at 30 BPM clamp to the 1.9 s maximum delay.
            fx.enabled = fx.delayOn = fx.delaySync = fx.reverbOn = true;
            fx.delayDiv = 5;
            fx.delayFeedback = 0.88f;
            fx.delayDamp = fx.reverbDamp = 0.0f;
            fx.delayMix = fx.reverbMix = 1.0f;
            fx.reverbSize = 0.95f;
            p.applyExtendedSettings(ext);
            juce::AudioBuffer<float> b(2, bs);
            std::vector<float> peaks;
            // Render a quarter past the reported tail, which the first block sets.
            for (int k = 0; k < offBlock + (int)(tail * 1.25 * 48000.0 / bs); k++) {
                juce::MidiBuffer m;
                if (withNote && k == 0)
                    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8)127), 0);
                if (withNote && k == offBlock)
                    m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                b.clear();
                p.processBlock(b, m);
                tail = p.getTailLengthSeconds();
                peaks.push_back(b.getMagnitude(0, bs));
            }
            return peaks;
        };
        const auto note = render(true), quiet = render(false);
        const int endBlock = offBlock + (int)(tail * 48000.0 / bs);
        const float floorPeak = *std::max_element(quiet.begin() + endBlock, quiet.end());
        const float loud = std::max(0.001f, floorPeak * juce::Decibels::decibelsToGain(1.0f));
        int lastLoud = 0;
        for (int k = 0; k < (int)note.size(); k++)
            if (note[(size_t)k] > loud)
                lastLoud = k + 1;
        std::printf("    max release and Post-FX: the note stays over %.1f dBFS for %.1f s after note-off; no-note floor %.1f dBFS\n",
                    juce::Decibels::gainToDecibels(loud), (lastLoud - offBlock) * bs / 48000.0,
                    juce::Decibels::gainToDecibels(floorPeak, -200.0f));
        check(lastLoud <= endBlock, ("at the longest release, delay and reverb, the tail (" + juce::String(tail, 1)
                                     + " s) lasts until the note falls below -60 dBFS or to the no-note floor").toRawUTF8());
    }
    {
        // SoftClip: a -6 dBFS sine passes unchanged, a +6 dBFS sine stays at or under the ceiling.
        suite::SafetyLimiter lim;
        lim.prepare(48000.0);
        lim.setMode(suite::SafetyLimiter::Mode::SoftClip);
        std::vector<float> quiet(4800), loud(4800);
        for (size_t i = 0; i < quiet.size(); i++) {
            const float s = std::sin(juce::MathConstants<float>::twoPi * 1000.0f * (float)i / 48000.0f);
            quiet[i] = 0.5f * s;
            loud[i] = 2.0f * s;
        }
        const std::vector<float> quietIn = quiet;
        lim.process(quiet.data(), quiet.data(), (int)quiet.size());
        lim.process(loud.data(), loud.data(), (int)loud.size());
        float quietChange = 0.0f, loudPeak = 0.0f;
        for (size_t i = 0; i < quiet.size(); i++) {
            quietChange = juce::jmax(quietChange, std::abs(quiet[i] - quietIn[i]));
            loudPeak = juce::jmax(loudPeak, std::abs(loud[i]));
        }
        check(quietChange == 0.0f && loudPeak <= juce::Decibels::decibelsToGain(lim.ceilingDb()),
              ("SoftClip leaves -6 dBFS unchanged (max change " + juce::String(quietChange, 4) + ") and caps +6 dBFS ("
               + juce::String(loudPeak, 4) + ")").toRawUTF8());
    }
    {
        // Scala: an empty line is the description of a scale that has none.
        suite::TuningTable tt;
        const bool loaded = tt.loadSclText("! t.scl\n!\n\n 12\n!\n 100.0\n 200.0\n 300.0\n 400.0\n 500.0\n 600.0\n"
                                           " 700.0\n 800.0\n 900.0\n 1000.0\n 1100.0\n 2/1\n");
        check(loaded && std::abs(tt.noteToHz(72) / tt.noteToHz(60) - 2.0) < 1e-9,
              "a .scl file with an empty description line loads 12-TET");
    }
    {
        // A dropped .kbm maps the loaded .scl. This map tunes C4 to 440 Hz.
        Am01Processor kp;
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
        const auto scl = dir.getChildFile("openam-01-test.scl");
        const auto kbm = dir.getChildFile("openam-01-test.kbm");
        scl.replaceWithText("12-TET\n 12\n 100.0\n 200.0\n 300.0\n 400.0\n 500.0\n 600.0\n 700.0\n 800.0\n 900.0\n"
                            " 1000.0\n 1100.0\n 2/1\n");
        kbm.replaceWithText("0\n0\n127\n60\n60\n440.0\n12\n");
        const bool loaded = kp.importPatchFile(scl) && kp.importPatchFile(kbm);
        check(loaded && std::abs(kp.tuningTable().noteToHz(60) - 440.0) < 1e-6,
              ("a dropped .kbm maps the loaded .scl (C4 = " + juce::String(kp.tuningTable().noteToHz(60), 2) + " Hz)")
                  .toRawUTF8());
        scl.deleteFile();
        kbm.deleteFile();
    }
    check(suite::LastSessionState::isPluginHelperProcessName("auvaltool")
              && suite::LastSessionState::isPluginHelperProcessName("pluginval")
              && suite::LastSessionState::isPluginHelperProcessName("vst3plugintesthost")
              && suite::LastSessionState::isPluginHelperProcessName("python")
              && suite::LastSessionState::isPluginHelperProcessName("python3")
              && suite::LastSessionState::isPluginHelperProcessName("python3.13")
              && suite::LastSessionState::isPluginHelperProcessName("pythonw")
              && !suite::LastSessionState::isPluginHelperProcessName("pythonic")
              && !suite::LastSessionState::isPluginHelperProcessName("reaper"),
          "auval, pluginval, VST3 test host and Python hosts do not write the last session");
    {
        // After a crash the Standalone restores its autosave. JUCE then applies the older state from the app's settings
        // file, and the newer autosave must win. The options match src/suite/LowLatencyStandaloneApp.cpp.
        juce::PropertiesFile::Options app;
        app.applicationName = "OpenAM-01";
        app.filenameSuffix = ".settings";
        app.osxLibrarySubFolder = "Application Support";
        app.folderName = "";
        const juce::File settingsFile = app.getDefaultFile();
        const bool settingsDirExisted = settingsFile.getParentDirectory().isDirectory();
        juce::MemoryBlock savedSettings;
        const bool settingsSaved = settingsFile.loadFileAsData(savedSettings);
        const auto autosave = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("openam-01-crash-test.bin");
        juce::MemoryBlock cleanQuit, crashed;
        {
            Am01Processor p;
            p.setValue(am::P_VCF_FREQ, 100);
            p.getStateInformation(cleanQuit);
            p.setValue(am::P_VCF_FREQ, 200);
            p.getStateInformation(crashed);
        }
        autosave.replaceWithData(crashed.getData(), crashed.getSize());
        settingsFile.create();
        settingsFile.setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::hours(1));
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
        {
            Am01Processor p;
            p.lastSessionForTesting().enableForTesting(autosave);
            p.setStateInformation(cleanQuit.getData(), (int)cleanQuit.getSize());
            check(p.value(am::P_VCF_FREQ) == 200, "after a crash the Standalone keeps its newer autosave");
        }
        juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined);
        autosave.deleteFile();
        settingsFile.deleteFile();
        if (settingsSaved)
            settingsFile.replaceWithData(savedSettings.getData(), savedSettings.getSize());
        if (!settingsDirExisted)
            settingsFile.getParentDirectory().deleteRecursively();
    }
    {
        // Every note let go must end, at any host block size and event offset. Each event: its sample, the message.
        std::vector<std::pair<int, juce::MidiMessage>> ev = {
            {0, juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)},
            {100, juce::MidiMessage::noteOn(1, 60, (juce::uint8)100)},
            {2000, juce::MidiMessage::noteOff(1, 60)},
            {2100, juce::MidiMessage::noteOff(1, 60)},
            {7000, juce::MidiMessage::noteOff(1, 62)},
            {7000, juce::MidiMessage::noteOn(1, 62, (juce::uint8)100)},
            {9000, juce::MidiMessage::noteOff(1, 62, (juce::uint8)64)},
            {10000, juce::MidiMessage::noteOn(1, 64, (juce::uint8)100)},
            {10000, juce::MidiMessage::noteOff(1, 64)},
            {14000, juce::MidiMessage::controllerEvent(1, 64, 127)},
            {14100, juce::MidiMessage::noteOn(1, 67, (juce::uint8)100)},
            {15000, juce::MidiMessage::noteOff(1, 67)},
            {15100, juce::MidiMessage::noteOn(1, 67, (juce::uint8)100)},
            {16000, juce::MidiMessage::noteOff(1, 67)},
            {17000, juce::MidiMessage::controllerEvent(1, 64, 0)},
        };
        for (int n = 48; n < 58; n++) {
            ev.push_back({3000, juce::MidiMessage::noteOn(1, n, (juce::uint8)100)});
            ev.push_back({6000, juce::MidiMessage::noteOn(1, n, (juce::uint8)0)});
        }
        std::stable_sort(ev.begin(), ev.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        proc.prepareToPlay(48000.0, 4096);
        for (int p : {0, 40})
            for (int bs : {1, 7, 64, 512, 4096}) {
                proc.setCurrentProgram(p);
                juce::AudioBuffer<float> b(2, bs);
                const int total = 48000 * 4;
                size_t i = 0;
                float loud = 0.0f, peak = 0.0f;
                for (int t = 0; t < total; t += bs) {
                    juce::MidiBuffer m;
                    for (; i < ev.size() && ev[i].first < t + bs; i++)
                        m.addEvent(ev[i].second, ev[i].first - t);
                    b.clear();
                    proc.processBlock(b, m);
                    float &to = t < total - 4800 ? loud : peak;
                    to = juce::jmax(to, b.getMagnitude(0, bs));
                }
                char what[96];
                std::snprintf(what, sizeof what, "program %d, %d-sample blocks: the notes play (%.2g) and end (%.2g)", p,
                              bs, loud, peak);
                check(loud > 0.01f && peak < 1e-4f && proc.voicesNow.load() == 0, what);
            }
        proc.prepareToPlay(48000.0, 512);

        // A note-off or pedal up sent while the host bypasses the plugin is lost, so the bypass must end the notes.
        proc.setCurrentProgram(40);
        juce::MidiBuffer m;
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 0);
        m.addEvent(juce::MidiMessage::noteOn(1, 48, (juce::uint8)100), 0);
        m.addEvent(juce::MidiMessage::noteOn(1, 52, (juce::uint8)100), 0);
        m.addEvent(juce::MidiMessage::noteOff(1, 52), 100);
        block(m);
        m.clear();
        m.addEvent(juce::MidiMessage::noteOff(1, 48), 0);
        m.addEvent(juce::MidiMessage::controllerEvent(1, 64, 0), 10);
        proc.processBlockBypassed(buf, m);
        check(!proc.keyboardState.isNoteOn(1, 48), "a note-off sent during a host bypass releases the key on the keyboard");
        m.clear();
        m.addEvent(juce::MidiMessage::noteOn(1, 55, (juce::uint8)100), 0);
        m.addEvent(juce::MidiMessage::noteOff(1, 55), 200);
        float peak = 0.0f;
        for (int b = 0; b < 400; b++) {
            const float pk = block(b == 0 ? m : juce::MidiBuffer());
            peak = b < 390 ? 0.0f : juce::jmax(peak, pk);
        }
        char what[96];
        std::snprintf(what, sizeof what, "a note-off and pedal up sent during a host bypass end the notes (peak %.2g)", peak);
        check(peak < 1e-4f && proc.voicesNow.load() == 0, what);
    }
    } // !shotOnly
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get()))
        ed->setSize((int)std::lround(Am01Panel::W * scale), amEd->totalHeightForScale(scale));
    if (dynamic_cast<Am01Editor *>(ed.get()) == nullptr)
        ed->setSize((int)std::lround(Am01Panel::W * scale), (int)std::lround(Am01Panel::H * scale));
    if (!shotOnly) {
    std::function<juce::TextButton *(juce::Component &, const juce::String &)> findButton =
        [&](juce::Component &c, const juce::String &text) -> juce::TextButton * {
        auto *b = dynamic_cast<juce::TextButton *>(&c);
        if (b != nullptr && b->getButtonText() == text)
            return b;
        for (auto *k : c.getChildren())
            if (auto *found = findButton(*k, text))
                return found;
        return nullptr;
    };
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
        amEd->toggleBrowser();
        check(findButton(*ed, "Exp .PRM") != nullptr, "the patch browser export button reads Exp .PRM");
        amEd->toggleBrowser();
    }
    {
        auto *lim = findButton(*ed, "SOFT");
        check(lim != nullptr, "the toolbar LIM button reads SOFT");
        if (lim != nullptr) {
            const auto litColour = lim->findColour(juce::TextButton::buttonColourId);
            for (int i = 0; i < 3; i++)
                lim->onClick(); // SOFT, BRKW, LOOK, LIM:-
            check(lim->getButtonText() == "LIM:-" && lim->findColour(juce::TextButton::buttonColourId) != litColour,
                  "the LIM button goes dark when the limiter is off");
            lim->onClick();
        }
    }
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
        juce::Component *bar = nullptr;
        for (auto *c : ed->getChildren())
            if (dynamic_cast<suite::SuiteToolbar *>(c) != nullptr)
                bar = c;
        juce::Component *abCopy = nullptr;
        for (auto *c : bar->getChildren())
            if (c->getTitle() == "Copy A/B")
                abCopy = c;
        // Same font, indents and 0.7 minimum squash as LookAndFeel_V2::drawButtonText; Verdana is the Windows default.
        const float fontH = std::min(16.0f, (float)abCopy->getHeight() * 0.6f);
        const int indent = std::min(juce::roundToInt(fontH * 0.6f), 2 + std::min(abCopy->getWidth(), abCopy->getHeight()) / 4);
        const float need =
            juce::GlyphArrangement::getStringWidth(juce::Font(juce::FontOptions("Verdana", fontH, juce::Font::plain)), "A>B") * 0.7f;
        check(need <= (float)(abCopy->getWidth() - 2 * indent),
              ("the A>B label fits its button in Verdana, the Windows default font (needs " + juce::String(need, 1) + " of "
               + juce::String(abCopy->getWidth() - 2 * indent) + " px)").toRawUTF8());
        // In the smallest editor the toolbar stays inside the editor, every button keeps its width, and the patch box and
        // the volume slider keep the 130 and 44 px minimums of SuiteToolbar::resized.
        std::vector<int> widths;
        for (auto *c : bar->getChildren())
            widths.push_back(c->getWidth());
        const auto shotBounds = ed->getBounds();
        ed->setSize((int)(Am01Panel::W * 0.4f), amEd->totalHeightForScale(0.4f));
        bool kept = ed->getLocalBounds().contains(ed->getLocalArea(bar, bar->getLocalBounds()));
        int volW = 0;
        for (int i = 0; i < bar->getNumChildComponents(); i++) {
            auto *c = bar->getChildComponent(i);
            int least = widths[(size_t)i];
            if (c->getTitle() == "Patch Browser")
                least = 130;
            if (c->getTitle() == "Master Volume") {
                least = 44;
                volW = c->getWidth();
            }
            if (c->isVisible())
                kept = kept && c->getWidth() >= least && bar->getLocalBounds().contains(c->getBounds());
        }
        check(kept, ("every toolbar control keeps its minimum width inside the smallest editor (volume slider "
                     + juce::String(volW) + " px)").toRawUTF8());
        ed->setBounds(shotBounds);
    }
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
        amEd->toggleSettings();
        juce::StringArray shown;
        std::function<void(juce::Component *)> collect = [&](juce::Component *c) {
            if (auto *b = dynamic_cast<juce::Button *>(c))
                shown.add(b->getButtonText());
            if (auto *l = dynamic_cast<juce::Label *>(c))
                shown.add(l->getText());
            if (auto *t = dynamic_cast<juce::TabbedComponent *>(c))
                for (int i = 0; i < t->getNumTabs(); i++)
                    collect(t->getTabContentComponent(i));
            for (auto *k : c->getChildren())
                collect(k);
        };
        collect(amEd);
        amEd->toggleSettings();
        bool unreadHidden = true;
        for (const char *unread : {"HW Safety Buffer:", "Turbo MIDI (vs Authentic 31.25 kbps UART)", "CPU Multicore Processing",
                                   "OpenGL UI Acceleration (restart editor)", "Assignable Macros (1-8):",
                                   "Authentic Hardware DAC Character"})
            unreadHidden = unreadHidden && !shown.contains(unread);
        check(shown.contains("Mono Note Priority:") && unreadHidden,
              "Extended Settings hides the 6 controls that OpenAM-01 never reads");

        // SUITE-005: default realtimeQuality (-1) follows panel QUALITY, overrides force 1x/2x/4x, and v1 XML migrates 1 -> -1.
        juce::XmlElement v1("OpenAMExtendedSettings");
        v1.setAttribute("version", 1);
        v1.setAttribute("realtimeQuality", 1);
        juce::XmlElement v2("OpenAMExtendedSettings");
        v2.setAttribute("version", 2);
        v2.setAttribute("realtimeQuality", 1);
        suite::ExtendedSettings migrated, explicit2x;
        migrated.fromXml(&v1);
        explicit2x.fromXml(&v2);
        auto renderQual = [](int rtQual, int panelQual) {
            Am01Processor qp;
            qp.setPlayConfigDetails(0, 2, 48000.0, 256);
            qp.prepareToPlay(48000.0, 256);
            qp.setCurrentProgram(0);
            qp.setValue(am::P_QUALITY, panelQual);
            auto s = qp.extendedSettings();
            s.rt.vintageDrift = 0.0f;
            s.rt.unisonModel = 0;
            s.rt.realtimeQuality = rtQual;
            qp.applyExtendedSettings(s);
            juce::AudioBuffer<float> b(2, 256);
            juce::MidiBuffer on;
            on.addEvent(juce::MidiMessage::noteOn(1, 96, (juce::uint8)110), 0);
            b.clear();
            qp.processBlock(b, on);
            return std::vector<float>(b.getReadPointer(0), b.getReadPointer(0) + 256);
        };
        const auto autoEco = renderQual(-1, 0);
        const auto autoHigh = renderQual(-1, 1);
        const auto force1x = renderQual(0, 1);
        const auto force2x = renderQual(1, 1);
        const auto force4x = renderQual(2, 0);
        check(proc.extendedSettings().rt.realtimeQuality == -1 && migrated.rt.realtimeQuality == -1
                  && explicit2x.rt.realtimeQuality == 1 && autoEco != autoHigh && force1x != force2x
                  && force2x == autoEco && force4x == autoHigh,
              "Realtime Quality defaults to Auto (Panel Quality), migrates v1, and forces 1x/2x/4x overrides");
    }
    } // !shotOnly
    if (auto *panel = dynamic_cast<Am01Panel *>(ed->getChildComponent(0))) {
        panel->setPanelColour(juce::jmax(0, panelcolour::NAMES.indexOf(colourWord, true)));
        if (!shotOnly) {
            const int last = proc.programCount() - 1;
            proc.setCurrentProgram(0);
            panel->stepPatch(-1);
            check(proc.getCurrentProgram() == last, "PREV from 1-1 goes round to the last patch");
            panel->stepPatch(1);
            check(proc.getCurrentProgram() == 0, "NEXT from the last patch comes back to 1-1");
            for (int i = 0; i < 8; i++)
                panel->stepPatch(1);
            check(proc.getProgramName(proc.getCurrentProgram()) == "2-1" && panel->bank == 1, "NEXT goes on into the next bank");
            proc.setCurrentProgram(prog);
            panel->bank = prog / 8;
        }
        if (lit) {
            /* cache the slow background first: a touched control leaves the LCD soon */
            ed->createComponentSnapshot(ed->getLocalBounds());
            proc.setValue(am::P_ARP, am::ARP_UP);
            proc.setValue(am::P_ARP_RANGE, 1);
            proc.setValue(am::P_HOLD, 1);
            proc.setValue(am::P_ASSIGN, am::AS_POLY);
            proc.setValue(am::P_CHORD2, 1);
            proc.lfoNow = 1.0f;                  /* (the LFO's top; no block runs after this) */
            panel->touch(am::P_VCF_FREQ);
            if (auto *mw = panel->findChildWithID("wheel:mod")) {
                const auto now = juce::Time::getCurrentTime();
                const auto at = mw->getLocalBounds().getCentre().toFloat();
                auto src = juce::Desktop::getInstance().getMainMouseSource();
                mw->mouseDown(juce::MouseEvent(src, at, {}, 0.0f, 0, 0, 0, 0, mw, mw, now, at, now, 1, false));
                mw->mouseDrag(juce::MouseEvent(src, at.translated(0.0f, -70.0f), {}, 0.0f, 0, 0, 0, 0, mw, mw, now, at, now, 1, true));
            }
            for (const int n : {48, 52, 55, 60})
                proc.keyboardState.noteOn(1, n, 0.85f);
        }
    }
    auto parts = [&ed] {
        std::vector<juce::Component *> v;
        for (auto *c : ed->getChildren())
            for (auto *k : c->getChildren())
                v.push_back(k);
        return v;
    };
    for (auto *k : parts())
        if (auto *lv = dynamic_cast<Am01Panel::Live *>(k))
            lv->poll();
    // In a session the editor's timer keeps the toolbar on the current patch. This tool has no message loop, so it
    // calls that timer once, through a C-style cast because the Timer base is private. The CPU readout starts at 0 %:
    // the tests above leave a load that changes from run to run.
    proc.cpuPercent.store(0.0f);
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
        if (showBrowser)
            amEd->toggleBrowser();
        if (showSettings) {
            amEd->toggleSettings();
            if (words.contains("interface", true)) {
                for (auto *c : amEd->getChildren())
                    if (auto *dlg = dynamic_cast<suite::ExtendedSettingsDialog *>(c))
                        for (auto *dc : dlg->getChildren())
                            if (auto *tabs = dynamic_cast<juce::TabbedComponent *>(dc))
                                tabs->setCurrentTabIndex(3, false);
            }
        }
        ((juce::Timer *)amEd)->timerCallback();
    }
    auto img = ed->createComponentSnapshot(ed->getLocalBounds());
    juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
    f.deleteFile();
    {
        juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(img, os);
    }
    std::printf("wrote %s (%d x %d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
    if (!shotOnly) {
    if (auto *panel = dynamic_cast<Am01Panel *>(ed->getChildComponent(0)))
        for (auto *c : ed->getChildren())
            if (dynamic_cast<suite::SuiteToolbar *>(c) != nullptr)
                for (auto *k : c->getChildren())
                    if (auto *b = dynamic_cast<juce::Button *>(k); b != nullptr && b->getTitle() == "Patch Browser") {
                        const auto name =
                            b->getButtonText().fromLastOccurrenceOf("* ", false, false).upToLastOccurrenceOf("  v", false, false);
                        check(panel->lcdLine(0).startsWith(name),
                              ("the toolbar names the patch that the LCD names (toolbar " + name + ", LCD "
                               + panel->lcdLine(0).upToFirstOccurrenceOf(" ", false, false) + ")").toRawUTF8());
                    }
    if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
        // At 100% and 125% the LCD glow must land on its dots: line 1's blank cells (columns 5 to 14) stay dark.
        juce::Component *lcd = nullptr;
        for (auto *k : parts())
            if (auto *t = dynamic_cast<juce::SettableTooltipClient *>(k);
                t != nullptr && t->getTooltip().startsWith("Click: patch list"))
                lcd = k;
        const auto shotBounds = ed->getBounds();
        for (const float s : {1.0f, 1.25f}) {
            ed->setSize((int)std::lround(Am01Panel::W * s), amEd->totalHeightForScale(s));
            const auto shot = ed->createComponentSnapshot(ed->getLocalBounds());
            // The glass of drawLcd in src/ui/Look.cpp, and its 119 dots a whole number of pixels apart
            const auto glass = ed->getLocalArea(lcd, lcd->getLocalBounds()).toFloat().reduced(9.0f * s, 6.5f * s);
            const float pitch = std::floor(358.0f / 119.0f * s), x0 = glass.getCentreX() - pitch * 119.0f * 0.5f;
            int maxRed = 0;
            for (int y = (int)glass.getY(); y < (int)glass.getCentreY(); y++)
                for (int x = (int)(x0 + pitch * 30.0f); x < (int)(x0 + pitch * 89.0f); x++)
                    maxRed = juce::jmax(maxRed, (int)shot.getPixelAt(x, y).getRed());
            check(maxRed < 60, ("at " + juce::String(s, 2) + "x the LCD glow lines up with its dots (blank cells: red "
                                + juce::String(maxRed) + ")").toRawUTF8());
        }
        ed->setBounds(shotBounds);
    }
    {
        auto src = juce::Desktop::getInstance().getMainMouseSource();
        auto left = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
        int n = 0, moved = 0;
        for (auto *k : parts()) {
            if (!k->isVisible() || juce::String(typeid(*k).name()).indexOf("Fader") < 0)
                continue;
            auto params = proc.getParameters();
            std::vector<float> v0;
            for (auto *p : params)
                v0.push_back(p->getValue());
            auto changed = [&] {
                for (size_t i = 0; i < v0.size(); i++)
                    if (params[(int)i]->getValue() != v0[i])
                        return true;
                return false;
            };
            auto mid = juce::Point<float>((float)k->getWidth() * 0.5f, (float)k->getHeight() * 0.5f);
            auto t = juce::Time::getCurrentTime();
            auto at = [&](float dy, bool drag) {
                return juce::MouseEvent(src, mid.translated(0.0f, dy), left, 0.0f, 0, 0, 0, 0, k, k, t, mid, t, 1, drag);
            };
            k->mouseDown(at(0.0f, false));
            k->mouseDrag(at(-60.0f, true));
            if (!changed())                          /* (a fader already at the top: down instead) */
                k->mouseDrag(at(60.0f, true));
            k->mouseUp(at(0.0f, false));
            n++;
            moved += changed() ? 1 : 0;
        }
        std::printf("  left drags on %d faders: %d moved their parameter\n", n, moved);
        check(n == 20 && moved == n, "every fader moves its parameter");
        if (auto *panel = dynamic_cast<Am01Panel *>(ed->getChildComponent(0))) {
            auto *ak = panel->findChildWithID("unison_analog");
            check(ak != nullptr && proc.extendedSettings().rt.unisonModel == 1,
                  "front-panel ANALOG unison button exists and defaults to Analog 60% (model 1)");
            if (ak != nullptr) {
                bool anyOverlap = false;
                for (auto *sib : panel->getChildren()) {
                    if (sib != ak && sib->isVisible() && sib->getBounds().intersects(ak->getBounds()))
                        anyOverlap = true;
                }
                check(!anyOverlap, "front-panel ANALOG unison button does not overlap any sibling control");
                const auto t = juce::Time::getCurrentTime();
                const auto akMid = ak->getLocalBounds().getCentre().toFloat();
                auto clickAk = [&] {
                    ak->mouseDown(juce::MouseEvent(src, akMid, left, 0.0f, 0, 0, 0, 0, ak, ak, t, akMid, t, 1, false));
                    ak->mouseUp(juce::MouseEvent(src, akMid, left, 0.0f, 0, 0, 0, 0, ak, ak, t, akMid, t, 1, false));
                };
                clickAk();
                const int m1 = proc.extendedSettings().rt.unisonModel;
                clickAk();
                const int m2 = proc.extendedSettings().rt.unisonModel;
                clickAk();
                const int m3 = proc.extendedSettings().rt.unisonModel;
                check(m1 == 2 && m2 == 0 && m3 == 1, "front-panel ANALOG button cycles Analog 60% -> Analog Full -> Classic -> Analog 60%");
            }
            auto *pw = panel->findChildWithID("wheel:pitch");
            auto *mw = panel->findChildWithID("wheel:mod");
            auto *kb = panel->findChildWithID("keyboard:sh01");
            check(pw != nullptr && mw != nullptr && kb != nullptr, "pitch wheel, mod wheel, and 32-key keyboard exist");
            if (pw != nullptr && mw != nullptr && kb != nullptr) {
                const auto t = juce::Time::getCurrentTime();
                const auto pwMid = pw->getLocalBounds().getCentre().toFloat();
                pw->mouseDown(juce::MouseEvent(src, pwMid, left, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, false));
                pw->mouseDrag(juce::MouseEvent(src, pwMid.translated(0.0f, -50.0f), left, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, true));
                proc.pitchBendNow.store(0.0f);
                block({});
                const float bent = proc.pitchBendNow.load();
                pw->mouseUp(juce::MouseEvent(src, pwMid.translated(0.0f, -50.0f), left, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, false));
                check(bent > 0.25f && std::abs(proc.pitchBendNow.load()) < 0.01f,
                      "pitch wheel bends up on drag and spring-returns to center on release");

                const auto mwMid = mw->getLocalBounds().getCentre().toFloat();
                mw->mouseDown(juce::MouseEvent(src, mwMid, left, 0.0f, 0, 0, 0, 0, mw, mw, t, mwMid, t, 1, false));
                mw->mouseDrag(juce::MouseEvent(src, mwMid.translated(0.0f, -60.0f), left, 0.0f, 0, 0, 0, 0, mw, mw, t, mwMid, t, 1, true));
                proc.modWheelNow.store(0.0f);
                block({});
                mw->mouseUp(juce::MouseEvent(src, mwMid.translated(0.0f, -60.0f), left, 0.0f, 0, 0, 0, 0, mw, mw, t, mwMid, t, 1, false));
                const float modHeld = proc.modWheelNow.load();
                mw->mouseDoubleClick(juce::MouseEvent(src, mwMid, left, 0.0f, 0, 0, 0, 0, mw, mw, t, mwMid, t, 2, false));
                check(modHeld > 0.25f && proc.modWheelNow.load() < 0.01f,
                      "mod wheel holds value on release and resets on double-click");

                proc.setCurrentProgram(prog);
                block({});
                const juce::Point<float> keyPt((float)kb->getWidth() * 0.42f, (float)kb->getHeight() * 0.82f);
                kb->mouseDown(juce::MouseEvent(src, keyPt, left, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));
                float kbPeak = 0.0f;
                for (int b = 0; b < 30; b++)
                    kbPeak = juce::jmax(kbPeak, block({}));
                kb->mouseUp(juce::MouseEvent(src, keyPt, left, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));
                for (int b = 0; b < 10; b++)
                    block({});
                check(kbPeak > 0.01f, "clicking the 32-key keyboard sounds audio through processBlock");
            }
        }
        {
            proc.setCurrentProgram(5);
            std::unique_ptr<juce::AudioProcessorEditor> freshEd(proc.createEditor());
            auto *freshPanel = dynamic_cast<Am01Panel *>(freshEd->getChildComponent(0));
            check(freshPanel != nullptr && freshPanel->lcdLine(0).containsIgnoreCase(proc.programName()),
                  "Frame-0 panel constructor syncs active program on LCD before first timer tick");
            proc.setCurrentProgram(prog);
        }
        {
            auto *volP = proc.apvts.getParameter("volume");
            check(volP != nullptr
                      && proc.midiCc.setParamFromText("volume", "0")
                      && volP->getCurrentValueAsText() == "0.0 dB"
                      && proc.midiCc.setParamFromText("volume", "-6 dB")
                      && volP->getCurrentValueAsText() == "-6.0 dB"
                      && proc.midiCc.setParamFromText("tune", "-12")
                      && proc.value(am::P_TUNE) == -12,
                  "Direct numeric entry parses formatted dB and bipolar cents instead of raw 0..1");
            if (volP != nullptr)
                volP->setValueNotifyingHost(volP->getDefaultValue());
            proc.setValue(am::P_TUNE, 0);
            juce::PopupMenu valMenu;
            std::vector<float> quickVals;
            proc.midiCc.addValueMenuItems(valMenu, "volume", quickVals);
            bool hasZeroDb = false;
            for (float nrm : quickVals)
                if (volP != nullptr && volP->getText(nrm, 32) == "0.0 dB")
                    hasZeroDb = true;
            check(hasZeroDb, "Volume quick-value menu includes 0.0 dB unity preset");
        }
        if (auto *amEd = dynamic_cast<Am01Editor *>(ed.get())) {
            juce::TooltipWindow *tw = nullptr;
            suite::SuiteToolbar *tb = nullptr;
            for (auto *c : amEd->getChildren()) {
                if (auto *t = dynamic_cast<juce::TooltipWindow *>(c)) tw = t;
                if (auto *bar = dynamic_cast<suite::SuiteToolbar *>(c)) tb = bar;
            }
            juce::Component *prevBtn = tb != nullptr ? tb->getChildComponent(0) : nullptr;
            auto es = proc.extendedSettings();
            es.tooltipsEnabled = false;
            proc.applyExtendedSettings(es);
            amEd->toggleSettings();
            amEd->toggleSettings();
            const juce::String tipOff = (tw != nullptr && prevBtn != nullptr) ? tw->getTipFor(*prevBtn) : "missing";
            es.tooltipsEnabled = true;
            proc.applyExtendedSettings(es);
            amEd->toggleSettings();
            amEd->toggleSettings();
            const juce::String tipOn = (tw != nullptr && prevBtn != nullptr) ? tw->getTipFor(*prevBtn) : juce::String();
            check(tipOff.isEmpty() && tipOn.isNotEmpty(),
                  "Show Tooltips setting genuinely disables and re-enables TooltipWindow");

            const auto &edChildren = amEd->getChildren();
            const auto hbIt = std::find_if(edChildren.begin(), edChildren.end(),
                                           [](juce::Component *c) { return dynamic_cast<suite::HoverInfoBar *>(c) != nullptr; });
            const juce::String expectedVer = "v" JucePlugin_VersionString;
            const bool hasVersion = hbIt != edChildren.end() && expectedVer.length() > 1
                                 && static_cast<suite::HoverInfoBar *>(*hbIt)->versionText() == expectedVer;
            check(hasVersion, ("HoverInfoBar displays " + expectedVer).toRawUTF8());

            amEd->toggleBrowser();
            suite::PatchBrowserComponent *browser = nullptr;
            for (auto *c : amEd->getChildren())
                if (auto *b = dynamic_cast<suite::PatchBrowserComponent *>(c))
                    browser = b;
            juce::Component *closeBtn = nullptr;
            if (browser != nullptr) {
                for (auto *c : browser->getChildren())
                    if (auto *b = dynamic_cast<juce::Button *>(c); b != nullptr && b->getButtonText() == "Close")
                        closeBtn = b;
            }
            if (browser != nullptr && closeBtn != nullptr) {
                const auto t = juce::Time::getCurrentTime();
                const auto mid = closeBtn->getLocalBounds().getCentre().toFloat();
                const juce::ModifierKeys rightMods(juce::ModifierKeys::rightButtonModifier);
                const juce::ModifierKeys altMods(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier);
                closeBtn->mouseDown(juce::MouseEvent(src, mid, rightMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                closeBtn->mouseDrag(juce::MouseEvent(src, mid.translated(2.0f, 1.0f), rightMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, true));
                closeBtn->mouseUp(juce::MouseEvent(src, mid.translated(2.0f, 1.0f), rightMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                closeBtn->mouseDown(juce::MouseEvent(src, mid, altMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                closeBtn->mouseDrag(juce::MouseEvent(src, mid.translated(1.0f, 2.0f), altMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, true));
                closeBtn->mouseUp(juce::MouseEvent(src, mid.translated(1.0f, 2.0f), altMods, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                const bool stayedOpen = browser->isVisible();
                closeBtn->mouseDown(juce::MouseEvent(src, mid, left, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                closeBtn->mouseUp(juce::MouseEvent(src, mid, left, 0.0f, 0, 0, 0, 0, closeBtn, closeBtn, t, mid, t, 1, false));
                check(stayedOpen && !browser->isVisible(),
                      "PatchBrowserComponent buttons ignore right-click and Alt-click (with drag) and respond to left-click");
            }

            // Wave 2: off-bounds keybed drag releases note immediately, secondary right-click mouseUp preserves held
            // left-click note & pitch bend, hiding keyboard mid-drag resets pitch bend & held note, locked controls ignore direct drag.
            if (auto *panel = dynamic_cast<Am01Panel *>(amEd->getChildComponent(0))) {
                auto *pw = panel->findChildWithID("wheel:pitch");
                auto *kb = panel->findChildWithID("keyboard:sh01");
                auto *vcf = panel->findChildWithID("vcf_freq");
                if (pw != nullptr && kb != nullptr && vcf != nullptr) {
                    const auto t = juce::Time::getCurrentTime();
                    const juce::ModifierKeys rightMods(juce::ModifierKeys::rightButtonModifier);
                    const juce::Point<float> keyPt((float)kb->getWidth() * 0.42f, (float)kb->getHeight() * 0.82f);
                    kb->mouseDown(juce::MouseEvent(src, keyPt, left, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));
                    int heldNote = -1;
                    for (int n = 36; n <= 84; ++n)
                        if (proc.keyboardState.isNoteOn(1, n))
                            heldNote = n;
                    kb->mouseDown(juce::MouseEvent(src, keyPt, rightMods, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));
                    kb->mouseUp(juce::MouseEvent(src, keyPt, rightMods, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));
                    const bool rightUpKeptNote = heldNote >= 0 && proc.keyboardState.isNoteOn(1, heldNote);
                    kb->mouseDrag(juce::MouseEvent(src, {-20.0f, -20.0f}, left, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, true));
                    const bool offBoundsReleased = heldNote >= 0 && !proc.keyboardState.isNoteOn(1, heldNote);
                    kb->mouseUp(juce::MouseEvent(src, {-20.0f, -20.0f}, left, 0.0f, 0, 0, 0, 0, kb, kb, t, keyPt, t, 1, false));

                    const auto pwMid = pw->getLocalBounds().getCentre().toFloat();
                    pw->mouseDown(juce::MouseEvent(src, pwMid, left, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, false));
                    pw->mouseDrag(juce::MouseEvent(src, pwMid.translated(0.0f, -55.0f), left, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, true));
                    pw->mouseUp(juce::MouseEvent(src, pwMid.translated(0.0f, -55.0f), rightMods, 0.0f, 0, 0, 0, 0, pw, pw, t, pwMid, t, 1, false));
                    const bool rightUpKeptBend = proc.pitchBendNow.load() > 0.25f;
                    panel->setKeyboardDeckVisible(false);
                    const bool hideSnappedBend = std::abs(proc.pitchBendNow.load()) < 0.01f;
                    panel->setKeyboardDeckVisible(true);

                    const int lockedCut = proc.value(am::P_VCF_FREQ);
                    proc.midiCc.setLocked("vcf_freq", true);
                    const auto vcfMid = vcf->getLocalBounds().getCentre().toFloat();
                    vcf->mouseDown(juce::MouseEvent(src, vcfMid, left, 0.0f, 0, 0, 0, 0, vcf, vcf, t, vcfMid, t, 1, false));
                    vcf->mouseDrag(juce::MouseEvent(src, vcfMid.translated(0.0f, -70.0f), left, 0.0f, 0, 0, 0, 0, vcf, vcf, t, vcfMid, t, 1, true));
                    vcf->mouseDrag(juce::MouseEvent(src, vcfMid.translated(0.0f, 70.0f), left, 0.0f, 0, 0, 0, 0, vcf, vcf, t, vcfMid, t, 1, true));
                    vcf->mouseUp(juce::MouseEvent(src, vcfMid, left, 0.0f, 0, 0, 0, 0, vcf, vcf, t, vcfMid, t, 1, false));
                    const bool lockHeld = proc.value(am::P_VCF_FREQ) == lockedCut;
                    proc.midiCc.setLocked("vcf_freq", false);

                    check(rightUpKeptNote && offBoundsReleased && rightUpKeptBend && hideSnappedBend && lockHeld,
                          "Keybed off-bounds drag releases note, secondary right-click mouseUp preserves drag, hiding keyboard resets bend, and locked fader ignores drag");
                }
            }
            const bool blockedInOverlay = [&] {
                amEd->toggleBrowser();
                const bool handled = amEd->keyPressed(juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0));
                amEd->toggleBrowser();
                return !handled;
            }();
            check(blockedInOverlay, "Cmd+Z shortcut does not mutate synth undo stack while Patch Browser overlay is open");
            proc.refreshPatchBanks();
            bool noDupCountInName = true;
            bool embeddedBankBranded = false;
            for (const auto &b : proc.patchManager().banks()) {
                if (b.name.endsWith(")"))
                    noDupCountInName = false;
                if (b.id == "factory" && b.name == "Alan M SH-01A")
                    embeddedBankBranded = true;
            }
            check(noDupCountInName && embeddedBankBranded,
                  "Embedded bank is branded Alan M SH-01A without a redundant count suffix");
            check(am::MAXV == 24 && am::PARAMS[am::P_VOICES].def == am::NVOICES - 1
                      && proc.value(am::P_VOICES) == am::NVOICES - 1,
                  "Polyphony defaults to 24 VOICES with MAXV == 24");

            // Reset to Default clears active MIDI CC override even when host parameter already equals getDefaultValue().
            if (auto *vcfParam = proc.apvts.getParameter("vcf_freq")) {
                vcfParam->setValueNotifyingHost(vcfParam->getDefaultValue());
                proc.midiCc.assignCc("vcf_freq", 74);
                juce::MidiBuffer ccBuf;
                ccBuf.addEvent(juce::MidiMessage::controllerEvent(1, 74, 0), 0);
                block(ccBuf);
                const bool ccOverrodeAtDefault = (proc.value(am::P_VCF_FREQ) == 0)
                                              && std::abs(vcfParam->getValue() - vcfParam->getDefaultValue()) < 1e-5f;
                proc.midiCc.resetParamToDefault("vcf_freq");
                block({});
                const bool resetClearedOverride = (proc.value(am::P_VCF_FREQ) == am::PARAMS[am::P_VCF_FREQ].def);
                proc.midiCc.assignCc("vcf_freq", -1);
                check(ccOverrodeAtDefault && resetClearedOverride,
                      "Reset to Default clears active MIDI CC override even when host parameter already equals default");

                // Interactive MIDI Learn: arm, ignore CC 120/121/123, capture CC 0 (skipping Bank Select) and normal CC,
                // apply immediately, flushHostNotification(), unlearn, and banner attach/detach.
                proc.setCurrentProgram(1);
                proc.setValue(am::P_VCF_FREQ, 200);
                const int hostVcf = proc.value(am::P_VCF_FREQ);
                const int baseChildren = amEd->getNumChildComponents();
                proc.midiCc.startLearn("vcf_freq", amEd);
                const bool armedOk = proc.midiCc.isLearning("vcf_freq")
                                  && proc.midiCc.learningDisplayName() == vcfParam->getName(64)
                                  && amEd->getNumChildComponents() == baseChildren + 1;
                juce::MidiBuffer modeMsgs;
                modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 120, 0), 0);
                modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 1);
                modeMsgs.addEvent(juce::MidiMessage::controllerEvent(1, 123, 0), 2);
                block(modeMsgs);
                const bool ignoredModeMsgs = proc.midiCc.isLearning("vcf_freq")
                                          && proc.midiCc.assignment("vcf_freq") == -1;
                juce::MidiBuffer learnCc0;
                learnCc0.addEvent(juce::MidiMessage::controllerEvent(1, 0, 5), 0);
                block(learnCc0);
                const bool learnedCc0 = !proc.midiCc.isLearning()
                                     && proc.midiCc.assignment("vcf_freq") == 0
                                     && proc.midiCc.hasMapping(0)
                                     && proc.value(am::P_VCF_FREQ) == 10
                                     && proc.midiCc.flushHostNotification()
                                     && !proc.midiCc.flushHostNotification();
                juce::MidiBuffer pcAfterCc0;
                pcAfterCc0.addEvent(juce::MidiMessage::programChange(1, 0), 0);
                block(pcAfterCc0);
                ((juce::Timer *)&proc)->timerCallback();
                const bool bankSelectSkipped = (proc.getCurrentProgram() == 0);
                proc.setValue(am::P_VCF_FREQ, hostVcf);
                proc.midiCc.startLearn("vcf_freq", amEd);
                juce::MidiBuffer learnCc102;
                learnCc102.addEvent(juce::MidiMessage::controllerEvent(1, 102, 127), 0);
                block(learnCc102);
                const bool learnedCc102 = !proc.midiCc.isLearning()
                                       && proc.midiCc.assignment("vcf_freq") == 102
                                       && proc.value(am::P_VCF_FREQ) == 255
                                       && proc.midiCc.flushHostNotification()
                                       && !proc.midiCc.hasMapping(0);
                proc.midiCc.assignCc("vcf_freq", -1);
                const bool unlearnedOk = proc.midiCc.assignment("vcf_freq") == -1
                                      && !proc.midiCc.hasMapping(102)
                                      && proc.value(am::P_VCF_FREQ) == hostVcf;
                proc.midiCc.startLearn("vcf_freq", amEd);
                proc.midiCc.cancelLearn();
                const bool cancelledOk = !proc.midiCc.isLearning()
                                      && amEd->getNumChildComponents() == baseChildren;
                check(armedOk && ignoredModeMsgs && learnedCc0 && bankSelectSkipped
                          && learnedCc102 && unlearnedOk && cancelledOk,
                      "MIDI Learn ignores CC 120/121/123, captures CC 0 and normal CC with immediate apply, flushHostNotification, unlearn, and banner lifecycle");
            }

            // All-parameter getText -> getValueForText round-trip across min, default, mid, and max.
            int badRoundTrip = 0;
            for (auto *ap : proc.getParameters()) {
                auto *rp = dynamic_cast<juce::RangedAudioParameter *>(ap);
                if (rp == nullptr)
                    continue;
                for (const float norm : {0.0f, rp->getDefaultValue(), 0.5f, 1.0f}) {
                    const auto txt = rp->getText(norm, 64);
                    const float parsed = rp->getValueForText(txt);
                    if (!std::isfinite(parsed) || rp->getText(juce::jlimit(0.0f, 1.0f, parsed), 64) != txt)
                        ++badRoundTrip;
                }
            }
            check(badRoundTrip == 0, "Every parameter round-trips getText(norm) through getValueForText()");
            proc.setCurrentProgram(prog);
        }
    }
    } // !shotOnly
    ed.reset();
    if (sizeSaved)
        sizeFile.replaceWithText(savedSize);
    else
        sizeFile.deleteFile();
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
