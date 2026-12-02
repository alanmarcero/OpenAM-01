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
    const bool lit = argc > 4 && juce::String(argv[4]) == "lit";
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
    std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
    ed->setSize((int)std::lround(Am01Panel::W * scale), (int)std::lround(Am01Panel::H * scale));
    if (auto *panel = dynamic_cast<Am01Panel *>(ed->getChildComponent(0))) {
        panel->setPanelColour(juce::jmax(0, panelcolour::NAMES.indexOf(argc > 5 ? argv[5] : "GREY", true)));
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
            int ribbons = 0;                     /* (C2 held at 70%, its pipe lit) */
            for (auto *k : panel->getChildren())
                if (juce::String(typeid(*k).name()).contains("Ribbon") && ++ribbons == 2) {
                    const juce::Point<float> at((float)k->getWidth() * 0.5f, (float)k->getHeight() * 0.3f);
                    const auto now = juce::Time::getCurrentTime();
                    k->mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0.0f, 0, 0, 0, 0, k, k, now, at, now, 1,
                                                  false));
                }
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
    auto img = ed->createComponentSnapshot(ed->getLocalBounds());
    juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile(out);
    f.deleteFile();
    {
        juce::FileOutputStream os(f);
        juce::PNGImageFormat().writeImageToStream(img, os);
    }
    std::printf("wrote %s (%d x %d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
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
        check(n == 19 && moved == n, "every fader moves its parameter");
    }
    ed.reset();
    if (sizeSaved)
        sizeFile.replaceWithText(savedSize);
    else
        sizeFile.deleteFile();
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
