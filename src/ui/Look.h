/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
/* OpenAM-01's look: the SH-01A's own face on a rack front between two ears. A warm olive-grey metal panel
 * lit from the top left, ruled title cells, off-white legends in a Helvetica Bold twin, long-throw sliders with green
 * and orange stripes, smooth matte black knobs with orange pointers, satin silver keys with red LEDs, slide switches
 * (black toggles, spun aluminium caps), two ribbons with light pipes, the name in square dots and a backlit dot-matrix
 * LCD. The fonts are embedded (Public Sans, Fira Sans: SIL OFL, fonts/). */
#pragma once
#include <juce_audio_utils/juce_audio_utils.h>

namespace amui
{
/* the legends' print, larger than set when the window is small (readable on a 1080p screen) */
inline float printScale = 1.0f;
inline float legendSize(float s) { return printScale > 1.0f ? juce::jmax(s * printScale, juce::jmin(14.5f, s * 1.5f)) : s; }
namespace col
{
/* the SH-01A's colours, grey, red and blue, in panelcolour::NAMES's order */
const juce::Colour faces[] = {juce::Colour(0xff716f62), juce::Colour(0xff8b3b37), juce::Colour(0xff36688a)};
/* panel: the face shown (PANEL COLOUR); its rules, ears and ribbon bezels follow it */
inline juce::Colour panel = faces[0];
const juce::Colour legend{0xffe3e3de}, slot{0xff13120e}, cap{0xff262420}, capTop{0xff35332e},
    green{0xff7cba62}, orange{0xffd4763a}, knob{0xff33322d}, knobSide{0xff1e1d1a}, pointer{0xffd8803f}, key{0xffcdccc5},
    ledOff{0xff2e1f1c}, red{0xfff0301c}, pad{0xff42413d}, pipe{0xffa8b0e6}, metal{0xffc4c1ba}, dots{0xffb8b7ad},
    ledCore{0xffffb06a}, digits{0xff1c0a0a}, lcdInk{0xffff8a30}, lcdGlass{0xff0b0807};
}

enum class Face { label, title };   /* label: the menus' Fira Sans; title: the panel's print, Public Sans Bold */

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

/* the knobs' travel in radians from straight up: a pot's 300 degrees, a stepped knob's six detents over 150 */
inline constexpr float POT_A0 = -2.618f, POT_A1 = 2.618f, STEP_A0 = -1.309f, STEP_A1 = 1.309f;
enum class KnobKind { pot, bipolar, encoder, plain };   /* plain: a stepped knob; encoder: no pointer */
/* a knob seen from above in r, its radius r / 3.2 (the rest: its shadow): matte black, a tapered side, a flat top with
 * a soft rounded edge. The body is drawn once and kept; the orange pointer (drawKnobPointer) moves. pos 0..1 */
void drawKnob(juce::Graphics &, juce::Rectangle<float> r);
void drawKnobPointer(juce::Graphics &, juce::Rectangle<float> r, float pos, KnobKind kind);
/* a pot's printed scale round centre c (radius: the knob's): eleven ticks, or a bipolar one's arc (TUNE) */
void drawKnobScale(juce::Graphics &, juce::Point<float> c, float radius, KnobKind kind);
/* a key's face (satin silver, in its dark well) and an LED's lens (level 0..1) */
void drawKey(juce::Graphics &, juce::Rectangle<float> face, bool down, bool over);
void drawLed(juce::Graphics &, juce::Rectangle<float> lens, float level, bool emissiveOnly = false);
/* a legend (the panel's print, enlarged by legendSize; '\n' starts a second line) and a section title (not enlarged) */
void drawLegend(juce::Graphics &, const juce::String &, juce::Rectangle<float>, float size = 12.0f,
                juce::Justification j = juce::Justification::centred, juce::Colour c = col::legend);
void drawTitle(juce::Graphics &, const juce::String &, juce::Rectangle<float> r, float height);
/* a printed line (a rule, a scale line, a bracket): level and upright ones fall on whole pixels */
void drawRule(juce::Graphics &, juce::Line<float> l, float width, juce::Colour c);
/* the face: olive-grey painted metal, a broad light from the top left, a fine stipple (sc: the pixels a panel unit) */
void drawPanelFace(juce::Graphics &, juce::Rectangle<float> r, float sc);
void drawScrew(juce::Graphics &, juce::Point<float> c, float r);
/* the wave symbols (0 triangle, 1 sawtooth, 2 reverse sawtooth, 3 square, 4 random, 5 sine, 6 narrow pulse, 7 noise,
 * 8 envelope, 9 gate, 10 one ramp, 11 pulse width) */
void drawWaveIcon(juce::Graphics &, juce::Rectangle<float> r, int shape, float thick = 1.3f);

/* a rack ear: the face's metal, two oblong slots with chrome screws (sc: as drawPanelFace's) */
void drawRackEar(juce::Graphics &, juce::Rectangle<float> r, float sc);
/* a slider's slot (drawn with the panel), and its cap at pos 0..1 on travel (its top the 10 line, its bottom the 0,
 * its width the cap's); no stripe: a bender's small plain cap */
void drawSliderSlot(juce::Graphics &, juce::Rectangle<float> slot);
void drawSliderCap(juce::Graphics &, juce::Rectangle<float> travel, float pos, juce::Colour stripe);
/* a slide switch of n positions in its housing r: upright with a black toggle (pos 0 the bottom), or across with a
 * spun aluminium cap (pos 0 the left) */
void drawSwitch(juce::Graphics &, juce::Rectangle<float> r, int n, int pos);
void drawMetalSwitch(juce::Graphics &, juce::Rectangle<float> r, int n, int pos);
/* lines of cols characters in LcdFont.h's dots, as large as fits r in whole pixels and centred: the lit dots with their
 * soft glow, the unlit ones in their own colour (an LCD's ghost grid) */
void drawDotMatrix(juce::Graphics &, juce::Rectangle<float> r, const juce::StringArray &lines, int cols, juce::Colour lit,
                   juce::Colour unlit, bool emissiveOnly = false);
/* the backlit LCD in r: its bezel and glass (drawn with the panel), and two lines of twenty characters (pointedAt: the
 * mouse over it, its lip a little brighter) */
void drawLcdWindow(juce::Graphics &, juce::Rectangle<float> r);
void drawLcd(juce::Graphics &, juce::Rectangle<float> r, const juce::String &line1, const juce::String &line2, bool pointedAt,
             bool emissiveOnly = false);
/* a ribbon's frame r (drawn with the panel; centre: marks at its middle, the pitch ribbon's), and its light pipe lit
 * where it is held (v 0..1) */
void drawRibbonFrame(juce::Graphics &, juce::Rectangle<float> r, bool centre);
void drawRibbon(juce::Graphics &, juce::Rectangle<float> r, float v, bool touched, bool emissiveOnly = false);
/* red seven-segment digits behind a dark window (the SH-01A's display) */
void drawDigits(juce::Graphics &, juce::Rectangle<float> r, const juce::String &digits, bool emissiveOnly = false);
/* the name, OpenAM-01, in square dots centred in r (sc: the pixels a panel unit, for whole-pixel dots) */
void drawLogo(juce::Graphics &, juce::Rectangle<float> r, float sc);
/* lower SH-101 keyboard deck surround and orange/green-striped pitch & mod wheels */
void drawKeyboardDeck(juce::Graphics &, juce::Rectangle<float> deck, juce::Rectangle<float> pitchSlot,
                      juce::Rectangle<float> modSlot, juce::Rectangle<float> kbWell, float sc);
void drawSh01Wheel(juce::Graphics &, juce::Rectangle<float> slot, float value, bool isPitch, bool dragging);
} // namespace amui
