/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* The editor: the SH-01A's own face on a rack front between two ears, drawn at 2000 x 714 and scaled to the window
 * (drag the corner). The synth panel runs across the top (LFO, VCO, SOURCE MIXER, VCF, VCA, ENV), and under it
 * WAVE FORM, BENDER, TRANSPOSE, PORTAMENTO, MENU, the display (here a backlit LCD), VALUE, the name and TUNE.
 * OpenAM-01's own controls sit with them in the same style: the ASSIGN cell after ENV's, and under
 * the display PREV and NEXT, the patch keys 1-8 over the function keys (1 over LOAD, as on the unit), BANK - and +,
 * WRITE, IMPORT, 2 OCT, SCALE, TEMPO and VOLUME.
 *
 * The LCD shows the patch and the last control touched; a click on it lists every patch (and WRITE, IMPORT), the
 * wheel over it steps through them. MENU holds what the SH-01A keeps in its SYSTEM: NOISE MODE, LFO MODE, and
 * OpenAM-01's own VOICES, HOST SYNC and QUALITY. A right click on a control maps a MIDI controller to it, as in the
 * Open plugins. */
#pragma once
#include "PluginProcessor.h"
#include "suite/ExtendedSettingsDialog.h"
#include "suite/PatchBrowserComponent.h"
#include "suite/SuiteToolbar.h"
#include "ui/Look.h"

class Am01Panel : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 2000, H = 1020;
    explicit Am01Panel(Am01Processor &);
    ~Am01Panel() override;
    void paint(juce::Graphics &) override;

    Am01Processor &proc;
    struct Live {
        virtual ~Live() = default;
        virtual void poll() = 0;
    };

    void touch(int p);                           /* a control in hand: its value on the LCD for a moment */
    void message(const juce::String &);          /* a line on the LCD for a moment */
    juce::String lcdLine(int row, bool pointedAt = false) const;   /* pointedAt: the mouse is over the LCD */
    void patchMenu(juce::Rectangle<int> screen);
    void setupMenu(juce::Rectangle<int> screen);
    void writeDialog();
    void importPatches();
    void gotoProgram(int index);
    void stepPatch(int d);                       /* PREV, NEXT: the next patch, across the banks and round */
    void setPanelColour(int c);                  /* the face's colour (its place in panelcolour::NAMES), not saved */
    void setKeyboardDeckVisible(bool visible);
    void cancelPerformanceDrag();
    bool isKeyboardDeckVisible() const noexcept { return keyboardDeckVisible_; }
    int visiblePanelHeight() const noexcept { return keyboardDeckVisible_ ? H : 714; }
    int bank = 0;                                /* the patch keys' bank (eight a bank) */

private:
    struct Text {
        juce::String s;
        juce::Rectangle<float> r;
        float size;
        juce::Justification j;
    };
    struct Icon {
        juce::Rectangle<float> r;
        int shape;
        float thick = 2.2f;                      /* (the print's stroke, 0.04 of a pitch) */
    };
    struct Stroke {
        juce::Line<float> l;
        float w;
    };
    struct Dial {
        juce::Point<float> c;
        float r;
        amui::KnobKind kind;
    };

    static constexpr float LABEL = 13.2f, GROUP = 15.4f, FIGURE = 9.4f;   /* the print: legendSize makes them 15.2, 17.7, 14.1 high */
    void timerCallback() override;
    void build();
    void paintBackground(juce::Graphics &, float sc);
    /* the parts and their legends, placed on the panel's grid (x, y in slider pitches: see PluginEditor.cpp) */
    void fader(int p, float x, juce::Colour stripe, const juce::String &label, int icon = -1);
    void scale(std::initializer_list<float> xs, bool bender, float outLeft, float outRight, int figures = 0);
    void slide(int p, float x, float y, bool across = false, std::vector<int> order = {}, std::vector<std::pair<float, int>> legends = {});
    void stepped(int p, float x, float y, const juce::StringArray &labels, const float *degrees, const int *icons = nullptr);
    void pot(juce::RangedAudioParameter *param, int p, float x, float y, float size);
    juce::Component *key(float x, float y, const juce::String &label, std::function<void()> press, std::function<float()> lit);
    void group(const juce::String &name, float x, float x0, float x1, float y);
    void text(const juce::String &s, float x, float y, float size = LABEL, float w = 1.6f);
    void ink(float x0, float y0, float x1, float y1, float w = 0.034f);

    amui::Look look;
    std::vector<std::unique_ptr<juce::Component>> parts;
    std::vector<Live *> live;
    std::vector<Text> texts, titles;
    std::vector<Icon> icons;
    std::vector<Stroke> rules, lines;
    std::vector<Dial> dials;
    std::vector<juce::Rectangle<float>> slots;
    juce::Rectangle<float> logo;
    juce::Image background, litFrame_, bloomSrc_, bloomTmp_;
    float backgroundScale = 0.0f;
    bool menuOpen = false;                       /* (MENU's LED) */
    bool keyboardDeckVisible_ = true;
    int colour = 0;                              /* (PANEL COLOUR's tick) */
    juce::Component *lcd = nullptr;
    int shownParam = -1, shownProgram = -1;
    double shownAt = -10.0;
    juce::String msg, shownLines[2];
    juce::Component::SafePointer<juce::AlertWindow> dialog;
    template <class T, class... A> T *add(A &&...a);
};

class Am01Editor : public juce::AudioProcessorEditor,
                   public juce::FileDragAndDropTarget,
                   private juce::Timer
{
public:
    static constexpr int kTopBarH = suite::SuiteToolbar::kBarHeight;
    static constexpr int kBottomBarH = suite::HoverInfoBar::kBarHeight;

    explicit Am01Editor(Am01Processor &);
    ~Am01Editor() override;
    void paint(juce::Graphics &) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress &key) override;
    bool isInterestedInFileDrag(const juce::StringArray &files) override;
    void filesDropped(const juce::StringArray &files, int x, int y) override;

    int totalHeightForScale(float scale) const noexcept;
    void applyScale(float scale);
    void toggleBrowser();
    void toggleSettings();
    void toggleKeyboard();

private:
    void timerCallback() override;
    void syncThemeAndChrome();
    void updateHoverInfo();

    struct EditorTooltipWindow final : juce::TooltipWindow
    {
        using juce::TooltipWindow::TooltipWindow;
        void setEnabledState(bool on)
        {
            enabled_ = on;
            if (!enabled_)
                hideTip();
        }
        juce::String getTipFor(juce::Component &c) override
        {
            if (!enabled_ || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
                return {};
            for (auto *comp = &c; comp != nullptr; comp = comp->getParentComponent()) {
                if (comp->isCurrentlyBlockedByAnotherModalComponent())
                    return {};
                const auto tip = comp->getPeer() != nullptr ? juce::TooltipWindow::getTipFor(*comp)
                                                            : (dynamic_cast<juce::TooltipClient *>(comp) != nullptr
                                                                   ? dynamic_cast<juce::TooltipClient *>(comp)->getTooltip()
                                                                   : juce::String());
                if (tip.isNotEmpty())
                    return tip;
            }
            return {};
        }
        bool enabled_ = true;
    };

    Am01Processor &proc;
    juce::SharedResourcePointer<amui::UiResources> resources;   // (before the panel: freed after it)
    Am01Panel panel;
    std::unique_ptr<suite::SuiteToolbar> toolbar_;
    suite::HoverInfoBar hoverBar_;
    std::unique_ptr<suite::PatchBrowserComponent> browser_;
    std::unique_ptr<suite::ExtendedSettingsDialog> settings_;
    std::unique_ptr<juce::FileChooser> fileChooser_;
    EditorTooltipWindow tooltips{this, 650};
    bool sized = false;                          /* (resizes during the constructor keep nothing) */
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Am01Editor)
};
