/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "PluginProcessor.h"
#include "PanelDialog.h"
#include "PluginEditor.h"
#include "Prm.h"

using namespace am;

namespace
{
/* a backup file's name as a patch's: "SH01A_PATCH3_07" in folder "MyBackup" reads "MyBackup 3-7" */
juce::String nameOf(const juce::File &f, const juce::File &root)
{
    auto stem = f.getFileNameWithoutExtension();
    auto dir = f.getParentDirectory();
    juce::String folder = dir == root ? juce::String() : dir.getFileName();
    if (stem.startsWithIgnoreCase("SH01A_PATCH") && stem.containsChar('_')) {
        auto nums = stem.substring(11);
        int bank = nums.upToFirstOccurrenceOf("_", false, false).getIntValue();
        int number = nums.fromFirstOccurrenceOf("_", false, false).getIntValue();
        if (bank > 0 && number > 0)
            stem = juce::String(bank) + "-" + juce::String(number);
    }
    return folder.isEmpty() ? stem : folder + " " + stem;
}
} // namespace

/* ------------------------------------------------------------------------------- parameters --- */
juce::AudioProcessorValueTreeState::ParameterLayout Am01Processor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (int p = 0; p < NPARAM; p++) {
        const ParamDef &d = PARAMS[p];
        layout.add(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID{d.id, 1}, d.name, d.lo, d.hi, d.def,
            juce::AudioParameterIntAttributes().withStringFromValueFunction([p](int v, int) {
                char t[32];
                paramText(p, v, t, sizeof t);
                return juce::String(t);
            })));
    }
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(0.0f, 1.0f), 0.7f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            return v <= 0.0001f ? juce::String("-inf") : juce::String(20.0f * std::log10(v * v * 2.0f), 1) + " dB";
        })));
    return layout;
}

Am01Processor::Am01Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "AM01", createLayout())
{
    for (int p = 0; p < NPARAM; p++) {
        params[p] = apvts.getParameter(PARAMS[p].id);
        raw[p] = apvts.getRawParameterValue(PARAMS[p].id);
    }
    seqClear(seqPending);
    seqClear(seqLive);
    loadUserPrograms();
    applyProgram(FACTORY[0], true);
    startTimerHz(30);
}

int Am01Processor::value(int p) const { return (int)std::lround(midiCc.valueFor(raw[p])); }
void Am01Processor::setValue(int p, int v)
{
    auto *q = params[p];
    v = juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, v);
    q->beginChangeGesture();
    q->setValueNotifyingHost(q->convertTo0to1((float)v));
    q->endChangeGesture();
}

void Am01Processor::command(Cmd c, int v)
{
    int s1, n1, s2, n2;
    fifo.prepareToWrite(1, s1, n1, s2, n2);
    if (n1 > 0)
        cmds[(size_t)s1] = {(int)c, v};
    else if (n2 > 0)
        cmds[(size_t)s2] = {(int)c, v};
    fifo.finishedWrite(n1 + n2);
}

/* ------------------------------------------------------------------------------- programs --- */
void Am01Processor::applyProgram(const Program &p, bool toHost, bool toEngine)
{
    Program kept = p;
    for (int i = 0; i < NPATCH; i++) {
        if (midiCc.isLocked(params[i]->paramID))
            kept.p[i] = (int16_t)value(i);
    }
    {
        juce::SpinLock::ScopedLockType lock(progLock);
        if (toEngine)
            pending = kept;
        live = kept;
    }
    if (toEngine) {
        pcProgram.store(-1);
        pcDone.store(pcSeq.load());
        pendingSet.store(true);
    }
    if (toHost) {
        for (int i = 0; i < NPATCH; i++) {
            if (!midiCc.isLocked(params[i]->paramID))
                params[i]->setValueNotifyingHost(params[i]->convertTo0to1((float)kept.p[i]));
        }
        if (!midiCc.isLocked(params[P_VCF_HPF]->paramID))
            params[P_VCF_HPF]->setValueNotifyingHost(0.0f);
    }
}

const Program &Am01Processor::storedProgram() const
{
    return program < NFACTORY ? FACTORY[program] : userPrograms[(size_t)(program - NFACTORY)];
}

void Am01Processor::setCurrentProgram(int index)
{
    if (index < 0 || index >= programCount())
        return;
    program = index;
    applyProgram(storedProgram(), true);
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

const juce::String Am01Processor::getProgramName(int index)
{
    if (index >= 0 && index < NFACTORY)
        return juce::String(FACTORY[index].name);
    if (index >= NFACTORY && index < programCount())
        return juce::String(userPrograms[(size_t)(index - NFACTORY)].name);
    return {};
}

juce::String Am01Processor::programName() const
{
    juce::SpinLock::ScopedLockType lock(progLock);
    return juce::String(live.name);
}

Program Am01Processor::currentProgram() const
{
    Program p;
    {
        juce::SpinLock::ScopedLockType lock(progLock);
        p = live;
    }
    for (int i = 0; i < NPATCH; i++)
        p.p[i] = (int16_t)value(i);
    return p;
}

bool Am01Processor::edited() const
{
    if (program < 0 || program >= programCount())
        return false;
    const Program &s = storedProgram();
    for (int i = 0; i < NPATCH; i++)
        if (value(i) != s.p[i])
            return true;
    return false;
}

juce::File Am01Processor::patchFolder() { return pdlg::docsOrAppData().getChildFile("OpenAM-01").getChildFile("Patches"); }

void Am01Processor::loadUserPrograms()
{
    std::vector<Program> progs;
    std::vector<juce::File> found;
    auto root = patchFolder();
    auto files = root.findChildFiles(juce::File::findFiles, true, "*.PRM;*.prm");
    files.sort();
    for (auto &f : files) {
        juce::MemoryBlock mb;
        if (f.getFileName().startsWith("._") || f.getSize() > 65536 || !f.loadFileAsData(mb))
            continue;
        Program p;
        std::snprintf(p.name, NAME_LEN, "%s", nameOf(f, root).substring(0, NAME_LEN - 1).toRawUTF8());
        if (prmParse((const char *)mb.getData(), mb.getSize(), p)) {
            progs.push_back(p);
            found.push_back(f);
        }
    }
    juce::SpinLock::ScopedLockType lock(progLock);
    userPrograms.swap(progs);
    userFiles.swap(found);
}

void Am01Processor::rescanUser()
{
    auto cur = getProgramName(program);
    loadUserPrograms();
    if (getProgramName(program) != cur)
        for (int i = programCount(); --i >= 0;)
            if (getProgramName(i) == cur) {
                program = i;
                break;
            }
    updateHostDisplay(ChangeDetails().withProgramChanged(true));
}

int Am01Processor::writeProgram(const juce::String &name)
{
    auto clean = juce::File::createLegalFileName(name.trim()).substring(0, NAME_LEN - 1);
    if (clean.isEmpty())
        return -1;
    auto folder = patchFolder();
    folder.createDirectory();
    auto file = folder.getChildFile(clean + ".PRM");
    if (!file.replaceWithText(juce::String(prmWrite(currentProgram())), false, false, "\n"))
        return -1;
    {
        juce::SpinLock::ScopedLockType lock(progLock);
        std::snprintf(live.name, NAME_LEN, "%s", clean.toRawUTF8());
    }
    loadUserPrograms();
    for (size_t i = 0; i < userFiles.size(); i++)
        if (userFiles[i] == file) {
            program = NFACTORY + (int)i;
            updateHostDisplay(ChangeDetails().withProgramChanged(true));
            return program;
        }
    return -1;
}

/* ------------------------------------------------------------------------------- the block --- */
bool Am01Processor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Am01Processor::prepareToPlay(double sampleRate, int)
{
    uiMidi.reset(sampleRate);
    engine.prepare(sampleRate);
    pcProgram.store(-1);
    pcDone.store(pcSeq.load());
    Program cur = currentProgram();                  /* (it takes the lock itself: not inside it) */
    {
        juce::SpinLock::ScopedLockType lock(progLock);
        pending = cur;
    }
    pendingSet.store(true);
    for (int i = NPATCH; i < NPARAM; i++)            /* (the performance controls: sent again below) */
        sent[i] = -1;
    lastGain = -1.0f;
}

void Am01Processor::reset()
{
    engine.panic();
    keyboardState.allNotesOff(0);
    if (pcSeq.load() != pcDone.load()) {
        pcProgram.store(-1);
        pcDone.store(pcSeq.load());
        Program cur = currentProgram();
        {
            juce::SpinLock::ScopedLockType lock(progLock);
            pending = cur;
        }
        pendingSet.store(true);
    }
    for (int i = 0; i < NPARAM; i++)
        sent[i] = -1;
    lastGain = -1.0f;
}

void Am01Processor::handleMidi(const juce::MidiMessage &m)
{
    if (m.isNoteOn())
        engine.noteOn(m.getNoteNumber());
    else if (m.isNoteOff())
        engine.noteOff(m.getNoteNumber());
    else if (m.isPitchWheel()) {
        const float bend = (float)(m.getPitchWheelValue() - 8192) / 8192.0f;
        engine.bend(bend);
        pitchBendNow.store(bend, std::memory_order_relaxed);
    } else if (m.isSustainPedalOn() || m.isSustainPedalOff())
        engine.sustain(m.isSustainPedalOn());
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        engine.allOff();
    else if (m.isProgramChange())
        programChange(m.getProgramChangeNumber());
    else if (m.isController()) {
        switch (m.getControllerNumber()) {
        case 0: bankMsb = m.getControllerValue(); break;
        case 32: bankLsb = m.getControllerValue(); break;
        case 1: {
            const float mw = (float)m.getControllerValue() / 127.0f;
            engine.modWheel(mw);
            modWheelNow.store(mw, std::memory_order_relaxed);
            break;
        }
        default: break;
        }
    }
}

void Am01Processor::programChange(int pc)
{
    const int index = (bankMsb * 128 + bankLsb) * 128 + pc;
    Program p;
    bool found = index < NFACTORY;
    if (found)
        p = FACTORY[index];
    else {
        juce::SpinLock::ScopedTryLockType lock(progLock);   /* (a user patch: only if the list is not being read in) */
        found = lock.isLocked() && index - NFACTORY < (int)userPrograms.size();
        if (found)
            p = userPrograms[(size_t)(index - NFACTORY)];
    }
    if (!found)
        return;
    for (int i = 0; i < NPATCH; i++) {
        if (midiCc.isLocked(params[i]->paramID))
            p.p[i] = (int16_t)value(i);
        else
            midiCc.clearOverride(params[i]->paramID);
    }
    engine.setPatch(p);                          /* the sound from this sample on */
    for (int i = 0; i < NPATCH; i++) {
        sent[i] = p.p[i];
        pcStale[i] = midiCc.isLocked(params[i]->paramID) ? (int16_t)-32768 : (int16_t)value(i);
    }
    if (midiCc.isLocked(params[P_VCF_HPF]->paramID)) {
        const int hpf = value(P_VCF_HPF);
        engine.setParam(P_VCF_HPF, hpf);
        sent[P_VCF_HPF] = (int16_t)hpf;
        pcStaleHpf = -32768;
    } else {
        midiCc.clearOverride(params[P_VCF_HPF]->paramID);
        sent[P_VCF_HPF] = 0;
        pcStaleHpf = (int16_t)value(P_VCF_HPF);
    }
    pcProgram.store(index);
    pcSeq.fetch_add(1);
}

void Am01Processor::timerCallback()
{
    const uint32_t seq = pcSeq.load();
    const int index = pcProgram.exchange(-1);
    if (index >= 0 && index < programCount()) {
        program = index;
        applyProgram(storedProgram(), true, false); /* engine already applied PC sample-accurately on audio thread */
        updateHostDisplay(ChangeDetails().withProgramChanged(true));
    }
    pcDone.store(seq);
}

void Am01Processor::sendParams()
{
    const bool pcWaiting = pcSeq.load() != pcDone.load();   /* (a program change the host has not caught up with) */
    for (int i = 0; i < NPARAM; i++) {
        int v = value(i);
        if (pcWaiting) {
            if (i < NPATCH && v == pcStale[i])
                continue;
            if (i == P_VCF_HPF && v == pcStaleHpf)
                continue;
            if (i < NPATCH)
                pcStale[i] = -32768;
            else if (i == P_VCF_HPF)
                pcStaleHpf = -32768;
        }
        if (v != sent[i]) {
            engine.setParam(i, v);
            sent[i] = (int16_t)v;
        }
    }
}

void Am01Processor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    float *L = buffer.getWritePointer(0), *R = buffer.getWritePointer(buffer.getNumChannels() > 1 ? 1 : 0);

    /* a whole patch (a program change, a project), a sequence, a KEY TRANSPOSE from the project */
    if (pendingSet.exchange(false)) {
        Program p;
        {
            juce::SpinLock::ScopedLockType lock(progLock);
            p = pending;
        }
        engine.setPatch(p);
        for (int i = 0; i < NPATCH; i++)
            sent[i] = p.p[i];
        if (midiCc.isLocked(params[P_VCF_HPF]->paramID)) {
            const int hpf = value(P_VCF_HPF);
            engine.setParam(P_VCF_HPF, hpf);
            sent[P_VCF_HPF] = (int16_t)hpf;
        } else {
            sent[P_VCF_HPF] = 0;
        }
    }
    if (seqPendingSet.exchange(false)) {
        juce::SpinLock::ScopedLockType lock(progLock);
        engine.setSeq(seqPending);
    }
    int kt = keyTransPending.exchange(-100);
    if (kt != -100)
        engine.setKeyTranspose(kt);
    sendParams();

    /* the panel's commands */
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead(fifo.getNumReady(), s1, n1, s2, n2);
        auto run = [&](const Command &c) {
            switch (c.c) {
            case C_LOAD: engine.seqLoad(c.v != 0); break;
            case C_REST: engine.seqRest(); break;
            case C_LEGATO: engine.seqLegato(); break;
            case C_KEY_TRANSPOSE:
                if (c.v < 0) {
                    engine.setKeyTranspose(0);
                    engine.armKeyTranspose(false);
                } else {
                    engine.armKeyTranspose(c.v != 0);
                }
                break;
            case C_PANIC:
                engine.panic();
                keyboardState.allNotesOff(0);
                break;
            default: break;
            }
        };
        for (int i = 0; i < n1; i++)
            run(cmds[(size_t)(s1 + i)]);
        for (int i = 0; i < n2; i++)
            run(cmds[(size_t)(s2 + i)]);
        fifo.finishedRead(n1 + n2);
    }

    /* the host's tempo and position */
    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    if (auto *ph = getPlayHead())
        if (auto pos = ph->getPosition()) {
            if (auto b = pos->getBpm())
                bpm = *b;
            playing = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition())
                ppq = *q;
        }
    engine.host(playing, ppq, bpm, sent[P_HOST_SYNC] != 0);

    uiMidi.removeNextBlockOfMessages(midi, n);
    keyboardState.processNextMidiBuffer(midi, 0, n, true);
    int done = 0;
    for (const auto meta : midi) {
        int at = juce::jlimit(0, n, meta.samplePosition);
        if (at > done) {
            engine.render(L + done, R + done, at - done);
            done = at;
        }
        auto m = meta.getMessage();
        handleMidi(m);
        if (m.isController() && midiCc.applyCc(m.getControllerNumber(), m.getControllerValue()))
            sendParams();                        /* (a mapped controller: the sound from this sample on) */
    }
    if (n > done)
        engine.render(L + done, R + done, n - done);

    /* for the editor and the project */
    voicesNow.store(engine.voicesSounding(), std::memory_order_relaxed);
    seqStepNow.store(engine.seqStep(), std::memory_order_relaxed);
    seqLengthNow.store(engine.seq().length, std::memory_order_relaxed);
    loadingNow.store(engine.seqLoading(), std::memory_order_relaxed);
    keyTransNow.store(engine.keyTranspose(), std::memory_order_relaxed);
    keyTransArmed.store(engine.keyTransposeArmed(), std::memory_order_relaxed);
    beatLed.store(engine.clockBeat(), std::memory_order_relaxed);
    bpmNow.store(engine.bpmNow(), std::memory_order_relaxed);
    lfoNow.store(engine.lfoValue(), std::memory_order_relaxed);
    {
        juce::SpinLock::ScopedTryLockType lock(progLock);
        if (lock.isLocked() && !seqPendingSet.load())
            seqLive = engine.seq();
    }

    float vol = midiCc.valueFor("volume");
    float gain = vol * vol * 2.0f;
    if (lastGain < 0.0f)
        lastGain = gain;
    for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); c++)
        buffer.applyGainRamp(c, 0, n, lastGain, gain);
    lastGain = gain;
    for (int c = 2; c < buffer.getNumChannels(); c++)
        buffer.clear(c, 0, n);
}

/* ------------------------------------------------------------------------------ state --- */
void Am01Processor::getStateInformation(juce::MemoryBlock &destData)
{
    auto state = apvts.copyState();
    state.setProperty("program", program, nullptr);
    state.setProperty("uiScale", (double)uiScale.load(), nullptr);
    state.setProperty("uiScaleSet", uiScaleSet.load(), nullptr);
    state.setProperty("keyTranspose", keyTransNow.load(), nullptr);
    midiCc.writeState(state);
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    auto *pg = xml->createNewChildElement("PATCH");
    pg->setAttribute("name", programName());
    pg->addTextElement(juce::String(prmWrite(currentProgram())));
    SeqData s;
    {
        juce::SpinLock::ScopedLockType lock(progLock);
        s = seqLive;
    }
    xml->createNewChildElement("SEQUENCE")->setAttribute("data", juce::MemoryBlock(&s, sizeof s).toBase64Encoding());
    copyXmlToBinary(*xml, destData);
}

void Am01Processor::setStateInformation(const void *data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts.state.getType()))
        return;
    Program p;
    bool hasPatch = false;
    if (auto *pg = xml->getChildByName("PATCH")) {
        std::snprintf(p.name, NAME_LEN, "%s", pg->getStringAttribute("name").substring(0, NAME_LEN - 1).toRawUTF8());
        auto text = pg->getAllSubText().toStdString();
        hasPatch = prmParse(text.data(), text.size(), p);
        xml->removeChildElement(pg, true);
    }
    if (auto *sq = xml->getChildByName("SEQUENCE")) {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding(sq->getStringAttribute("data")) && mb.getSize() == sizeof(SeqData)) {
            juce::SpinLock::ScopedLockType lock(progLock);
            std::memcpy(&seqPending, mb.getData(), sizeof(SeqData));
            seqLive = seqPending;
            seqPendingSet.store(true);
        }
        xml->removeChildElement(sq, true);
    }
    auto state = juce::ValueTree::fromXml(*xml);
    midiCc.restoreState(state);
    state.removeChild(state.getChildWithName("MidiCcMappings"), nullptr);
    state.removeChild(state.getChildWithName("LockedParams"), nullptr);
    program = juce::jlimit(0, juce::jmax(0, programCount() - 1), (int)state.getProperty("program", 0));
    uiScale = (float)(double)state.getProperty("uiScale", 0.75);
    uiScaleSet = (bool)state.getProperty("uiScaleSet", false);
    keyTransPending.store((int)state.getProperty("keyTranspose", 0));
    apvts.replaceState(state);
    if (hasPatch) {
        for (int i = 0; i < NPATCH; i++)             /* (the values came with the state; the name with the patch) */
            p.p[i] = (int16_t)value(i);
        applyProgram(p, false);
    }
}

juce::AudioProcessorEditor *Am01Processor::createEditor() { return new Am01Editor(*this); }

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Am01Processor(); }
