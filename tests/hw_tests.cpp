/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5) */
/* The hardware link (swtd-hw/) against a pretend Take 5 that answers as the MIDI implementation says: the device
 * inquiry, the sound being played, programs (counted from 1, so the link has to find that out), banks; it plays an
 * edit buffer dump sent to it, stores a program dump, and records the NRPNs FOLLOW sends. Bytes FAKE5 does not
 * understand must come back exactly as they went. A failure exits non-zero. */
#include "SwtdHw.h"
#include "Presets.h"
#include "SyxImport.h"
#include <cstdio>
#include <map>
#include <random>

using namespace swtd::hw;
static int fails = 0;
#define CHECK(c, ...)                                                                                                   \
    do {                                                                                                                \
        if (!(c)) {                                                                                                     \
            std::printf("FAIL: " __VA_ARGS__);                                                                          \
            std::printf("\n");                                                                                          \
            fails++;                                                                                                    \
        } else                                                                                                          \
            std::printf("  ok  %s\n", #c);                                                                              \
    } while (0)

/* the pretend Take 5 */
struct FakeTake5 : Transport {
    int base = 1;                                 /* (its programs counted from 1) */
    Bytes slot[16][16], current;
    std::vector<std::pair<int, int>> nrpns;
    int nrpnNum = 0, msb = 0, lsb = 0, editDumps = 0;
    std::mt19937 rng{5};
    FakeTake5()
    {
        for (int b = 0; b < 16; b++)
            for (int p = 0; p < 16; p++) {
                auto pr = f5::FACTORY[(b * 16 + p) % f5::NFACTORY];
                std::snprintf(pr.name, f5::NAME_LEN, "B%d P%d %s", b + 1, p + 1, f5::FACTORY[(b * 16 + p) % f5::NFACTORY].name);
                slot[b][p] = f5::take5ToRaw(pr);
                for (size_t i : {13, 14, 15, 16, 17, 18, 300, 301, 2000, 4100})   /* (bytes FAKE5 does not know) */
                    slot[b][p][i] = (uint8_t)(rng() & 0xff);
            }
        current = slot[0][3];
    }
    void reply(const Bytes &m) { receive(m); }
    void send(const Bytes &m) override
    {
        if (m.size() == 3 && (m[0] & 0xF0) == 0xB0) {
            if (m[1] == 99) nrpnNum = (nrpnNum & 127) | (m[2] << 7);
            if (m[1] == 98) nrpnNum = (nrpnNum & ~127) | m[2];
            if (m[1] == 6) msb = m[2];
            if (m[1] == 38 && (m[0] & 15) == 4) nrpns.push_back({nrpnNum, (msb << 7) | m[2]});   /* (it listens on channel 5) */
            return;
        }
        if (m == Bytes{0xF0, 0x7E, 0x7F, 0x06, 0x01, 0xF7}) {
            reply({0xF0, 0x7E, 0x04, 0x06, 0x02, 0x01, 0x35, 0x01, 0x00, 0x00, 1, 2, 7, 0xF7});   /* (on channel 5) */
            return;
        }
        if (m.size() == 5 && m[3] == 0x06) {
            Bytes r = {0xF0, 0x01, 0x35, 0x03};
            auto pk = Profile::pack(current);
            r.insert(r.end(), pk.begin(), pk.end());
            r.push_back(0xF7);
            reply(r);
            return;
        }
        if (m.size() == 7 && m[3] == 0x05) {
            int b = m[4], p = m[5] - base;
            if (b > 15 || p < 0 || p > 15)
                return;                           /* (no answer to what it does not have) */
            Bytes r = {0xF0, 0x01, 0x35, 0x02, (uint8_t)b, (uint8_t)(p + base)};
            auto pk = Profile::pack(slot[b][p]);
            r.insert(r.end(), pk.begin(), pk.end());
            r.push_back(0xF7);
            reply(r);
            return;
        }
        if (m.size() > 100 && m[3] == 0x03) {
            current = Profile::unpack(m.data() + 4, m.size() - 5);
            editDumps++;
        }
        if (m.size() > 100 && m[3] == 0x02)
            slot[m[4]][m[5] - base] = Profile::unpack(m.data() + 6, m.size() - 7);
    }
};

static void pump(Session &s, int ms)
{
    auto end = juce::Time::getMillisecondCounterHiRes() + ms;
    while (juce::Time::getMillisecondCounterHiRes() < end) {
        s.poll();
        juce::Thread::sleep(2);
        if (!s.busy() && ms < 0)
            break;
    }
}
static void wait(Session &s)
{
    for (int i = 0; i < 6000 && s.busy(); i++) {
        s.poll();
        juce::Thread::sleep(2);
    }
    s.poll();
}

int main(int argc, char **argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc < 2) {
        std::printf("usage: fake5_hw_tests <swtd-hw/synths/sequential-take-5.json>\n");
        return 2;
    }
    juce::String err;
    auto prof = Profile::fromJson(juce::File(argv[1]).loadFileAsString(), err);
    CHECK(prof != nullptr, "the description: %s", err.toRawUTF8());
    if (!prof)
        return 1;
    CHECK(prof->nrpns.size() > 100, "NRPNs: %d", (int)prof->nrpns.size());
    CHECK(prof->requestProgram(2, 5, 0) == (Bytes{0xF0, 0x01, 0x35, 0x05, 2, 5, 0xF7}), "program request");
    CHECK(prof->requestEdit() == (Bytes{0xF0, 0x01, 0x35, 0x06, 0xF7}), "edit request");

    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("fake5-hw-test");
    dir.deleteRecursively();
    Session s("FAKE5-TEST");
    s.setProfile(std::move(prof));
    s.setLibraryFolder(dir);
    s.forgetProgramBase();
    auto *fake = new FakeTake5();
    s.useTransport(std::unique_ptr<Transport>(fake));
    f5::Program loaded;
    int loads = 0;
    s.hooks.load = [&](const Dump &d) {
        loads++;
        f5::take5FromRaw(d.raw, loaded);
    };
    f5::Program plugin = f5::FACTORY[7];
    s.hooks.current = [&](const Dump *base, Bytes &raw) {
        raw = f5::take5ToRaw(plugin, base ? &base->raw : nullptr);
        return true;
    };

    std::printf("device inquiry\n");
    s.detect();
    wait(s);
    CHECK(s.detected.contains("Take 5") && s.detected.contains("1.2.7"), "detected: %s", s.detected.toRawUTF8());
    CHECK(s.channel == 5, "its MIDI channel from the reply: %d", s.channel);

    std::printf("the sound being played\n");
    s.getCurrent();
    wait(s);
    CHECK(loads == 1 && juce::String(loaded.name) == "B1 P4 " + juce::String(f5::FACTORY[3].name), "loaded %s", loaded.name);
    CHECK(s.library().list(*s.profile(), s.programBase()).size() == 1, "library: 1");

    std::printf("a program (the synth counts from 1: found out)\n");
    s.getProgram(2, 5);
    wait(s);
    CHECK(s.programBase() == 1, "base %d", s.programBase());
    CHECK(s.lastDump.program && s.lastDump.bank == 2 && s.lastDump.prog == 5, "B%d P%d", s.lastDump.bank, s.lastDump.prog);
    CHECK(s.lastDump.raw == fake->slot[2][5], "the bytes as they were");
    CHECK(juce::String(loaded.name).startsWith("B3 P6"), "loaded %s", loaded.name);

    std::printf("a bank\n");
    s.getBank(4);
    wait(s);
    auto lib = s.library().list(*s.profile(), s.programBase());
    CHECK(lib.size() == 18, "library: %d", (int)lib.size());
    CHECK(loads == 2, "a bank does not load (%d)", loads);

    std::printf("a library sound back to the synth\n");
    Dump d;
    bool found = false;
    for (auto &e : lib)
        if (e.from == "B05 P09")
            found = s.library().read(*s.profile(), e.file, d, s.programBase());
    CHECK(found && d.raw == fake->slot[4][8], "read back as it came");
    s.sendToEdit(d);
    CHECK(fake->current == d.raw, "the synth plays it, every byte");
    s.writeTo(d, 9, 15);
    CHECK(fake->slot[9][15] == d.raw, "written into B10 P16, every byte");

    std::printf("FAKE5's sound over the synth's: its own bytes kept\n");
    f5::Program p;
    f5::take5FromRaw(d.raw, p);
    auto back = f5::take5ToRaw(p, &d.raw);
    CHECK(back[13] == d.raw[13] && back[2000] == d.raw[2000] && back[4100] == d.raw[4100], "unknown bytes kept");
    int differ = 0;
    for (size_t i = 0; i < back.size(); i++)
        differ += back[i] != d.raw[i];
    std::printf("  (%d of %d bytes differ after FAKE5's round trip)\n", differ, (int)back.size());

    std::printf("rename\n");
    juce::File f;
    for (auto &e : s.library().list(*s.profile(), s.programBase()))
        if (e.from == "B05 P09")
            f = e.file;
    CHECK(s.library().rename(*s.profile(), f, "My Fat Bass", s.programBase()), "renamed");
    Dump r;
    bool there = false;
    for (auto &e : s.library().list(*s.profile(), s.programBase()))
        if (e.name == "My Fat Bass")
            there = s.library().read(*s.profile(), e.file, r, s.programBase());
    CHECK(there && r.program && r.bank == 4 && r.prog == 8, "its place kept");
    int nd = 0;
    for (size_t i = 0; i < r.raw.size(); i++)
        nd += r.raw[i] != d.raw[i] && (int)i < s.profile()->nameAt;
    CHECK(nd == 0, "only the name changed");

    std::printf("import\n");
    auto syx = dir.getChildFile("../fake5-hw-import.syx");
    juce::MemoryOutputStream mo;
    for (int k = 0; k < 3; k++) {
        auto b = f5::exportTake5Syx(f5::FACTORY[20 + k], 1, k);
        mo.write(b.data(), b.size());
    }
    syx.replaceWithData(mo.getData(), mo.getDataSize());
    CHECK(s.library().import(*s.profile(), syx, 0) == 3, "3 imported");

    std::printf("FOLLOW\n");
    s.lastDump = d;
    s.haveLast = true;
    f5::take5FromRaw(d.raw, plugin);
    fake->editDumps = 0;
    fake->nrpns.clear();
    s.follow = true;
    pump(s, 80);
    CHECK(fake->editDumps == 1, "switched on: the sound first (%d)", fake->editDumps);
    plugin.p[f5::P_CUTOFF] = 777;
    plugin.p[f5::P_RESO] = 100;
    pump(s, 80);
    bool cut = false, res = false;
    for (auto &n : fake->nrpns) {
        cut |= n.first == 29 && n.second == 777;
        res |= n.first == 31 && n.second == 100;
    }
    CHECK(cut, "CUTOFF 777 sent as NRPN 29");
    CHECK(res, "RESONANCE 100 sent as NRPN 31");
    CHECK(fake->nrpns.size() <= 4, "only what changed (%d)", (int)fake->nrpns.size());
    plugin = f5::FACTORY[30];                      /* (a new preset: the whole sound in one dump) */
    fake->editDumps = 0;
    pump(s, 80);
    CHECK(fake->editDumps == 1, "a new preset: one dump (%d)", fake->editDumps);
    s.follow = false;

    std::printf("no answer: told\n");
    fake->base = 7;                               /* (it answers nothing now) */
    s.getProgram(0, 0);
    wait(s);
    CHECK(s.error && s.status.contains("no answer"), "%s", s.status.toRawUTF8());

    std::printf("a synth counting from 0: found out too\n");
    {
        Session s0("FAKE5-TEST0");
        juce::String e2;
        s0.setProfile(Profile::fromJson(juce::File(argv[1]).loadFileAsString(), e2));
        s0.setLibraryFolder(dir.getChildFile("zero"));
        s0.forgetProgramBase();
        auto *f0 = new FakeTake5();
        f0->base = 0;
        s0.useTransport(std::unique_ptr<Transport>(f0));
        s0.getProgram(1, 15);
        wait(s0);
        CHECK(s0.programBase() == 0 && s0.programBaseSure(), "base %d", s0.programBase());
        CHECK(s0.lastDump.raw == f0->slot[1][15], "B02 P16, the right one");
    }
    dir.deleteRecursively();
    syx.deleteFile();
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
