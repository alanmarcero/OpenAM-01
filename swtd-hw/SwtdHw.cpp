// SWTD HARDWARE LINK (SwtdHw.h)
#include "SwtdHw.h"

#include <algorithm>
#include <cmath>

namespace swtd::hw
{
    // ------------------------------------------------------------------------------------------------ the description
    int Nrpn::fromRaw (const Bytes& raw) const
    {
        if (dump < 0 || (size_t) dump >= raw.size() || (dumpHigh >= 0 && (size_t) dumpHigh >= raw.size()))
            return -1;
        int v = raw[(size_t) dump];
        if (dumpHigh >= 0)
            v += 256 * raw[(size_t) dumpHigh];
        v /= juce::jmax (1, dumpDiv);
        return juce::jlimit (min, max, v);
    }

    Profile::Tpl Profile::tpl (const juce::String& s)
    {
        Tpl t;
        for (auto& w : juce::StringArray::fromTokens (s, " ", ""))
        {
            if (w.isEmpty()) continue;
            if (w == "{bank}") t.push_back (-1);
            else if (w == "{prog}") t.push_back (-2);
            else if (w == "{data}") t.push_back (-3);
            else if (w == "??") t.push_back (-4);
            else t.push_back (w.getHexValue32() & 0xff);
        }
        return t;
    }

    Bytes Profile::build (const Tpl& t, int bank, int prog, const Bytes* data)
    {
        Bytes m;
        for (int x : t)
        {
            if (x >= 0) m.push_back ((uint8_t) x);
            else if (x == -1) m.push_back ((uint8_t) juce::jlimit (0, 127, bank));
            else if (x == -2) m.push_back ((uint8_t) juce::jlimit (0, 127, prog));
            else if (x == -3 && data != nullptr) m.insert (m.end(), data->begin(), data->end());
            else if (x == -4) m.push_back (0x7f);
        }
        return m;
    }

    bool Profile::match (const Tpl& t, const Bytes& m, int& bank, int& prog, size_t& dataAt, size_t& dataLen)
    {
        size_t i = 0;
        dataAt = dataLen = 0;
        for (size_t k = 0; k < t.size(); k++)
        {
            int x = t[k];
            if (x == -3)
            {
                const size_t rest = t.size() - k - 1;   // what follows the data (F7)
                if (m.size() < i + rest) return false;
                dataAt = i;
                dataLen = m.size() - rest - i;
                i = m.size() - rest;
                continue;
            }
            if (i >= m.size()) return false;
            if (x >= 0 && m[i] != x) return false;
            if (x == -1) bank = m[i];
            if (x == -2) prog = m[i];
            i++;
        }
        return i == m.size() || (t.size() && t.back() != 0xF7 && i <= m.size());   // (a reply's template: its start)
    }

    std::unique_ptr<Profile> Profile::fromJson (const juce::String& json, juce::String& error)
    {
        auto v = juce::JSON::parse (json);
        if (! v.isObject() || v["format"].toString() != "swtd-synth/1")
        {
            error = "not a swtd-synth/1 description";
            return {};
        }
        auto p = std::make_unique<Profile>();
        p->id = v["id"].toString();
        p->name = v["name"].toString();
        p->maker = v["maker"].toString();
        auto sx = v["sysex"];
        p->tInq = tpl (sx["inquiry"].toString());
        p->tInqReply = tpl (sx["inquiryReply"].toString());
        p->versionAt = sx.hasProperty ("inquiryVersionAt") ? (int) sx["inquiryVersionAt"] : -1;
        p->tReqEdit = tpl (sx["requestEdit"].toString());
        p->tReqProg = tpl (sx["requestProgram"].toString());
        p->tEdit = tpl (sx["editDump"].toString());
        p->tProg = tpl (sx["programDump"].toString());
        p->dataBytes = (int) sx["dataBytes"];
        p->banks = juce::jmax (1, (int) sx["banks"]);
        p->programs = juce::jmax (1, (int) sx["programs"]);
        p->programBase = (int) sx["programBase"];
        p->nameAt = sx.hasProperty ("nameAt") ? (int) sx["nameAt"] : -1;
        p->nameLength = (int) sx["nameLength"];
        if (sx["packing"].toString() != "msbit7")
        {
            error = "unknown packing " + sx["packing"].toString();
            return {};
        }
        if (auto* a = v["nrpn"]["params"].getArray())
            for (auto& e : *a)
            {
                int count = e.hasProperty ("count") ? juce::jmax (1, (int) e["count"]) : 1;
                for (int k = 0; k < count; k++)
                {
                    Nrpn n;
                    n.n = (int) e["n"] + k;
                    n.name = count > 1 ? e["name"].toString().replace ("1-16", juce::String (k + 1)) : e["name"].toString();
                    n.min = (int) e["min"];
                    n.max = (int) e["max"];
                    n.dump = e.hasProperty ("dump") ? (int) e["dump"] + k : -1;
                    n.dumpHigh = e.hasProperty ("dumpHigh") ? (int) e["dumpHigh"] + k : -1;
                    n.dumpDiv = e.hasProperty ("dumpDiv") ? (int) e["dumpDiv"] : 1;
                    n.verify = e.hasProperty ("verify");
                    p->nrpns.push_back (n);
                }
            }
        if (p->tEdit.empty() || p->tProg.empty() || p->tReqEdit.empty() || p->tReqProg.empty())
        {
            error = "the description lacks a SysEx message";
            return {};
        }
        return p;
    }

    Bytes Profile::inquiry() const { return build (tInq, 0, 0, nullptr); }

    bool Profile::isInquiryReply (const Bytes& m) const
    {
        if (tInqReply.empty() || m.size() < tInqReply.size()) return false;
        for (size_t i = 0; i < tInqReply.size(); i++)
            if (tInqReply[i] >= 0 && m[i] != tInqReply[i]) return false;
        return true;
    }

    Bytes Profile::requestEdit() const { return build (tReqEdit, 0, 0, nullptr); }
    Bytes Profile::requestProgram (int bank, int prog, int b) const { return build (tReqProg, bank, prog + b, nullptr); }
    Bytes Profile::editDump (const Dump& d) const { return build (tEdit, 0, 0, &d.packed); }
    Bytes Profile::programDump (const Dump& d, int bank, int prog, int b) const { return build (tProg, bank, prog + b, &d.packed); }

    bool Profile::parse (const Bytes& m, Dump& out, int b) const
    {
        int bank = -1, prog = -1;
        size_t at = 0, len = 0;
        Dump d;
        if (match (tProg, m, bank, prog, at, len) && len > 0)
        {
            d.program = true;
            d.bank = bank;
            d.prog = prog - b;
        }
        else if (! match (tEdit, m, bank, prog, at, len) || len == 0)
            return false;
        d.packed.assign (m.begin() + (long) at, m.begin() + (long) (at + len));
        d.raw = unpack (d.packed.data(), d.packed.size());
        if (dataBytes > 0 && (int) d.raw.size() + 8 < dataBytes)   // (cut short: not a whole sound)
            return false;
        d.name = nameOf (d.raw);
        out = std::move (d);
        return true;
    }

    juce::String Profile::nameOf (const Bytes& raw) const
    {
        if (nameAt < 0 || (size_t) (nameAt + nameLength) > raw.size()) return "Untitled";
        juce::String s;
        for (int i = 0; i < nameLength; i++)
        {
            auto c = raw[(size_t) (nameAt + i)];
            if (c == 0) break;
            s << juce::String::charToString (c >= 32 && c < 127 ? (juce::juce_wchar) c : ' ');
        }
        s = s.trim();
        return s.isEmpty() ? juce::String ("Untitled") : s;
    }

    juce::String Profile::place (int bank, int prog) const
    {
        return "B" + juce::String (bank + 1).paddedLeft ('0', 2) + " P" + juce::String (prog + 1).paddedLeft ('0', 2);
    }

    // Sequential's packed MS-bit format: each 7 bytes go out as 8, their top bits gathered in the first
    Bytes Profile::pack (const Bytes& raw)
    {
        Bytes out;
        out.reserve (raw.size() * 8 / 7 + 8);
        for (size_t k = 0; k < raw.size(); k += 7)
        {
            uint8_t hb = 0;
            size_t n = std::min<size_t> (7, raw.size() - k);
            for (size_t j = 0; j < n; j++)
                hb |= (uint8_t) (((raw[k + j] >> 7) & 1) << j);
            out.push_back (hb);
            for (size_t j = 0; j < n; j++)
                out.push_back ((uint8_t) (raw[k + j] & 0x7f));
        }
        return out;
    }

    Bytes Profile::unpack (const uint8_t* d, size_t n)
    {
        Bytes out;
        out.reserve (n * 7 / 8 + 7);
        for (size_t k = 0; k < n; k += 8)
        {
            uint8_t hb = d[k];
            for (size_t j = 0; j < 7 && k + 1 + j < n; j++)
                out.push_back ((uint8_t) (d[k + 1 + j] | (((hb >> j) & 1) << 7)));
        }
        return out;
    }

    // ------------------------------------------------------------------------------------------------ MIDI ports
    MidiTransport::~MidiTransport() { close(); }

    bool MidiTransport::open (const juce::String& inName, const juce::String& outName, juce::String& error)
    {
        close();
        juce::String inId, outId;
        for (auto& d : juce::MidiInput::getAvailableDevices())
            if (d.name == inName) inId = d.identifier;
        for (auto& d : juce::MidiOutput::getAvailableDevices())
            if (d.name == outName) outId = d.identifier;
        if (inId.isEmpty() || outId.isEmpty())
        {
            error = "The MIDI port " + (inId.isEmpty() ? inName : outName).quoted() + " is not there (unplugged or switched off?).";
            return false;
        }
        const juce::String busy = " could not be opened: another program is using it - often the DAW itself. Windows lets"
                                  " only one program use a MIDI port at a time: switch the port off in the DAW's MIDI"
                                  " settings, or give the DAW one port (DIN) and this link the other (USB).";
        in = juce::MidiInput::openDevice (inId, this);
        if (in == nullptr)
        {
            error = "MIDI IN " + inName.quoted() + busy;
            return false;
        }
        out = juce::MidiOutput::openDevice (outId);
        if (out == nullptr)
        {
            in.reset();
            error = "MIDI OUT " + outName.quoted() + busy;
            return false;
        }
        in->start();
        return true;
    }

    void MidiTransport::close()
    {
        if (in != nullptr) in->stop();
        in.reset();
        out.reset();
    }

    void MidiTransport::send (const Bytes& m)
    {
        if (out == nullptr || m.empty()) return;
        if (m[0] == 0xF0)
            out->sendMessageNow (juce::MidiMessage::createSysExMessage (m.data() + 1, (int) m.size() - 2));
        else
            out->sendMessageNow (juce::MidiMessage (m.data(), (int) m.size()));
    }

    void MidiTransport::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
    {
        if (! m.isSysEx() || ! receive) return;
        auto* d = m.getRawData();
        receive (Bytes (d, d + m.getRawDataSize()));
    }

    // ------------------------------------------------------------------------------------------------ the library
    namespace
    {
        Bytes fileBytes (const juce::File& f)
        {
            juce::MemoryBlock mb;
            if (! f.loadFileAsData (mb)) return {};
            auto* p = (const uint8_t*) mb.getData();
            return Bytes (p, p + mb.getSize());
        }

        // the SysEx messages in some bytes
        std::vector<Bytes> messages (const Bytes& b)
        {
            std::vector<Bytes> out;
            size_t i = 0;
            while (i < b.size())
            {
                while (i < b.size() && b[i] != 0xF0) i++;
                size_t s = i;
                while (i < b.size() && b[i] != 0xF7) i++;
                if (i >= b.size()) break;
                out.emplace_back (b.begin() + (long) s, b.begin() + (long) i + 1);
                i++;
            }
            return out;
        }

        juce::File freeName (const juce::File& dir, const juce::String& stem)
        {
            auto clean = juce::File::createLegalFileName (stem).trim();
            if (clean.isEmpty()) clean = "Untitled";
            auto f = dir.getChildFile (clean + ".syx");
            for (int k = 2; f.exists(); k++)
                f = dir.getChildFile (clean + " " + juce::String (k) + ".syx");
            return f;
        }
    }

    std::vector<Entry> Library::list (const Profile& p, int base) const
    {
        std::vector<Entry> out;
        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "*.syx"))
        {
            Dump d;
            if (! read (p, f, d, base)) continue;
            Entry e;
            e.file = f;
            e.name = d.name;
            e.from = d.program ? p.place (d.bank, d.prog) : juce::String ("edit buffer");
            e.when = f.getLastModificationTime();
            out.push_back (e);
        }
        std::sort (out.begin(), out.end(), [] (const Entry& a, const Entry& b) {
            return a.name.compareNatural (b.name) < 0 || (a.name == b.name && a.from < b.from);
        });
        return out;
    }

    juce::File Library::add (const Profile& p, const Dump& d, int base)
    {
        if (! dir.createDirectory()) return {};
        auto f = freeName (dir, d.name);
        auto m = d.program ? p.programDump (d, d.bank, d.prog, base) : p.editDump (d);
        return f.replaceWithData (m.data(), m.size()) ? f : juce::File();
    }

    bool Library::read (const Profile& p, const juce::File& f, Dump& d, int base) const
    {
        for (auto& m : messages (fileBytes (f)))
            if (p.parse (m, d, base)) return true;
        return false;
    }

    int Library::import (const Profile& p, const juce::File& syx, int base)
    {
        int n = 0;
        for (auto& m : messages (fileBytes (syx)))
        {
            Dump d;
            if (p.parse (m, d, base) && add (p, d, base) != juce::File()) n++;
        }
        return n;
    }

    bool Library::rename (const Profile& p, const juce::File& f, const juce::String& name, int base)
    {
        Dump d;
        if (! read (p, f, d, base) || p.nameAt < 0) return false;
        for (int i = 0; i < p.nameLength; i++)
        {
            auto c = i < name.length() ? (uint32_t) name[i] : (uint32_t) ' ';
            d.raw[(size_t) (p.nameAt + i)] = (uint8_t) (c >= 32 && c < 127 ? c : ' ');
        }
        d.packed = Profile::pack (d.raw);
        d.name = p.nameOf (d.raw);
        auto nf = freeName (dir, d.name);
        auto m = d.program ? p.programDump (d, d.bank, d.prog, base) : p.editDump (d);
        if (! nf.replaceWithData (m.data(), m.size())) return false;
        f.deleteFile();
        return true;
    }

    // ------------------------------------------------------------------------------------------------ the session
    Session::Session (juce::String productName) : product (std::move (productName))
    {
        auto& s = settings();
        inName = s.getValue ("in");
        outName = s.getValue ("out");
        channel = juce::jlimit (1, 16, s.getIntValue ("channel", 1));
        base = s.getIntValue ("programBase", 0);
        baseSure = s.getBoolValue ("programBaseSure", false);
        auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        lib = std::make_unique<Library> (docs.getChildFile (product).getChildFile ("Hardware Library"));
    }

    Session::~Session()
    {
        alive->store (false);
        stopTimer();
        transport.reset();
    }

    juce::PropertiesFile& Session::settings()
    {
        if (props == nullptr)
        {
            juce::PropertiesFile::Options o;
            o.applicationName = product + " hardware";
            o.filenameSuffix = ".settings";
            o.folderName = "swtdr34mz";
            o.osxLibrarySubFolder = "Application Support";
            props = std::make_unique<juce::PropertiesFile> (o);
        }
        return *props;
    }

    void Session::saveSettings()
    {
        auto& s = settings();
        s.setValue ("in", inName);
        s.setValue ("out", outName);
        s.setValue ("channel", channel);
        s.setValue ("programBase", base);
        s.setValue ("programBaseSure", baseSure);
        s.saveIfNeeded();
    }

    void Session::setProfile (std::unique_ptr<Profile> p)
    {
        prof = std::move (p);
        if (prof != nullptr)
        {
            if (! baseSure) base = prof->programBase;
            /* Documents/<product>/Hardware Library (until FAKE5 1.6 named after the synth: its sounds come along once) */
            auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (product);
            auto now = dir.getChildFile ("Hardware Library"), old = dir.getChildFile (prof->name + " Library");
            if (! now.isDirectory() && old.isDirectory())
                old.copyDirectoryTo (now);
            lib = std::make_unique<Library> (now);
        }
    }

    juce::StringArray Session::inputNames()
    {
        juce::StringArray a;
        for (auto& d : juce::MidiInput::getAvailableDevices()) a.add (d.name);
        return a;
    }

    juce::StringArray Session::outputNames()
    {
        juce::StringArray a;
        for (auto& d : juce::MidiOutput::getAvailableDevices()) a.add (d.name);
        return a;
    }

    void Session::useTransport (std::unique_ptr<Transport> t)
    {
        disconnect();
        transport = std::move (t);
        std::weak_ptr<std::atomic<bool>> live = alive;
        transport->receive = [this, live] (const Bytes& m) {
            auto l = live.lock();
            if (l == nullptr || ! l->load()) return;
            std::lock_guard<std::mutex> g (inLock);
            inbox.push_back (m);
        };
        startTimer (20);
    }

    bool Session::connect (const juce::String& in, const juce::String& out)
    {
        disconnect();
        auto t = std::make_unique<MidiTransport>();
        juce::String err;
        if (! t->open (in, out, err))
        {
            say (err, true);
            return false;
        }
        inName = in;
        outName = out;
        saveSettings();
        useTransport (std::move (t));
        say ("Connected: IN " + in + ", OUT " + out + ".");
        detect();
        return true;
    }

    void Session::disconnect()
    {
        stopTimer();
        queue.clear();
        waiting = false;
        transport.reset();
        follow = false;
        followed.clear();
        if (changed) changed();
    }

    void Session::say (const juce::String& s, bool err)
    {
        status = s;
        error = err;
        if (changed) changed();
    }

    void Session::detect()
    {
        if (prof == nullptr || transport == nullptr) return;
        queue.push_back ({ Req::inquiry });
        if (! waiting) startNext();
    }

    void Session::getCurrent()
    {
        if (prof == nullptr || transport == nullptr) return say ("Not connected.", true);
        Req r { Req::edit };
        r.load = true;
        queue.push_back (r);
        total += 1;
        if (! waiting) startNext();
    }

    void Session::getProgram (int bank, int prog)
    {
        if (prof == nullptr || transport == nullptr) return say ("Not connected.", true);
        Req r { Req::program, bank, prog };
        r.load = true;
        queue.push_back (r);
        total += 1;
        if (! waiting) startNext();
    }

    void Session::getBank (int bank)
    {
        if (prof == nullptr || transport == nullptr) return say ("Not connected.", true);
        for (int p = 0; p < prof->programs; p++)
            queue.push_back ({ Req::program, bank, p });
        total += prof->programs;
        if (! waiting) startNext();
    }

    void Session::getAll()
    {
        if (prof == nullptr || transport == nullptr) return say ("Not connected.", true);
        for (int b = 0; b < prof->banks; b++)
            for (int p = 0; p < prof->programs; p++)
                queue.push_back ({ Req::program, b, p });
        total += prof->banks * prof->programs;
        if (! waiting) startNext();
    }

    void Session::cancel()
    {
        queue.clear();
        waiting = false;
        done = total = 0;
        say ("Stopped.");
    }

    void Session::startNext()
    {
        waiting = false;
        if (queue.empty() || transport == nullptr)
        {
            if (total > 0 && queue.empty())
            {
                if (! error) say ("Done: " + juce::String (done) + " of " + juce::String (total) + " received.");
                done = total = 0;
            }
            return;
        }
        cur = queue.front();
        queue.pop_front();
        if (cur.kind == Req::program && ! baseSure && probeHigh < 0)
        {
            // which way does the synth count its programs (the documentation says both)? A request for number 0
            // and one for one past the last: the one it answers tells
            queue.push_front (cur);
            queue.push_front ({ Req::probe, cur.bank, prof->programs });
            cur = { Req::probe, cur.bank, 0 };
        }
        Bytes m = cur.kind == Req::inquiry ? prof->inquiry()
                : cur.kind == Req::edit    ? prof->requestEdit()
                : cur.kind == Req::probe   ? prof->requestProgram (cur.bank, cur.prog, 0)
                                           : prof->requestProgram (cur.bank, cur.prog, base);
        transport->send (m);
        waiting = true;
        sentAt = juce::Time::getMillisecondCounterHiRes();
        if (cur.kind == Req::program) say ("Asking for " + prof->place (cur.bank, cur.prog) + " ...");
        else if (cur.kind == Req::probe) say ("Finding out how the " + prof->name + " counts its programs ...");
        else if (cur.kind == Req::edit) say ("Asking for the sound being played ...");
        if (changed) changed();
    }

    void Session::timerCallback() { poll(); }

    void Session::poll()
    {
        std::deque<Bytes> got_;
        {
            std::lock_guard<std::mutex> g (inLock);
            got_.swap (inbox);
        }
        for (auto& m : got_) got (m);

        if (waiting)
        {
            const double limit = cur.kind == Req::inquiry ? 1500.0 : cur.kind == Req::probe ? 3000.0 : 4000.0;   // (a dump over DIN: 1.5 s)
            if (juce::Time::getMillisecondCounterHiRes() - sentAt > limit)
            {
                if (cur.kind == Req::probe)
                    probed (false);
                else if (cur.kind == Req::inquiry)
                {
                    say ("No answer to the device inquiry. Is SysEx on in the " + prof->name + "'s globals (MIDI SysEx: On, and"
                         " its cable: USB or MIDI as connected)?", true);
                    startNext();
                }
                else if (cur.tries < 1)
                {
                    cur.tries++;
                    queue.push_front (cur);
                    startNext();
                }
                else
                {
                    say ((cur.kind == Req::program ? prof->place (cur.bank, cur.prog) : juce::String ("The sound being played"))
                             + ": no answer. SysEx on in the " + prof->name + "'s globals?",
                         true);
                    startNext();
                }
            }
        }
        if (follow.load()) followNow();
        else followWas = false;
    }

    void Session::got (const Bytes& m)
    {
        if (prof == nullptr) return;
        if (prof->isInquiryReply (m))
        {
            juce::String v;
            if (prof->versionAt > 0 && (size_t) prof->versionAt + 3 <= m.size())
                v = " (OS " + juce::String (m[(size_t) prof->versionAt]) + "." + juce::String (m[(size_t) prof->versionAt + 1]) + "."
                    + juce::String (m[(size_t) prof->versionAt + 2]) + ")";
            detected = prof->maker + " " + prof->name + v;
            // the reply carries the synth's MIDI channel (0-15; 7F: ALL): FOLLOW's NRPNs go there
            if (m.size() > 2 && m[2] < 16 && channel != m[2] + 1)
            {
                channel = m[2] + 1;
                saveSettings();
            }
            say ("Found: " + detected + ", MIDI channel " + juce::String (channel) + ".");
            if (waiting && cur.kind == Req::inquiry) startNext();
            return;
        }
        Dump d;
        if (! prof->parse (m, d, base)) return;
        if (waiting && cur.kind == Req::probe && d.program)
            return probed (true);   // (a probe's answer: not kept)
        lib->add (*prof, d, base);
        libVersion++;
        lastDump = d;
        haveLast = true;
        if (hooks.received) hooks.received (d);
        const bool load = waiting && cur.load;
        if (load && hooks.load) hooks.load (d);
        if (waiting && (cur.kind == Req::edit || (cur.kind == Req::program && d.program)))
        {
            done++;
            say ("Received " + d.name.quoted() + (d.program ? " from " + prof->place (d.bank, d.prog) : juce::String()) + ".");
            startNext();
        }
        else
            say ("Received " + d.name.quoted() + " (sent from the " + prof->name + ").");
    }

    void Session::probed (bool answered)
    {
        (cur.prog == 0 ? probeLow : probeHigh) = answered ? 1 : 0;
        if (probeHigh >= 0)
        {
            if (probeLow == 1 && probeHigh == 0) { base = 0; baseSure = true; }
            else if (probeLow == 0 && probeHigh == 1) { base = 1; baseSure = true; }
            else if (probeLow == 1) probeHigh = 1;          // (both answered: no telling - the description's guess, and the panel can set it)
            else probeLow = probeHigh = -1;                   // (neither: a bank it does not have - asked again next time)
            saveSettings();
        }
        startNext();
    }

    bool Session::sendToEdit (const Dump& d)
    {
        if (prof == nullptr || transport == nullptr) { say ("Not connected.", true); return false; }
        transport->send (prof->editDump (d));
        lastDump = d;
        haveLast = true;
        followed = d.raw;
        say ("Sent " + d.name.quoted() + " to the " + prof->name + " (it plays it; nothing in its memory is changed).");
        return true;
    }

    bool Session::writeTo (const Dump& d, int bank, int prog)
    {
        if (prof == nullptr || transport == nullptr) { say ("Not connected.", true); return false; }
        transport->send (prof->programDump (d, bank, prog, base));
        say ("Written " + d.name.quoted() + " into " + prof->place (bank, prog) + " of the " + prof->name + ".");
        return true;
    }

    bool Session::sendCurrent()
    {
        if (prof == nullptr || transport == nullptr || ! hooks.current) { say ("Not connected.", true); return false; }
        Dump d;
        if (! hooks.current (haveLast ? &lastDump : nullptr, d.raw)) return false;
        d.packed = Profile::pack (d.raw);
        d.name = prof->nameOf (d.raw);
        return sendToEdit (d);
    }

    void Session::sendNrpn (int n, int v)
    {
        if (transport == nullptr) return;
        const uint8_t st = (uint8_t) (0xB0 | ((channel - 1) & 15));
        transport->send ({ st, 99, (uint8_t) ((n >> 7) & 127) });
        transport->send ({ st, 98, (uint8_t) (n & 127) });
        transport->send ({ st, 6, (uint8_t) ((v >> 7) & 127) });
        transport->send ({ st, 38, (uint8_t) (v & 127) });
    }

    void Session::followNow()
    {
        if (prof == nullptr || transport == nullptr || ! hooks.current) return;
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastFollow < 30.0) return;
        lastFollow = now;
        Bytes raw;
        if (! hooks.current (haveLast ? &lastDump : nullptr, raw)) return;
        std::vector<std::pair<int, int>> ex;
        if (hooks.extras) hooks.extras (ex);
        if (! followWas)
        {
            // FOLLOW switched on: the synth gets the whole sound first, then only what changes
            followWas = true;
            Dump d;
            d.raw = raw;
            d.packed = Profile::pack (raw);
            d.name = prof->nameOf (raw);
            transport->send (prof->editDump (d));
            for (auto& e : ex) sendNrpn (e.first, e.second);
            followed = raw;
            followedExtras = ex;
            return;
        }
        if (followed.size() != raw.size()) followed = raw;
        std::vector<std::pair<int, int>> diff;
        for (auto& n : prof->nrpns)
        {
            int v = n.fromRaw (raw);
            if (v >= 0 && v != n.fromRaw (followed)) diff.push_back ({ n.n, v });
        }
        if (diff.size() > 24)
        {
            // a new sound (a preset chosen): the whole of it, in one dump
            Dump d;
            d.raw = raw;
            d.packed = Profile::pack (raw);
            d.name = prof->nameOf (raw);
            transport->send (prof->editDump (d));
        }
        else
            for (auto& x : diff) sendNrpn (x.first, x.second);
        for (auto& e : ex)
        {
            bool same = false;
            for (auto& o : followedExtras)
                if (o.first == e.first) same = o.second == e.second;
            if (! same) sendNrpn (e.first, e.second);
        }
        followed = std::move (raw);
        followedExtras = std::move (ex);
    }

    // ------------------------------------------------------------------------------------------------ the panel
    namespace
    {
        const juce::Colour cBg (0xff101417), cBox (0xff182026), cText (0xffd8e2e6), cDim (0xff7d8d94), cAccent (0xff00f6ff),
            cRed (0xffff5a4e), cGreen (0xff47e07a);

        struct Look : juce::LookAndFeel_V4
        {
            Look()
            {
                setColour (juce::ResizableWindow::backgroundColourId, cBg);
                setColour (juce::TextButton::buttonColourId, cBox);
                setColour (juce::TextButton::buttonOnColourId, cAccent.withAlpha (0.35f));
                setColour (juce::TextButton::textColourOffId, cText);
                setColour (juce::TextButton::textColourOnId, juce::Colours::white);
                setColour (juce::ComboBox::backgroundColourId, cBox);
                setColour (juce::ComboBox::textColourId, cText);
                setColour (juce::ComboBox::outlineColourId, cDim.withAlpha (0.5f));
                setColour (juce::ComboBox::arrowColourId, cAccent);
                setColour (juce::PopupMenu::backgroundColourId, cBox);
                setColour (juce::PopupMenu::textColourId, cText);
                setColour (juce::PopupMenu::highlightedBackgroundColourId, cAccent.withAlpha (0.3f));
                setColour (juce::ListBox::backgroundColourId, cBox);
                setColour (juce::ToggleButton::textColourId, cText);
                setColour (juce::ToggleButton::tickColourId, cAccent);
                setColour (juce::ToggleButton::tickDisabledColourId, cDim);
                setColour (juce::Label::textColourId, cText);
                setColour (juce::AlertWindow::backgroundColourId, cBg);
                setColour (juce::AlertWindow::textColourId, cText);
                setColour (juce::TextEditor::backgroundColourId, cBox);
                setColour (juce::TextEditor::textColourId, cText);
                setColour (juce::ProgressBar::foregroundColourId, cAccent);
                setColour (juce::ProgressBar::backgroundColourId, cBox);
                setColour (juce::ScrollBar::thumbColourId, cDim);
            }
            juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::Font (juce::FontOptions (juce::jmin (15.0f, h * 0.5f), juce::Font::bold)); }
        };

        // a dialog in the plugin's window (a window of its own could open behind the host's)
        void ask (juce::Component& from, juce::AlertWindow* w, std::function<void (int, juce::AlertWindow&)> done)
        {
            auto* top = from.getTopLevelComponent();
            top->addAndMakeVisible (w);
            w->setCentrePosition (top->getLocalBounds().getCentre());
            w->toFront (true);
            w->enterModalState (true, juce::ModalCallbackFunction::create ([w, done] (int r) {
                if (done) done (r, *w);
                delete w;
            }));
        }

        class Panel : public juce::Component, private juce::ListBoxModel, private juce::Timer
        {
        public:
            Panel (Session& s, std::shared_ptr<std::atomic<bool>> a) : session (s), alive (std::move (a))
            {
                setLookAndFeel (&look);
                auto* p = session.profile();
                title = p ? p->maker.toUpperCase() + " " + p->name.toUpperCase() + "  -  HARDWARE LINK" : juce::String ("HARDWARE LINK");
                for (auto* c : { &inBox, &outBox, &chBox, &bankBox, &progBox, &baseBox }) addAndMakeVisible (c);
                baseBox.addItem ("programs counted 0-15", 1);
                baseBox.addItem ("programs counted 1-16", 2);
                baseBox.setTooltip ("How the synth numbers its programs in SysEx. Found out by itself on the first GET;"
                                    " set it here if GET brings the neighbouring program.");
                baseBox.onChange = [this] { session.setProgramBase (baseBox.getSelectedId() - 1); };
                for (int c = 1; c <= 16; c++) chBox.addItem ("CH " + juce::String (c), c);
                chBox.setSelectedId (session.channel, juce::dontSendNotification);
                chBox.onChange = [this] { session.channel = chBox.getSelectedId(); session.saveSettings(); };
                if (p != nullptr)
                {
                    for (int b = 1; b <= p->banks; b++) bankBox.addItem ("Bank " + juce::String (b), b);
                    for (int q = 1; q <= p->programs; q++) progBox.addItem ("Program " + juce::String (q), q);
                }
                bankBox.setSelectedId (1);
                progBox.setSelectedId (1);
                fillPorts();

                auto button = [this] (juce::TextButton& b, const juce::String& t, std::function<void()> f) {
                    b.setButtonText (t);
                    b.onClick = std::move (f);
                    addAndMakeVisible (b);
                };
                button (connectB, "CONNECT", [this] {
                    if (session.connected()) session.disconnect();
                    else session.connect (inBox.getText(), outBox.getText());
                    update();
                });
                button (rescanB, "RESCAN", [this] { fillPorts(); });
                button (findB, "FIND", [this] { session.detect(); });
                button (curB, "GET THE SOUND PLAYING", [this] { session.getCurrent(); });
                button (progB, "GET", [this] { session.getProgram (bankBox.getSelectedId() - 1, progBox.getSelectedId() - 1); });
                button (bankB, "GET BANK", [this] { session.getBank (bankBox.getSelectedId() - 1); });
                button (allB, "GET ALL", [this] {
                    auto* w = new juce::AlertWindow ("Get all sounds?",
                                                     "Every program of every bank, one after the other, into the library. Over DIN MIDI this takes"
                                                     " about 7 minutes (over USB much less). You can stop it any time.",
                                                     juce::MessageBoxIconType::NoIcon);
                    w->addButton ("GET ALL", 1);
                    w->addButton ("Cancel", 0);
                    Session* ses = &session;
                    ask (*this, w, [ses] (int r, juce::AlertWindow&) { if (r == 1) ses->getAll(); });
                });
                button (stopB, "STOP", [this] { session.cancel(); });
                button (sendCurB, "SEND THIS SOUND", [this] { session.sendCurrent(); });
                button (loadB, "LOAD INTO THE PLUGIN", [this] { loadSelected(); });
                button (playB, "PLAY ON SYNTH", [this] {
                    Dump d;
                    if (selected (d)) session.sendToEdit (d);
                });
                button (writeB, "WRITE INTO THE SYNTH ...", [this] { writeSelected(); });
                button (renameB, "RENAME", [this] { renameSelected(); });
                button (deleteB, "DELETE", [this] { deleteSelected(); });
                button (importB, "IMPORT .SYX", [this] { importSyx(); });
                button (folderB, "FOLDER", [this] {
                    session.library().folder().createDirectory();
                    session.library().folder().revealToUser();
                });
                followT.setButtonText ("FOLLOW: turning a knob here turns it on the synth (the sound is sent first)");
                followT.onClick = [this] { session.follow = followT.getToggleState(); };
                followT.setToggleState (session.follow.load(), juce::dontSendNotification);
                addAndMakeVisible (followT);
                addAndMakeVisible (bar);
                list.setModel (this);
                list.setRowHeight (24);
                list.setColour (juce::ListBox::outlineColourId, cDim.withAlpha (0.4f));
                list.setOutlineThickness (1);
                addAndMakeVisible (list);
                setSize (900, 560);
                refreshList();
                update();
                startTimer (100);
            }

            ~Panel() override
            {
                list.setModel (nullptr);
                setLookAndFeel (nullptr);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (cBg);
                g.setColour (cAccent);
                g.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
                g.drawText (title, 16, 10, getWidth() - 32, 26, juce::Justification::centredLeft);
                g.setColour (cDim);
                g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
                g.drawText ("MIDI IN", 16, 42, 200, 16, juce::Justification::left);
                g.drawText ("MIDI OUT", 250, 42, 200, 16, juce::Justification::left);
                g.drawText ("FROM THE SYNTH", 16, 112, 300, 16, juce::Justification::left);
                g.drawText ("TO THE SYNTH", 16, 352, 300, 16, juce::Justification::left);
                g.drawText ("LIBRARY  (" + juce::String ((int) entries.size()) + ")", 330, 112, 400, 16, juce::Justification::left);
                // the status line, and the LED
                auto led = juce::Rectangle<float> (16.0f, (float) getHeight() - 30.0f, 12.0f, 12.0f);
                g.setColour (session.connected() ? (session.busy() ? cAccent : cGreen) : cDim.darker());
                g.fillEllipse (led);
                g.setColour (session.error ? cRed : cText);
                g.setFont (juce::Font (juce::FontOptions (14.0f)));
                g.drawFittedText (session.status.isEmpty() ? juce::String ("Choose the synth's MIDI ports and CONNECT.") : session.status,
                                  36, getHeight() - 42, getWidth() - 52, 36, juce::Justification::centredLeft, 2, 0.8f);
            }

            void resized() override
            {
                inBox.setBounds (16, 60, 222, 30);
                outBox.setBounds (250, 60, 222, 30);
                chBox.setBounds (484, 60, 86, 30);
                rescanB.setBounds (580, 60, 90, 30);
                connectB.setBounds (680, 60, 110, 30);
                findB.setBounds (800, 60, 84, 30);
                curB.setBounds (16, 132, 298, 36);
                bankBox.setBounds (16, 178, 104, 30);
                progBox.setBounds (126, 178, 118, 30);
                progB.setBounds (250, 178, 64, 30);
                bankB.setBounds (16, 218, 146, 32);
                allB.setBounds (168, 218, 146, 32);
                bar.setBounds (16, 262, 218, 22);
                stopB.setBounds (240, 258, 74, 30);
                baseBox.setBounds (16, 300, 298, 28);
                sendCurB.setBounds (16, 372, 298, 36);
                followT.setBounds (330, getHeight() - 84, getWidth() - 346, 28);
                list.setBounds (330, 132, getWidth() - 346, getHeight() - 306);
                // under the list: what to do with a sound (two rows: the names readable)
                const int W = getWidth() - 346, y1 = getHeight() - 168, y2 = y1 + 40;
                int x = 330, bw = (W - 2 * 6) / 3;
                for (auto* b : { &loadB, &playB, &writeB })
                {
                    b->setBounds (x, y1, bw, 34);
                    x += bw + 6;
                }
                x = 330;
                bw = (W - 3 * 6) / 4;
                for (auto* b : { &renameB, &deleteB, &importB, &folderB })
                {
                    b->setBounds (x, y2, bw, 34);
                    x += bw + 6;
                }
            }

        private:
            int getNumRows() override { return (int) entries.size(); }

            void paintOverChildren (juce::Graphics& g) override
            {
                if (! entries.empty()) return;
                g.setColour (cDim);
                g.setFont (juce::Font (juce::FontOptions (15.0f)));
                g.drawFittedText ("Empty. GET sounds from the synth, or IMPORT a .syx file.\nDouble-click a sound to load it into the plugin.",
                                  list.getBounds().reduced (20), juce::Justification::centred, 3);
            }

            void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
            {
                if (row < 0 || row >= (int) entries.size()) return;
                auto& e = entries[(size_t) row];
                if (sel) g.fillAll (cAccent.withAlpha (0.22f));
                g.setColour (cText);
                g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
                g.drawText (e.name, 10, 0, w - 260, h, juce::Justification::centredLeft);
                g.setColour (cDim);
                g.setFont (juce::Font (juce::FontOptions (13.0f)));
                g.drawText (e.from, w - 250, 0, 110, h, juce::Justification::centredLeft);
                g.drawText (e.when.formatted ("%d.%m.%Y %H:%M"), w - 136, 0, 126, h, juce::Justification::centredRight);
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { loadSelected(); }

            void timerCallback() override
            {
                if (! alive->load()) return;
                if (seenLib != session.libVersion) refreshList();
                update();
            }

            void update()
            {
                const bool on = session.connected();
                connectB.setButtonText (on ? "DISCONNECT" : "CONNECT");
                for (auto* b : { &findB, &curB, &progB, &bankB, &allB, &sendCurB, &playB, &writeB })
                    b->setEnabled (on);
                stopB.setEnabled (session.busy());
                if (chBox.getSelectedId() != session.channel) chBox.setSelectedId (session.channel, juce::dontSendNotification);
                bar.setVisible (session.busy());
                if (baseBox.getSelectedId() != session.programBase() + 1)
                    baseBox.setSelectedId (session.programBase() + 1, juce::dontSendNotification);
                followT.setEnabled (on);
                if (followT.getToggleState() != session.follow.load())
                    followT.setToggleState (session.follow.load(), juce::dontSendNotification);
                progress = session.total > 0 ? (double) session.done / (double) session.total : (session.busy() ? -1.0 : 0.0);
                repaint (0, getHeight() - 46, getWidth(), 46);
            }

            void fillPorts()
            {
                inBox.clear (juce::dontSendNotification);
                outBox.clear (juce::dontSendNotification);
                auto ins = Session::inputNames(), outs = Session::outputNames();
                for (int i = 0; i < ins.size(); i++) inBox.addItem (ins[i], i + 1);
                for (int i = 0; i < outs.size(); i++) outBox.addItem (outs[i], i + 1);
                // the ports used last; else one whose name has the synth's
                auto pick = [this] (juce::ComboBox& b, const juce::StringArray& names, const juce::String& last) {
                    int i = names.indexOf (last);
                    if (i < 0 && session.profile() != nullptr)
                        for (int k = 0; k < names.size() && i < 0; k++)
                            if (names[k].containsIgnoreCase (session.profile()->name)) i = k;
                    if (i >= 0) b.setSelectedId (i + 1, juce::dontSendNotification);
                    b.setTextWhenNothingSelected (names.isEmpty() ? "(no MIDI ports)" : "choose ...");
                };
                pick (inBox, ins, session.inName);
                pick (outBox, outs, session.outName);
            }

            void refreshList()
            {
                seenLib = session.libVersion;
                auto keep = list.getSelectedRow() >= 0 && list.getSelectedRow() < (int) entries.size()
                                ? entries[(size_t) list.getSelectedRow()].file : juce::File();
                entries = session.profile() ? session.library().list (*session.profile(), session.programBase()) : std::vector<Entry>();
                list.updateContent();
                for (int i = 0; i < (int) entries.size(); i++)
                    if (entries[(size_t) i].file == keep) list.selectRow (i);
                repaint();
            }

            bool selected (Dump& d)
            {
                int r = list.getSelectedRow();
                if (r < 0 || r >= (int) entries.size() || session.profile() == nullptr) return false;
                return session.library().read (*session.profile(), entries[(size_t) r].file, d, session.programBase());
            }

            void loadSelected()
            {
                Dump d;
                if (! selected (d)) return;
                session.lastDump = d;
                session.haveLast = true;
                if (session.hooks.load) session.hooks.load (d);
                if (session.follow.load() && session.connected()) session.sendToEdit (d);
                session.status = "Loaded " + d.name.quoted() + ".";
                session.error = false;
            }

            void writeSelected()
            {
                Dump d;
                if (! selected (d) || session.profile() == nullptr) return;
                auto* p = session.profile();
                auto* w = new juce::AlertWindow ("Write into the " + p->name + "?",
                                                 d.name.quoted() + " will replace the program in that place of the " + p->name
                                                     + "'s memory. That cannot be undone - GET it first if you want to keep it.",
                                                 juce::MessageBoxIconType::WarningIcon);
                juce::StringArray banks, progs;
                for (int b = 1; b <= p->banks; b++) banks.add ("Bank " + juce::String (b));
                for (int q = 1; q <= p->programs; q++) progs.add ("Program " + juce::String (q));
                w->addComboBox ("bank", banks);
                w->addComboBox ("prog", progs);
                if (d.program)
                {
                    w->getComboBoxComponent ("bank")->setSelectedItemIndex (d.bank);
                    w->getComboBoxComponent ("prog")->setSelectedItemIndex (d.prog);
                }
                w->addButton ("WRITE", 1);
                w->addButton ("Cancel", 0);
                Session* ses = &session;
                ask (*this, w, [ses, d] (int r, juce::AlertWindow& aw) {
                    if (r == 1)
                        ses->writeTo (d, aw.getComboBoxComponent ("bank")->getSelectedItemIndex(),
                                    aw.getComboBoxComponent ("prog")->getSelectedItemIndex());
                });
            }

            void renameSelected()
            {
                int r = list.getSelectedRow();
                if (r < 0 || r >= (int) entries.size()) return;
                auto e = entries[(size_t) r];
                auto* w = new juce::AlertWindow ("Rename", "The name the synth shows (up to "
                                                     + juce::String (session.profile()->nameLength) + " letters):",
                                                 juce::MessageBoxIconType::NoIcon);
                w->addTextEditor ("name", e.name);
                w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
                w->addButton ("Cancel", 0);
                Session* ses = &session;
                ask (*this, w, [ses, e] (int res, juce::AlertWindow& aw) {
                    if (res != 1 || ses->profile() == nullptr) return;
                    auto n = aw.getTextEditorContents ("name").substring (0, ses->profile()->nameLength);
                    if (n.trim().isNotEmpty() && ses->library().rename (*ses->profile(), e.file, n, ses->programBase()))
                        ses->libVersion++;
                });
            }

            void deleteSelected()
            {
                int r = list.getSelectedRow();
                if (r < 0 || r >= (int) entries.size()) return;
                auto e = entries[(size_t) r];
                auto* w = new juce::AlertWindow ("Delete " + e.name.quoted() + "?",
                                                 "From the library (into the computer's trash). The synth keeps its own copy.",
                                                 juce::MessageBoxIconType::NoIcon);
                w->addButton ("DELETE", 1);
                w->addButton ("Cancel", 0);
                Session* ses = &session;
                ask (*this, w, [ses, e] (int res, juce::AlertWindow&) {
                    if (res == 1 && (e.file.moveToTrash() || e.file.deleteFile())) ses->libVersion++;
                });
            }

            void importSyx()
            {
                chooser = std::make_unique<juce::FileChooser> ("Import .syx into the library", juce::File(), "*.syx");
                std::weak_ptr<std::atomic<bool>> live = alive;
                Session* ses = &session;
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                          | juce::FileBrowserComponent::canSelectMultipleItems,
                                      [ses, live] (const juce::FileChooser& fc) {
                                          auto l = live.lock();
                                          if (l == nullptr || ! l->load() || ses->profile() == nullptr) return;
                                          int n = 0;
                                          for (auto& f : fc.getResults()) n += ses->library().import (*ses->profile(), f, ses->programBase());
                                          if (! fc.getResults().isEmpty())
                                          {
                                              ses->status = n > 0 ? "Imported " + juce::String (n) + " sound" + (n == 1 ? "" : "s") + "."
                                                                : "No " + ses->profile()->name + " sounds in that file.";
                                              ses->error = n == 0;
                                              ses->libVersion++;
                                          }
                                      });
            }

            Session& session;
            std::shared_ptr<std::atomic<bool>> alive;
            Look look;
            juce::String title;
            juce::ComboBox inBox, outBox, chBox, bankBox, progBox, baseBox;
            juce::TextButton connectB, rescanB, findB, curB, progB, bankB, allB, stopB, sendCurB, loadB, playB, writeB, renameB,
                deleteB, importB, folderB;
            juce::ToggleButton followT;
            double progress = 0.0;
            juce::ProgressBar bar { progress };
            juce::ListBox list;
            std::vector<Entry> entries;
            int seenLib = -1;
            std::unique_ptr<juce::FileChooser> chooser;
        };

        // the panel over the plugin's window, the window dimmed round it; X, ESC or a click beside it closes it
        class Overlay : public juce::Component
        {
        public:
            Overlay (std::unique_ptr<Panel> p, std::function<void()> closed) : panel (std::move (p)), onClose (std::move (closed))
            {
                setName ("swtd-hw-overlay");
                addAndMakeVisible (*panel);
                close.setButtonText ("X");
                close.setColour (juce::TextButton::buttonColourId, cBox);
                close.setColour (juce::TextButton::textColourOffId, cText);
                close.onClick = [this] { dismiss(); };
                addAndMakeVisible (close);
                setWantsKeyboardFocus (true);
            }
            void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black.withAlpha (0.55f)); }
            void resized() override
            {
                const float s = juce::jmin (1.0f, (getWidth() - 16.0f) / (float) panel->getWidth(), (getHeight() - 16.0f) / (float) panel->getHeight());
                const float x = (getWidth() - panel->getWidth() * s) * 0.5f, y = (getHeight() - panel->getHeight() * s) * 0.5f;
                panel->setTransform (juce::AffineTransform::scale (s).translated (x, y));
                close.setTransform (panel->getTransform());
                close.setBounds (panel->getWidth() - 42, 8, 32, 28);
            }
            void mouseDown (const juce::MouseEvent& e) override
            {
                if (! panel->getBoundsInParent().contains (e.getPosition())) dismiss();
            }
            bool keyPressed (const juce::KeyPress& k) override
            {
                if (k == juce::KeyPress::escapeKey) { dismiss(); return true; }
                return false;
            }
            void dismiss()
            {
                juce::Component::SafePointer<Overlay> me (this);
                juce::MessageManager::callAsync ([me] { if (me != nullptr && me->onClose) me->onClose(); });
            }

        private:
            std::unique_ptr<Panel> panel;
            std::function<void()> onClose;   // (its owner, the button, lets it go)
            juce::TextButton close;
        };

        class LinkButton : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
        {
        public:
            LinkButton (Session& s, std::shared_ptr<std::atomic<bool>> a, juce::String t) : session (s), alive (std::move (a)), text (std::move (t))
            {
                setMouseCursor (juce::MouseCursor::PointingHandCursor);
                setTooltip ("The hardware link: your real synth's sounds into a library, back into the synth, and its knobs"
                            " turned from here (FOLLOW).");
                startTimer (250);
            }
            void paint (juce::Graphics& g) override
            {
                auto r = getLocalBounds().toFloat().reduced (1.0f);
                float rad = r.getHeight() * 0.5f;
                g.setColour (juce::Colour (0xff0b1012).withAlpha (over ? 1.0f : 0.85f));
                g.fillRoundedRectangle (r, rad);
                g.setColour (cAccent.withAlpha (over ? 1.0f : 0.75f));
                g.drawRoundedRectangle (r.reduced (0.6f), rad, 1.2f);
                auto led = juce::Rectangle<float> (r.getHeight() * 0.42f, r.getHeight() * 0.42f).withCentre ({ r.getX() + rad, r.getCentreY() });
                bool on = alive->load() && session.connected();
                g.setColour (on ? (session.busy() && blink ? cAccent : cGreen) : juce::Colour (0xff2a3338));
                g.fillEllipse (led);
                g.setColour (cAccent.withAlpha (over ? 1.0f : 0.85f));
                g.setFont (juce::Font (juce::FontOptions (r.getHeight() * 0.56f, juce::Font::bold)));
                g.drawText (text, r.withTrimmedLeft (rad * 1.7f).withTrimmedRight (rad * 0.6f), juce::Justification::centred);
            }
            void mouseEnter (const juce::MouseEvent&) override { over = true; repaint(); }
            void mouseExit (const juce::MouseEvent&) override { over = false; repaint(); }
            ~LinkButton() override
            {
                if (overlay != nullptr && overlay->getParentComponent() != nullptr) overlay->getParentComponent()->removeChildComponent (overlay.get());
            }
            void mouseUp (const juce::MouseEvent& e) override
            {
                if (e.mods.isPopupMenu() || ! getLocalBounds().contains (e.getPosition())) return;
                if (alive->load()) open();
            }
            // the panel, over the whole window (this button owns it: it goes with the editor)
            void open()
            {
                auto* top = getTopLevelComponent();
                if (overlay == nullptr)
                {
                    juce::Component::SafePointer<LinkButton> me (this);
                    overlay = std::make_unique<Overlay> (std::make_unique<Panel> (session, alive), [me] {
                        if (me == nullptr || me->overlay == nullptr) return;
                        if (auto* p = me->overlay->getParentComponent()) p->removeChildComponent (me->overlay.get());
                        me->overlay.reset();
                    });
                    top->addAndMakeVisible (*overlay);
                }
                overlay->setBounds (top->getLocalBounds());
                overlay->toFront (true);
            }
            std::unique_ptr<Overlay> overlay;

        private:
            void timerCallback() override
            {
                blink = ! blink;
                repaint();
            }
            Session& session;
            std::shared_ptr<std::atomic<bool>> alive;
            juce::String text;
            bool over = false, blink = false;
        };
    }

    std::unique_ptr<juce::Component> Session::makeButton (const juce::String& label)
    {
        return std::make_unique<LinkButton> (*this, alive, label);
    }

    void Session::showPanel (juce::Component& button)
    {
        if (auto* b = dynamic_cast<LinkButton*> (&button)) b->open();
    }
}
