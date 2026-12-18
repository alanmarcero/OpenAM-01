/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "Look.h"
#include "BinaryData.h"
#include "LcdFont.h"
#include <map>
#include <tuple>

namespace amui
{
/* the fonts: plain pointers, made when first drawn and freed when the last editor closes. Never function
 * statics: those are freed while the host unloads the DLL, under Windows' loader lock (PROPHET 67's lesson) */
struct Store
{
    juce::Typeface::Ptr t[2];
    std::map<int, juce::Image> coat[2];  /* the textures' tiles, per pixel density: the face's stipple, the ribbon pads' grain */
    std::map<std::tuple<int, int, int, int>, juce::Image> shadows;   /* the blurred shapes, per size and pixel density */
};
static Store *store = nullptr;
static Store &get()
{
    if (store == nullptr)
    {
        store = new Store();
        store->t[0] = juce::Typeface::createSystemTypefaceFor(BinaryData::FiraSansSemiBold_ttf, BinaryData::FiraSansSemiBold_ttfSize);
        store->t[1] = juce::Typeface::createSystemTypefaceFor(BinaryData::PublicSansBold_ttf, BinaryData::PublicSansBold_ttfSize);
    }
    return *store;
}
UiResources::~UiResources()
{
    /* (the last editor closed: the fonts and the coat let go here, on the message thread, never when the
     * host unloads the plugin: on Windows that runs under the loader's lock) */
    delete store;
    store = nullptr;
    juce::Typeface::clearTypefaceCache();
    juce::ImageCache::releaseUnusedImages();
}

juce::Font font(Face f, float height) { return juce::Font(juce::FontOptions(get().t[(int)f]).withHeight(height)); }

float textWidth(const juce::Font &f, const juce::String &t)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText(f, t, 0.0f, 0.0f);
    return ga.getBoundingBox(0, -1, true).getWidth();
}

Look::Look()
{
    using namespace juce;
    setColour(ResizableWindow::backgroundColourId, col::panel);
    setColour(PopupMenu::backgroundColourId, Colour(0xff1f2023));
    setColour(PopupMenu::textColourId, col::legend);
    setColour(PopupMenu::highlightedBackgroundColourId, Colour(0xffc0281a));
    setColour(PopupMenu::highlightedTextColourId, Colours::white);
    setColour(PopupMenu::headerTextColourId, col::orange);
    setColour(AlertWindow::backgroundColourId, Colour(0xff1f2023));
    setColour(AlertWindow::textColourId, col::legend);
    setColour(TextEditor::backgroundColourId, Colour(0xff0b0b0c));
    setColour(TextEditor::textColourId, col::legend);
    setColour(TextButton::buttonColourId, Colour(0xff2d2e31));
}

juce::Typeface::Ptr Look::getTypefaceForFont(const juce::Font &) { return get().t[0]; }

void Look::drawPopupMenuBackground(juce::Graphics &g, int w, int h)
{
    g.fillAll(findColour(juce::PopupMenu::backgroundColourId));
    g.setColour(col::orange.withAlpha(0.7f));
    g.drawRect(0, 0, w, h, 1);
}

/* a soft shadow: the shape (a rounded rectangle; a circle when corner is half its side) blurred, sigma in units, and
 * dropped by offset, away from the light at the top left. Each blur is made once a size and pixel density, in floats
 * so it has no bands */
static void softShadow(juce::Graphics &g, juce::Rectangle<float> r, float corner, float sigma, juce::Point<float> offset, float alpha)
{
    using namespace juce;
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor(), margin = sigma * 3.0f, s = sigma * sc;
    const auto key = std::make_tuple(roundToInt(r.getWidth() * sc * 4.0f), roundToInt(r.getHeight() * sc * 4.0f), roundToInt(corner * sc * 4.0f),
                                     roundToInt(s * 4.0f));
    auto &cache = get().shadows;
    auto it = cache.find(key);
    if (it == cache.end()) {
        Image im(Image::SingleChannel, (int)std::ceil((r.getWidth() + margin * 2.0f) * sc), (int)std::ceil((r.getHeight() + margin * 2.0f) * sc),
                 true);
        {
            Graphics shape(im);
            shape.addTransform(AffineTransform::scale(sc));
            shape.setColour(Colours::white);
            shape.fillRoundedRectangle({margin, margin, r.getWidth(), r.getHeight()}, corner);
        }
        const int w = im.getWidth(), h = im.getHeight(), k = jmax(1, (int)std::ceil(s * 3.0f));
        std::vector<float> kernel((size_t)(2 * k + 1)), rows((size_t)(w * h));
        float sum = 0.0f;
        for (int i = -k; i <= k; i++)
            sum += kernel[(size_t)(i + k)] = std::exp(-0.5f * (float)(i * i) / (s * s));
        Image::BitmapData bd(im, Image::BitmapData::readWrite);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float v = 0.0f;
                for (int i = -k; i <= k; i++)
                    v += kernel[(size_t)(i + k)] * (float)*bd.getPixelPointer(jlimit(0, w - 1, x + i), y);
                rows[(size_t)(y * w + x)] = v / sum;
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float v = 0.0f;
                for (int i = -k; i <= k; i++)
                    v += kernel[(size_t)(i + k)] * rows[(size_t)(jlimit(0, h - 1, y + i) * w + x)];
                *bd.getPixelPointer(x, y) = (uint8)jlimit(0, 255, roundToInt(v / sum));
            }
        it = cache.emplace(key, im).first;
    }
    g.setColour(Colours::black.withAlpha(alpha));
    g.drawImageTransformed(it->second, AffineTransform::scale(1.0f / sc).translated(r.getX() + offset.x - margin, r.getY() + offset.y - margin),
                           true);
}

/* ------------------------------------------------------------------------------- the knob --- */
void drawKnob(juce::Graphics &g, juce::Rectangle<float> r)
{
    using namespace juce;
    const Point<float> c = r.getCentre();
    const float R = jmin(r.getWidth(), r.getHeight()) / 3.2f, top = R * 0.85f;
    const auto base = Rectangle<float>(R * 2.0f, R * 2.0f).withCentre(c), face = Rectangle<float>(top * 2.0f, top * 2.0f).withCentre(c);

    softShadow(g, base, R, R * 0.11f, {R * 0.06f, R * 0.16f}, 0.55f);
    /* the side: a slightly tapered cylinder, seen as a ring round the top, lit toward the light */
    g.setGradientFill(ColourGradient(col::knobSide.brighter(0.7f), c.x - R * 0.7f, c.y - R * 0.8f, col::knobSide.darker(0.7f), c.x + R * 0.6f,
                                     c.y + R * 0.8f, false));
    g.fillEllipse(base);
    g.setColour(Colours::black.withAlpha(0.7f));
    g.drawEllipse(base.reduced(0.4f), jmax(0.8f, R * 0.03f));
    /* the side's darker band under the top's edge */
    g.setColour(Colours::black.withAlpha(0.32f));
    g.drawEllipse(face.expanded(R * 0.035f), R * 0.07f);
    /* the flat top, smooth matte, a soft rounded edge: lit along its upper left, shaded at its lower right */
    g.setGradientFill(ColourGradient(col::knob.brighter(0.16f), c.x - top * 0.55f, c.y - top * 0.7f, col::knob.darker(0.3f), c.x + top * 0.55f,
                                     c.y + top * 0.75f, false));
    g.fillEllipse(face);
    Path rim;
    rim.addCentredArc(c.x, c.y, top * 0.95f, top * 0.95f, 0.0f, -2.5f, -0.25f, true);
    g.setColour(col::knob.withMultipliedBrightness(1.47f).withAlpha(0.5f));
    g.strokePath(rim, PathStrokeType(top * 0.1f, PathStrokeType::curved, PathStrokeType::rounded));
    Path shade;
    shade.addCentredArc(c.x, c.y, top * 0.96f, top * 0.96f, 0.0f, 0.8f, 2.9f, true);
    g.setColour(Colours::black.withAlpha(0.35f));
    g.strokePath(shade, PathStrokeType(top * 0.07f, PathStrokeType::curved, PathStrokeType::rounded));
    g.setColour(Colours::black.withAlpha(0.55f));
    g.drawEllipse(face, jmax(0.6f, R * 0.02f));
    /* a one-unit highlight on the edge that faces the light */
    Path glint;
    glint.addCentredArc(c.x, c.y, top - 0.9f, top - 0.9f, 0.0f, -2.2f, -0.55f, true);
    g.setColour(col::knob.withMultipliedBrightness(2.3f).withAlpha(0.85f));
    g.strokePath(glint, PathStrokeType(1.0f, PathStrokeType::curved, PathStrokeType::rounded));
    /* a faint sheen, brightest at the top left */
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.045f), c.x - top * 0.4f, c.y - top * 0.45f, Colours::transparentWhite,
                                     c.x - top * 0.4f + top * 0.95f, c.y - top * 0.45f, true));
    g.fillEllipse(face);
}

void drawKnobPointer(juce::Graphics &g, juce::Rectangle<float> r, float pos, KnobKind kind)
{
    using namespace juce;
    if (kind == KnobKind::encoder)
        return;                                        /* (an encoder has no pointer: it turns for ever) */
    const Point<float> c = r.getCentre();
    const float R = jmin(r.getWidth(), r.getHeight()) / 3.2f, top = R * 0.85f;
    const float a0 = kind == KnobKind::plain ? STEP_A0 : POT_A0, a1 = kind == KnobKind::plain ? STEP_A1 : POT_A1;
    const float ang = a0 + jlimit(0.0f, 1.0f, pos) * (a1 - a0);
    /* an orange stripe inlaid at the top's rim: its groove, the paint, a glint on its lit edge */
    auto p0 = c.getPointOnCircumference(top * 0.92f, ang), p1 = c.getPointOnCircumference(top * 0.56f, ang);
    g.setColour(Colours::black.withAlpha(0.55f));
    g.drawLine(Line<float>(p0, p1), R * 0.17f);
    g.setColour(col::pointer);
    g.drawLine(Line<float>(p0, p1), R * 0.11f);
    auto side = Point<float>(0.0f, 0.0f).getPointOnCircumference(R * 0.03f, ang - 1.5708f);
    g.setColour(col::pointer.brighter(0.6f).withAlpha(0.55f));
    g.drawLine(Line<float>(p0 + side, p1 + side), R * 0.03f);
}

void drawKnobScale(juce::Graphics &g, juce::Point<float> c, float R, KnobKind kind)
{
    using namespace juce;
    g.setColour(col::legend);
    if (kind == KnobKind::bipolar) {                   /* TUNE: an arc, a mark at its middle and its ends */
        Path arc;
        arc.addCentredArc(c.x, c.y, R * 1.27f, R * 1.27f, 0.0f, -2.42f, 2.42f, true);
        g.strokePath(arc, PathStrokeType(R * 0.075f));
        g.drawLine(Line<float>(c.getPointOnCircumference(R * 1.08f, 0.0f), c.getPointOnCircumference(R * 1.42f, 0.0f)), R * 0.09f);
        for (float a : {-2.42f, 2.42f})
            g.drawLine(Line<float>(c.getPointOnCircumference(R * 1.03f, a), c.getPointOnCircumference(R * 1.3f, a)), R * 0.075f);
        /* a flat and a sharp past its ends */
        const auto flat = c.getPointOnCircumference(R * 1.62f, -2.6f), sharp = c.getPointOnCircumference(R * 1.62f, 2.6f);
        const float s = R * 0.11f;
        Path signs;
        signs.startNewSubPath(flat.x - s, flat.y - s * 2.6f);
        signs.lineTo(flat.x - s, flat.y + s * 1.6f);
        signs.quadraticTo(flat.x + s * 1.9f, flat.y + s * 0.5f, flat.x + s * 1.3f, flat.y - s * 0.5f);
        signs.quadraticTo(flat.x + s * 0.4f, flat.y - s * 1.3f, flat.x - s, flat.y);
        for (float d : {-0.8f, 0.8f}) {
            signs.startNewSubPath(sharp.x + s * d, sharp.y - s * 2.4f);
            signs.lineTo(sharp.x + s * d, sharp.y + s * 2.4f);
            signs.startNewSubPath(sharp.x - s * 1.8f, sharp.y + s * (d * 1.4f + 0.35f));
            signs.lineTo(sharp.x + s * 1.8f, sharp.y + s * (d * 1.4f - 0.35f));
        }
        g.strokePath(signs, PathStrokeType(R * 0.075f));
        return;
    }
    for (int i = 0; i <= 10; i++) {
        float a = POT_A0 + (POT_A1 - POT_A0) * (float)i / 10.0f;
        g.drawLine(Line<float>(c.getPointOnCircumference(R * 1.06f, a), c.getPointOnCircumference(R * 1.36f, a)), R * 0.055f);
    }
}

/* ----------------------------------------------------------------------------- the keys --- */
void drawKey(juce::Graphics &g, juce::Rectangle<float> face, bool down, bool over)
{
    using namespace juce;
    const float h = face.getHeight(), rad = h * 0.13f;
    /* the well: a dark gap round the key, its far (lower) lip catching the light, the key's shadow in it */
    auto well = face.expanded(h * 0.13f);
    g.setColour(Colours::white.withAlpha(0.1f));
    g.fillRoundedRectangle(well.translated(0.0f, h * 0.05f), rad * 1.8f);
    g.setColour(col::slot.withMultipliedBrightness(1.7f));
    g.fillRoundedRectangle(well, rad * 1.8f);
    {
        Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(well.toNearestIntEdges());
        g.setColour(Colours::black.withAlpha(0.75f));
        g.fillRoundedRectangle(face.translated(h * 0.08f, h * 0.12f).expanded(h * 0.04f), rad * 1.5f);
    }
    /* the key stands proud: its front side a darker band below its top; pressed, it sinks */
    auto key = face.translated(0.0f, down ? h * 0.07f : 0.0f);
    const float foot = h * (down ? 0.09f : 0.17f);
    g.setGradientFill(ColourGradient(col::key.withMultipliedBrightness(0.69f), 0.0f, key.getBottom() - foot, col::key.withMultipliedBrightness(0.42f), 0.0f,
                                     key.getBottom(), false));
    g.fillRoundedRectangle(key, rad);
    auto top = key.withTrimmedBottom(foot);
    g.setColour(Colours::black.withAlpha(0.3f));
    g.fillRect(top.getX() + rad, top.getBottom() - 0.2f, top.getWidth() - rad * 2.0f, jmax(0.5f, h * 0.035f));
    const float lift = (over && !down ? 0.04f : 0.0f) - (down ? 0.07f : 0.0f);
    ColourGradient cg(col::key.withMultipliedBrightness(1.1f + lift), 0.0f, top.getY(), col::key.withMultipliedBrightness(0.875f + lift), 0.0f,
                      top.getBottom(), false);
    cg.addColour(0.4, col::key.withMultipliedBrightness(1.0f + lift));
    g.setGradientFill(cg);
    g.fillRoundedRectangle(top, rad);
    {   /* satin: a fine level grain */
        Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(top.toNearestIntEdges());
        Random rnd(77);
        for (float y = top.getY() + 0.5f; y < top.getBottom(); y += 0.7f) {
            g.setColour((rnd.nextBool() ? Colours::white : Colours::black).withAlpha(0.02f + 0.03f * rnd.nextFloat()));
            g.fillRect(top.getX(), y, top.getWidth(), 0.35f);
        }
    }
    /* its edges: the top one bright, the left a touch lit, the right a touch shaded */
    g.setColour(Colours::white.withAlpha(0.75f));
    g.fillRect(top.getX() + rad, top.getY(), top.getWidth() - rad * 2.0f, jmax(0.6f, h * 0.05f));
    g.setColour(Colours::white.withAlpha(0.25f));
    g.fillRect(top.getX(), top.getY() + rad, jmax(0.5f, h * 0.04f), top.getHeight() - rad * 2.0f);
    g.setColour(Colours::black.withAlpha(0.12f));
    g.fillRect(top.getRight() - jmax(0.5f, h * 0.05f), top.getY() + rad, jmax(0.5f, h * 0.05f), top.getHeight() - rad);
    g.setColour(Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(key, rad, jmax(0.5f, h * 0.03f));
}

void drawLed(juce::Graphics &g, juce::Rectangle<float> lens, float level, bool emissiveOnly)
{
    using namespace juce;
    level = jlimit(0.0f, 1.0f, level);
    if (emissiveOnly) {
        if (level <= 0.04f)
            return;
        g.setColour(Colour(0xFFFF2C18));
        g.fillRect(lens);
        g.setColour(Colour(0xFFFFF0E8));
        g.fillRect(lens.reduced(lens.getWidth() * 0.28f, lens.getHeight() * 0.28f));
        return;
    }
    const float h = lens.getHeight();
    /* the bezel: black, the lens flush in it */
    g.setColour(col::slot);
    g.fillRoundedRectangle(lens.expanded(h * 0.22f), h * 0.18f);
    const Colour lo = col::ledOff.interpolatedWith(col::red, level),
                 hi = col::ledOff.interpolatedWith(col::red.interpolatedWith(col::ledCore, 0.35f), level);
    g.setGradientFill(ColourGradient(hi, 0.0f, lens.getY(), lo, 0.0f, lens.getBottom(), false));
    g.fillRect(lens);
    if (level > 0.01f) {                               /* the hot core */
        auto c = lens.getCentre();
        g.setGradientFill(ColourGradient(col::ledCore.withAlpha(0.9f * level * level), c.x, c.y, col::ledCore.withAlpha(0.0f),
                                         c.x + lens.getWidth() * 0.42f, c.y, true));
        g.fillRect(lens);
    }
    g.setColour(Colours::white.withAlpha(0.10f + 0.2f * level));   /* the glass's top edge */
    g.fillRect(lens.getX(), lens.getY(), lens.getWidth(), jmax(0.5f, h * 0.12f));
}

/* ------------------------------------------------------------------------------- legends --- */
void drawLegend(juce::Graphics &g, const juce::String &t, juce::Rectangle<float> r, float size, juce::Justification j, juce::Colour c)
{
    const float h = legendSize(size), pitch = h * 0.615f * 1.55f;   /* (Public Sans: the cap is 0.615 of the height) */
    const auto f = font(Face::title, h);
    const auto lines = juce::StringArray::fromLines(t);
    g.setColour(c);
    for (int i = 0; i < lines.size(); i++) {   /* (glyphs at float positions: on their control's axis at any scale) */
        const float cy = r.getCentreY() + pitch * ((float)i - (float)(lines.size() - 1) * 0.5f);
        juce::GlyphArrangement ga;
        ga.addFittedText(f, lines[i], r.getX(), cy - h * 0.5f, r.getWidth(), h, j, 1, 0.66f);
        ga.draw(g);
    }
}

void drawTitle(juce::Graphics &g, const juce::String &t, juce::Rectangle<float> r, float height)
{
    juce::GlyphArrangement ga;
    ga.addFittedText(font(Face::title, height), t, r.getX(), r.getCentreY() - height * 0.5f, r.getWidth(), height, juce::Justification::centred, 1);
    g.setColour(col::legend);
    ga.draw(g);
}

void drawRule(juce::Graphics &g, juce::Line<float> l, float width, juce::Colour c)
{
    using namespace juce;
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor(), w = jmax(1.0f, std::round(width * sc)) / sc;
    auto snap = [sc](float v) { return std::round(v * sc) / sc; };
    g.setColour(c);
    const float x0 = jmin(l.getStartX(), l.getEndX()), x1 = jmax(l.getStartX(), l.getEndX());
    const float y0 = jmin(l.getStartY(), l.getEndY()), y1 = jmax(l.getStartY(), l.getEndY());
    if (y1 - y0 < 0.001f)
        g.fillRect(Rectangle<float>(snap(x0), snap(y0 - w * 0.5f), snap(x1) - snap(x0), w));
    else if (x1 - x0 < 0.001f)
        g.fillRect(Rectangle<float>(snap(x0 - w * 0.5f), snap(y0), w, snap(y1) - snap(y0)));
    else
        g.drawLine(l, width);
}

/* ---------------------------------------------------------------------------- the coats --- */
/* A painted finish: a dense field of tiny round bumps lit from the top left (a bright crown, a dark foot), the pigment's
 * grain between them; or, without bumps, a flat sand grain a pixel fine (the ribbon pads'). Made at the pixel density
 * it is shown at, kept per density, tiling seamlessly; grain: the bumps' size in panel units. */
static juce::Image makeCoat(float sc, float strength, float grain, bool bumps)
{
    using namespace juce;
    const int T = 512;
    std::vector<float> h((size_t)(T * T), 0.0f);
    Random rnd(7719);
    const float spacing = jmax(1.6f, 1.05f * sc * grain);
    const int n = (int)((float)T / spacing);
    const float cell = (float)T / (float)n;
    for (int gy = 0; gy < n; gy++)
        for (int gx = 0; gx < n; gx++) {
            float cx = ((float)gx + 0.2f + 0.6f * rnd.nextFloat()) * cell, cy = ((float)gy + 0.2f + 0.6f * rnd.nextFloat()) * cell;
            float rad = cell * (0.42f + 0.18f * rnd.nextFloat()), amp = 0.7f + 0.5f * rnd.nextFloat();
            int x0 = (int)std::floor(cx - rad * 1.8f), x1 = (int)std::ceil(cx + rad * 1.8f);
            int y0 = (int)std::floor(cy - rad * 1.8f), y1 = (int)std::ceil(cy + rad * 1.8f);
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    float dx = ((float)x - cx) / rad, dy = ((float)y - cy) / rad, e = dx * dx + dy * dy;
                    if (e < 3.2f)
                        h[(size_t)(((y % T + T) % T) * T + ((x % T + T) % T))] += amp * std::exp(-e);
                }
        }
    Image im(Image::ARGB, T, T, true);
    Image::BitmapData bd(im, Image::BitmapData::writeOnly);
    const float LX = -0.55f, LY = -0.68f, LZ = 0.48f, ln = std::sqrt(LX * LX + LY * LY + LZ * LZ);
    const float lx = LX / ln, ly = LY / ln, lz = LZ / ln, k = 0.9f;
    const float soft = jlimit(0.55f, 1.0f, sc * 0.5f) * strength;
    for (int y = 0; y < T; y++)
        for (int x = 0; x < T; x++) {
            float dx = h[(size_t)(y * T + (x + 1) % T)] - h[(size_t)(y * T + (x + T - 1) % T)];
            float dy = h[(size_t)(((y + 1) % T) * T + x)] - h[(size_t)(((y + T - 1) % T) * T + x)];
            float nx = -dx * k, ny = -dy * k, nl = std::sqrt(nx * nx + ny * ny + 1.0f);
            const float speck = rnd.nextFloat() - 0.5f;
            float v = (nx * lx + ny * ly + lz) / nl - lz + speck * 0.05f;
            if (!bumps)
                v = speck * 0.4f;
            Colour c = v > 0.0f ? Colour(0xffe8e6e0).withAlpha(soft * jmin(0.16f, v * 0.4f)) : Colours::black.withAlpha(soft * jmin(0.3f, -v * 0.55f));
            bd.setPixelColour(x, y, c);
        }
    return im;
}

static void coat(juce::Graphics &g, juce::Rectangle<float> r, float sc, int which, const juce::Path *clip = nullptr)
{
    using namespace juce;
    auto &cache = get().coat[which];
    int key = jlimit(4, 32, (int)std::lround(sc * 4.0f));
    auto it = cache.find(key);
    if (it == cache.end())
        it = cache.emplace(key, makeCoat((float)key / 4.0f, which ? 0.6f : 0.15f, 0.8f, which == 0)).first;
    Graphics::ScopedSaveState ss(g);
    if (clip)
        g.reduceClipRegion(*clip);
    else
        g.reduceClipRegion(r.toNearestInt());
    float k = 4.0f / (float)key;
    g.setFillType(FillType(it->second, AffineTransform::scale(k).translated(r.getX(), r.getY())));
    g.fillRect(r);
}

void drawPanelFace(juce::Graphics &g, juce::Rectangle<float> r, float sc)
{
    using namespace juce;
    g.setColour(col::panel);
    g.fillRect(r);
    coat(g, r, sc, 0);
    /* the light: from the top left, falling off toward the front right */
    ColourGradient light(Colours::white.withAlpha(0.075f), r.getX(), r.getY(), Colours::black.withAlpha(0.1f), r.getRight(), r.getBottom(), false);
    light.addColour(0.42, Colours::transparentBlack);
    g.setGradientFill(light);
    g.fillRect(r);
    /* its bends: at the top the metal turns back toward the light (a bright line), at the bottom away from it */
    g.setColour(Colours::white.withAlpha(0.22f));
    g.fillRect(r.getX(), r.getY() + 1.0f, r.getWidth(), 1.2f);
    g.setColour(Colours::black.withAlpha(0.18f));
    g.fillRect(r.getX(), r.getY(), r.getWidth(), 1.0f);
    const float lip = 26.0f;
    ColourGradient roll(Colours::transparentBlack, 0.0f, r.getBottom() - lip, Colours::black.withAlpha(0.3f), 0.0f, r.getBottom(), false);
    roll.addColour(0.45, Colours::black.withAlpha(0.06f));
    g.setGradientFill(roll);
    g.fillRect(r.withTop(r.getBottom() - lip));
    g.setColour(Colours::white.withAlpha(0.1f));
    g.fillRect(r.getX(), r.getBottom() - 3.0f, r.getWidth(), 1.0f);
    /* the seams where it meets the ears */
    g.setColour(Colours::black.withAlpha(0.55f));
    g.fillRect(r.getX(), r.getY(), 1.2f, r.getHeight());
    g.fillRect(r.getRight() - 1.2f, r.getY(), 1.2f, r.getHeight());
    g.setColour(Colours::white.withAlpha(0.12f));
    g.fillRect(r.getX() + 1.2f, r.getY(), 1.0f, r.getHeight());
}

void drawScrew(juce::Graphics &g, juce::Point<float> c, float rr)
{
    using namespace juce;
    Random rnd((int64)(c.x * 13.0f + c.y * 7.0f));
    const auto head = Rectangle<float>(rr * 2.0f, rr * 2.0f).withCentre(c);
    g.setColour(Colours::black.withAlpha(0.5f));
    g.fillEllipse(head.expanded(rr * 0.08f).translated(rr * 0.1f, rr * 0.2f));
    /* a chrome pan head, lit from the top left */
    ColourGradient dome(Colour(0xfff3f3f1), c.x - rr * 0.42f, c.y - rr * 0.5f, Colour(0xff4c4d51), c.x + rr * 0.75f, c.y + rr * 0.85f, true);
    dome.addColour(0.3, Colour(0xffc9cbce));
    dome.addColour(0.62, Colour(0xff6e7074));
    dome.addColour(0.86, Colour(0xff9a9b9e));
    g.setGradientFill(dome);
    g.fillEllipse(head);
    /* the cross recess, turned by the screw's position */
    const auto turn = AffineTransform::rotation(rnd.nextFloat() * MathConstants<float>::halfPi).translated(c);
    Path cross;
    cross.addRectangle(-rr * 0.56f, -rr * 0.1f, rr * 1.12f, rr * 0.2f);
    cross.addRectangle(-rr * 0.1f, -rr * 0.56f, rr * 0.2f, rr * 1.12f);
    g.setColour(Colours::white.withAlpha(0.5f));
    g.fillPath(cross, turn.translated(rr * 0.05f, rr * 0.07f));
    g.setColour(Colour(0xff2a2b2e));
    g.fillPath(cross, turn);
    g.setColour(Colours::black.withAlpha(0.55f));
    g.drawEllipse(head, jmax(0.5f, rr * 0.06f));
}

void drawWaveIcon(juce::Graphics &g, juce::Rectangle<float> r, int shape, float thick)
{
    using namespace juce;
    Path p;
    float x0 = r.getX(), x1 = r.getRight(), y0 = r.getY(), y1 = r.getBottom(), ym = r.getCentreY(), w = r.getWidth();
    switch (shape) {
    case 0: p.startNewSubPath(x0, ym); p.lineTo(x0 + w * 0.25f, y0); p.lineTo(x0 + w * 0.75f, y1); p.lineTo(x1, ym); break;
    case 1: p.startNewSubPath(x0, y1); p.lineTo(x0 + w * 0.5f, y0); p.lineTo(x0 + w * 0.5f, y1); p.lineTo(x1, y0); p.lineTo(x1, y1); break;
    case 2: p.startNewSubPath(x0, y1); p.lineTo(x0, y0); p.lineTo(x0 + w * 0.5f, y1); p.lineTo(x0 + w * 0.5f, y0); p.lineTo(x1, y1); break;
    case 3:
        p.startNewSubPath(x0, y1); p.lineTo(x0, y0); p.lineTo(x0 + w * 0.5f, y0); p.lineTo(x0 + w * 0.5f, y1); p.lineTo(x1, y1);
        p.lineTo(x1, y0);
        break;
    case 4: {
        const float hs[4] = {0.3f, 0.0f, 0.7f, 0.15f};
        p.startNewSubPath(x0, y0 + (y1 - y0) * hs[0]);
        for (int i = 0; i < 4; i++) {
            float xa = x0 + w * (float)i / 4.0f, xb = x0 + w * (float)(i + 1) / 4.0f, y = y0 + (y1 - y0) * hs[i];
            p.lineTo(xa, y);
            p.lineTo(xb, y);
        }
        break;
    }
    case 5:
        p.startNewSubPath(x0, ym);
        for (int i = 1; i <= 24; i++) {
            float t = (float)i / 24.0f;
            p.lineTo(x0 + w * t, ym - (y1 - y0) * 0.5f * std::sin(t * MathConstants<float>::twoPi));
        }
        break;
    case 7: {
        const float hs[9] = {0.5f, 0.1f, 0.8f, 0.3f, 0.95f, 0.0f, 0.6f, 0.25f, 0.7f};
        p.startNewSubPath(x0, y0 + (y1 - y0) * hs[0]);
        for (int i = 1; i < 9; i++)
            p.lineTo(x0 + w * (float)i / 8.0f, y0 + (y1 - y0) * hs[i]);
        break;
    }
    case 8:   /* an envelope, flat-topped as the unit prints it: a foot, the attack, a small dip, sustain, release */
        p.startNewSubPath(x0, y1); p.lineTo(x0 + w * 0.12f, y1); p.lineTo(x0 + w * 0.3f, y0);
        p.lineTo(x0 + w * 0.4f, y0 + (y1 - y0) * 0.15f); p.lineTo(x0 + w * 0.72f, y0 + (y1 - y0) * 0.15f);
        p.lineTo(x0 + w * 0.88f, y1); p.lineTo(x1, y1);
        break;
    case 9:   /* a gate */
        p.startNewSubPath(x0, y1); p.lineTo(x0 + w * 0.2f, y1); p.lineTo(x0 + w * 0.2f, y0); p.lineTo(x0 + w * 0.8f, y0);
        p.lineTo(x0 + w * 0.8f, y1); p.lineTo(x1, y1);
        break;
    case 10:  /* one ramp */
        p.startNewSubPath(x0, y1); p.lineTo(x1, y0); p.lineTo(x1, y1);
        break;
    case 11: {   /* a pulse as the unit prints it: a narrow high part, the low part, and a dotted edge where the width moves */
        p.startNewSubPath(x0, y1); p.lineTo(x0, y0); p.lineTo(x0 + w * 0.25f, y0); p.lineTo(x0 + w * 0.25f, y1); p.lineTo(x1, y1);
        p.lineTo(x1, y0);
        g.strokePath(p, PathStrokeType(thick, PathStrokeType::mitered, PathStrokeType::square));
        const float dx = x0 + w * 0.5f, step = (y1 - y0) * 0.25f, dot = jmin(thick, step * 0.5f);
        for (int i = 0; i < 4; i++)
            g.fillRect(dx - dot * 0.5f, y0 + step * (float)i - dot * 0.5f, dot, dot);
        return;
    }
    default:
        p.startNewSubPath(x0, y1); p.lineTo(x0, y0); p.lineTo(x0 + w * 0.22f, y0); p.lineTo(x0 + w * 0.22f, y1); p.lineTo(x1, y1);
        p.lineTo(x1, y0);
    }
    g.strokePath(p, PathStrokeType(thick, PathStrokeType::mitered, PathStrokeType::square));
}

/* ------------------------------------------------------------------------------ AM-01's parts --- */
void drawRackEar(juce::Graphics &g, juce::Rectangle<float> r, float sc)
{
    using namespace juce;
    /* the face's paint; its left edge lit, its right edge shaded */
    g.setGradientFill(ColourGradient(col::panel.withMultipliedBrightness(0.97f), r.getX(), r.getY(), col::panel.withMultipliedBrightness(0.8f),
                                     r.getRight(), r.getBottom(), false));
    g.fillRect(r);
    coat(g, r, sc, 0);
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.3f), r.getX(), 0.0f, Colours::transparentWhite, r.getX() + 3.0f, 0.0f, false));
    g.fillRect(r.withWidth(3.0f));
    g.setGradientFill(ColourGradient(Colours::transparentBlack, r.getRight() - 3.0f, 0.0f, Colours::black.withAlpha(0.35f), r.getRight(), 0.0f, false));
    g.fillRect(r.withLeft(r.getRight() - 3.0f));
    /* two oval slots, a screw in each */
    for (float fy : {0.1f, 0.9f}) {
        auto slot = Rectangle<float>(r.getWidth() * 0.5f, r.getWidth() * 0.25f).withCentre({r.getCentreX(), r.getY() + r.getHeight() * fy});
        g.setColour(Colours::white.withAlpha(0.22f));
        g.fillRoundedRectangle(slot.translated(0.0f, 1.0f), slot.getHeight() * 0.5f);
        g.setColour(Colours::black.withAlpha(0.45f));
        g.fillRoundedRectangle(slot.translated(0.0f, -0.6f), slot.getHeight() * 0.5f);
        g.setColour(col::slot);
        g.fillRoundedRectangle(slot, slot.getHeight() * 0.5f);
        drawScrew(g, slot.getCentre().translated(-slot.getWidth() * 0.12f, 0.0f), slot.getHeight() * 0.62f);
    }
}

void drawSliderSlot(juce::Graphics &g, juce::Rectangle<float> s)
{
    using namespace juce;
    const float w = s.getWidth(), rad = w * 0.1f;
    /* the cut: its near edge (top, left) in shade, its far edge on the panel catching the light */
    g.setColour(Colours::white.withAlpha(0.13f));
    g.fillRoundedRectangle(s.expanded(w * 0.03f).translated(w * 0.04f, w * 0.06f), rad);
    g.setColour(Colours::black.withAlpha(0.3f));
    g.fillRoundedRectangle(s.expanded(w * 0.05f).translated(-w * 0.02f, -w * 0.03f), rad);
    g.setColour(col::slot);
    g.fillRoundedRectangle(s, rad);
    /* inside: the far wall (the right, the lower end) lit faintly, a few streaks down the guide */
    g.setColour(col::slot.withMultipliedBrightness(2.3f));
    g.fillRect(s.getRight() - w * 0.1f, s.getY() + w * 0.18f, w * 0.1f, s.getHeight() - w * 0.3f);
    g.setColour(col::slot.withMultipliedBrightness(1.85f));
    g.fillRect(s.getX() + w * 0.12f, s.getBottom() - w * 0.1f, w * 0.76f, w * 0.1f);
    g.setColour(Colours::white.withAlpha(0.025f));
    for (float f : {0.32f, 0.5f, 0.66f})
        g.fillRect(s.getX() + w * f, s.getY() + w * 0.3f, w * 0.04f, s.getHeight() - w * 0.6f);
}

void drawSliderCap(juce::Graphics &g, juce::Rectangle<float> travel, float pos, juce::Colour stripe)
{
    using namespace juce;
    const bool plain = stripe.isTransparent();
    const float w = travel.getWidth(), L = w * (plain ? 1.35f : 2.28f);
    const float y = travel.getBottom() - travel.getHeight() * jlimit(0.0f, 1.0f, pos);
    const auto cap = Rectangle<float>(w, L).withCentre({travel.getCentreX(), y});
    const float rad = w * 0.09f;
    softShadow(g, cap, rad, w * 0.075f, {w * 0.04f, w * 0.15f}, 0.6f);
    g.setColour(col::cap);
    g.fillRoundedRectangle(cap, rad);
    auto band = [&cap, L](float a, float b) { return Rectangle<float>(cap.getX(), cap.getY() + L * a, cap.getWidth(), L * (b - a)); };
    auto ridges = [&g, &cap, w](float from, float to, float pitch) {   /* (faint, as the unit's) */
        for (float ry = from; ry < to; ry += pitch) {
            g.setColour(Colours::black.withAlpha(0.25f));
            g.fillRect(cap.getX() + w * 0.07f, ry, w * 0.86f, pitch * 0.35f);
            g.setColour(Colours::white.withAlpha(0.04f));
            g.fillRect(cap.getX() + w * 0.07f, ry + pitch * 0.35f, w * 0.86f, pitch * 0.25f);
        }
    };
    if (plain) {                                       /* a bender's cap: a small black block, its top lit, two grips */
        g.setGradientFill(ColourGradient(col::capTop.brighter(0.3f), 0.0f, cap.getY(), col::capTop, 0.0f, cap.getY() + L * 0.4f, false));
        g.fillRect(band(0.05f, 0.42f));
        ridges(cap.getY() + L * 0.5f, cap.getBottom() - L * 0.1f, L * 0.16f);
    } else {
        /* back to front: a lit rear lip, the ridged rear step, the block's top evenly lit with its stripe across the
         * middle, the ridged front step (the cap's own black, a value under the block); four ridges a step, 0.07 of a
         * pitch apart */
        g.setColour(col::capTop.brighter(0.35f));
        g.fillRect(band(0.0f, 0.05f).reduced(rad, 0.0f));
        ridges(cap.getY() + L * 0.07f, cap.getY() + L * 0.3f, w * 0.14f);
        auto block = band(0.31f, 0.69f);
        g.setColour(col::capTop);
        g.fillRect(block);
        g.setColour(Colours::white.withAlpha(0.16f));
        g.fillRect(block.withHeight(jmax(0.6f, L * 0.012f)));
        g.setColour(Colours::black.withAlpha(0.35f));
        g.fillRect(block.withTop(block.getBottom() - jmax(0.6f, L * 0.016f)));
        const float sh = L * 0.066f;
        g.setColour(stripe);
        g.fillRect(cap.getX(), y - sh * 0.5f, w, sh);
        g.setColour(Colours::white.withAlpha(0.22f));
        g.fillRect(cap.getX(), y - sh * 0.5f, w, sh * 0.25f);
        ridges(cap.getY() + L * 0.72f, cap.getBottom() - L * 0.04f, w * 0.14f);
    }
    /* its sides: the left lit, the right in shade */
    g.setColour(Colours::white.withAlpha(0.09f));
    g.fillRect(cap.getX(), cap.getY() + rad, w * 0.06f, L - rad * 2.0f);
    g.setColour(Colours::black.withAlpha(0.3f));
    g.fillRect(cap.getRight() - w * 0.07f, cap.getY() + rad, w * 0.07f, L - rad * 2.0f);
    g.setColour(Colours::black.withAlpha(0.75f));
    g.drawRoundedRectangle(cap, rad, jmax(0.6f, w * 0.03f));
}

void drawSwitch(juce::Graphics &g, juce::Rectangle<float> r, int n, int pos)
{
    using namespace juce;
    const float w = r.getWidth(), rad = w * 0.16f;
    /* the housing: black, set in the panel, its lip lit at the top left */
    g.setColour(Colours::white.withAlpha(0.12f));
    g.fillRoundedRectangle(r.translated(w * 0.04f, w * 0.06f), rad);
    g.setColour(col::slot.withMultipliedBrightness(1.5f));
    g.fillRoundedRectangle(r, rad);
    auto well = r.reduced(w * 0.1f);
    g.setColour(col::slot.withMultipliedBrightness(0.63f));
    g.fillRoundedRectangle(well, rad * 0.6f);
    g.setColour(Colours::white.withAlpha(0.1f));
    g.fillRect(r.getX() + rad, r.getY(), w - rad * 2.0f, jmax(0.6f, w * 0.04f));
    /* the toggle: a black block with three grooves at its place (0 the bottom) */
    const float tl = r.getHeight() * (n > 2 ? 0.4f : 0.52f);
    const float lo = well.getBottom() - tl * 0.5f, hi = well.getY() + tl * 0.5f;
    const float y = n > 1 ? lo + (hi - lo) * (float)jlimit(0, n - 1, pos) / (float)(n - 1) : lo;
    auto t = Rectangle<float>(well.getWidth() - w * 0.04f, tl).withCentre({r.getCentreX(), y});
    softShadow(g, t, rad * 0.5f, w * 0.04f, {0.0f, w * 0.06f}, 0.5f);
    g.setGradientFill(ColourGradient(col::capTop.withMultipliedBrightness(1.4f), 0.0f, t.getY(), col::capTop.withMultipliedBrightness(1.15f), 0.0f,
                                     t.getBottom(), false));
    g.fillRoundedRectangle(t, rad * 0.5f);
    for (int i = -1; i <= 1; i++) {
        const float gy = y + (float)i * tl * 0.22f;
        g.setColour(Colours::black.withAlpha(0.65f));
        g.fillRect(t.getX() + w * 0.06f, gy - tl * 0.035f, t.getWidth() - w * 0.12f, tl * 0.06f);
        g.setColour(Colours::white.withAlpha(0.1f));
        g.fillRect(t.getX() + w * 0.06f, gy + tl * 0.025f, t.getWidth() - w * 0.12f, tl * 0.035f);
    }
    g.setColour(col::capTop.withMultipliedBrightness(1.93f));
    g.fillRect(t.getX() + rad * 0.5f, t.getY(), t.getWidth() - rad, 1.0f);
}

void drawMetalSwitch(juce::Graphics &g, juce::Rectangle<float> r, int n, int pos)
{
    using namespace juce;
    const float h = r.getHeight(), rad = h * 0.18f;
    /* the housing: black plastic, a little proud, its lip lit at the top left; a channel along its middle */
    softShadow(g, r, rad, h * 0.05f, {h * 0.03f, h * 0.07f}, 0.4f);
    g.setGradientFill(ColourGradient(col::cap.withMultipliedBrightness(1.13f), 0.0f, r.getY(), col::slot, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle(r, rad);
    g.setColour(Colours::white.withAlpha(0.16f));
    g.fillRect(r.getX() + rad, r.getY() + 0.6f, r.getWidth() - rad * 2.0f, jmax(0.6f, h * 0.025f));
    g.setColour(Colours::black.withAlpha(0.8f));
    g.drawRoundedRectangle(r, rad, jmax(0.6f, h * 0.02f));
    auto channel = r.reduced(h * 0.14f, h * 0.24f);
    g.setColour(col::slot.withMultipliedBrightness(0.5f));
    g.fillRoundedRectangle(channel, channel.getHeight() * 0.3f);
    g.setColour(Colours::white.withAlpha(0.07f));
    g.fillRect(channel.getX() + 2.0f, channel.getBottom() - 1.0f, channel.getWidth() - 4.0f, 0.8f);
    /* the cap: a tall spun aluminium cylinder seen from above, its shadow long toward the front right */
    const float d = h * 0.61f, x0 = r.getX() + h * 0.12f + d * 0.5f, x1 = r.getRight() - h * 0.12f - d * 0.5f;
    const float cx = n > 1 ? x0 + (x1 - x0) * (float)jlimit(0, n - 1, pos) / (float)(n - 1) : r.getCentreX();
    const Point<float> c(cx, r.getCentreY());
    const auto disc = Rectangle<float>(d, d).withCentre(c);
    softShadow(g, disc, d * 0.5f, d * 0.1f, {d * 0.1f, d * 0.2f}, 0.8f);
    const int slices = 72;
    for (int i = 0; i < slices; i++) {                 /* the lathe's conic sheen: two bright sectors, two dark */
        float a = MathConstants<float>::twoPi * (float)i / (float)slices, a2 = a + MathConstants<float>::twoPi / (float)slices + 0.02f;
        float v = 0.78f + 0.2f * std::cos(2.0f * (a + 0.65f)) + 0.025f * std::sin(a * 9.0f);
        Path p;
        p.addPieSegment(disc, a, a2, 0.0f);
        g.setColour(col::metal.withMultipliedBrightness(v));
        g.fillPath(p);
    }
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.22f), c.x - d * 0.25f, c.y - d * 0.3f, Colours::black.withAlpha(0.18f), c.x + d * 0.45f,
                                     c.y + d * 0.5f, true));
    g.fillEllipse(disc);
    g.setColour(Colours::black.withAlpha(0.18f));      /* the fine rings of the lathe */
    for (int i = 1; i < 5; i++)
        g.drawEllipse(disc.reduced(d * 0.09f * (float)i), 0.35f);
    Path lit;
    lit.addCentredArc(c.x, c.y, d * 0.47f, d * 0.47f, 0.0f, -2.6f, -0.2f, true);
    g.setColour(Colours::white.withAlpha(0.7f));
    g.strokePath(lit, PathStrokeType(jmax(0.6f, d * 0.04f)));
    g.setColour(Colours::black.withAlpha(0.6f));
    g.drawEllipse(disc, jmax(0.6f, d * 0.03f));
}

void drawDotMatrix(juce::Graphics &g, juce::Rectangle<float> r, const juce::StringArray &lines, int cols, juce::Colour lit,
                   juce::Colour unlit, bool emissiveOnly)
{
    using namespace juce;
    /* square dots: a character five across and a dot apart, the lines a dot and a half apart; the pitch and the
     * origin in whole pixels, so every dot comes out the same at any scale */
    const int cell = lcdfont::COLS + 1, dotCols = cols * cell - 1, dotRows = lines.size() * lcdfont::ROWS;
    const float sc = g.getInternalContext().getPhysicalPixelScaleFactor(), gapDots = 1.5f;
    const float tallDots = (float)dotRows + gapDots * (float)(lines.size() - 1);
    const float fit = jmin(r.getWidth() / (float)dotCols, r.getHeight() / tallDots);
    const float pitch = jmax(1.0f, std::floor(fit * sc)) / sc, lineGap = std::round(pitch * gapDots * sc) / sc;
    const float width = pitch * (float)dotCols, height = pitch * (float)dotRows + lineGap * (float)(lines.size() - 1);
    const float x0 = std::round((r.getCentreX() - width * 0.5f) * sc) / sc;
    const float y0 = std::round((r.getCentreY() - height * 0.5f) * sc) / sc;
    const float dot = pitch * 0.86f, corner = dot * 0.2f;

    std::vector<const uint8_t *> glyphs;
    for (auto &line : lines) {
        auto padded = line.paddedRight(' ', cols);
        for (int c = 0; c < cols; c++)
            glyphs.push_back(lcdfont::glyph((uint32_t)padded[c]));
    }

    /* (round corners only on the lit dots: on the faint ones they would not show, and they are slow to fill) */
    Path ghost, ink;
    for (int y = 0; y < dotRows; y++) {
        const float top = y0 + (float)y * pitch + (float)(y / lcdfont::ROWS) * lineGap;
        for (int x = 0; x < dotCols; x++) {
            if (x % cell == lcdfont::COLS)
                continue;
            const uint8_t *glyph = glyphs[(size_t)((y / lcdfont::ROWS) * cols + x / cell)];
            const bool on = (glyph[y % lcdfont::ROWS] >> (lcdfont::COLS - 1 - x % cell)) & 1;
            const Rectangle<float> square(x0 + (float)x * pitch, top, dot, dot);
            if (!on) {
                ghost.addRectangle(square);
                continue;
            }
            ink.addRoundedRectangle(square, corner);
        }
    }

    if (emissiveOnly) {
        g.setColour(Colour(0xFFFFC080));
        g.fillPath(ink);
        return;
    }
    g.setColour(unlit);
    g.fillPath(ghost);
    g.setColour(lit);
    g.fillPath(ink);
}

static constexpr float LCD_BEZEL = 9.0f, LCD_BEZEL_Y = 6.5f;   /* (the frame thinner above and below the glass) */

void drawLcdWindow(juce::Graphics &g, juce::Rectangle<float> r)
{
    using namespace juce;
    /* the panel's cut: the near edge shaded, the far edge lit */
    g.setColour(Colours::white.withAlpha(0.2f));
    g.fillRoundedRectangle(r.expanded(1.2f).translated(0.5f, 1.0f), 4.5f);
    g.setColour(Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(r.expanded(1.2f).translated(-0.3f, -0.6f), 4.5f);
    /* the bezel: a satin lip, then the black frame */
    g.setGradientFill(ColourGradient(Colour(0xff2a2926), 0.0f, r.getY(), Colour(0xff45433e), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle(r, 4.0f);
    auto frame = r.reduced(2.5f);
    g.setGradientFill(ColourGradient(Colour(0xff070706), 0.0f, frame.getY(), Colour(0xff151412), 0.0f, frame.getBottom(), false));
    g.fillRoundedRectangle(frame, 2.5f);
    /* the glass, shaded at its top and left edges */
    auto glass = r.reduced(LCD_BEZEL, LCD_BEZEL_Y);
    g.setColour(col::lcdGlass);
    g.fillRect(glass);
    g.setGradientFill(ColourGradient(col::lcdGlass.interpolatedWith(col::lcdInk, 0.05f), glass.getCentreX(), glass.getCentreY(), col::lcdGlass,
                                     glass.getX(), glass.getCentreY(), true));
    g.fillRect(glass);
    g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.85f), 0.0f, glass.getY(), Colours::transparentBlack, 0.0f, glass.getY() + 2.5f, false));
    g.fillRect(glass.withHeight(2.5f));
    g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.6f), glass.getX(), 0.0f, Colours::transparentBlack, glass.getX() + 2.0f, 0.0f, false));
    g.fillRect(glass.withWidth(2.0f));
    g.setColour(Colours::white.withAlpha(0.07f));
    g.fillRect(glass.getX(), glass.getBottom() - 1.0f, glass.getWidth(), 1.0f);
    g.fillRect(glass.getRight() - 1.0f, glass.getY(), 1.0f, glass.getHeight());
}

void drawLcd(juce::Graphics &g, juce::Rectangle<float> r, const juce::String &line1, const juce::String &line2, bool pointedAt,
             bool emissiveOnly)
{
    using namespace juce;
    if (emissiveOnly) {
        const auto glass = r.reduced(LCD_BEZEL, LCD_BEZEL_Y);
        drawDotMatrix(g, glass.withSizeKeepingCentre(358.0f, glass.getHeight()), StringArray(line1, line2), 20, col::lcdInk,
                      col::lcdInk.withAlpha(0.07f), true);
        return;
    }
    if (pointedAt) {                                   /* (drawLcdWindow's lip, 10% brighter) */
        Path lip;
        lip.addRoundedRectangle(r, 4.0f);
        lip.addRoundedRectangle(r.reduced(2.5f), 2.5f);
        lip.setUsingNonZeroWinding(false);
        g.setColour(Colours::white.withAlpha(0.035f));
        g.fillPath(lip);
    }
    const auto glass = r.reduced(LCD_BEZEL, LCD_BEZEL_Y);
    /* 358 wide: the 119 dots three units apart, whole pixels at 1x, 2x and 3x */
    drawDotMatrix(g, glass.withSizeKeepingCentre(358.0f, glass.getHeight()), StringArray(line1, line2), 20, col::lcdInk,
                  col::lcdInk.withAlpha(0.07f));
    /* the glass's reflection over the dots */
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.075f), 0.0f, glass.getY(), Colours::transparentWhite, 0.0f, glass.getCentreY(), false));
    g.fillRect(glass);
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.045f), glass.getX(), glass.getY(), Colours::transparentWhite,
                                     glass.getX() + glass.getWidth() * 0.4f, glass.getBottom(), false));
    g.fillRect(glass);
}

void drawRibbonFrame(juce::Graphics &g, juce::Rectangle<float> r, bool centre)
{
    using namespace juce;
    const float k = r.getWidth() / 2.4f, rad = k * 0.22f;   /* k: the frame's proportions, as the SH-01A's (2.4 wide) */
    /* the bezel: raised, the panel's paint, a light shadow down and right */
    softShadow(g, r, rad, k * 0.05f, {k * 0.04f, k * 0.06f}, 0.28f);
    g.setGradientFill(ColourGradient(col::panel.withMultipliedBrightness(1.1f), r.getX(), r.getY(), col::panel.withMultipliedBrightness(0.96f),
                                     r.getRight(), r.getY() + r.getWidth() * 1.5f, false));
    g.fillRoundedRectangle(r, rad);
    coat(g, r.reduced(rad * 0.5f), (float)g.getInternalContext().getPhysicalPixelScaleFactor(), 0);
    /* its outer edge: a dark line round it, and inside that a rim as bright as it faces the light from the top left: lit
     * along the top and left, fading round the top right and bottom left corners, in shade along the right and bottom */
    g.setColour(col::panel.withMultipliedBrightness(0.62f));
    g.drawRoundedRectangle(r, rad, k * 0.025f);
    const auto rim = r.reduced(k * 0.04f);
    const float rr = rad * 0.85f, quarter = MathConstants<float>::halfPi;
    const Point<float> corners[4] = {{rim.getRight() - rr, rim.getY() + rr}, {rim.getRight() - rr, rim.getBottom() - rr},
                                     {rim.getX() + rr, rim.getBottom() - rr}, {rim.getX() + rr, rim.getY() + rr}};
    auto rimPiece = [&g, k](const Path &piece, float facing) {   /* (facing: its outward normal, clockwise from up) */
        const float lit = 0.8f * std::cos(facing) - 0.6f * std::sin(facing);
        g.setColour((lit > 0.0f ? Colours::white : Colours::black).withAlpha(std::abs(lit) * (lit > 0.0f ? 0.32f : 0.2f)));
        g.strokePath(piece, PathStrokeType(k * 0.03f));
    };
    for (int c = 0; c < 4; c++) {                      /* the side before corner c, then the corner in sixteen */
        Path side;
        side.startNewSubPath(corners[(c + 3) % 4].getPointOnCircumference(rr, quarter * (float)c));
        side.lineTo(corners[c].getPointOnCircumference(rr, quarter * (float)c));
        rimPiece(side, quarter * (float)c);
        for (int i = 0; i < 16; i++) {
            const float a = quarter * ((float)c + (float)i / 16.0f);
            Path arc;
            arc.addCentredArc(corners[c].x, corners[c].y, rr, rr, 0.0f, a, a + quarter / 16.0f, true);
            rimPiece(arc, a + quarter / 32.0f);
        }
    }
    /* the recessed pad's chamfers: the left and front ones lit, as in Roland's photo, each a little darker toward the pad */
    auto pad = Rectangle<float>(r.getX() + k * 0.5f, r.getY() + k * 0.5f, k * 0.98f, r.getHeight() - k * 1.0f);
    auto chamfer = pad.expanded(k * 0.13f);
    const Point<float> o[4] = {chamfer.getTopLeft(), chamfer.getTopRight(), chamfer.getBottomRight(), chamfer.getBottomLeft()};
    const Point<float> in[4] = {pad.getTopLeft(), pad.getTopRight(), pad.getBottomRight(), pad.getBottomLeft()};
    const float brightness[4] = {0.8f, 0.74f, 1.24f, 1.34f};  /* top, right, bottom, left */
    for (int side = 0; side < 4; side++) {
        Path wall;
        wall.addQuadrilateral(o[side].x, o[side].y, o[(side + 1) % 4].x, o[(side + 1) % 4].y, in[(side + 1) % 4].x, in[(side + 1) % 4].y,
                              in[side].x, in[side].y);
        const auto tone = col::panel.withMultipliedBrightness(brightness[side]);
        g.setGradientFill(ColourGradient(tone.withMultipliedBrightness(1.06f), (o[side] + o[(side + 1) % 4]) * 0.5f,
                                         tone.withMultipliedBrightness(0.92f), (in[side] + in[(side + 1) % 4]) * 0.5f, false));
        g.fillPath(wall);
    }
    g.setGradientFill(ColourGradient(col::pad.withMultipliedBrightness(1.2f), 0.0f, pad.getY(), col::pad.withMultipliedBrightness(0.79f), 0.0f,
                                     pad.getBottom(), false));
    g.fillRect(pad);
    coat(g, pad, (float)g.getInternalContext().getPhysicalPixelScaleFactor(), 1);   /* its sand grain */
    g.setColour(Colours::black.withAlpha(0.2f));       /* (a soft crease where the chamfers meet it) */
    g.drawRect(pad, 1.0f);
    g.setColour(Colours::black.withAlpha(0.35f));
    g.fillRect(pad.withHeight(k * 0.05f));
    /* the light pipe: a black slot right of the pad (drawRibbon lights it), its far wall lit faintly */
    const Rectangle<float> pipe(r.getX() + k * 1.78f, r.getY() + k * 0.55f, k * 0.2f, r.getHeight() - k * 1.1f);
    g.setColour(Colours::white.withAlpha(0.14f));
    g.fillRoundedRectangle(pipe.expanded(k * 0.02f).translated(k * 0.02f, k * 0.03f), pipe.getWidth() * 0.5f);
    g.setColour(col::pad.withMultipliedBrightness(0.52f));
    g.fillRoundedRectangle(pipe, pipe.getWidth() * 0.5f);
    g.setColour(Colours::white.withAlpha(0.07f));
    g.fillRect(pipe.getRight() - pipe.getWidth() * 0.25f, pipe.getY() + pipe.getWidth(), pipe.getWidth() * 0.2f, pipe.getHeight() - pipe.getWidth() * 2.0f);
    if (centre) {                                      /* the pitch ribbon's middle: a triangle either side */
        const float y = pad.getCentreY(), s = k * 0.1f, left = r.getX() + k * 0.1f, right = r.getRight() - k * 0.1f;
        Path marks;
        marks.addTriangle(left, y - s, left, y + s, left + s * 1.4f, y);
        marks.addTriangle(right, y - s, right, y + s, right - s * 1.4f, y);
        g.setColour(col::legend);
        g.fillPath(marks);
    }
}

void drawRibbon(juce::Graphics &g, juce::Rectangle<float> r, float v, bool touched, bool emissiveOnly)
{
    using namespace juce;
    if (!touched)
        return;                                        /* (at rest the pipe is dark: the frame shows through) */
    const float k = r.getWidth() / 2.4f;                /* (the pipe: as drawRibbonFrame's) */
    const Rectangle<float> pipe(r.getX() + k * 1.78f, r.getY() + k * 0.55f, k * 0.2f, r.getHeight() - k * 1.1f);
    const float y = pipe.getBottom() - pipe.getHeight() * jlimit(0.0f, 1.0f, v), len = r.getWidth() * 0.45f;
    if (emissiveOnly) {
        g.setColour(Colour(0xFFD2DCFF));
        g.fillRect(pipe.withY(y - len * 0.28f).withHeight(len * 0.56f));
        g.setColour(Colour(0xFFF7F9FF));
        g.fillRect(pipe.withY(y - len * 0.1f).withHeight(len * 0.2f));
        return;
    }
    Graphics::ScopedSaveState ss(g);
    Path clip;
    clip.addRoundedRectangle(pipe, pipe.getWidth() * 0.5f);
    g.reduceClipRegion(clip);
    ColourGradient seg(col::pipe.brighter(0.8f), pipe.getCentreX(), y, col::pipe.withAlpha(0.0f), pipe.getCentreX(), y + len * 0.7f, true);
    seg.addColour(0.45, col::pipe);
    g.setGradientFill(seg);
    g.fillRect(pipe.withY(y - len * 0.7f).withHeight(len * 1.4f));
}

void drawDigits(juce::Graphics &g, juce::Rectangle<float> r, const juce::String &digits, bool emissiveOnly)
{
    using namespace juce;
    static const uint8_t SEG[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};   /* a b c d e f g, bit 0 first */
    if (!emissiveOnly) {
        /* the window: the SH-01A's dark red filter, flush */
        g.setColour(Colours::white.withAlpha(0.12f));
        g.fillRoundedRectangle(r.expanded(1.0f).translated(0.5f, 1.0f), 2.0f);
        g.setColour(col::digits);
        g.fillRoundedRectangle(r, 2.0f);
    }
    const int n = digits.length();
    const float dh = r.getHeight() * 0.62f, dw = dh * 0.55f, t = dh * 0.13f, gap = dw * 0.45f;
    const float x0 = r.getCentreX() - ((float)n * dw + (float)(n - 1) * gap) * 0.5f, ym = r.getCentreY();
    for (int i = 0; i < n; i++) {
        const int ch = digits[i] - '0', on = ch >= 0 && ch <= 9 ? SEG[ch] : 0;
        const float x = x0 + (float)i * (dw + gap), yt = ym - dh * 0.5f, yb = ym + dh * 0.5f;
        /* each segment a long hexagon: a top b upper right c lower right d bottom e lower left f upper left g middle */
        const Line<float> segs[7] = {{x, yt, x + dw, yt}, {x + dw, yt, x + dw, ym}, {x + dw, ym, x + dw, yb}, {x, yb, x + dw, yb},
                                     {x, ym, x, yb},      {x, yt, x, ym},           {x, ym, x + dw, ym}};
        for (int s = 0; s < 7; s++) {
            const bool lit = (on >> s) & 1;
            if (emissiveOnly && !lit)
                continue;
            auto l = segs[s];
            auto dir = (l.getEnd() - l.getStart()) / l.getLength(), nrm = Point<float>(-dir.y, dir.x) * (t * 0.5f);
            auto a = l.getStart() + dir * (t * 0.6f), b = l.getEnd() - dir * (t * 0.6f);
            Path p;
            p.startNewSubPath(a - dir * (t * 0.5f));
            p.lineTo(a + nrm);
            p.lineTo(b + nrm);
            p.lineTo(b + dir * (t * 0.5f));
            p.lineTo(b - nrm);
            p.lineTo(a - nrm);
            p.closeSubPath();
            auto slant = AffineTransform::shear(-0.1f, 0.0f).translated(ym * 0.1f, 0.0f);
            if (emissiveOnly)
                g.setColour(Colour(0xFFFF2A18));
            else if (lit)
                g.setColour(col::red.brighter(0.1f));
            else
                g.setColour(col::digits.withMultipliedBrightness(1.18f));
            g.fillPath(p, slant);
        }
    }
    if (emissiveOnly)
        return;
    g.setGradientFill(ColourGradient(Colours::white.withAlpha(0.08f), r.getX(), r.getY(), Colours::transparentWhite, r.getX(), r.getCentreY(), false));
    g.fillRoundedRectangle(r, 2.0f);
}

/* the name in square dots, as the SH-01A's model name: twelve dots a capital, ten a small letter (no descender, so the
 * name stays one block) */
static const char *const LOGO[9][12] = {
    {".######.", "########", "########", "###..###", "###..###", "###..###", "###..###", "###..###", "###..###", "########",
     "########", ".######."},
    {"", "", "#######.", "########", "########", "###..###", "###..###", "########", "########", "#######.", "###.....", "###....."},
    {"", "", ".######.", "########", "###..###", "###..###", "########", "########", "###.....", "########", "########", ".#######"},
    {"", "", "#######.", "########", "########", "###..###", "###..###", "###..###", "###..###", "###..###", "###..###", "###..###"},
    {".######.", "########", "########", "###..###", "###..###", "########", "########", "###..###", "###..###", "###..###",
     "###..###", "###..###"},
    {".#########.", "###########", "###########", "###.###.###", "###.###.###", "###.###.###", "###.###.###", "###.###.###",
     "###.###.###", "###.###.###", "###.###.###", "###.###.###"},
    {"", "", "", "", "", "#####", "#####", "#####", "", "", "", ""},
    {".######.", "########", "########", "###..###", "###..###", "###..###", "###..###", "###..###", "###..###", "########",
     "########", ".######."},
    {"####", "####", "####", ".###", ".###", ".###", ".###", ".###", ".###", ".###", ".###", ".###"},
};

void drawLogo(juce::Graphics &g, juce::Rectangle<float> r, float sc)
{
    using namespace juce;
    const int gap = 1;
    int widths[9] = {}, cols = -gap;
    for (int i = 0; i < 9; i++) {
        for (auto *line : LOGO[i])
            widths[i] = jmax(widths[i], (int)std::strlen(line));
        cols += widths[i] + gap;
    }
    /* a four-unit pitch and dots about 65% of it, both whole pixels: 2 of 3 at 0.75, 3 of 4 at 1x, 5 of 8 at 2x */
    const float px = jmax(2.0f, std::round(4.0f * sc));
    const float pitch = px / sc, dot = jmax(1.0f, std::round(px * 0.65f)) / sc;
    float x = std::round((r.getCentreX() - pitch * (float)cols * 0.5f) * sc) / sc;
    const float y0 = std::round((r.getCentreY() - pitch * 6.0f) * sc) / sc;   /* (centred on the capitals) */
    Path dots;
    for (int i = 0; i < 9; i++) {
        for (int row = 0; row < 12; row++)
            for (int c = 0; LOGO[i][row][c] != 0; c++)
                if (LOGO[i][row][c] == '#')
                    dots.addRectangle(x + (float)c * pitch, y0 + (float)row * pitch, dot, dot);
        x += (float)(widths[i] + gap) * pitch;
    }
    g.setColour(col::dots);
    g.fillPath(dots);
}

void drawKeyboardDeck(juce::Graphics &g, juce::Rectangle<float> deck, juce::Rectangle<float> pitchSlot,
                      juce::Rectangle<float> modSlot, juce::Rectangle<float> kbWell, float sc)
{
    using namespace juce;
    // Seamless lower SH-101 chassis matching the active Grey / Red / Blue panel colour
    drawPanelFace(g, deck, sc);
    g.setColour(Colours::black.withAlpha(0.14f));
    g.fillRect(deck);

    // Molded horizontal SH-101 step/seam between the upper control face and lower keyboard bed
    g.setColour(Colours::black.withAlpha(0.55f));
    g.fillRect(deck.withHeight(3.0f));
    g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.32f), 0.0f, deck.getY() + 3.0f, Colours::transparentBlack, 0.0f, deck.getY() + 14.0f, false));
    g.fillRect(deck.withTrimmedTop(3.0f).withHeight(11.0f));
    g.setColour(Colours::white.withAlpha(0.14f));
    g.fillRect(deck.withTrimmedTop(3.0f).withHeight(1.2f));

    // Left-hand SH-101 performance bay framed with matching ruled cell border & header
    const Rectangle<float> bay(76.0f, deck.getY() + 16.0f, 418.0f, deck.getHeight() - 34.0f);
    const Colour cellRule = col::panel.withMultipliedBrightness(0.74f);
    drawRule(g, {bay.getX(), bay.getY(), bay.getRight(), bay.getY()}, 2.2f, cellRule);
    drawRule(g, {bay.getX(), bay.getY() + 34.0f, bay.getRight(), bay.getY() + 34.0f}, 2.2f, cellRule);
    drawRule(g, {bay.getX(), bay.getBottom(), bay.getRight(), bay.getBottom()}, 2.2f, cellRule);
    drawRule(g, {bay.getX(), bay.getY(), bay.getX(), bay.getBottom()}, 2.2f, cellRule);
    drawRule(g, {bay.getRight(), bay.getY(), bay.getRight(), bay.getBottom()}, 2.2f, cellRule);
    drawTitle(g, "BENDER / MOD", {bay.getX(), bay.getY(), bay.getWidth(), 34.0f}, 22.0f);

    // Crisp SH-101 silkscreen tick ladders beside each wheel
    auto drawTicks = [&](Rectangle<float> s, bool isPitch) {
        const float y0 = s.getY() + 18.0f, y1 = s.getBottom() - 18.0f;
        for (int i = 0; i <= 10; i++) {
            const float y = y1 - (y1 - y0) * (float)i / 10.0f;
            const bool major = i == 0 || i == 5 || i == 10;
            const float len = major ? 15.0f : 9.0f;
            drawRule(g, {s.getX() - 6.0f - len, y, s.getX() - 6.0f, y}, major ? 2.0f : 1.3f, col::legend);
            drawRule(g, {s.getRight() + 6.0f, y, s.getRight() + 6.0f + len, y}, major ? 2.0f : 1.3f, col::legend);
        }
        if (isPitch) {
            Path tri;
            const float cy = s.getCentreY();
            tri.addTriangle(s.getX() - 28.0f, cy - 5.0f, s.getX() - 28.0f, cy + 5.0f, s.getX() - 21.0f, cy);
            g.setColour(col::legend);
            g.fillPath(tri);
            return;
        }
        drawLegend(g, "10", {s.getRight() + 24.0f, y0 - 8.0f, 24.0f, 16.0f}, 10.5f, Justification::centredLeft);
        drawLegend(g, "5", {s.getRight() + 24.0f, (y0 + y1) * 0.5f - 8.0f, 24.0f, 16.0f}, 10.5f, Justification::centredLeft);
        drawLegend(g, "0", {s.getRight() + 24.0f, y1 - 8.0f, 24.0f, 16.0f}, 10.5f, Justification::centredLeft);
    };
    drawTicks(pitchSlot, true);
    drawTicks(modSlot, false);

    // Crisp Public Sans Bold legends beneath each wheel
    const float lblY = pitchSlot.getBottom() + 7.0f;
    drawLegend(g, "PITCH", {pitchSlot.getCentreX() - 48.0f, lblY, 96.0f, 20.0f}, 13.5f);
    drawLegend(g, "MOD", {modSlot.getCentreX() - 48.0f, lblY, 96.0f, 20.0f}, 13.5f);

    // Deep recessed 32-key SH-101 keybed bezel
    const auto kbFrame = kbWell.expanded(4.0f);
    g.setColour(Colours::white.withAlpha(0.14f));
    g.fillRoundedRectangle(kbFrame.translated(1.0f, 1.5f), 4.0f);
    g.setColour(col::slot);
    g.fillRoundedRectangle(kbFrame, 4.0f);
}

void drawSh01Wheel(juce::Graphics &g, juce::Rectangle<float> slot, float value, bool isPitch, bool dragging)
{
    using namespace juce;
    const float v = jlimit(0.0f, 1.0f, value);
    const auto outer = slot.expanded(3.5f);

    // Recessed slot matching SH-01A slider cutouts
    g.setColour(Colours::white.withAlpha(0.14f));
    g.fillRoundedRectangle(outer.translated(1.0f, 1.4f), 4.5f);
    g.setColour(Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(outer.translated(-0.8f, -1.0f), 4.5f);
    g.setColour(col::slot);
    g.fillRoundedRectangle(outer, 4.0f);

    {
        Graphics::ScopedSaveState ss(g);
        Path clip;
        clip.addRoundedRectangle(slot.reduced(0.8f), 3.0f);
        g.reduceClipRegion(clip);

        const auto drum = slot.reduced(4.5f, 3.0f);
        ColourGradient vert(col::cap.darker(0.55f), drum.getX(), drum.getY(), col::cap.darker(0.65f), drum.getX(), drum.getBottom(), false);
        vert.addColour(0.24, col::cap);
        vert.addColour(0.48, col::capTop.brighter(0.16f));
        vert.addColour(0.75, col::cap.darker(0.25f));
        g.setGradientFill(vert);
        g.fillRoundedRectangle(drum, 2.8f);

        ColourGradient horiz(Colours::white.withAlpha(0.10f), drum.getX(), drum.getCentreY(),
                             Colours::black.withAlpha(0.38f), drum.getRight(), drum.getCentreY(), false);
        horiz.addColour(0.24, Colours::white.withAlpha(0.02f));
        horiz.addColour(0.76, Colours::black.withAlpha(0.14f));
        g.setGradientFill(horiz);
        g.fillRoundedRectangle(drum, 2.8f);

        // Tactile SH-101 slider-cap style ridges rotating across the drum
        const float travelAngle = (v - 0.5f) * 1.15f;
        for (int i = -13; i <= 13; i++) {
            const float a = (float)i * 0.11f - travelAngle;
            if (std::abs(a) > 1.4f)
                continue;
            const float ry = drum.getCentreY() + std::sin(a) * drum.getHeight() * 0.48f;
            const float cosA = std::cos(a);
            g.setColour(Colours::black.withAlpha(0.44f * cosA));
            g.fillRect(drum.getX() + 1.5f, ry, drum.getWidth() - 3.0f, 1.4f);
            g.setColour(Colours::white.withAlpha(0.08f * cosA));
            g.fillRect(drum.getX() + 1.5f, ry + 1.4f, drum.getWidth() - 3.0f, 0.9f);
        }

        // Concave thumb groove with signature SH-101 orange (PITCH) or green (MOD) inlay stripe
        const float stripeY = drum.getBottom() - drum.getHeight() * (0.16f + 0.68f * v);
        const auto scoop = Rectangle<float>(drum.getWidth() - 2.0f, 18.0f).withCentre({drum.getCentreX(), stripeY});
        ColourGradient sGrad(Colour(0xff100f0d), scoop.getX(), scoop.getY(), col::capTop.brighter(0.22f), scoop.getX(), scoop.getBottom(), false);
        sGrad.addColour(0.46, col::cap.darker(0.35f));
        g.setGradientFill(sGrad);
        g.fillRoundedRectangle(scoop, 3.0f);

        const Colour stripeCol = (isPitch ? col::orange : col::green).brighter(dragging ? 0.22f : 0.0f);
        const auto bar = Rectangle<float>(drum.getWidth() - 5.0f, 5.2f).withCentre({drum.getCentreX(), stripeY});
        g.setColour(stripeCol);
        g.fillRoundedRectangle(bar, 1.4f);
        g.setColour(Colours::white.withAlpha(0.28f));
        g.fillRect(bar.getX() + 1.0f, bar.getY(), bar.getWidth() - 2.0f, 1.2f);
        g.setColour(Colours::black.withAlpha(0.6f));
        g.drawRoundedRectangle(scoop, 3.0f, 0.9f);

        // Top & bottom recessed slot shadow
        g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.82f), 0.0f, slot.getY(), Colours::transparentBlack, 0.0f, slot.getY() + 26.0f, false));
        g.fillRect(slot.withHeight(26.0f));
        g.setGradientFill(ColourGradient(Colours::transparentBlack, 0.0f, slot.getBottom() - 26.0f, Colours::black.withAlpha(0.84f), 0.0f, slot.getBottom(), false));
        g.fillRect(slot.withTop(slot.getBottom() - 26.0f));
    }
}
} // namespace amui
