/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <mutex>
#include <vector>
#include "Engine.h"
#include "Presets.h"
#include "suite/AbSlots.h"
#include "suite/ExtendedSettings.h"
#include "suite/LastSessionState.h"
#include "suite/LockFreeQueue.h"
#include "suite/MidiCcMapping.h"
#include "suite/ParameterUndo.h"
#include "suite/PatchBankManager.h"
#include "suite/PostFxRack.h"
#include "suite/SafetyLimiter.h"
#include "suite/StandaloneAudioBridge.h"
#include "suite/WavDragButton.h"

class Am01Processor : public juce::AudioProcessor, private juce::Timer
{
public:
    Am01Processor();
    ~Am01Processor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported(const BusesLayout &layouts) const override;
    void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;
    void processBlockBypassed(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

    juce::AudioProcessorEditor *createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "OpenAM-01"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return tailSeconds_.load(std::memory_order_relaxed); }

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
    int value(int p) const;
    void setValue(int p, int v);

    enum Cmd { C_LOAD, C_REST, C_LEGATO, C_KEY_TRANSPOSE, C_PANIC, C_AUDITION, C_STOP_AUDITION };
    void command(Cmd c, int v = 0);

    std::atomic<int> voicesNow{0}, seqStepNow{-1}, seqLengthNow{0}, keyTransNow{0};
    std::atomic<bool> loadingNow{false}, keyTransArmed{false}, beatLed{false};
    std::atomic<float> bpmNow{120.0f}, lfoNow{0.0f};
    std::atomic<float> pitchBendNow{0.0f}, modWheelNow{0.0f};
    std::atomic<float> peakL{0.0f}, peakR{0.0f}, limiterGrDb{0.0f}, cpuPercent{0.0f};
    std::atomic<bool> clipHold{false};
    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector uiMidi;
    std::atomic<float> uiScale{0.75f};
    std::atomic<bool> uiScaleSet{false};

    juce::String programName() const;
    std::vector<am::Program> userPrograms;
    std::vector<juce::File> userFiles;
    static juce::File patchFolder();
    void loadUserPrograms();
    void rescanUser();
    int writeProgram(const juce::String &name);
    am::Program currentProgram() const;
    bool edited() const;

    // Commercial suite API
    const suite::ExtendedSettings &extendedSettings() const noexcept { return extendedSettings_; }
    void applyExtendedSettings(const suite::ExtendedSettings &s);
    suite::LastSessionState &lastSessionForTesting() noexcept { return lastSession_; }
    suite::PatchBankManager &patchManager() noexcept { return patchManager_; }
    const suite::MtsEspClient &mtsClient() const noexcept { return mtsClient_; }
    const suite::TuningTable &tuningTable() const noexcept { return tuningTable_; }
    void refreshPatchBanks();
    bool loadPatchRecord(const suite::PatchRecord &rec);
    bool importPatchFile(const juce::File &file);
    bool exportCurrentPatchPrm(const juce::File &destPrm);
    bool exportPatchPackZip(const juce::File &destZip);
    bool createUserBank(const juce::String &name);
    bool renameUserBank(const juce::String &bankId, const juce::String &newName);
    bool duplicateUserBank(const juce::String &bankId);
    bool deleteUserBank(const juce::String &bankId);
    void initPatch();
    void revertPatch();
    void mutatePatch(float amount01);
    void copyPatchClipboard();
    bool pastePatchClipboard();
    void triggerAutoAudition();
    void stopAutoAudition();
    bool loadScalaFiles(const juce::File &scl, const juce::File &kbm = {});
    bool loadTunFile(const juce::File &tun);
    void resetMicrotuning();

    // Undo / Redo & A/B Compare
    void recordUndoCheckpoint(const juce::String &label = "Edit");
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return undoMgr_.canUndo(); }
    bool canRedo() const noexcept { return undoMgr_.canRedo(); }
    int activeAbSlot() const noexcept { return abSlots_.activeSlot(); }
    void selectAbSlot(int slot);
    void copyAbSlot();
    juce::MemoryBlock capturePatchSnapshot();
    bool applyPatchSnapshot(const juce::MemoryBlock &mb, bool preserveLocked = false);

    // Drag-to-DAW WAV & MIDI exports
    juce::File renderPreviewWav();
    juce::File renderArpSeqMidiFile();
    void syncLatencyIfNeeded();

private:
    struct UserBankSnapshot {
        static constexpr int kMaxUserPatches = 256;
        int count = 0;
        std::array<am::Program, kMaxUserPatches> progs{};
    };
    struct TuningCentsPod {
        std::array<float, 128> cents{};
        float masterCents = 0.0f;
    };

    am::Engine engine;
    suite::PostFxRack postFx_;
    std::atomic<double> tailSeconds_{10.0};
    suite::SafetyLimiter safetyLimiter_;
    juce::RangedAudioParameter *params[am::NPARAM] = {};
    std::atomic<float> *raw[am::NPARAM] = {};
    const MidiCcMapping::Entry *ccEntries_[am::NPARAM] = {};
    const MidiCcMapping::Entry *ccVolume_ = nullptr;
    int16_t sent[am::NPARAM] = {};
    am::SeqData lastPublishedSeq_{};
    bool hasPublishedSeq_ = false;
    int program = 0;
    am::Glide masterGain_;
    std::atomic<float> ccVolScale_{1.0f};
    float ccExprScale_ = 1.0f;
    double preparedRate_ = 48000.0;
    int lastMidiFilter_ = 0;
    int lastScaleType_ = 0;
    int lastScaleRoot_ = 0;
    bool lastMpeEnabled_ = false;
    bool lastSustainInv_ = false;
    int reportedLatency_ = 0;

    mutable std::mutex liveMutex_;
    am::Program live;
    suite::SpscRing<am::Program, 16> patchQueue_;
    suite::SpscRing<am::SeqData, 16> seqQueue_;
    suite::TripleBuffer<am::SeqData> seqOut_;
    suite::TripleBuffer<UserBankSnapshot> userBankSnap_;
    suite::TripleBuffer<suite::RtSettings> rtSettingsBuf_;
    suite::TripleBuffer<TuningCentsPod> tuningBuf_;
    suite::RtSettings audioRt_{};
    std::atomic<int> keyTransPending{-100};

    std::atomic<int> pcProgram{-1};
    std::atomic<uint32_t> pcSeq{0}, pcDone{0};
    int16_t pcStale[am::NPATCH] = {};
    int16_t pcStaleHpf = -32768;
    int bankMsb = 0, bankLsb = 0;
    int auditionSamplesLeft_ = 0;
    int auditionNote_ = 48;
    bool bypassed_ = false;

    struct Command {
        int c, v;
    };
    suite::SpscRing<Command, 256> cmdQueue_;

    suite::ExtendedSettings extendedSettings_;
    suite::MtsEspClient mtsClient_;
    suite::TuningTable tuningTable_;
    suite::PatchBankManager patchManager_{"OpenAM-01"};
    suite::StateUndoManager undoMgr_;
    suite::AbCompareSlots abSlots_;
    juce::MemoryBlock patchClipboard_;
    bool applyingSnapshot_ = false;

    void publishRtSettings();
    void publishTuningTable();
    void publishUserBankSnapshot();
    void sendParams();
    void programChange(int pc);
    void timerCallback() override;
    void handleMidi(const juce::MidiMessage &m, bool ccConsumed);
    void applyProgram(const am::Program &p, bool toHost, bool toEngine = true);
    const am::Program &storedProgram() const;
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    suite::LastSessionState lastSession_{*this, "OpenAM-01"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Am01Processor)
};
