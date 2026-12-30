/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "PluginProcessor.h"
#include "PanelDialog.h"
#include "PluginEditor.h"
#include "Prm.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

using namespace am;

namespace
{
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

std::unique_ptr<juce::AudioParameterInt> makeIntParam(int p)
{
    const ParamDef &d = PARAMS[p];
    auto fmt = [p](int v) {
        char t[32];
        paramText(p, v, t, sizeof t);
        return juce::String(t);
    };
    return std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID{d.id, 1}, d.name, d.lo, d.hi, d.def,
        juce::AudioParameterIntAttributes()
            .withStringFromValueFunction([fmt](int v, int) { return fmt(v); })
            .withValueFromStringFunction([lo = d.lo, hi = d.hi, def = d.def, fmt](const juce::String &s) {
                return MidiCcMapping::parseFormattedIntParam(lo, hi, def, fmt, s);
            }));
}
} // namespace

/* ------------------------------------------------------------------------------- parameters --- */
juce::AudioProcessorValueTreeState::ParameterLayout Am01Processor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto addGroup = [&](const char *id, const char *name, int fromP, int toP) {
        auto grp = std::make_unique<juce::AudioProcessorParameterGroup>(id, name, " | ");
        for (int p = fromP; p <= toP; ++p)
            grp->addChild(makeIntParam(p));
        layout.add(std::move(grp));
    };

    addGroup("grp_lfo", "LFO", P_LFO_RATE, P_LFO_WAVE);
    addGroup("grp_vco", "VCO", P_VCO_MOD, P_VCO_PWM_SRC);
    addGroup("grp_mix", "Source Mixer", P_MIX_PULSE, P_MIX_NOISE);
    addGroup("grp_vcf", "VCF", P_VCF_FREQ, P_VCF_KYBD);
    addGroup("grp_env", "VCA & ENV", P_VCA_MODE, P_ENV_R);
    addGroup("grp_play", "Performance", P_ASSIGN, P_SHIFT4);
    addGroup("grp_arp", "Arp, Sequencer & System", P_ARP, P_VCF_HPF);

    auto masterGrp = std::make_unique<juce::AudioProcessorParameterGroup>("grp_master", "Master", " | ");
    masterGrp->addChild(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"volume", 1}, "Volume", juce::NormalisableRange<float>(0.0f, 1.0f), 0.7f,
        juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([](float v, int) {
                if (v <= 0.0001f)
                    return juce::String("-inf");
                const float db = 20.0f * std::log10(v * v * 2.0f);
                return juce::String(std::abs(db) < 0.05f ? 0.0f : db, 1) + " dB";
            })
            .withValueFromStringFunction([](const juce::String &s) {
                const auto t = s.trim();
                if (t.startsWithIgnoreCase("-inf"))
                    return 0.0f;
                const double db = static_cast<double>(t.getFloatValue());
                if (db <= -140.0)
                    return 0.0f;
                return juce::jlimit(0.0f, 1.0f, static_cast<float>(std::sqrt(0.5 * std::pow(10.0, db / 20.0))));
            })));
    layout.add(std::move(masterGrp));
    return layout;
}

Am01Processor::Am01Processor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "AM01", createLayout())
{
    for (int p = 0; p < NPARAM; p++) {
        params[p] = apvts.getParameter(PARAMS[p].id);
        raw[p] = apvts.getRawParameterValue(PARAMS[p].id);
        ccEntries_[p] = midiCc.findEntry(raw[p]);
    }
    ccVolume_ = midiCc.findEntry("volume");
    midiCc.setOverrideClearedHook([](void *ctx, const juce::RangedAudioParameter *param) noexcept {
        auto *self = static_cast<Am01Processor *>(ctx);
        if (param == nullptr || (self->ccVolume_ != nullptr && param == &self->ccVolume_->parameter))
            self->ccVolScale_.store(1.0f, std::memory_order_relaxed);
    }, this);
    (void)suite::StandaloneAudioBridge::instance();
    extendedSettings_.qwertyCaptureEnabled = (wrapperType == wrapperType_Standalone);
    extendedSettings_.rt.vintageDrift = 0.5f; // maps 0.5 -> 1.0x calibrated hardware drift
    if (wrapperType != wrapperType_Undefined)
        extendedSettings_.loadDefaults("OpenAM-01");

    SeqData initSeq{};
    seqClear(initSeq);
    seqOut_.publish(initSeq);
    loadUserPrograms();
    applyProgram(FACTORY[0], true);
    if (wrapperType != wrapperType_Undefined)
        patchManager_.loadDatabase();
    refreshPatchBanks();
    publishRtSettings();
    publishTuningTable();

    const auto seed = capturePatchSnapshot();
    undoMgr_.reset(seed);
    abSlots_.captureCurrentIntoActive(seed);

    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz(30);
    lastSession_.initialize();
    syncLatencyIfNeeded();
}

Am01Processor::~Am01Processor()
{
    stopTimer();
    lastSession_.shutdown();
}

int Am01Processor::value(int p) const { return (int)std::lround(MidiCcMapping::valueForEntry(ccEntries_[p])); }
void Am01Processor::setValue(int p, int v)
{
    auto *q = params[p];
    v = juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, v);
    q->beginChangeGesture();
    q->setValueNotifyingHost(q->convertTo0to1((float)v));
    q->endChangeGesture();
    recordUndoCheckpoint({});
}

void Am01Processor::command(Cmd c, int v)
{
    cmdQueue_.push({(int)c, v});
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
        std::lock_guard<std::mutex> lock(liveMutex_);
        live = kept;
    }
    if (toEngine) {
        pcProgram.store(-1, std::memory_order_relaxed);
        pcDone.store(pcSeq.load(std::memory_order_acquire), std::memory_order_release);
        patchQueue_.push(kept);
    }
    if (toHost) {
        for (int i = 0; i < NPATCH; i++) {
            if (!midiCc.isLocked(params[i]->paramID))
                params[i]->setValueNotifyingHost(params[i]->convertTo0to1((float)kept.p[i]));
        }
        if (!midiCc.isLocked(params[P_VCF_HPF]->paramID))
            params[P_VCF_HPF]->setValueNotifyingHost(0.0f);
    }
    lastSession_.markDirty();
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
    if (!applyingSnapshot_)
        recordUndoCheckpoint("Program");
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
    std::lock_guard<std::mutex> lock(liveMutex_);
    return juce::String(live.name);
}

Program Am01Processor::currentProgram() const
{
    Program p;
    {
        std::lock_guard<std::mutex> lock(liveMutex_);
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

void Am01Processor::publishUserBankSnapshot()
{
    UserBankSnapshot snap;
    snap.count = std::min((int)userPrograms.size(), UserBankSnapshot::kMaxUserPatches);
    for (int i = 0; i < snap.count; ++i)
        snap.progs[(size_t)i] = userPrograms[(size_t)i];
    userBankSnap_.publish(snap);
}

void Am01Processor::loadUserPrograms()
{
    std::vector<Program> progs;
    std::vector<juce::File> found;
    auto root = patchFolder();
    const auto zipCache = patchManager_.zipCacheDirectory();
    const auto files = suite::PatchBankManager::collectPatchFiles(root, ".prm", zipCache, true);
    for (const auto &f : files) {
        juce::MemoryBlock mb;
        if (f.getFileName().startsWith("._") || f.getSize() > 65536 || !f.loadFileAsData(mb))
            continue;
        Program p;
        const bool fromZip = (zipCache != juce::File() && f.isAChildOf(zipCache));
        std::snprintf(p.name, NAME_LEN, "%s",
                      nameOf(f, fromZip ? f.getParentDirectory() : root).substring(0, NAME_LEN - 1).toRawUTF8());
        if (prmParse((const char *)mb.getData(), mb.getSize(), p)) {
            progs.push_back(p);
            found.push_back(f);
        }
    }
    userPrograms.swap(progs);
    userFiles.swap(found);
    publishUserBankSnapshot();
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
    refreshPatchBanks();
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
        std::lock_guard<std::mutex> lock(liveMutex_);
        std::snprintf(live.name, NAME_LEN, "%s", clean.toRawUTF8());
    }
    loadUserPrograms();
    refreshPatchBanks();
    for (size_t i = 0; i < userFiles.size(); i++)
        if (userFiles[i] == file) {
            program = NFACTORY + (int)i;
            updateHostDisplay(ChangeDetails().withProgramChanged(true));
            lastSession_.markDirty();
            return program;
        }
    return -1;
}

/* ----------------------------------------------------------- commercial suite & tuning --- */
void Am01Processor::publishRtSettings()
{
    rtSettingsBuf_.publish(extendedSettings_.rt);
    auto *mm = juce::MessageManager::getInstanceWithoutCreating();
    if (mm == nullptr || mm->isThisTheMessageThread())
        syncLatencyIfNeeded();
}

void Am01Processor::publishTuningTable()
{
    TuningCentsPod pod{};
    const double a4Cents = 1200.0 * std::log2(std::clamp(extendedSettings_.rt.masterTuneA4Hz, 415.0, 466.0) / 440.0);
    pod.masterCents = static_cast<float>(a4Cents + extendedSettings_.rt.masterTuneCents);
    for (int n = 0; n < 128; ++n) {
        const double hz = tuningTable_.noteToHz(n, &mtsClient_);
        // The engine adds masterCents, so the offsets start from the master-tuned A4.
        const double eqHz = 440.0 * std::pow(2.0, ((static_cast<double>(n) - 69.0) * 100.0 + pod.masterCents) / 1200.0);
        pod.cents[(size_t)n] = static_cast<float>(1200.0 * std::log2(std::max(1e-6, hz / eqHz)));
    }
    tuningBuf_.publish(pod);
}

void Am01Processor::syncLatencyIfNeeded()
{
    const auto mode = static_cast<suite::SafetyLimiter::Mode>(
        std::clamp(extendedSettings_.rt.limiterMode, 0, 3));
    const int desired = (mode == suite::SafetyLimiter::Mode::Lookahead && !extendedSettings_.rt.zeroLatencyMode)
                            ? suite::SafetyLimiter::kLookaheadSamples
                            : 0;
    if (desired == reportedLatency_)
        return;
    reportedLatency_ = desired;
    setLatencySamples(desired);
}

void Am01Processor::applyExtendedSettings(const suite::ExtendedSettings &s)
{
    extendedSettings_ = s;
    if (!tuningTable_.isCustomLoaded())
        tuningTable_.resetTo12Tet(s.rt.masterTuneA4Hz, s.rt.masterTuneCents);
    publishRtSettings();
    publishTuningTable();
    lastSession_.markDirty();
}

bool Am01Processor::loadScalaFiles(const juce::File &scl, const juce::File &kbm)
{
    if (!scl.existsAsFile())
        return false;
    const std::string sclText = scl.loadFileAsString().toStdString();
    const std::string kbmText = kbm.existsAsFile() ? kbm.loadFileAsString().toStdString() : std::string{};
    if (!tuningTable_.loadSclText(sclText, kbmText))
        return false;
    extendedSettings_.sclFilePath = scl.getFullPathName();
    extendedSettings_.kbmFilePath = kbm.existsAsFile() ? kbm.getFullPathName() : juce::String{};
    publishTuningTable();
    lastSession_.markDirty();
    return true;
}

bool Am01Processor::loadTunFile(const juce::File &tun)
{
    if (!tun.existsAsFile())
        return false;
    if (!tuningTable_.loadTunText(tun.loadFileAsString().toStdString()))
        return false;
    extendedSettings_.tunFilePath = tun.getFullPathName();
    publishTuningTable();
    lastSession_.markDirty();
    return true;
}

void Am01Processor::resetMicrotuning()
{
    tuningTable_.resetTo12Tet(extendedSettings_.rt.masterTuneA4Hz, extendedSettings_.rt.masterTuneCents);
    extendedSettings_.sclFilePath.clear();
    extendedSettings_.kbmFilePath.clear();
    extendedSettings_.tunFilePath.clear();
    publishTuningTable();
    lastSession_.markDirty();
}

void Am01Processor::refreshPatchBanks()
{
    std::vector<suite::BankRecord> banks;
    suite::BankRecord factoryBank;
    factoryBank.id = "factory";
    factoryBank.name = "Alan M SH-01A";
    factoryBank.kind = suite::BankKind::Factory;
    factoryBank.readOnly = true;
    factoryBank.originalIndex = 0;

    for (int i = 0; i < NFACTORY; ++i) {
        suite::PatchRecord rec;
        rec.uri = "factory::" + juce::String(i);
        rec.bankId = factoryBank.id;
        rec.bankIndex = 0;
        rec.slotIndex = i;
        rec.name = FACTORY[i].name;
        rec.nativeCategory = (FACTORY[i].p[P_ASSIGN] == AS_POLY) ? "Poly"
                           : (FACTORY[i].p[P_ASSIGN] == AS_UNISON) ? "Unison"
                           : (FACTORY[i].p[P_ASSIGN] == AS_CHORD) ? "Chord" : "Mono";
        rec.stdCategory = suite::mapNativeCategoryToStandard(rec.nativeCategory, rec.name);
        rec.contentHash = suite::fnv1a64(FACTORY[i].p, sizeof(FACTORY[i].p));
        rec.readOnly = true;
        factoryBank.patches.push_back(std::move(rec));
    }
    banks.push_back(std::move(factoryBank));

    // Group user patches by folder under patchFolder()
    const auto root = patchFolder();
    suite::BankRecord userRoot;
    userRoot.id = "user_root";
    userRoot.name = "User Patches";
    userRoot.kind = suite::BankKind::User;
    userRoot.readOnly = false;
    userRoot.originalIndex = 1;
    userRoot.folderPath = root;

    const auto zipCache = patchManager_.zipCacheDirectory();
    std::map<juce::String, suite::BankRecord> subBanks;
    for (size_t i = 0; i < userPrograms.size() && i < userFiles.size(); ++i) {
        const auto &f = userFiles[i];
        const auto parent = f.getParentDirectory();
        const bool fromZip = (zipCache != juce::File() && f.isAChildOf(zipCache));
        suite::PatchRecord rec;
        rec.name = userPrograms[i].name;
        rec.slotIndex = NFACTORY + (int)i;
        rec.nativeCategory = (userPrograms[i].p[P_ASSIGN] == AS_POLY) ? "Poly" : "Mono";
        rec.stdCategory = suite::mapNativeCategoryToStandard(rec.nativeCategory, rec.name);
        rec.contentHash = suite::fnv1a64(userPrograms[i].p, sizeof(userPrograms[i].p));
        rec.readOnly = fromZip;
        rec.sourceFile = f;

        if (fromZip) {
            const auto bid = juce::String("user_zip");
            auto &b = subBanks[bid];
            if (b.id.isEmpty()) {
                b.id = bid;
                b.name = "ZIP Archives";
                b.kind = suite::BankKind::User;
                b.readOnly = true;
                b.folderPath = zipCache;
            }
            rec.bankId = bid;
            rec.uri = bid + "::" + juce::String((int)i) + "::" + f.getFileNameWithoutExtension();
            b.patches.push_back(std::move(rec));
        } else if (parent == root) {
            rec.bankId = userRoot.id;
            rec.bankIndex = 1;
            rec.uri = "user_root::" + f.getFileNameWithoutExtension();
            userRoot.patches.push_back(std::move(rec));
        } else {
            const auto folderName = parent.getFileName();
            const auto bid = "user_" + folderName;
            auto &b = subBanks[bid];
            if (b.id.isEmpty()) {
                b.id = bid;
                b.name = folderName;
                b.kind = suite::BankKind::User;
                b.readOnly = false;
                b.folderPath = parent;
            }
            rec.bankId = bid;
            rec.uri = bid + "::" + f.getFileNameWithoutExtension();
            b.patches.push_back(std::move(rec));
        }
    }
    banks.push_back(std::move(userRoot));

    if (root.isDirectory()) {
        for (const auto &dir : root.findChildFiles(juce::File::findDirectories, false)) {
            const auto bid = "user_" + dir.getFileName();
            if (subBanks.find(bid) == subBanks.end()) {
                suite::BankRecord empty;
                empty.id = bid;
                empty.name = dir.getFileName();
                empty.kind = suite::BankKind::User;
                empty.readOnly = false;
                empty.folderPath = dir;
                subBanks[bid] = std::move(empty);
            }
        }
    }
    int idx = 2;
    for (auto &kv : subBanks) {
        kv.second.originalIndex = idx++;
        banks.push_back(std::move(kv.second));
    }
    for (const auto &src : patchManager_.externalSources()) {
        if (!src.enabled)
            continue;
        const juce::File target(src.path);
        if (!target.exists())
            continue;
        suite::BankRecord extBank;
        extBank.id = "ext_" + src.id;
        extBank.name = target.getFileNameWithoutExtension();
        extBank.kind = suite::BankKind::User;
        extBank.readOnly = true;
        extBank.originalIndex = idx++;
        extBank.folderPath = target;
        const auto files = suite::PatchBankManager::collectPatchFiles(target, ".prm", zipCache, true);
        int slot = 0;
        for (const auto &f : files) {
            juce::MemoryBlock mb;
            if (f.getFileName().startsWith("._") || f.getSize() > 65536 || !f.loadFileAsData(mb))
                continue;
            Program p;
            std::snprintf(p.name, NAME_LEN, "%s", f.getFileNameWithoutExtension().substring(0, NAME_LEN - 1).toRawUTF8());
            if (!prmParse((const char *)mb.getData(), mb.getSize(), p))
                continue;
            suite::PatchRecord rec;
            rec.uri = extBank.id + "::" + juce::String(slot++) + "::" + f.getFileNameWithoutExtension();
            rec.bankId = extBank.id;
            rec.bankIndex = extBank.originalIndex;
            rec.slotIndex = -1;
            rec.name = p.name;
            rec.nativeCategory = (p.p[P_ASSIGN] == AS_POLY) ? "Poly" : "Mono";
            rec.stdCategory = suite::mapNativeCategoryToStandard(rec.nativeCategory, rec.name);
            rec.contentHash = suite::fnv1a64(p.p, sizeof(p.p));
            rec.readOnly = true;
            rec.sourceFile = f;
            extBank.patches.push_back(std::move(rec));
        }
        banks.push_back(std::move(extBank));
    }
    patchManager_.setBanks(std::move(banks));
}

bool Am01Processor::loadPatchRecord(const suite::PatchRecord &rec)
{
    if (rec.bankId == "factory" && rec.slotIndex >= 0 && rec.slotIndex < NFACTORY) {
        setCurrentProgram(rec.slotIndex);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.slotIndex >= NFACTORY && rec.slotIndex < programCount()) {
        setCurrentProgram(rec.slotIndex);
        patchManager_.recordRecent(rec.uri);
        return true;
    }
    if (rec.sourceFile.existsAsFile()) {
        const bool ok = importPatchFile(rec.sourceFile);
        if (ok)
            patchManager_.recordRecent(rec.uri);
        return ok;
    }
    return false;
}

bool Am01Processor::importPatchFile(const juce::File &file)
{
    if (!file.existsAsFile())
        return false;
    const auto ext = file.getFileExtension().toLowerCase();
    if (ext == ".scl")
        return loadScalaFiles(file);
    if (ext == ".kbm")
        return loadScalaFiles(juce::File(extendedSettings_.sclFilePath), file);
    if (ext == ".tun")
        return loadTunFile(file);
    if (ext == ".zip") {
        std::vector<juce::File> extracted;
        const auto dest = patchFolder().getChildFile(file.getFileNameWithoutExtension());
        if (!suite::PatchBankManager::extractZipToFolder(file, dest, extracted))
            return false;
        rescanUser();
        return true;
    }
    if (ext == ".fxp") {
        juce::String name;
        juce::MemoryBlock chunk;
        if (!suite::PatchBankManager::readFxpChunk(file, name, chunk))
            return false;
        return applyPatchSnapshot(chunk);
    }
    juce::MemoryBlock mb;
    if (!file.loadFileAsData(mb) || mb.getSize() == 0)
        return false;
    Program p;
    std::snprintf(p.name, NAME_LEN, "%s", file.getFileNameWithoutExtension().substring(0, NAME_LEN - 1).toRawUTF8());
    if (!prmParse((const char *)mb.getData(), mb.getSize(), p))
        return false;
    applyProgram(p, true);
    recordUndoCheckpoint("Import PRM");
    return true;
}

bool Am01Processor::exportCurrentPatchPrm(const juce::File &destPrm)
{
    destPrm.getParentDirectory().createDirectory();
    return destPrm.replaceWithText(juce::String(prmWrite(currentProgram())), false, false, "\n");
}

bool Am01Processor::exportPatchPackZip(const juce::File &destZip)
{
    std::vector<juce::File> files = userFiles;
    if (patchManager_.databaseFile().existsAsFile())
        files.push_back(patchManager_.databaseFile());
    if (files.empty()) {
        const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile(juce::File::createLegalFileName(programName()) + ".PRM");
        exportCurrentPatchPrm(tmp);
        files.push_back(tmp);
        const bool ok = suite::PatchBankManager::exportFilesToZip(destZip, files);
        tmp.deleteFile();
        return ok;
    }
    return suite::PatchBankManager::exportFilesToZip(destZip, files);
}

bool Am01Processor::createUserBank(const juce::String &name)
{
    const auto clean = juce::File::createLegalFileName(name.trim());
    if (clean.isEmpty())
        return false;
    if (!patchFolder().getChildFile(clean).createDirectory())
        return false;
    refreshPatchBanks();
    return true;
}

bool Am01Processor::renameUserBank(const juce::String &bankId, const juce::String &newName)
{
    const auto clean = juce::File::createLegalFileName(newName.trim());
    if (clean.isEmpty() || bankId == "factory" || bankId == "user_root")
        return false;
    for (const auto &b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory())
            continue;
        const auto dst = b.folderPath.getSiblingFile(clean);
        if (dst.exists() || !b.folderPath.moveFileTo(dst))
            return false;
        rescanUser();
        return true;
    }
    return false;
}

bool Am01Processor::duplicateUserBank(const juce::String &bankId)
{
    if (bankId == "factory")
        return false;
    for (const auto &b : patchManager_.banks()) {
        if (b.id != bankId || !b.folderPath.isDirectory())
            continue;
        const auto dst = patchFolder().getNonexistentChildFile(b.name + " Copy", "");
        if (!b.folderPath.copyDirectoryTo(dst))
            return false;
        rescanUser();
        return true;
    }
    return false;
}

bool Am01Processor::deleteUserBank(const juce::String &bankId)
{
    if (bankId == "factory" || bankId == "user_root")
        return false;
    for (const auto &b : patchManager_.banks()) {
        if (b.id != bankId || b.readOnly || !b.folderPath.isDirectory())
            continue;
        if (!b.folderPath.deleteRecursively())
            return false;
        rescanUser();
        return true;
    }
    return false;
}

void Am01Processor::initPatch()
{
    Program p;
    programInit(p);
    std::snprintf(p.name, NAME_LEN, "Init");
    applyProgram(p, true);
    recordUndoCheckpoint("Init Patch");
}

void Am01Processor::revertPatch()
{
    if (program >= 0 && program < programCount()) {
        applyProgram(storedProgram(), true);
        recordUndoCheckpoint("Revert Patch");
    }
}

void Am01Processor::mutatePatch(float amount01)
{
    suite::PatchBankManager::mutateApvtsParameters(
        apvts, amount01,
        [this](const juce::String &id) { return midiCc.isLocked(id); },
        [](const juce::String &id) {
            return id == "volume" || id == "host_sync" || id == "quality" || id == "voices"
                || id == "arp" || id == "seq_play" || id == "tempo";
        },
        static_cast<uint32_t>(juce::Time::getHighResolutionTicks()));
    recordUndoCheckpoint("Mutate");
}

void Am01Processor::copyPatchClipboard() { patchClipboard_ = capturePatchSnapshot(); }
bool Am01Processor::pastePatchClipboard()
{
    if (patchClipboard_.getSize() == 0)
        return false;
    const bool ok = applyPatchSnapshot(patchClipboard_, true);
    if (ok)
        recordUndoCheckpoint("Paste Patch");
    return ok;
}

void Am01Processor::triggerAutoAudition() { command(C_AUDITION, 48); }
void Am01Processor::stopAutoAudition() { command(C_STOP_AUDITION); }

juce::MemoryBlock Am01Processor::capturePatchSnapshot()
{
    auto state = apvts.copyState();
    state.setProperty("program", program, nullptr);
    state.setProperty("patchName", programName(), nullptr);
    juce::MemoryBlock mb;
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, mb);
    return mb;
}

bool Am01Processor::applyPatchSnapshot(const juce::MemoryBlock &mb, bool preserveLocked)
{
    if (mb.getSize() == 0)
        return false;
    auto xml = getXmlFromBinary(mb.getData(), (int)mb.getSize());
    if (xml == nullptr || !xml->hasTagName(apvts.state.getType()))
        return false;
    auto state = juce::ValueTree::fromXml(*xml);
    std::vector<std::pair<juce::RangedAudioParameter *, float>> preserved;
    if (preserveLocked) {
        const bool lockMaster = extendedSettings_.rt.lockMasterSection;
        for (auto *p : getParameters()) {
            if (auto *ranged = dynamic_cast<juce::RangedAudioParameter *>(p)) {
                const auto id = ranged->getParameterID();
                if (midiCc.isLocked(id) || (lockMaster && id == "volume"))
                    preserved.emplace_back(ranged, ranged->getValue());
            }
        }
    }
    applyingSnapshot_ = true;
    program = juce::jlimit(0, juce::jmax(0, programCount() - 1), (int)state.getProperty("program", program));
    const juce::String name = state.getProperty("patchName", programName()).toString();
    apvts.replaceState(state);
    for (const auto &[ranged, val] : preserved)
        ranged->setValueNotifyingHost(val);
    Program p = currentProgram();
    std::snprintf(p.name, NAME_LEN, "%s", name.substring(0, NAME_LEN - 1).toRawUTF8());
    applyProgram(p, false);
    applyingSnapshot_ = false;
    lastSession_.markDirty();
    return true;
}

void Am01Processor::recordUndoCheckpoint(const juce::String &label)
{
    if (applyingSnapshot_)
        return;
    undoMgr_.pushSnapshot(capturePatchSnapshot(), label);
}

bool Am01Processor::undo()
{
    juce::MemoryBlock snap;
    if (!undoMgr_.undo(snap))
        return false;
    return applyPatchSnapshot(snap);
}

bool Am01Processor::redo()
{
    juce::MemoryBlock snap;
    if (!undoMgr_.redo(snap))
        return false;
    return applyPatchSnapshot(snap);
}

void Am01Processor::selectAbSlot(int slot)
{
    abSlots_.selectSlot(
        slot,
        [this] { return capturePatchSnapshot(); },
        [this](const juce::MemoryBlock &mb) { applyPatchSnapshot(mb); });
}

void Am01Processor::copyAbSlot()
{
    abSlots_.copyActiveToOther([this] { return capturePatchSnapshot(); });
}

juce::File Am01Processor::renderPreviewWav()
{
    constexpr double sr = 44100.0;
    constexpr int totalSamples = 44100 * 2;
    auto offlinePtr = std::make_unique<am::Engine>();
    auto &offline = *offlinePtr;
    offline.prepare(sr);
    const auto &rt = extendedSettings_.rt;
    offline.setAnalogUnison(rt.unisonModel, rt.unisonVintage, rt.unisonBody);
    if (rt.unisonModel) {
        offline.setVintageDriftScale(rt.vintageDrift * 2.0f);
        offline.setStereoVoiceSpread(rt.voiceSpread);
    }
    offline.setPatch(currentProgram());
    for (int i = NPATCH; i < NPARAM; ++i)
        offline.setParam(i, value(i));
    juce::AudioBuffer<float> buf(2, totalSamples);
    buf.clear();
    offline.noteOn(48, 0.9f, 1);
    offline.render(buf.getWritePointer(0), buf.getWritePointer(1), 44100);
    offline.noteOff(48, 1);
    offline.render(buf.getWritePointer(0) + 44100, buf.getWritePointer(1) + 44100, 44100);

    float vol = midiCc.valueFor("volume");
    buf.applyGain(vol * vol * 2.0f);
    return suite::WavDragButton::writeTempWav("OpenAM-01-" + programName(), buf, sr);
}

juce::File Am01Processor::renderArpSeqMidiFile()
{
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote(480);
    juce::MidiMessageSequence seq;
    const SeqData sq = seqOut_.read();
    const int stepTicks = 120; // 1/16th default
    if (sq.length > 0) {
        for (int i = 0; i < sq.length; ++i) {
            if (sq.kind[i] == SK_REST)
                continue;
            const double start = (double)i * stepTicks;
            const double dur = (i + 1 < sq.length && sq.kind[i + 1] == SK_LEGATO) ? stepTicks * 1.05 : stepTicks * 0.85;
            seq.addEvent(juce::MidiMessage::noteOn(1, (int)sq.note[i], (juce::uint8)100), start);
            seq.addEvent(juce::MidiMessage::noteOff(1, (int)sq.note[i]), start + dur);
        }
    } else {
        // Export an arpeggiator chord pattern based on current Arp mode
        const int baseNotes[4] = {48, 52, 55, 60};
        for (int i = 0; i < 16; ++i) {
            const int idx = (value(P_ARP) == ARP_DOWN) ? (3 - (i % 4)) : (i % 4);
            const int oct = (value(P_ARP_RANGE) && ((i / 4) & 1)) ? 12 : 0;
            const int note = baseNotes[idx] + oct;
            seq.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8)100), (double)i * stepTicks);
            seq.addEvent(juce::MidiMessage::noteOff(1, note), (double)i * stepTicks + stepTicks * 0.8);
        }
    }
    const double bpm = std::clamp(static_cast<double>(value(P_TEMPO)), 30.0, 300.0);
    seq.addEvent(juce::MidiMessage::tempoMetaEvent(static_cast<int>(std::lround(60000000.0 / bpm))), 0.0);
    seq.sort();
    seq.updateMatchedPairs();
    mf.addTrack(seq);

    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OpenAM-01-clips");
    dir.createDirectory();
    const auto dest = dir.getChildFile("OpenAM-01-pattern-" + juce::String(juce::Time::currentTimeMillis()) + ".mid");
    if (dest.existsAsFile())
        dest.deleteFile();
    if (auto out = dest.createOutputStream()) {
        out->setPosition(0);
        out->truncate();
        if (mf.writeTo(*out))
            return dest;
    }
    return {};
}

/* ------------------------------------------------------------------------------- the block --- */
bool Am01Processor::isBusesLayoutSupported(const BusesLayout &layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void Am01Processor::prepareToPlay(double sampleRate, int)
{
    preparedRate_ = sampleRate;
    uiMidi.reset(sampleRate);
    engine.prepare(sampleRate);
    postFx_.prepare(sampleRate);
    safetyLimiter_.prepare(sampleRate);
    pcProgram.store(-1, std::memory_order_relaxed);
    pcDone.store(pcSeq.load(std::memory_order_acquire), std::memory_order_release);
    patchQueue_.push(currentProgram());
    for (int i = NPATCH; i < NPARAM; i++)
        sent[i] = -1;
    masterGain_.prepare(preparedRate_, 0.005f);
    ccVolScale_ = 1.0f;
    ccExprScale_ = 1.0f;
    syncLatencyIfNeeded();
}

void Am01Processor::reset()
{
    engine.panic();
    postFx_.reset();
    safetyLimiter_.reset();
    keyboardState.reset();
    ccVolScale_ = 1.0f;
    ccExprScale_ = 1.0f;
    if (pcSeq.load(std::memory_order_acquire) != pcDone.load(std::memory_order_acquire)) {
        pcProgram.store(-1, std::memory_order_relaxed);
        pcDone.store(pcSeq.load(std::memory_order_acquire), std::memory_order_release);
        patchQueue_.push(currentProgram());
    }
    for (int i = 0; i < NPARAM; i++)
        sent[i] = -1;
    masterGain_.prepare(preparedRate_, 0.005f);
}

void Am01Processor::handleMidi(const juce::MidiMessage &m, bool ccConsumed)
{
    const int ch = m.getChannel();
    const bool mpeMember = audioRt_.mpeEnabled && ((audioRt_.mpeLowerZone && ch >= 2 && ch <= 1 + audioRt_.mpeMemberChannels)
                                                   || (!audioRt_.mpeLowerZone && ch <= 15 && ch >= 16 - audioRt_.mpeMemberChannels));
    if (m.isNoteOn()) {
        int note = m.getNoteNumber();
        const auto st = static_cast<suite::ScaleLockType>(audioRt_.scaleLockType);
        if (st != suite::ScaleLockType::Off)
            note = suite::applyScaleLock(note, audioRt_.scaleLockRoot, st);
        const float vel = suite::shapeCurve01(m.getFloatVelocity(), audioRt_.velocityCurve);
        engine.noteOn(note, vel, ch);
        return;
    }
    if (m.isNoteOff()) {
        int note = m.getNoteNumber();
        const auto st = static_cast<suite::ScaleLockType>(audioRt_.scaleLockType);
        if (st != suite::ScaleLockType::Off)
            note = suite::applyScaleLock(note, audioRt_.scaleLockRoot, st);
        engine.noteOff(note, ch);
        return;
    }
    if (m.isPitchWheel()) {
        const float bend = (float)(m.getPitchWheelValue() - 8192) / 8192.0f;
        if (mpeMember) {
            engine.mpePitchBend(ch, bend);
        } else {
            engine.bend(bend);
            pitchBendNow.store(bend, std::memory_order_relaxed);
        }
        return;
    }
    if (m.isChannelPressure()) {
        const float p = suite::shapeCurve01((float)m.getChannelPressureValue() / 127.0f, audioRt_.aftertouchCurve);
        if (mpeMember)
            engine.mpePressure(ch, p);
        else
            engine.channelPressure(p);
        return;
    }
    if (m.isAftertouch()) {
        const float p = suite::shapeCurve01((float)m.getAfterTouchValue() / 127.0f, audioRt_.aftertouchCurve);
        engine.polyAftertouch(m.getNoteNumber(), p);
        return;
    }
    if (m.isProgramChange()) {
        if (!audioRt_.ignoreProgramChange)
            programChange(m.getProgramChangeNumber());
        return;
    }
    if (!m.isController())
        return;

    const int cc = m.getControllerNumber();
    const int val = m.getControllerValue();
    if (cc == 120) {
        engine.panic();
        keyboardState.reset();
        return;
    }
    if (cc == 123) {
        engine.allOff();
        return;
    }
    if (cc == 121) {
        engine.resetControllers();
        ccVolScale_ = 1.0f;
        ccExprScale_ = 1.0f;
        pitchBendNow.store(0.0f, std::memory_order_relaxed);
        modWheelNow.store(0.0f, std::memory_order_relaxed);
        midiCc.clearPerformance();
        sendParams();
        return;
    }
    if (ccConsumed)
        return;
    if (cc == 0) { bankMsb = val; return; }
    if (cc == 32) { bankLsb = val; return; }

    if (cc == 64) {
        const bool down = audioRt_.sustainInverted ? (val < 64) : (val >= 64);
        engine.sustain(down);
        return;
    }
    if (cc == 1) {
        const float mw = (float)val / 127.0f;
        engine.modWheel(mw);
        modWheelNow.store(mw, std::memory_order_relaxed);
        return;
    }
    if (cc == 7) {
        ccVolScale_ = (float)val / 127.0f;
        return;
    }
    if (cc == 11) {
        ccExprScale_ = (float)val / 127.0f;
        return;
    }
    if (cc == 74 && mpeMember) {
        engine.mpeSlide(ch, (float)val / 127.0f);
    }
}

void Am01Processor::programChange(int pc)
{
    const int index = (bankMsb * 128 + bankLsb) * 128 + pc;
    Program p;
    bool found = index >= 0 && index < NFACTORY;
    if (found) {
        p = FACTORY[index];
    } else if (index >= NFACTORY) {
        const auto &snap = userBankSnap_.read();
        const int uIdx = index - NFACTORY;
        if (uIdx >= 0 && uIdx < snap.count) {
            p = snap.progs[(size_t)uIdx];
            found = true;
        }
    }
    if (!found)
        return;
    for (int i = 0; i < NPATCH; i++) {
        if (midiCc.isLocked(params[i]->paramID))
            p.p[i] = (int16_t)value(i);
        else
            midiCc.clearOverride(params[i]->paramID);
    }
    for (int i = NPATCH; i < NPARAM; i++) {
        if (!midiCc.isLocked(params[i]->paramID))
            midiCc.clearOverride(params[i]->paramID);
    }
    engine.setPatch(p);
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
    pcProgram.store(index, std::memory_order_release);
    pcSeq.fetch_add(1, std::memory_order_acq_rel);
}

void Am01Processor::timerCallback()
{
    const uint32_t seq = pcSeq.load(std::memory_order_acquire);
    const int index = pcProgram.exchange(-1, std::memory_order_acq_rel);
    if (index >= 0 && index < programCount()) {
        program = index;
        applyProgram(storedProgram(), true, false);
        updateHostDisplay(ChangeDetails().withProgramChanged(true));
    }
    pcDone.store(seq, std::memory_order_release);
    syncLatencyIfNeeded();
}

void Am01Processor::sendParams()
{
    const bool pcWaiting = pcSeq.load(std::memory_order_acquire) != pcDone.load(std::memory_order_acquire);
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

// JUCE's default ignores MIDI while bypassed, so a note-off or pedal up sent then is lost.
void Am01Processor::processBlockBypassed(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    if (!bypassed_) {
        engine.resetControllers();
        engine.allOff();
        bypassed_ = true;
    }
    // The on-screen keys follow the host's notes during a bypass too.
    keyboardState.processNextMidiBuffer(midi, 0, buffer.getNumSamples(), false);
    buffer.clear();
}

void Am01Processor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi)
{
    juce::ScopedNoDenormals noDenormals;
    bypassed_ = false;
    const auto t0 = std::chrono::steady_clock::now();
    const int n = buffer.getNumSamples();
    if (n <= 0 || buffer.getNumChannels() <= 0)
        return;
    float *L = buffer.getWritePointer(0);
    float *R = buffer.getWritePointer(buffer.getNumChannels() > 1 ? 1 : 0);

    // Wait-free RT settings & tuning updates
    audioRt_ = rtSettingsBuf_.read();
    // Release held notes and pedal if a MIDI routing setting changes so note-offs are never stranded.
    if (audioRt_.midiChannelFilter != lastMidiFilter_ || audioRt_.scaleLockType != lastScaleType_
        || audioRt_.scaleLockRoot != lastScaleRoot_ || audioRt_.mpeEnabled != lastMpeEnabled_
        || audioRt_.sustainInverted != lastSustainInv_) {
        lastMidiFilter_ = audioRt_.midiChannelFilter;
        lastScaleType_ = audioRt_.scaleLockType;
        lastScaleRoot_ = audioRt_.scaleLockRoot;
        lastMpeEnabled_ = audioRt_.mpeEnabled;
        lastSustainInv_ = audioRt_.sustainInverted;
        engine.resetControllers();
        engine.allOff();
    }
    const auto &tun = tuningBuf_.read();
    engine.setMpeConfig(audioRt_.mpeEnabled, static_cast<float>(audioRt_.mpePitchBendRange));
    engine.setMasterTuneCents(tun.masterCents);
    engine.setTuningCents(tun.cents.data());
    engine.setVintageDriftScale(audioRt_.vintageDrift * 2.0f);
    engine.setAnalogUnison(audioRt_.unisonModel, audioRt_.unisonVintage, audioRt_.unisonBody);
    engine.setStereoVoiceSpread(audioRt_.voiceSpread);
    engine.setPolyphonyLimitOverride(audioRt_.polyphonyLimit);
    engine.setVoiceStealMode(audioRt_.voiceStealPriority);
    /* suite::NotePriorityMode (0=Last, 1=Low, 2=High) maps to Engine override (1..3); 0 stays Engine patch default. */
    engine.setNotePriorityOverride(std::clamp(audioRt_.notePriority, 0, 2) + 1);
    engine.setPitchBendRangeOverride(audioRt_.pitchBendRangeOverride);
    const int qIdx = isNonRealtime() ? audioRt_.offlineQuality : audioRt_.realtimeQuality;
    engine.setQualityOverride(qIdx == 0 ? 1 : (qIdx == 1 ? 2 : (qIdx == 2 ? 4 : 0)));

    // Lock-free SPSC patch & sequence queues
    Program nextPatch;
    bool gotPatch = false;
    while (patchQueue_.pop(nextPatch))
        gotPatch = true;
    if (gotPatch) {
        engine.setPatch(nextPatch);
        for (int i = 0; i < NPATCH; i++)
            sent[i] = nextPatch.p[i];
        if (midiCc.isLocked(params[P_VCF_HPF]->paramID)) {
            const int hpf = value(P_VCF_HPF);
            engine.setParam(P_VCF_HPF, hpf);
            sent[P_VCF_HPF] = (int16_t)hpf;
        } else {
            sent[P_VCF_HPF] = 0;
        }
    }
    SeqData nextSeq;
    bool gotSeq = false;
    while (seqQueue_.pop(nextSeq))
        gotSeq = true;
    if (gotSeq)
        engine.setSeq(nextSeq);

    const int kt = keyTransPending.exchange(-100, std::memory_order_acq_rel);
    if (kt != -100)
        engine.setKeyTranspose(kt);
    sendParams();

    // Lock-free SPSC panel commands
    Command cmd{};
    while (cmdQueue_.pop(cmd)) {
        switch (cmd.c) {
        case C_LOAD: engine.seqLoad(cmd.v != 0); break;
        case C_REST: engine.seqRest(); break;
        case C_LEGATO: engine.seqLegato(); break;
        case C_KEY_TRANSPOSE:
            if (cmd.v < 0) {
                engine.setKeyTranspose(0);
                engine.armKeyTranspose(false);
            } else {
                engine.armKeyTranspose(cmd.v != 0);
            }
            break;
        case C_PANIC:
            engine.panic();
            engine.bend(0.0f);
            pitchBendNow.store(0.0f, std::memory_order_relaxed);
            postFx_.reset();
            safetyLimiter_.reset();
            keyboardState.reset();
            midiCc.clearPerformance();
            ccVolScale_ = 1.0f;
            ccExprScale_ = 1.0f;
            auditionSamplesLeft_ = 0;
            break;
        case C_AUDITION:
            if (auditionSamplesLeft_ > 0)
                engine.noteOff(auditionNote_, 1);
            auditionNote_ = cmd.v > 0 ? cmd.v : 48;
            engine.noteOn(auditionNote_, 0.85f, 1);
            auditionSamplesLeft_ = std::max(1, (int)(preparedRate_ * 0.35));
            break;
        case C_STOP_AUDITION:
            if (auditionSamplesLeft_ > 0) {
                engine.noteOff(auditionNote_, 1);
                auditionSamplesLeft_ = 0;
            }
            break;
        default: break;
        }
    }

    if (auditionSamplesLeft_ > 0) {
        auditionSamplesLeft_ -= n;
        if (auditionSamplesLeft_ <= 0) {
            auditionSamplesLeft_ = 0;
            engine.noteOff(auditionNote_, 1);
        }
    }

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
    engine.beginRenderBlock();

    const int chFilter = audioRt_.midiChannelFilter;
    int done = 0;
    for (const auto meta : midi) {
        int at = juce::jlimit(0, n, meta.samplePosition);
        if (at > done) {
            engine.render(L + done, R + done, at - done);
            done = at;
        }
        auto m = meta.getMessage();
        if (chFilter > 0 && !audioRt_.mpeEnabled && m.getChannel() > 0 && m.getChannel() != chFilter)
            continue;
        // Phase 0 fix: evaluate midiCc BEFORE built-in handleMidi CC handling so remapped CCs never double-trigger
        bool ccConsumed = false;
        if (m.isController()) {
            const int ccNum = m.getControllerNumber();
            const bool allowBankCc = (ccNum != 0 && ccNum != 32) || midiCc.isLearning() || midiCc.hasMapping(ccNum);
            if (ccNum != 120 && ccNum != 121 && ccNum != 123 && allowBankCc) {
                ccConsumed = midiCc.applyCc(ccNum, m.getControllerValue());
                if (ccConsumed)
                    sendParams();
            }
        }
        handleMidi(m, ccConsumed);
    }
    if (n > done)
        engine.render(L + done, R + done, n - done);

    // Emit live Arp/Seq MIDI output
    midi.clear();
    const int nOut = engine.midiOutEventsCount();
    const auto *outEv = engine.midiOutEvents();
    for (int i = 0; i < nOut; ++i) {
        const int pos = juce::jlimit(0, std::max(0, n - 1), outEv[i].sampleOffset);
        if (outEv[i].noteOn)
            midi.addEvent(juce::MidiMessage::noteOn(1, outEv[i].note, (juce::uint8)100), pos);
        else
            midi.addEvent(juce::MidiMessage::noteOff(1, outEv[i].note), pos);
    }

    // Optional studio Post-FX Rack (bypassed by default)
    postFx_.process(L, R, n, audioRt_.postFx, bpm);
    // 10 s stays the minimum, so no tail gets shorter than before.
    tailSeconds_.store(std::max(10.0, Engine::releaseTailSeconds(engine.param(P_ENV_R))
                                          + postFx_.tailSeconds(audioRt_.postFx, bpm)),
                       std::memory_order_relaxed);

    // Panel volume + CC 7 / CC 11 + Safety Limiter + Master Trim
    const float vol = MidiCcMapping::valueForEntry(ccVolume_);
    const float gain = vol * vol * 2.0f * ccVolScale_.load(std::memory_order_relaxed) * ccExprScale_;
    smoothGain(L, R, n, masterGain_, gain);

    const auto limMode = audioRt_.zeroLatencyMode
                             ? (audioRt_.limiterMode == static_cast<int>(suite::SafetyLimiter::Mode::Lookahead)
                                    ? suite::SafetyLimiter::Mode::Brickwall
                                    : static_cast<suite::SafetyLimiter::Mode>(std::clamp(audioRt_.limiterMode, 0, 3)))
                             : static_cast<suite::SafetyLimiter::Mode>(std::clamp(audioRt_.limiterMode, 0, 3));
    safetyLimiter_.setMode(limMode);
    safetyLimiter_.setMasterVolumeDb(audioRt_.masterVolumeDb);
    safetyLimiter_.setCeilingDb(audioRt_.limiterCeilingDb);
    safetyLimiter_.process(L, R, n);

    // Standalone quick metronome & WAV recorder tap
    auto &bridge = suite::StandaloneAudioBridge::instance();
    bridge.mixMetronomeIfEnabled(L, buffer.getNumChannels() > 1 ? R : nullptr, n, preparedRate_);
    bridge.tapAudioBlock(buffer.getArrayOfReadPointers(), buffer.getNumChannels(), n);

    for (int c = 2; c < buffer.getNumChannels(); c++)
        buffer.clear(c, 0, n);

    // Wait-free telemetry
    voicesNow.store(engine.voicesSounding(), std::memory_order_relaxed);
    seqStepNow.store(engine.seqStep(), std::memory_order_relaxed);
    seqLengthNow.store(engine.seq().length, std::memory_order_relaxed);
    loadingNow.store(engine.seqLoading(), std::memory_order_relaxed);
    keyTransNow.store(engine.keyTranspose(), std::memory_order_relaxed);
    keyTransArmed.store(engine.keyTransposeArmed(), std::memory_order_relaxed);
    beatLed.store(engine.clockBeat(), std::memory_order_relaxed);
    bpmNow.store(engine.bpmNow(), std::memory_order_relaxed);
    lfoNow.store(engine.lfoValue(), std::memory_order_relaxed);
    const auto &curSeq = engine.seq();
    if (!hasPublishedSeq_ || std::memcmp(&curSeq, &lastPublishedSeq_, sizeof(curSeq)) != 0) {
        lastPublishedSeq_ = curSeq;
        hasPublishedSeq_ = true;
        seqOut_.publish(curSeq);
    }

    peakL.store(safetyLimiter_.peakL(), std::memory_order_relaxed);
    peakR.store(safetyLimiter_.peakR(), std::memory_order_relaxed);
    limiterGrDb.store(safetyLimiter_.gainReductionDb(), std::memory_order_relaxed);
    if (safetyLimiter_.clipped())
        clipHold.store(true, std::memory_order_relaxed);

    const double elapsedUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    const double budgetUs = (static_cast<double>(n) / std::max(8000.0, preparedRate_)) * 1.0e6;
    if (budgetUs > 0.0)
        cpuPercent.store(static_cast<float>(std::clamp(elapsedUs * 100.0 / budgetUs, 0.0, 100.0)), std::memory_order_relaxed);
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
    const SeqData s = seqOut_.read();
    xml->createNewChildElement("SEQUENCE")->setAttribute("data", juce::MemoryBlock(&s, sizeof s).toBase64Encoding());
    if (auto ext = extendedSettings_.toXml())
        xml->addChildElement(ext.release());
    abSlots_.captureCurrentIntoActive(capturePatchSnapshot());
    if (auto abXml = abSlots_.toXml())
        xml->addChildElement(abXml.release());
    copyXmlToBinary(*xml, destData);
}

void Am01Processor::setStateInformation(const void *data, int sizeInBytes)
{
    if (lastSession_.shouldIgnoreIncomingState())
        return;
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (!xml || !xml->hasTagName(apvts.state.getType()))
        return;

    {
        auto suppress = lastSession_.suppressMarkingDirty();
        const bool prevLock = extendedSettings_.rt.lockMasterSection;
        const float prevMasterDb = extendedSettings_.rt.masterVolumeDb;
        const int prevLimiterMode = extendedSettings_.rt.limiterMode;
        const float prevCeilingDb = extendedSettings_.rt.limiterCeilingDb;
        auto *volParam = apvts.getParameter("volume");
        const float prevVolNorm = volParam != nullptr ? volParam->getValue() : 0.7f;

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
                SeqData loadedSeq{};
                std::memcpy(&loadedSeq, mb.getData(), sizeof(SeqData));
                seqOut_.publish(loadedSeq);
                seqQueue_.push(loadedSeq);
            }
            xml->removeChildElement(sq, true);
        }
        if (auto *ext = xml->getChildByName("OpenAMExtendedSettings")) {
            extendedSettings_.fromXml(ext);
            if (prevLock) {
                extendedSettings_.rt.lockMasterSection = true;
                extendedSettings_.rt.masterVolumeDb = prevMasterDb;
                extendedSettings_.rt.limiterMode = prevLimiterMode;
                extendedSettings_.rt.limiterCeilingDb = prevCeilingDb;
            }
            if (!tuningTable_.isCustomLoaded())
                tuningTable_.resetTo12Tet(extendedSettings_.rt.masterTuneA4Hz, extendedSettings_.rt.masterTuneCents);
            publishRtSettings();
            publishTuningTable();
            xml->removeChildElement(ext, true);
        } else {
            extendedSettings_.rt.unisonModel = 0;
            extendedSettings_.rt.unisonVintage = 1.0f;
            extendedSettings_.rt.unisonBody = 1.0f;
            publishRtSettings();
        }
        if (auto *abEl = xml->getChildByName("OpenAMAbCompare")) {
            abSlots_.fromXml(abEl);
            xml->removeChildElement(abEl, true);
        }

        auto state = juce::ValueTree::fromXml(*xml);
        midiCc.restoreState(state);
        state.removeChild(state.getChildWithName("MidiCcMappings"), nullptr);
        state.removeChild(state.getChildWithName("LockedParams"), nullptr);
        program = juce::jlimit(0, juce::jmax(0, programCount() - 1), (int)state.getProperty("program", 0));
        uiScale = (float)(double)state.getProperty("uiScale", 0.75);
        uiScaleSet = (bool)state.getProperty("uiScaleSet", false);
        keyTransPending.store((int)state.getProperty("keyTranspose", 0), std::memory_order_release);
        apvts.replaceState(state);
        if (prevLock && volParam != nullptr)
            volParam->setValueNotifyingHost(prevVolNorm);
        if (hasPatch) {
            for (int i = 0; i < NPATCH; i++)
                p.p[i] = (int16_t)value(i);
            applyProgram(p, false);
        }
        const auto restoredSnap = capturePatchSnapshot();
        undoMgr_.reset(restoredSnap);
        if (!abSlots_.isSlotValid(abSlots_.activeSlot()))
            abSlots_.captureCurrentIntoActive(restoredSnap);
    }
    lastSession_.onExternalStateRestored();
}

juce::AudioProcessorEditor *Am01Processor::createEditor() { return new Am01Editor(*this); }

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() { return new Am01Processor(); }
