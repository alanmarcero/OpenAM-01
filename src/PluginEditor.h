/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* The editor: the SH-01A's controls on a 3U-high rack front with a backlit LCD, drawn at 1920 x 660 and scaled to the
 * window (drag the corner). The top row is the SH-01A's synth panel (LFO, VCO, SOURCE MIXER, VCF, VCA, ENV); the left
 * block its ribbons, BENDER, MOD, PORTAMENTO and TRANSPOSE; the bottom row the LCD, VALUE / TEMPO / TUNE, SEQUENCER,
 * ARPEGGIO, HOLD / LEGATO, KEY TRANSPOSE / REST, the assign mode, the chord voices and the patch keys 1-8 between
 * BANK - and BANK +. PREV and NEXT under the LCD step through every patch (held, they run on).
 *
 * The LCD shows the patch and the last control touched; a click on it lists every patch (and WRITE, IMPORT), the
 * wheel over it steps through them. MENU holds what the SH-01A keeps in its SYSTEM: NOISE MODE, LFO MODE, and
 * OpenAM-01's own VOICES, HOST SYNC and QUALITY. A right click on a control maps a MIDI controller to it, as in the
 * Open plugins. */
#pragma once
#include "PluginProcessor.h"
#include "ui/Look.h"

class Am01Panel : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1920, H = 660;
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
    juce::String lcdLine(int row) const;
    void patchMenu(juce::Rectangle<int> screen);
    void setupMenu(juce::Rectangle<int> screen);
    void writeDialog();
    void importPatches();
    void gotoProgram(int index);
    void stepPatch(int d);                       /* PREV, NEXT: the next patch, across the banks and round */
    int bank = 0;                                /* the patch keys' bank (eight a bank) */

private:
    struct Text {
        juce::String s;
        juce::Rectangle<float> r;
        float size;
        juce::Justification j;
    };
    struct Frame {
        juce::Rectangle<float> r;
        juce::String title;
    };
    struct Icon {
        juce::Rectangle<float> r;
        int shape;
    };

    void timerCallback() override;
    void build();
    void paintBackground(juce::Graphics &, float sc);
    /* the parts and their legends */
    void fader(int p, float x, const juce::String &label, int icon = -1);
    void slide(int p, float x, float y0, float y1, const juce::StringArray &labelsTopDown, bool labelsAround = false);
    void stepped(int p, float cx, float cy, const juce::String &label, const juce::StringArray &labels, const int *icons = nullptr);
    void pot(juce::RangedAudioParameter *param, int p, float cx, float cy, float size, const juce::String &label);
    juce::Component *key(float cx, float cy, const juce::String &label, std::function<void()> press, std::function<bool()> lit);
    void frame(float x0, float y0, float x1, float y1, const juce::String &title);
    void text(const juce::String &s, float cx, float cy, float size = 12.0f, float w = 90.0f);

    amui::Look look;
    std::vector<std::unique_ptr<juce::Component>> parts;
    std::vector<Live *> live;
    std::vector<Text> texts;
    std::vector<Frame> frames;
    std::vector<Icon> icons;
    std::vector<juce::Rectangle<float>> slots;
    juce::Image background;
    float backgroundScale = 0.0f;
    juce::Component *lcd = nullptr;
    int shownParam = -1, shownProgram = -1;
    double shownAt = -10.0;
    juce::String msg, shownLines[2];
    juce::Component::SafePointer<juce::AlertWindow> dialog;
    template <class T, class... A> T *add(A &&...a);
};

class Am01Editor : public juce::AudioProcessorEditor
{
public:
    explicit Am01Editor(Am01Processor &);
    void resized() override;

private:
    Am01Processor &proc;
    juce::SharedResourcePointer<amui::UiResources> resources;   // (before the panel: freed after it)
    Am01Panel panel;
    bool sized = false;                          /* (resizes during the constructor keep nothing) */
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Am01Editor)
};
