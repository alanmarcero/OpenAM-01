/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* OpenAM-01 as a plugin (VST3, AU on the Mac) and a standalone app: the engine (dsp/Engine.h), its parameters for the
 * host (automation, saved with the project), the factory bank and the user's own patches as the host's programs, MIDI
 * in (notes, pitch bend, mod wheel, sustain), the host's tempo and position for the arpeggio and the sequencer.
 * Patches are the SH-01A's backup files (.PRM): the factory bank is the owner's 64, WRITE saves a .PRM, Import takes
 * .PRM files (or a zip of a BACKUP folder). MIDI CC mapping as in the Open plugins (src/suite/MidiCcMapping.h): a
 * right click on a control assigns a controller; it moves the sound, the host's parameter keeps its value and its
 * automation; the mappings belong to the instance and are saved with the project. The panel's buttons that act on
 * the engine (LOAD, REST, LEGATO, KEY TRANSPOSE) come through a small queue. A MIDI program change picks a patch (0-63
 * the factory bank, the user's from 64; bank select CC 0 / 32 for more than 128): the sound changes at its sample, the
 * host's program and the panel follow on the message thread. */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include "Engine.h"
#include "Presets.h"
#include "suite/MidiCcMapping.h"

class Am01Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    Am01Processor();
    ~Am01Processor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "OpenAM-01"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    /* A VST3 host sizes its program list when the plugin opens: a patch saved later would lie past it. It is told a
     * fixed number of slots instead (FAKE5's lesson); the slots past the real patches are empty. */
    static constexpr int HOST_PROGRAMS = 1024;
    int getNumPrograms() override { return wrapperType == wrapperType_VST3 ? juce::jmax(HOST_PROGRAMS, programCount()) : programCount(); }
    int programCount() const { return am::NFACTORY + (int)userPrograms.size(); }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &destData) override;
    void setStateInformation(const void *data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    MidiCcMapping midiCc{apvts};
    juce::RangedAudioParameter *param(int p) const { return params[p]; }
    int value(int p) const;                          /* a parameter as it sounds now (a mapped controller's, else the host's) */
    void setValue(int p, int v);                     /* (from the editor: a whole gesture) */

    /* the panel's commands to the engine (any thread; done at the next block) */
    enum Cmd { C_LOAD, C_REST, C_LEGATO, C_KEY_TRANSPOSE, C_PANIC };
    void command(Cmd c, int v = 0);

    /* what the engine shows (the editor's LEDs and display) */
    std::atomic<int> voicesNow{0}, seqStepNow{-1}, seqLengthNow{0}, keyTransNow{0};
    std::atomic<bool> loadingNow{false}, keyTransArmed{false}, beatLed{false};
    std::atomic<float> bpmNow{120.0f}, lfoNow{0.0f};
    std::atomic<float> pitchBendNow{0.0f}, modWheelNow{0.0f};
    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector uiMidi;               /* (the ribbons and wheels: pitch bend and modulation, as from a keyboard) */
    std::atomic<float> uiScale{0.75f};
    std::atomic<bool> uiScaleSet{false};

    juce::String programName() const;

    /* the user's patches: .PRM files in Documents/OpenAM-01/Patches (and its folders), after the factory bank */
    std::vector<am::Program> userPrograms;          /* (swapped under progLock: a program change reads it on the audio thread) */
    std::vector<juce::File> userFiles;
    static juce::File patchFolder();
    void loadUserPrograms();
    void rescanUser();                               /* the folder read again (after an import): the sound playing keeps its place */
    int writeProgram(const juce::String &name);      /* WRITE: the sound as a .PRM; its program number, -1: not saved */
    am::Program currentProgram() const;              /* the sound as it is now */
    bool edited() const;                             /* the sound no longer the stored patch's */

private:
    am::Engine engine;
    juce::RangedAudioParameter *params[am::NPARAM] = {};
    std::atomic<float> *raw[am::NPARAM] = {};
    int16_t sent[am::NPARAM] = {};
    int program = 0;
    float lastGain = -1.0f;

    mutable juce::SpinLock progLock;
    am::Program pending, live;
    std::atomic<bool> pendingSet{false};
    am::SeqData seqPending, seqLive;                 /* (live: the engine's sequence, for the project) */
    std::atomic<bool> seqPendingSet{false};
    std::atomic<int> keyTransPending{-100};
    /* a program change from MIDI: the engine has it at once, the host's side (its program, the parameters) follows on
     * the message thread; until then the patch's parameters are left to the engine */
    std::atomic<int> pcProgram{-1};
    std::atomic<uint32_t> pcSeq{0}, pcDone{0};
    int16_t pcStale[am::NPATCH] = {};
    int16_t pcStaleHpf = -32768;
    int bankMsb = 0, bankLsb = 0;

    struct Command {
        int c, v;
    };
    juce::AbstractFifo fifo{256};
    std::array<Command, 256> cmds;

    void sendParams();                               /* the values that changed, to the engine */
    void programChange(int pc);                      /* (the audio thread) */
    void timerCallback() override;                   /* (the message thread: a program change's host side) */
    void handleMidi(const juce::MidiMessage &m);
    void applyProgram(const am::Program &p, bool toHost, bool toEngine = true);
    const am::Program &storedProgram() const;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Am01Processor)
};
