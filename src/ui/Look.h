/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* OpenAM-01's look: a 3U rack front in graphite powder coat with brushed aluminium ears, white legends, the SH-01A's
 * sections framed in fine lines, long-throw sliders with black caps and a white index, slide switches, FAKE5's knurled
 * knobs and soft-touch keys with their red light, two ribbon strips, and a backlit LCD (yellow-green, dark letters).
 * The fonts are embedded (Fira Sans, Anonymous Pro: SIL OFL, fonts/). */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace amui
{
/* the legends' print, larger than set when the window is small (readable on a 1080p screen) */
inline float printScale = 1.0f;
inline float legendSize(float s) { return printScale > 1.0f ? juce::jmax(s * printScale, juce::jmin(14.5f, s * 1.5f)) : s; }
namespace col
{
const juce::Colour panel{0xff2c2e31}, legend{0xffefeee9}, dim{0xff9a9c9f}, line{0xffc9cac5}, orange{0xffe8562a},
    red{0xffff2a14}, lcdBack{0xffb4cf63}, lcdInk{0xff17240c};
}

enum class Face { label, title, logo, mono };

/* the fonts: they live while an editor is open (a SharedResourcePointer in each) */
struct UiResources
{
    UiResources() = default;
    ~UiResources();
};
juce::Font font(Face f, float height);
float textWidth(const juce::Font &, const juce::String &);

class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    juce::Typeface::Ptr getTypefaceForFont(const juce::Font &) override;
    juce::Font getPopupMenuFont() override { return font(Face::label, 15.0f); }
    void drawPopupMenuBackground(juce::Graphics &, int w, int h) override;
};

enum class KnobKind { pot, bipolar, encoder, big, plain };   /* plain: a pointer, no scale (a stepped knob) */
/* a knob in r (square), seen from above: its scale (a pot's), the black knurled skirt, the light grey cap. The body is
 * drawn once and kept; the line (drawKnobPointer) moves. pos 0..1 */
void drawKnob(juce::Graphics &, juce::Rectangle<float> r, KnobKind kind, bool scale = true);
void drawKnobPointer(juce::Graphics &, juce::Rectangle<float> r, float pos, KnobKind kind);
/* a key: soft-touch rubber, glowing red from inside when lit */
void drawButton(juce::Graphics &, juce::Rectangle<float> r, bool lit, bool down, bool over);
/* a small round LED */
void drawLed(juce::Graphics &, juce::Point<float> c, float size, float level);
/* a legend (white, the panel's sans) */
void drawLegend(juce::Graphics &, const juce::String &, juce::Rectangle<float>, float size = 12.0f,
                juce::Justification j = juce::Justification::centred, juce::Colour c = col::legend);
/* a wide title, stretched */
void drawWide(juce::Graphics &, const juce::String &, juce::Rectangle<float> r, float height, float stretch = 1.25f,
              juce::Colour c = col::legend, juce::Justification j = juce::Justification::centred);
/* a section: a fine frame, its name in its top line */
void drawSection(juce::Graphics &, juce::Rectangle<float> r, const juce::String &title);
/* the panel: graphite steel under a fine powder coat (sc: the pixels a panel unit, for the coat's density) */
void drawPanelFace(juce::Graphics &, juce::Rectangle<float> r, float sc);
void drawScrew(juce::Graphics &, juce::Point<float> c, float r);
/* the wave symbols (0 triangle, 1 sawtooth, 2 reverse sawtooth, 3 square, 4 random, 5 sine, 6 pulse, 7 noise) */
void drawWaveIcon(juce::Graphics &, juce::Rectangle<float> r, int shape, float thick = 1.3f);

/* a rack ear: brushed aluminium, two oval slots with their screws */
void drawRackEar(juce::Graphics &, juce::Rectangle<float> r);
/* a slider's slot and its scale (drawn with the panel), and its cap at pos 0..1 (0 the bottom) */
void drawSliderSlot(juce::Graphics &, juce::Rectangle<float> track);
void drawSliderCap(juce::Graphics &, juce::Rectangle<float> track, float pos);
/* a slide switch of n positions (pos 0 the bottom) */
void drawSwitch(juce::Graphics &, juce::Rectangle<float> r, int n, int pos);
/* lines of cols characters in LcdFont.h's dots, as large as fits r in whole pixels and centred: the lit dots with their
 * soft shadow, the unlit ones in their own colour (an LCD's ghost grid) */
void drawDotMatrix(juce::Graphics &, juce::Rectangle<float> r, const juce::StringArray &lines, int cols, juce::Colour lit,
                   juce::Colour unlit);
/* the backlit LCD: two lines of twenty characters */
void drawLcd(juce::Graphics &, juce::Rectangle<float> r, const juce::String &line1, const juce::String &line2);
/* a ribbon: a touch strip, where it is held lit (v 0..1; centre: a mark in its middle, the pitch ribbon's) */
void drawRibbon(juce::Graphics &, juce::Rectangle<float> r, float v, bool touched, bool centre);
/* the name, OpenAM-01 */
void drawLogo(juce::Graphics &, juce::Rectangle<float> r);
} // namespace amui
