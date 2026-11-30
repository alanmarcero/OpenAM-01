#pragma once
// SWTD PHONE REMOTE - the BR41NROD phone remote as a building block for every plugin and tool.
//
// A tiny web server on the local network. A phone on the same Wi-Fi scans the QR code and gets a page with big
// controls (knobs, faders, buttons, pads, presets) - nothing to install on the phone. Every API call needs the
// secret key that is part of the QR link. Values from the phone are applied on the message thread.
//
// Off until the user switches it on (so no firewall question at load). On/off and the key are remembered per
// product, so a phone's bookmark keeps working. Several instances in one project each get their own port.
//
//   remote.addParam ("cutoff", "CUTOFF", "FILTER", swtd::remote::Kind::knob);   // an APVTS parameter
//   remote.addAction ("fill", "FILL", "PERFORM", [this] { ... });                  // a pad / button
//   remote.addValue ("x", "SCENE", "MAIN", Kind::hfader, getter, setter);          // anything else
//   remote.setPresetHooks (...);   remote.start();   ... editor: addAndMakeVisible (remote.makeButton());
//
// Files: SwtdRemote.h, SwtdRemote.cpp (one source file to add), SwtdRemotePage.inc, qrcodegen/.

#include <juce_gui_basics/juce_gui_basics.h>
#if JUCE_MODULE_AVAILABLE_juce_audio_processors
 #include <juce_audio_processors/juce_audio_processors.h>
 #define SWTD_REMOTE_PARAMS 1
#else
 namespace juce { class AudioProcessor; class RangedAudioParameter; }   // an app without plugin parameters
 #define SWTD_REMOTE_PARAMS 0
#endif

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace swtd::remote
{
    enum class Kind { knob, fader, hfader, toggle, choice, trigger, pad, hold };   // hold: addValue, 1 while pressed

    class Server;

    class Remote : private juce::Timer
    {
    public:
        // product: "PROBLEM 12" (shown on the phone, names the settings file). accent: the phone page's colour.
        Remote (juce::String product, juce::Colour accent, juce::AudioProcessor* processor = nullptr);
        ~Remote() override;

        // ---- what the phone shows (call before the editor opens; groups appear in the order first used)
        void addParam (const juce::String& paramId, const juce::String& label, const juce::String& group, Kind kind = Kind::knob);
        void addAction (const juce::String& id, const juce::String& label, const juce::String& group,
                        std::function<void()> action, Kind kind = Kind::trigger);
        // a value that is not a parameter (0..1); getter/setter run on the message thread. options: for Kind::choice
        void addValue (const juce::String& id, const juce::String& label, const juce::String& group, Kind kind,
                       std::function<float()> get, std::function<void (float)> set,
                       std::function<juce::String()> text = {}, juce::StringArray options = {}, float defaultValue = 0.0f);
        // lit state for pads / triggers (e.g. a mute that is on); message thread
        void setLitGetter (const juce::String& id, std::function<bool()> lit);
        // presets: prev / next / name (message thread). Without hooks: the processor's programs, if it has any.
        void setPresetHooks (std::function<void (int delta)> step, std::function<juce::String()> name);
        // new option names for a control (e.g. the scene names at both ends of an hfader); the phone rebuilds itself
        void setOptions (const juce::String& id, const juce::StringArray& options);
        // a short line under the title on the phone (e.g. "PATTERN A3 · 128 BPM"); message thread
        void setStatusGetter (std::function<juce::String()> status);

        // ---- on / off (remembered). start(): switches on only if the user had it on last time
        void start();
        bool setEnabled (bool on);      // false: no port could be opened
        bool isEnabled() const;
        juce::String url() const;       // http://<lan address>:<port>/?k=<key>, empty when off
        int connectedPhones() const;
        void newKey();                  // old QR codes stop working
        std::function<void()> onChange; // on / off / phones changed (message thread)

        // ---- the editor's part: a small "PHONE" button that opens the panel with the QR code.
        // hardware: a moulded key with an LED (photoreal panels). flat: a plain rounded key (flat UIs).
        // lamp: only a square lamp and the word, like a status lamp in a header (fill = the unlit lamp).
        // font: the panel's own font (left out: a bold sans that fits the height).
        enum class Style { hardware, flat, lamp };
        std::unique_ptr<juce::Component> makeButton (juce::Colour text = juce::Colour (0xffd8dde2),
                                                     juce::Colour fill = juce::Colour (0xff15181b),
                                                     Style style = Style::hardware, juce::Font font = juce::Font (juce::FontOptions (1.0f)));
        void showPanel (juce::Component& anchor);
        void showPanel (juce::Component& parent, juce::Rectangle<int> areaInParent);   // for a key the panel draws itself

        // ---- the user's own page. EDIT on the phone: hide, add (any plugin parameter), move, rename, other control
        // type, own tabs. Saved per product on this computer; the controls added above are the default and RESET.
        bool hasCustomLayout() const { return ! custom.empty(); }
        void resetLayout();
        bool applyLayout (const juce::String& json);   // false: nothing usable in it (kept as it was)

        // the JSON the phone polls / the layout it builds itself from / everything it can choose (public for the tests)
        juce::String layoutJson() const;
        juce::String stateJson();
        juce::String catalogJson() const;

    private:
        struct Control
        {
            juce::String id, label, group;
            Kind kind = Kind::knob;
            juce::RangedAudioParameter* param = nullptr;
            std::function<float()> get;
            std::function<void (float)> set;
            std::function<juce::String()> text;
            std::function<void()> action;
            std::function<bool()> lit;
            juce::StringArray options;
            float defaultValue = 0.0f;
            int gestureMs = 0;          // > 0: a change gesture is open, closed this many ms after the last value
            bool extra = false;         // not on the default page, only in the list for EDIT
            std::vector<Kind> kinds;    // the control types the user may pick for it
            juce::StringArray steps;    // the list for Kind::choice when the user picks it for a parameter
        };
        struct Item { int index; Kind kind; juce::String label; };
        struct Page { juce::String title; std::vector<Item> items; };

        void timerCallback() override;
        void prepare();                  // adds the remaining parameters for EDIT, loads the user's page
        std::vector<Page> pages() const; // what the phone shows now
        void layoutChanged();
        int indexOf (const juce::String& id) const;
        void command (const juce::String& action, const juce::String& id, double value);
        Control* find (const juce::String& id);
        juce::PropertiesFile& settings();
        int basePort() const;

        juce::String product;
        juce::Colour accent;
        juce::AudioProcessor* processor;
        std::vector<Control> controls;
        juce::StringArray groups, missing;
        std::function<void (int)> presetStep;
        std::function<juce::String()> presetName, status;
        std::unique_ptr<Server> server;
        std::unique_ptr<juce::PropertiesFile> props;
        std::vector<Page> custom;
        std::vector<int> shown;          // control indices on the current page (only those go into the state)
        bool prepared = false;
        int lastPhones = -1, layoutVersion = 1;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Remote)
    };

    // The QR code as a component (also used by the panel).
    class QrView : public juce::Component
    {
    public:
        void setText (const juce::String& t);
        void paint (juce::Graphics&) override;
    private:
        juce::String text;
        std::vector<std::vector<bool>> modules;
    };

    // ---- the bits of HTTP the server needs (public for the tests)
    struct HttpRequest { bool ok = false; std::string method, path, body; std::map<std::string, std::string> query; };
    HttpRequest parseHttpRequest (const std::string& head);
    std::string urlDecode (const std::string& s);
    juce::String jsonString (const juce::String& s);   // with the quotes
    bool sameSecret (const std::string& a, const std::string& b);
}
