#pragma once
// SWTD HARDWARE LINK - a librarian for the real synth a plugin is modelled on, as a building block for every plugin.
//
// The plugin opens the synth's MIDI ports itself (a VST3 host passes no SysEx to a plugin). It asks the synth for its
// sounds (the one being played, a program, a bank, all), keeps them in a library folder (one .syx per sound, exactly
// as it came: what the plugin does not understand is kept too), sends them back (to play, or written into a program
// place), and while FOLLOW is on, turning a knob in the plugin turns it on the synth too (NRPN).
//
// What a synth is - its SysEx, its packing, its NRPN numbers - comes from a description in JSON
// (synths/<maker>-<model>.json, format "swtd-synth/1"), shared with 0MN1. The plugin adds only what its own sound
// has to do with the synth's bytes (Session::Hooks).
//
//   Files: SwtdHw.h, SwtdHw.cpp (one source file to add), synths/*.json (as binary data), juce_audio_devices.
//
//   session.setProfile (Profile::fromJson (json, err));          // once
//   session.hooks.load = [&] (const Dump& d) { ... };            // a sound into the plugin
//   session.hooks.current = [&] (std::vector<uint8_t>& raw) {...} // the plugin's sound as the synth's bytes
//   editor: addAndMakeVisible (session.makeButton ("HW LINK"));     // its panel: ports, GET, the library, FOLLOW

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace swtd::hw
{
    using Bytes = std::vector<uint8_t>;

    // a sound from the synth (or a file): its packed bytes exactly as they came, and where it came from
    struct Dump
    {
        bool program = false;     // a program dump (bank, prog known), else the edit buffer
        int bank = -1, prog = -1; // from 0, whatever the synth counts from
        Bytes packed;             // the data between the header and F7
        Bytes raw;                // unpacked
        juce::String name;
    };

    // one NRPN parameter of the description; dump: its byte(s) in the unpacked data (-1: not in a dump)
    struct Nrpn
    {
        int n = 0, min = 0, max = 127, dump = -1, dumpHigh = -1, dumpDiv = 1;
        juce::String name;
        bool verify = false;
        int fromRaw (const Bytes& raw) const;   // the value as the synth wants it over NRPN (-1: none)
    };

    // a synth's description (synths/*.json)
    class Profile
    {
    public:
        static std::unique_ptr<Profile> fromJson (const juce::String& json, juce::String& error);

        juce::String id, name, maker;
        int banks = 16, programs = 16, programBase = 0, dataBytes = 0, nameAt = -1, nameLength = 0, versionAt = -1;
        std::vector<Nrpn> nrpns;

        Bytes inquiry() const;
        bool isInquiryReply (const Bytes& m) const;
        Bytes requestEdit() const;
        Bytes requestProgram (int bank, int prog, int base) const;   // prog from 0; base: the synth's first number
        Bytes editDump (const Dump&) const;
        Bytes programDump (const Dump&, int bank, int prog, int base) const;
        bool parse (const Bytes& m, Dump& out, int base) const;       // a dump of this synth? (fills out)
        juce::String nameOf (const Bytes& raw) const;
        juce::String place (int bank, int prog) const;               // "B03 P07" (from 1, as the panel shows)

        static Bytes pack (const Bytes& raw);
        static Bytes unpack (const uint8_t* d, size_t n);

    private:
        // a message's template: bytes, and -1 {bank}, -2 {prog}, -3 {data}, -4 ?? (any byte)
        using Tpl = std::vector<int>;
        static Tpl tpl (const juce::String& s);
        static Bytes build (const Tpl& t, int bank, int prog, const Bytes* data);
        static bool match (const Tpl& t, const Bytes& m, int& bank, int& prog, size_t& dataAt, size_t& dataLen);
        Tpl tReqEdit, tReqProg, tEdit, tProg, tInq, tInqReply;
    };

    // how bytes get to and from the synth: its MIDI ports (or, in a test, a pretend synth)
    class Transport
    {
    public:
        virtual ~Transport() = default;
        virtual void send (const Bytes& m) = 0;   // a SysEx message (F0..F7) or 1-3 channel bytes
        std::function<void (const Bytes&)> receive; // from any thread
    };

    class MidiTransport : public Transport, private juce::MidiInputCallback
    {
    public:
        ~MidiTransport() override;
        // false: error says why (a port in use, gone)
        bool open (const juce::String& inId, const juce::String& outId, juce::String& error);
        void close();
        void send (const Bytes& m) override;

    private:
        void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
        std::unique_ptr<juce::MidiInput> in;
        std::unique_ptr<juce::MidiOutput> out;
    };

    // a sound in the library: a .syx file
    struct Entry
    {
        juce::File file;
        juce::String name, from;   // from: "B03 P07", "edit buffer", "imported"
        juce::Time when;
    };

    class Library
    {
    public:
        explicit Library (juce::File folder) : dir (std::move (folder)) {}
        juce::File folder() const { return dir; }
        std::vector<Entry> list (const Profile&, int base) const;
        juce::File add (const Profile&, const Dump&, int base);      // the file written ("" when it failed)
        bool read (const Profile&, const juce::File&, Dump&, int base) const;
        int import (const Profile&, const juce::File& syx, int base); // every dump in it, how many
        bool rename (const Profile&, const juce::File&, const juce::String& name, int base);

    private:
        juce::File dir;
    };

    // the link: ports, requests one at a time (a dump over DIN MIDI takes 1.5 s), FOLLOW
    class Session : private juce::Timer
    {
    public:
        explicit Session (juce::String productName);
        ~Session() override;

        void setProfile (std::unique_ptr<Profile> p);
        const Profile* profile() const { return prof.get(); }

        struct Hooks
        {
            std::function<void (const Dump&)> load;                 // a sound into the plugin
            std::function<bool (const Dump* base, Bytes& raw)> current; // the plugin's sound as raw bytes (base: kept bytes)
            std::function<void (const Dump&)> received;             // (optional) every dump that arrives
            std::function<void (std::vector<std::pair<int, int>>&)> extras; // FOLLOW: NRPNs not in a dump (number, value)
        } hooks;

        // ports (remembered per product)
        static juce::StringArray inputNames(), outputNames();
        bool connect (const juce::String& inName, const juce::String& outName);
        void disconnect();
        bool connected() const { return transport != nullptr; }
        juce::String inName, outName;
        int channel = 1;                 // FOLLOW's NRPNs on this MIDI channel

        // a pretend synth instead of the ports (tests)
        void useTransport (std::unique_ptr<Transport> t);

        // what to do; each queues its requests
        void detect();
        void getCurrent();
        void getProgram (int bank, int prog);
        void getBank (int bank);
        void getAll();
        void cancel();
        bool sendToEdit (const Dump&);                  // the synth plays it (nothing stored there)
        bool writeTo (const Dump&, int bank, int prog); // into the synth's memory
        bool sendCurrent();                             // the plugin's sound to the edit buffer

        // FOLLOW: the plugin's sound sent as NRPN, the bytes that changed (call often; cheap)
        std::atomic<bool> follow { false };
        void followNow();

        Library& library() { return *lib; }
        void setLibraryFolder (const juce::File& f) { lib = std::make_unique<Library> (f); }
        void poll();                     // (what the timer does: the inbox, timeouts, FOLLOW; tests call it)
        Dump lastDump;                   // the sound last received or loaded (kept bytes for a send)
        bool haveLast = false;

        // the state shown: status line, busy, progress
        juce::String status;
        bool error = false;
        int done = 0, total = 0;
        bool busy() const { return ! queue.empty() || waiting; }
        std::function<void()> changed;   // (on the message thread)

        juce::String detected;           // "Take 5 (OS 1.2.3)" after detect
        int libVersion = 0;              // (counts up when the library changes)
        int programBase() const { return base; }
        bool programBaseSure() const { return baseSure; }
        void setProgramBase (int b) { base = b; baseSure = true; saveSettings(); }   // (the user knows)
        void forgetProgramBase() { base = prof ? prof->programBase : 0; baseSure = false; probeLow = probeHigh = -1; saveSettings(); }

        // the panel and the button that opens it
        std::unique_ptr<juce::Component> makeButton (const juce::String& label);
        void showPanel (juce::Component& button);   // (the button made by makeButton)

        void saveSettings();

    private:
        // probe: a program request with the raw number prog (0, or one past the last): which way the synth counts
        struct Req { enum Kind { inquiry, edit, program, probe } kind = edit; int bank = 0, prog = 0, tries = 0; bool load = false; };
        int probeLow = -1, probeHigh = -1;   // (-1 not asked, 0 no answer, 1 answered)
        void timerCallback() override;
        void startNext();
        void got (const Bytes& m);
        void say (const juce::String& s, bool err = false);
        void probed (bool answered);
        void sendNrpn (int n, int v);
        juce::PropertiesFile& settings();

        juce::String product;
        std::unique_ptr<Profile> prof;
        std::unique_ptr<Transport> transport;
        std::unique_ptr<Library> lib;
        std::unique_ptr<juce::PropertiesFile> props;

        std::mutex inLock;
        std::deque<Bytes> inbox;
        std::deque<Req> queue;
        Req cur;
        bool waiting = false;
        double sentAt = 0.0;
        int base = 0;
        bool baseSure = false;
        Bytes followed;                  // the raw bytes last sent
        std::vector<std::pair<int, int>> followedExtras;
        bool followWas = false;
        double lastFollow = 0.0;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };
}
