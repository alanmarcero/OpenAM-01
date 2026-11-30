/* SwtdHelp.h: tooltips and the ? button, the same in every swtdr34mz plugin.

   - swtd::Tips: a TooltipWindow over the editor. Hover over a control: its name in bold and one line on what it
     does (the line comes from the plugin's manual, TipsText.h, made by the manual tools). The plugin gives it a
     finder: for the component under the mouse (and the mouse there), the control's parameter and/or its printed
     label. Anything else with a JUCE tooltip (setTooltip) shows that.
   - swtd::HelpButton: a small round "?" with two items: Open the manual (the homepage's /manuals/<slug>/) and
     Tooltips on / off. The switch is one setting for all the plugins (Documents/../swtdr34mz/help.settings).

   Use (in the editor):   swtd::Tips tips { this, "aria", kTips };    (a member, after the panel; then in the
                          constructor tips.setFinder(...): the control under the mouse -> its parameter / label)
                          swtd::HelpButton help { "aria" };  addAndMakeVisible(help);  help.setBounds(...)
*/
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>

namespace swtd {

struct TipText { const char *key, *text; };   /* key: a printed label in capitals ("CUTOFF"), text: one short line */

struct HelpSettings {
    static juce::PropertiesFile &file()
    {
        static juce::PropertiesFile f([] {
            juce::PropertiesFile::Options o;
            o.applicationName = "help"; o.folderName = "swtdr34mz"; o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            return o; }());
        return f;
    }
    static bool tips() { return file().getBoolValue("tooltips", true); }
    static void setTips(bool on) { file().setValue("tooltips", on); file().saveIfNeeded(); }
};

/* what a finder returns for the thing under the mouse: a parameter, a printed label, or both */
struct Found {
    juce::AudioProcessorParameter *param = nullptr;
    juce::String label;
};

class Tips : public juce::TooltipWindow
{
public:
    using Finder = std::function<Found(juce::Component &, juce::Point<int>)>;   /* (point: in that component) */

    template <size_t N>
    Tips(juce::Component *editor, Finder f, const char *slug, const TipText (&table)[N])
        : juce::TooltipWindow(editor, 650), finder(std::move(f)), tips(table), nTips((int)N)
    {
        juce::ignoreUnused(slug);
        setLookAndFeel(&look);
        setAlwaysOnTop(true);
    }
    template <size_t N>
    Tips(juce::Component *editor, const char *slug, const TipText (&table)[N]) : Tips(editor, Finder(), slug, table) {}
    ~Tips() override { setLookAndFeel(nullptr); }
    void setFinder(Finder f) { finder = std::move(f); }

    juce::String getTipFor(juce::Component &c) override
    {
        if (!HelpSettings::tips() || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()) return {};
        if (finder) {
            auto pos = c.getMouseXYRelative();
            Found fd = finder(c, pos);
            if (fd.param != nullptr || fd.label.isNotEmpty()) {
                juce::String full = fd.param != nullptr ? fd.param->getName(64).trim() : juce::String();
                juce::String name = (fd.label.isNotEmpty() ? fd.label : full).replaceCharacters("\n", " ").trim();
                juce::String desc = describe(name);
                if (desc.isEmpty() && full.isNotEmpty()) desc = describe(full);
                if (desc.isEmpty()) desc = generic(name);
                if (desc.isEmpty() && full.isNotEmpty()) desc = generic(full);
                if (desc.isEmpty() && (name.length() <= 2 || name.containsOnly("0123456789 ."))) return {};   /* ("1": says nothing) */
                return name.toUpperCase() + (desc.isNotEmpty() ? "\n" + desc : juce::String());
            }
        }
        /* a control's own JUCE tooltip ("NAME: value"): with the manual's line for NAME */
        auto t = juce::TooltipWindow::getTipFor(c);
        if (t.isNotEmpty() && !t.containsChar('\n')) {
            auto nm = t.upToFirstOccurrenceOf(":", false, false).trim();
            auto d = describe(nm);
            if (d.isEmpty()) d = generic(nm);
            if (d.isNotEmpty()) t << "\n" << d;
        }
        return t;
    }

    /* a line for the controls every synth has, when the manual has none of its own (the last word decides) */
    static juce::String generic(const juce::String &label)
    {
        static const TipText g[] = {
            { "ATTACK", "How fast it fades in." }, { "DECAY", "How fast it falls after the start." },
            { "SUSTAIN", "The level while you hold the key." }, { "RELEASE", "How long it rings after you let go." },
            { "CUTOFF", "Bright or dark." }, { "FREQ", "The frequency: pitch, or speed." }, { "FREQUENCY", "The frequency: pitch, or speed." },
            { "RESONANCE", "The whistle at the cutoff." }, { "RESO", "The whistle at the cutoff." }, { "RES", "The whistle at the cutoff." },
            { "RATE", "Speed." }, { "SPEED", "Speed." }, { "AMOUNT", "How much." }, { "AMT", "How much." }, { "DEPTH", "How much." },
            { "LEVEL", "Loudness." }, { "VOLUME", "Loudness." }, { "PAN", "Left or right." }, { "MIX", "Dry or wet, or the balance." },
            { "WAVE", "The waveform." }, { "SHAPE", "The waveform's shape." }, { "DEST", "Where it goes." }, { "DESTINATION", "Where it goes." },
            { "SOURCE", "What moves it." }, { "GLIDE", "Notes slide into each other." }, { "PORTAMENTO", "Notes slide into each other." },
            { "DETUNE", "A little out of tune: wider, fatter." }, { "FINE", "Fine tuning." }, { "TUNE", "Tuning." }, { "COARSE", "Tuning in semitones." },
            { "OCTAVE", "Octave up or down." }, { "NOISE", "Hiss." }, { "SYNC", "Locks to the tempo, or to the other oscillator." },
            { "TRACK", "High notes brighter (keyboard tracking)." }, { "KB TRACK", "High notes brighter (keyboard tracking)." }, { "KEYTRACK", "High notes brighter (keyboard tracking)." },
            { "VELOCITY", "Play harder: more of it." }, { "VELO", "Play harder: more of it." }, { "DRIVE", "Dirt." },
            { "PW", "Pulse width: hollow to thin." }, { "PULSE WIDTH", "Pulse width: hollow to thin." }, { "FEEDBACK", "How often it repeats." },
            { "TIME", "Time." }, { "SWING", "Groove: every second step later." }, { "TEMPO", "Speed." }, { "BPM", "Speed." },
            { "SPREAD", "Wider in stereo." }, { "WIDTH", "Stereo width." }, { "GATE", "Note length." }, { "LENGTH", "How many steps." },
            { "DELAY", "Echo, or a wait before it starts." }, { "REVERB", "Room." }, { "CHORUS", "Wider, shimmering." },
            { "HOLD", "Notes keep playing." }, { "LATCH", "Notes keep playing after you let go." }, { "UNISON", "All voices on one note: fat." },
            { "SUB", "An octave below." }, { "RING", "Ring modulation: bells and metal." }, { "ENV", "Envelope amount." },
            { "ENV AMT", "How much the envelope moves it." }, { "MONO", "One note at a time." }, { "LOOP", "Repeats like an LFO." },
        };
        auto words = juce::StringArray::fromTokens(label.toUpperCase().replaceCharacters("_-/.:", "     "), " ", "");
        words.removeEmptyStrings();
        for (int k = juce::jmin(2, words.size()); k >= 1; --k) {
            juce::StringArray tail; for (int i = words.size() - k; i < words.size(); ++i) tail.add(words[i]);
            auto key = tail.joinIntoString(" ");
            for (auto &t : g) if (key == t.key) return t.text;
        }
        return {};
    }

    /* the manual's line for a label: the whole label, then its words from the end ("FILTER CUTOFF": "CUTOFF") */
    juce::String describe(juce::String label) const
    {
        auto norm = [](juce::String s) {
            s = s.toUpperCase().replaceCharacters("_-/.:", "     ");
            return s.retainCharacters("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 +>&").trim().replace("  ", " ");
        };
        juce::String n = norm(label);
        auto find = [&](const juce::String &k) -> juce::String {
            for (int i = 0; i < nTips; ++i) if (k == tips[i].key) return juce::String::fromUTF8(tips[i].text);
            return {};
        };
        if (auto t = find(n); t.isNotEmpty()) return t;
        auto words = juce::StringArray::fromTokens(n, " ", "");
        for (int start = 1; start < words.size(); ++start) {           /* drop words from the front */
            juce::StringArray rest; for (int i = start; i < words.size(); ++i) rest.add(words[i]);
            if (auto t = find(rest.joinIntoString(" ")); t.isNotEmpty()) return t;
        }
        for (int end = words.size() - 1; end > 0; --end) {             /* or a number at the back ("CUTOFF 1") */
            if (words[end].length() > 2 && !words[end].containsOnly("0123456789")) break;
            juce::StringArray head; for (int i = 0; i < end; ++i) head.add(words[i]);
            if (auto t = find(head.joinIntoString(" ")); t.isNotEmpty()) return t;
        }
        return {};
    }

private:
    struct Look : juce::LookAndFeel_V4 {
        static juce::Font nameFont() { return juce::Font(juce::FontOptions(15.0f, juce::Font::bold)).withExtraKerningFactor(0.04f); }
        static juce::Font textFont() { return juce::Font(juce::FontOptions(13.5f)); }
        static constexpr int W = 270, P = 10;
        juce::Rectangle<int> getTooltipBounds(const juce::String &tip, juce::Point<int> pos, juce::Rectangle<int> area) override
        {
            auto lines = juce::StringArray::fromLines(tip);
            float w = 0;
            juce::AttributedString as = text(tip);
            juce::TextLayout tl; tl.createLayout(as, (float)(W - 2 * P));
            for (int i = 0; i < tl.getNumLines(); ++i) w = juce::jmax(w, tl.getLine(i).getLineBoundsX().getLength());
            int ww = juce::jmin(W, (int)std::ceil(w) + 2 * P + 2), hh = (int)std::ceil(tl.getHeight()) + 2 * P - 2;
            int x = pos.x + 14, y = pos.y + 20;
            if (x + ww > area.getRight()) x = pos.x - ww - 6;
            if (y + hh > area.getBottom()) y = pos.y - hh - 8;
            return juce::Rectangle<int>(x, y, ww, hh).constrainedWithin(area);
        }
        void drawTooltip(juce::Graphics &g, const juce::String &tip, int w, int h) override
        {
            auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(0.5f);
            g.setColour(juce::Colour(0xf20b1012)); g.fillRoundedRectangle(r, 7.0f);
            g.setColour(juce::Colour(0xff00f6ff).withAlpha(0.85f)); g.drawRoundedRectangle(r, 7.0f, 1.2f);
            juce::TextLayout tl; tl.createLayout(text(tip), (float)(W - 2 * P));
            tl.draw(g, juce::Rectangle<float>((float)P, (float)P - 2.0f, (float)(w - 2 * P), (float)(h - 2 * P + 2)));
        }
        static juce::AttributedString text(const juce::String &tip)
        {
            juce::AttributedString as;
            auto lines = juce::StringArray::fromLines(tip);
            as.append(lines[0], nameFont(), juce::Colour(0xff00f6ff));
            if (lines.size() > 1) {
                lines.remove(0);
                as.append("\n" + lines.joinIntoString(" "), textFont(), juce::Colour(0xffe6fbfc));
            }
            as.setWordWrap(juce::AttributedString::byWord);
            as.setLineSpacing(2.0f);
            return as;
        }
    } look;

    Finder finder;
    const TipText *tips;
    int nTips;
};

/* the round "?": Open the manual, Tooltips on / off */
class HelpButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit HelpButton(juce::String manualSlug) : slug(std::move(manualSlug))
    {
        setTooltip("HELP\nThe manual, and tooltips on / off.");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTitle("Help"); setDescription("The manual, and tooltips on or off");
    }
    /* its place in the editor: centre at (cx, cy) and diameter d, as fractions of the editor's width and height
       (d of the width), so it scales with the window; cy < 0: -cy of the width (a window whose height changes) */
    void place(float cx, float cy, float d)
    {
        if (auto *p = getParentComponent()) {
            float W = (float)p->getWidth(), H = (float)p->getHeight(), s = juce::jmax(16.0f, d * W);
            setBounds(juce::Rectangle<float>(s, s).withCentre({ cx * W, cy < 0.0f ? -cy * W : cy * H }).toNearestInt());
            toFront(false);
        }
    }
    void paint(juce::Graphics &g) override
    {
        auto r = getLocalBounds().toFloat().reduced(1.0f);
        float d = juce::jmin(r.getWidth(), r.getHeight());
        auto c = r.withSizeKeepingCentre(d, d);
        g.setColour(juce::Colour(0xff0b1012).withAlpha(over ? 1.0f : 0.85f)); g.fillEllipse(c);
        g.setColour(juce::Colour(0xff00f6ff).withAlpha(over ? 1.0f : 0.75f)); g.drawEllipse(c.reduced(0.6f), 1.2f);
        g.setFont(juce::Font(juce::FontOptions(d * 0.68f, juce::Font::bold)));
        g.drawText("?", c.translated(0.0f, -0.3f), juce::Justification::centred);
    }
    void mouseEnter(const juce::MouseEvent &) override { over = true; repaint(); }
    void mouseExit(const juce::MouseEvent &) override { over = false; repaint(); }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!getLocalBounds().contains(e.getPosition())) return;
        juce::PopupMenu m;
        m.addItem(1, "Open the manual");
        m.addItem(2, "Tooltips", true, HelpSettings::tips());
        juce::String s = slug;
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [s](int r) {
            if (r == 1) juce::URL("https://swtdr34mz-afk.github.io/manuals/" + s + "/").launchInDefaultBrowser();
            if (r == 2) HelpSettings::setTips(!HelpSettings::tips());
        });
    }
private:
    juce::String slug;
    bool over = false;
};

} // namespace swtd
