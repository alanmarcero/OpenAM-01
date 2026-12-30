/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "PluginEditor.h"
#include "PanelColour.h"
#include "PanelDialog.h"
#include "PatchFolderIO.h"
#include "WindowSize.h"

using namespace amui;
using namespace am;
using Panel = Am01Panel;

namespace
{
/* the grid: x, y in the SH-01A's slider pitch P, from the LFO cell's left rule and the title band's top rule.
 * The pitch and mod ribbons used to occupy the left margin. The field now starts there and spreads to the right ear. */
constexpr float P = 55.0f, Y0 = 26.0f, EAR = 60.0f;
constexpr float X0 = 98.0f;
constexpr float X_SCALE = (2000.0f - EAR - X0) / (2000.0f - EAR - 450.0f);
constexpr float gx(float x) { return X0 + x * P * X_SCALE; }
constexpr float gy(float y) { return Y0 + y * P; }
constexpr float KEY_W = 0.73f * P, KEY_H = 0.34f * P, LED_W = 0.41f * P, LED_H = 0.17f * P, LED_UP = 0.69f * P;
constexpr float KEY_BELOW = 0.3f * P;                  /* how far a key's place reaches under its centre */
constexpr float UPPER_H = 714.0f;
const juce::Rectangle<float> PITCH_SLOT{184.0f, 782.0f, 58.0f, 174.0f}, MOD_SLOT{328.0f, 782.0f, 58.0f, 174.0f};
const juce::Rectangle<float> KB_WELL{516.0f, 732.0f, 1384.0f, 266.0f};
constexpr double SHOW_FOR = 1.6;                       /* a touched control on the LCD: seconds */
constexpr int BLOOM_REACH = 32;                        /* how far a lamp's glow reaches, in panel units (down to 0.4x) */

void setInt(juce::RangedAudioParameter *p, int v) { p->setValueNotifyingHost(p->convertTo0to1((float)v)); }
bool isMenuTrigger(const juce::MouseEvent &e) { return e.mods.isPopupMenu() || e.mods.isAltDown(); }
bool isSecondaryReleaseWhileLeftHeld(const juce::MouseEvent &e) noexcept
{
    return e.mods.isRightButtonDown() && !e.mods.isLeftButtonDown();
}

/* -------------------------------------------------------------------------------- a fader --- */
class Fader : public juce::Component, public Panel::Live
{
public:
    Fader(Panel &pn, int param, juce::Rectangle<float> path, juce::Colour stripeColour)
        : panel(pn), p(param), q(pn.proc.param(param)), travel(path), stripe(stripeColour)
    {
        if (q != nullptr) {
            setComponentID(q->paramID);
            setTitle(q->getName(64));
            setDescription("Slider: " + q->getName(64));
        }
    }
    ~Fader() override
    {
        if (gestureOpen && q != nullptr)
            q->endChangeGesture();
    }
    void paint(juce::Graphics &g) override { drawSliderCap(g, travel, shown, stripe); }
    void poll() override
    {
        float v = q->convertTo0to1((float)panel.proc.value(p));   /* (a mapped controller's value shows too) */
        if (std::abs(v - shown) > 1e-6f) {
            shown = v;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        right = isMenuTrigger(e);
        if (right) {
            panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        if (q == nullptr || panel.proc.midiCc.isLocked(q->paramID))
            return;
        startY = e.position.y;
        startV = panel.proc.value(p);
        gestureOpen = true;
        q->beginChangeGesture();                 /* (the controller lets go; the host takes the value it had made) */
        setInt(q, startV);
        panel.touch(p);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!gestureOpen || right || isMenuTrigger(e))
            return;
        const ParamDef &d = PARAMS[p];
        float span = travel.getHeight() * (e.mods.isShiftDown() ? 4.0f : 1.0f);   /* (the cap follows the hand) */
        setInt(q, juce::jlimit(d.lo, d.hi, startV + (int)std::lround((startY - e.position.y) / span * (float)(d.hi - d.lo))));
        panel.touch(p);
        poll();                                  /* (the cap moves now, not on the next timer tick) */
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (isSecondaryReleaseWhileLeftHeld(e))
            return;
        if (gestureOpen && q != nullptr) {
            gestureOpen = false;
            q->endChangeGesture();
            panel.proc.recordUndoCheckpoint(q->getName(32));
        }
        right = false;
    }
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &w) override
    {
        if (!panel.proc.extendedSettings().scrollWheelEnabled || q == nullptr || panel.proc.midiCc.isLocked(q->paramID))
            return;
        int d = w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0;
        if (d == 0)
            return;
        int cur = panel.proc.value(p);
        q->beginChangeGesture();
        setInt(q, juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, cur + d * (e.mods.isShiftDown() ? 1 : 4)));
        q->endChangeGesture();
        panel.proc.recordUndoCheckpoint(q->getName(32));
        panel.touch(p);
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e) || q == nullptr || panel.proc.midiCc.isLocked(q->paramID))
            return;
        if (!gestureOpen)
            q->beginChangeGesture();
        gestureOpen = false;
        q->setValueNotifyingHost(q->getDefaultValue());
        q->endChangeGesture();
        panel.proc.recordUndoCheckpoint(q->getName(32));
    }

private:
    Panel &panel;
    int p;
    juce::RangedAudioParameter *q;
    juce::Rectangle<float> travel;               /* the index's path: its top the 10 line, its bottom the 0 */
    juce::Colour stripe;
    float shown = -1.0f, startY = 0.0f;
    int startV = 0;
    bool right = false, gestureOpen = false;
};

/* --------------------------------------------------------------------------------- a knob --- */
/* a parameter's knob (a pot; plain: a stepped switch's), or an endless encoder (onTurn) */
class Knob : public juce::Component, public Panel::Live
{
public:
    Knob(Panel &pn, juce::RangedAudioParameter *param, int index, KnobKind k) : panel(pn), q(param), p(index), kind(k)
    {
        if (q != nullptr) {
            setComponentID(q->paramID);
            setTitle(q->getName(64));
            setDescription("Knob: " + q->getName(64));
        }
    }
    Knob(Panel &pn, std::function<void(int)> turn) : panel(pn), onTurn(std::move(turn)), kind(KnobKind::encoder) {}
    ~Knob() override
    {
        if (gestureOpen && q != nullptr)
            q->endChangeGesture();
    }

    void paint(juce::Graphics &g) override
    {
        float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        auto r = getLocalBounds().toFloat();
        if (body.isNull() || std::abs(sc - bodyScale) > 0.001f) {
            bodyScale = sc;
            body = juce::Image(juce::Image::ARGB, juce::jmax(1, (int)std::ceil(r.getWidth() * sc)), juce::jmax(1, (int)std::ceil(r.getHeight() * sc)), true);
            juce::Graphics bg(body);
            bg.addTransform(juce::AffineTransform::scale(sc));
            drawKnob(bg, r);
        }
        g.drawImage(body, r, juce::RectanglePlacement::stretchToFit);
        if (kind != KnobKind::encoder)
            drawKnobPointer(g, r, shown, kind);
    }
    void poll() override
    {
        if (!q)
            return;
        float v = q->convertTo0to1(panel.proc.midiCc.valueFor(q->paramID));
        if (std::abs(v - shown) > 1e-6f) {
            shown = v;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        right = isMenuTrigger(e);
        if (right) {
            if (q)
                panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        if (q != nullptr && panel.proc.midiCc.isLocked(q->paramID))
            return;
        startY = e.position.y;
        acc = 0.0f;
        if (q && kind != KnobKind::plain) {
            startV = q->convertTo0to1(panel.proc.midiCc.valueFor(q->paramID));
            gestureOpen = true;
            q->beginChangeGesture();
            q->setValueNotifyingHost(startV);
            if (p >= 0)
                panel.touch(p);
        }
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (right || isMenuTrigger(e))
            return;
        if (q != nullptr && panel.proc.midiCc.isLocked(q->paramID))
            return;
        float dy = startY - e.position.y;
        bool fine = e.mods.isShiftDown();
        if (!q || kind == KnobKind::plain) {     /* an encoder, a stepped knob: a step every so many pixels */
            float step = fine ? 24.0f : 12.0f;
            int n = (int)((dy - acc) / step);
            if (n != 0) {
                acc += (float)n * step;
                turn(n);
            }
            return;
        }
        if (!gestureOpen)
            return;
        q->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, startV + dy / (fine ? 900.0f : 220.0f)));
        if (p >= 0)
            panel.touch(p);
        poll();
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (isSecondaryReleaseWhileLeftHeld(e))
            return;
        if (gestureOpen && q != nullptr) {
            gestureOpen = false;
            q->endChangeGesture();
            panel.proc.recordUndoCheckpoint(q->getName(32));
        }
        right = false;
    }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) override
    {
        if (!panel.proc.extendedSettings().scrollWheelEnabled)
            return;
        if (q != nullptr && panel.proc.midiCc.isLocked(q->paramID))
            return;
        int d = w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0;
        if (d == 0)
            return;
        if (!q || kind == KnobKind::plain) {
            turn(d);
            return;
        }
        float cur = panel.proc.midiCc.valueFor(q->paramID);
        q->beginChangeGesture();
        if (p >= 0)
            setInt(q, juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, (int)std::lround(cur) + d));
        if (p < 0)
            q->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, q->convertTo0to1(cur) + (float)d * 0.01f));
        q->endChangeGesture();
        panel.proc.recordUndoCheckpoint(q->getName(32));
        if (p >= 0)
            panel.touch(p);
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e) || !q || kind == KnobKind::plain || panel.proc.midiCc.isLocked(q->paramID))
            return;
        if (!gestureOpen)
            q->beginChangeGesture();
        gestureOpen = false;
        q->setValueNotifyingHost(q->getDefaultValue());
        q->endChangeGesture();
        panel.proc.recordUndoCheckpoint(q->getName(32));
    }

private:
    void turn(int n)
    {
        if (onTurn) {
            onTurn(n);
            return;
        }
        if (q == nullptr || panel.proc.midiCc.isLocked(q->paramID))
            return;
        int cur = panel.proc.value(p);
        q->beginChangeGesture();
        setInt(q, juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, cur + n));
        q->endChangeGesture();
        panel.proc.recordUndoCheckpoint(q->getName(32));
        panel.touch(p);
        poll();
    }
    Panel &panel;
    juce::RangedAudioParameter *q = nullptr;
    int p = -1;
    std::function<void(int)> onTurn;
    KnobKind kind;
    float shown = -1.0f, startY = 0.0f, acc = 0.0f, startV = 0.0f, bodyScale = 0.0f;
    bool right = false, gestureOpen = false;
    juce::Image body;
};

/* -------------------------------------------------------------------------- a slide switch --- */
/* upright (the bottom: the first value), or across with a metal cap; order: the value at each place from the left
 * (PORTAMENTO reads AUTO OFF ON, stored OFF 0, ON 1, AUTO 2). Its bounds take in its words; housing: where it is
 * drawn; legends: as Panel::slide's, in its own coordinates */
class Slide : public juce::Component, public Panel::Live
{
public:
    Slide(Panel &pn, int param, bool acrossPanel, std::vector<int> order, juce::Rectangle<float> housingIn,
          std::vector<std::pair<float, int>> legendsIn)
        : panel(pn), p(param), q(pn.proc.param(param)), n(PARAMS[param].hi - PARAMS[param].lo + 1), across(acrossPanel), values(std::move(order)),
          housing(housingIn), legends(std::move(legendsIn))
    {
        for (int i = (int)values.size(); i < n; i++)
            values.push_back(i);
        if (q != nullptr) {
            setComponentID(q->paramID);
            setTitle(q->getName(64));
            setDescription("Switch: " + q->getName(64));
        }
    }
    ~Slide() override
    {
        if (gestureOpen && q != nullptr)
            q->endChangeGesture();
    }
    void paint(juce::Graphics &g) override
    {
        if (across)
            drawMetalSwitch(g, housing, n, shown);
        else
            drawSwitch(g, housing, n, shown);
    }
    void poll() override
    {
        int place = (int)(std::find(values.begin(), values.end(), panel.proc.value(p) - PARAMS[p].lo) - values.begin());
        if (place != shown) {
            shown = place;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        right = isMenuTrigger(e);
        if (right) {
            panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        if (q == nullptr || panel.proc.midiCc.isLocked(q->paramID))
            return;
        gestureOpen = true;
        q->beginChangeGesture();
        place(e.position, true);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (gestureOpen && !right && !isMenuTrigger(e))
            place(e.position, false);
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (isSecondaryReleaseWhileLeftHeld(e))
            return;
        if (gestureOpen && q != nullptr) {
            gestureOpen = false;
            q->endChangeGesture();
            panel.proc.recordUndoCheckpoint(q->getName(32));
        }
        right = false;
    }

private:
    /* the place under the mouse; a click above or below an upright housing: the nearest word's place (a drag keeps to
     * the housing, so it never jumps between words) */
    void place(juce::Point<float> at, bool click)
    {
        const float along = across ? (at.x - housing.getX()) / housing.getWidth() : (housing.getBottom() - at.y) / housing.getHeight();
        int pos = juce::jlimit(0, n - 1, (int)(along * (float)n));
        if (click && !legends.empty() && (at.y < housing.getY() || at.y > housing.getBottom()))
            pos = std::min_element(legends.begin(), legends.end(), [at](const auto &a, const auto &b) {
                      return std::abs(a.first - at.y) < std::abs(b.first - at.y);
                  })->second;
        setInt(q, PARAMS[p].lo + values[(size_t)pos]);
        panel.touch(p);
        poll();
    }
    Panel &panel;
    int p;
    juce::RangedAudioParameter *q;
    int n, shown = -1;
    bool across, right = false, gestureOpen = false;
    std::vector<int> values;
    juce::Rectangle<float> housing;
    std::vector<std::pair<float, int>> legends;
};

/* a lamp the panel blooms. The pass paints only this core; the part itself stays in paint(). frameScale: the lit
 * frame's pixels per unit (the pass paints at half of it) */
struct EmissivePainter {
    virtual void paintEmissive(juce::Graphics &g, float frameScale) const = 0;
    virtual ~EmissivePainter() = default;
};

/* --------------------------------------------------------------------------------- a key --- */
class Key : public juce::Component, public Panel::Live, public EmissivePainter, private juce::Timer
{
public:
    Key(Panel &pn, std::function<void()> press, std::function<float()> on) : onPress(std::move(press)), isOn(std::move(on)), panel(pn)
    {
        setRepaintsOnMouseActivity(true);
    }
    ~Key() override { stopTimer(); }
    std::function<void()> onPress;
    std::function<float()> isOn;                    /* its LED: 0 off, 1 lit */
    std::function<void(int)> onDrag;                /* (a chord voice: dragged up or down, its shift) */
    std::function<void(const juce::MouseEvent &)> onMenu;
    juce::String ccId;                              /* the parameter a right click maps a controller to (none: no menu) */
    juce::String secondaryCcId;                     /* optional second parameter on the same key (e.g. chord voice shift) */
    int arrow = 0;                                  /* a triangle on its face: -1 left, 1 right */
    int sign = 0;                                   /* a sign on its face: -1 minus, 1 plus */
    bool repeats = false;                           /* held: pressed again and again (PREV, NEXT) */
    bool led = true;                                /* (none on a key that never lights) */
    void paintEmissive(juce::Graphics &g, float) const override
    {
        if (!led || lit <= 0.04f)
            return;
        auto face = juce::Rectangle<float>(KEY_W, KEY_H).withCentre({(float)getWidth() * 0.5f, (float)getHeight() - KEY_BELOW});
        drawLed(g, juce::Rectangle<float>(LED_W, LED_H).withCentre(face.getCentre().translated(0.0f, -LED_UP)), lit, true);
    }
    void paint(juce::Graphics &g) override
    {
        /* the key at the foot of its place, its LED above it */
        auto face = juce::Rectangle<float>(KEY_W, KEY_H).withCentre({(float)getWidth() * 0.5f, (float)getHeight() - KEY_BELOW});
        if (led)
            drawLed(g, juce::Rectangle<float>(LED_W, LED_H).withCentre(face.getCentre().translated(0.0f, -LED_UP)), lit);
        drawKey(g, face, down, isMouseOver());
        const auto c = face.getCentre().translated(0.0f, down ? 0.4f : -1.2f);   /* (printed on the key, dark grey) */
        g.setColour(col::key.withMultipliedBrightness(0.36f));
        if (arrow != 0) {
            juce::Path t;
            t.addTriangle(c.x - 3.5f * (float)arrow, c.y - 4.5f, c.x - 3.5f * (float)arrow, c.y + 4.5f, c.x + 4.5f * (float)arrow, c.y);
            g.fillPath(t);
        }
        if (sign != 0)
            g.fillRect(juce::Rectangle<float>(9.0f, 2.2f).withCentre(c));
        if (sign > 0)
            g.fillRect(juce::Rectangle<float>(2.2f, 9.0f).withCentre(c));
    }
    void poll() override
    {
        float l = isOn ? isOn() : 0.0f;
        if (std::abs(l - lit) > 1e-6f) {
            lit = l;
            if (auto *p = getParentComponent())
                p->repaint(getBounds().expanded(BLOOM_REACH));
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e)) {
            if (onMenu) {
                onMenu(e);
                return;
            }
            if (ccId.isNotEmpty() && secondaryCcId.isNotEmpty()) {
                panel.proc.midiCc.showMenu(std::vector<juce::String>{ccId, secondaryCcId}, *this);
                return;
            }
            if (ccId.isNotEmpty())
                panel.proc.midiCc.showMenu(ccId, *this);
            return;
        }
        if (ccId.isNotEmpty() && !panel.proc.loadingNow.load() && panel.proc.midiCc.isLocked(ccId))
            return;
        down = true;
        dragged = 0;
        startY = e.position.y;
        repaint();
        if (repeats && onPress) {
            onPress();
            startTimer(350);                     /* (a moment's wait, then quickly on) */
        }
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!onDrag || !down)
            return;
        if (secondaryCcId.isNotEmpty() && panel.proc.midiCc.isLocked(secondaryCcId))
            return;
        int steps = (int)((startY - e.position.y) / 10.0f);
        if (steps != dragged) {
            onDrag(steps - dragged);
            dragged = steps;
        }
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!down || isSecondaryReleaseWhileLeftHeld(e))
            return;
        down = false;
        repaint();
        stopTimer();
        if (!repeats && dragged == 0 && onPress)
            onPress();
        poll();
    }

private:
    void timerCallback() override
    {
        if (onPress)
            onPress();
        startTimer(110);
    }
    Panel &panel;
    float lit = 0.0f;
    bool down = false;
    int dragged = 0;
    float startY = 0.0f;
};

/* SH-101 inspired pitch-bend (orange stripe, spring-return) and modulation (green stripe) wheels. */
class Sh01Wheel : public juce::Component, public Panel::Live
{
public:
    Sh01Wheel(Panel &pn, juce::Rectangle<float> slotArea, bool pitchWheel)
        : panel(pn), slot(slotArea), isPitch(pitchWheel), value(pitchWheel ? 0.5f : 0.0f)
    {
        setBounds(slotArea.expanded(5.0f).getSmallestIntegerContainer());
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
    }
    ~Sh01Wheel() override { cancelDrag(); }
    void cancelDrag()
    {
        if (!dragging)
            return;
        dragging = false;
        if (isPitch) {
            setWheel(0.5f);
            return;
        }
        repaint();
    }
    void visibilityChanged() override
    {
        if (!isVisible())
            cancelDrag();
    }
    void paint(juce::Graphics &g) override
    {
        g.setOrigin(-getPosition());
        drawSh01Wheel(g, slot, value, isPitch, dragging);
    }
    void poll() override
    {
        if (dragging)
            return;
        const float liveVal = isPitch ? juce::jlimit(0.0f, 1.0f, 0.5f + 0.5f * panel.proc.pitchBendNow.load(std::memory_order_relaxed))
                                      : juce::jlimit(0.0f, 1.0f, panel.proc.modWheelNow.load(std::memory_order_relaxed));
        if (std::abs(liveVal - value) < 1e-4f)
            return;
        value = liveVal;
        repaint();
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e))
            return;
        dragging = true;
        startY = e.position.y;
        startV = value;
        repaint();
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!dragging)
            return;
        const float travel = slot.getHeight() * (e.mods.isShiftDown() ? 2.6f : 0.85f);
        setWheel(juce::jlimit(0.0f, 1.0f, startV + (startY - e.position.y) / juce::jmax(1.0f, travel)));
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!dragging || isSecondaryReleaseWhileLeftHeld(e))
            return;
        cancelDrag();
    }
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &w) override
    {
        if (!panel.proc.extendedSettings().scrollWheelEnabled)
            return;
        if (isPitch || std::abs(w.deltaY) < 1e-6f)
            return;
        const float step = e.mods.isShiftDown() ? 0.01f : 0.05f;
        setWheel(juce::jlimit(0.0f, 1.0f, value + (w.deltaY > 0.0f ? step : -step)));
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e))
            return;
        setWheel(isPitch ? 0.5f : 0.0f);
    }

private:
    void setWheel(float next)
    {
        value = next;
        const double ts = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (isPitch) {
            const int raw = juce::jlimit(0, 16383, (int)std::lround(value * 16383.0f));
            panel.proc.pitchBendNow.store((float)(raw - 8192) / 8192.0f, std::memory_order_relaxed);
            panel.proc.uiMidi.addMessageToQueue(juce::MidiMessage::pitchWheel(1, raw).withTimeStamp(ts));
            repaint();
            return;
        }
        const int ccVal = juce::jlimit(0, 127, (int)std::lround(value * 127.0f));
        panel.proc.modWheelNow.store((float)ccVal / 127.0f, std::memory_order_relaxed);
        panel.proc.uiMidi.addMessageToQueue(juce::MidiMessage::controllerEvent(1, 1, ccVal).withTimeStamp(ts));
        repaint();
    }

    Panel &panel;
    juce::Rectangle<float> slot;
    bool isPitch = false, dragging = false;
    float value = 0.0f, startY = 0.0f, startV = 0.0f;
};

/* Authentic 32-key SH-101 keyboard (F2..C5, MIDI 41..72: 19 white, 13 black). */
class Sh01Keyboard : public juce::Component, private juce::MidiKeyboardStateListener, private juce::AsyncUpdater
{
public:
    static constexpr int LOW_NOTE = 41, HIGH_NOTE = 72, NUM_WHITE = 19, BASE_WHITE = 24;

    Sh01Keyboard(juce::MidiKeyboardState &ks, juce::Rectangle<float> wellArea) : state(ks)
    {
        setBounds(wellArea.getSmallestIntegerContainer());
        state.addListener(this);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setOpaque(true);
    }
    ~Sh01Keyboard() override
    {
        cancelPendingUpdate();
        cancelDrag();
        state.removeListener(this);
    }
    void cancelDrag()
    {
        leftDragging = false;
        if (mouseNote >= 0) {
            state.noteOff(1, mouseNote, 0.0f);
            mouseNote = -1;
            repaint();
        }
    }
    void visibilityChanged() override
    {
        if (!isVisible())
            cancelDrag();
    }
    void paint(juce::Graphics &g) override
    {
        using namespace juce;
        const float w = (float)getWidth(), h = (float)getHeight();
        g.fillAll(col::slot);

        std::array<bool, 128> down{};
        for (int n = LOW_NOTE; n <= HIGH_NOTE; n++)
            down[(size_t)n] = state.isNoteOnForChannels(0xffff, n);

        // Pass 1: Bold full-size SH-101 F-to-C ivory-white keys
        for (int n = LOW_NOTE; n <= HIGH_NOTE; n++) {
            if (isBlack(n))
                continue;
            const auto r = keyRect(n);
            const bool pressed = down[(size_t)n], hover = hoverNote == n && !pressed;
            const auto k = r.withTrimmedLeft(0.9f).withTrimmedRight(0.9f).withTrimmedBottom(pressed ? 1.8f : 5.5f);
            const float lipH = pressed ? 7.5f : 13.0f;
            const auto face = k.withTrimmedBottom(lipH), lip = k.withTop(face.getBottom());

            ColourGradient grad(Colour(pressed ? 0xfff8dec2 : (hover ? 0xfffaf9f2 : 0xfff3f2ea)), face.getX(), face.getY(),
                                Colour(pressed ? 0xfff2c28e : (hover ? 0xffefede2 : 0xffe5e4d9)), face.getX(), face.getBottom(), false);
            grad.addColour(0.16, Colour(pressed ? 0xfff6d0a8 : 0xfffaf9f2));
            g.setGradientFill(grad);
            g.fillRoundedRectangle(k, 3.0f);

            ColourGradient lipGrad(Colour(pressed ? 0xffd97836 : 0xffcac8bc), lip.getX(), lip.getY(),
                                   Colour(pressed ? 0xff8d3b0e : 0xff949287), lip.getX(), lip.getBottom(), false);
            g.setGradientFill(lipGrad);
            g.fillRoundedRectangle(lip.expanded(0.0f, 0.6f), 2.4f);

            g.setColour(pressed ? col::lcdInk.withAlpha(0.85f) : Colours::white.withAlpha(0.88f));
            g.drawHorizontalLine((int)face.getBottom(), face.getX() + 1.4f, face.getRight() - 1.4f);
            g.setColour(Colours::white.withAlpha(pressed ? 0.25f : 0.65f));
            g.drawVerticalLine((int)(k.getX() + 0.9f), k.getY() + 3.0f, face.getBottom() - 1.0f);

            if (pressed) {
                g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.28f), k.getX(), k.getCentreY(),
                                                 Colours::transparentBlack, k.getX() + 7.0f, k.getCentreY(), false));
                g.fillRect(k.withWidth(7.0f));
                g.setGradientFill(ColourGradient(Colours::transparentBlack, k.getRight() - 7.0f, k.getCentreY(),
                                                 Colours::black.withAlpha(0.22f), k.getRight(), k.getCentreY(), false));
                g.fillRect(k.withLeft(k.getRight() - 7.0f));
                g.setColour(col::orange);
                g.fillRoundedRectangle(face.getCentreX() - face.getWidth() * 0.24f, face.getBottom() - 8.0f, face.getWidth() * 0.48f, 3.6f, 1.6f);
            }
            if (n == LOW_NOTE || n % 12 == 0) {
                const String label = n == LOW_NOTE ? "F2" : "C" + String(n / 12 - 1);
                g.setColour(pressed ? Colour(0xff7a2f08) : Colour(0xff7a786e));
                g.setFont(font(Face::title, 13.5f));
                g.drawText(label, (int)face.getX(), (int)(face.getBottom() - 32.0f), (int)face.getWidth(), 16, Justification::centred);
            }
        }

        // Vintage dark felt strip & recessed overhang shadow
        g.setColour(Colour(0xff2b1612));
        g.fillRect(0.0f, 0.0f, w, 6.0f);
        g.setGradientFill(ColourGradient(Colours::black.withAlpha(0.68f), 0.0f, 4.0f, Colours::transparentBlack, 0.0f, 22.0f, false));
        g.fillRect(0.0f, 4.0f, w, 18.0f);

        // Pass 2: Sculpted glossy SH-101 black sharps
        for (int n = LOW_NOTE; n <= HIGH_NOTE; n++) {
            if (!isBlack(n))
                continue;
            const auto r = keyRect(n);
            const bool pressed = down[(size_t)n], hover = hoverNote == n && !pressed;
            const float shX = pressed ? 2.0f : 4.8f, shY = pressed ? 2.8f : 6.8f;
            g.setColour(Colours::black.withAlpha(pressed ? 0.28f : 0.36f));
            g.fillRoundedRectangle(r.translated(shX, shY), 3.6f);

            const auto bk = pressed ? r.translated(0.0f, 2.5f) : r;
            g.setGradientFill(ColourGradient(col::capTop, bk.getX(), bk.getY(), Colour(0xff0b0a08), bk.getX(), bk.getBottom(), false));
            g.fillRoundedRectangle(bk, 3.2f);

            const float rampH = pressed ? 11.5f : 17.0f;
            const auto ramp = bk.reduced(2.0f, 1.4f).removeFromBottom(rampH);
            g.setGradientFill(ColourGradient(Colour(pressed ? 0xffc86a2a : 0xff4c4a43), ramp.getX(), ramp.getY(),
                                             Colour(pressed ? 0xff5a280a : 0xff141310), ramp.getX(), ramp.getBottom(), false));
            g.fillRoundedRectangle(ramp, 2.4f);

            const auto topCap = bk.reduced(3.4f, 0.0f).withTrimmedTop(1.8f).withTrimmedBottom(rampH + 0.8f);
            g.setGradientFill(ColourGradient(Colour(pressed ? 0xff4f2d18 : (hover ? 0xff3f3e38 : 0xff33322d)), topCap.getX(), topCap.getY(),
                                             Colour(pressed ? 0xff241208 : 0xff161512), topCap.getX(), topCap.getBottom(), false));
            g.fillRoundedRectangle(topCap, 2.2f);

            g.setColour(Colours::white.withAlpha(pressed ? 0.22f : 0.16f));
            g.drawVerticalLine((int)(topCap.getX() + 0.9f), topCap.getY() + 3.0f, topCap.getBottom() - 3.0f);
            g.setColour(pressed ? col::orange.brighter(0.25f) : Colours::white.withAlpha(0.28f));
            g.drawHorizontalLine((int)topCap.getBottom(), topCap.getX() + 1.8f, topCap.getRight() - 1.8f);
            if (pressed) {
                g.setColour(col::orange);
                g.fillRoundedRectangle(topCap.getCentreX() - topCap.getWidth() * 0.28f, topCap.getBottom() - 8.5f, topCap.getWidth() * 0.56f, 3.2f, 1.4f);
            }
            g.setColour(Colours::black.withAlpha(0.8f));
            g.drawRoundedRectangle(bk, 3.2f, 1.1f);
        }
        g.setColour(Colours::black.withAlpha(0.62f));
        g.drawHorizontalLine((int)(h - 1.0f), 0.0f, w);
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (isMenuTrigger(e))
            return;
        leftDragging = true;
        const int n = hitNote(e.position);
        if (n < 0)
            return;
        mouseNote = n;
        state.noteOn(1, n, velocityAt(e.position.y, isBlack(n)));
        repaint();
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!leftDragging)
            return;
        const int n = hitNote(e.position);
        if (n == mouseNote)
            return;
        if (mouseNote >= 0)
            state.noteOff(1, mouseNote, 0.0f);
        mouseNote = n;
        if (mouseNote >= 0)
            state.noteOn(1, mouseNote, velocityAt(e.position.y, isBlack(mouseNote)));
        repaint();
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!leftDragging || isSecondaryReleaseWhileLeftHeld(e))
            return;
        cancelDrag();
    }
    void mouseMove(const juce::MouseEvent &e) override
    {
        const int n = hitNote(e.position);
        if (n == hoverNote)
            return;
        hoverNote = n;
        repaint();
    }
    void mouseExit(const juce::MouseEvent &) override
    {
        if (hoverNote < 0)
            return;
        hoverNote = -1;
        repaint();
    }

private:
    static bool isBlack(int note)
    {
        const int pc = ((note % 12) + 12) % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    }
    juce::Rectangle<float> keyRect(int note) const
    {
        const float whiteW = (float)getWidth() / (float)NUM_WHITE, h = (float)getHeight();
        const int oct = note / 12, pc = note % 12;
        static constexpr int WHITE_IN_OCT[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
        const int wi = oct * 7 + WHITE_IN_OCT[pc] - BASE_WHITE;
        if (!isBlack(note))
            return {(float)wi * whiteW, 0.0f, whiteW, h};
        static constexpr float SHIFT[12] = {0.0f, -0.09f, 0.0f, 0.09f, 0.0f, 0.0f, -0.10f, 0.0f, 0.0f, 0.0f, 0.10f, 0.0f};
        const float bw = whiteW * 0.62f, bh = h * 0.60f, cx = ((float)wi + 1.0f + SHIFT[pc]) * whiteW;
        return {cx - bw * 0.5f, 0.0f, bw, bh};
    }
    int hitNote(juce::Point<float> p) const
    {
        if (!getLocalBounds().toFloat().contains(p))
            return -1;
        for (int n = LOW_NOTE; n <= HIGH_NOTE; n++)
            if (isBlack(n) && keyRect(n).contains(p))
                return n;
        for (int n = LOW_NOTE; n <= HIGH_NOTE; n++)
            if (!isBlack(n) && keyRect(n).contains(p))
                return n;
        return -1;
    }
    float velocityAt(float y, bool black) const
    {
        const float maxH = black ? (float)getHeight() * 0.60f : (float)getHeight();
        return juce::jlimit(0.45f, 0.98f, 0.45f + 0.52f * juce::jlimit(0.0f, 1.0f, y / juce::jmax(1.0f, maxH)));
    }
    void handleNoteOn(juce::MidiKeyboardState *, int, int, float) override { triggerAsyncUpdate(); }
    void handleNoteOff(juce::MidiKeyboardState *, int, int, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { repaint(); }

    juce::MidiKeyboardState &state;
    int mouseNote = -1, hoverNote = -1;
    bool leftDragging = false;
};

/* ------------------------------------------------------------------------- the keys' bank --- */
/* the bank the patch keys 1-8 play from, always in sight on two LED digits (the SH-01A shows it only on its display) */
class BankLabel : public juce::Component, public Panel::Live, public EmissivePainter
{
public:
    explicit BankLabel(Panel &pn) : panel(pn) { setInterceptsMouseClicks(false, false); }
    void paintEmissive(juce::Graphics &g, float) const override
    {
        drawDigits(g, getLocalBounds().toFloat(), juce::String(shown + 1).paddedLeft('0', 2), true);
    }
    void paint(juce::Graphics &g) override { drawDigits(g, getLocalBounds().toFloat(), juce::String(shown + 1).paddedLeft('0', 2)); }
    void poll() override
    {
        if (panel.bank != shown) {
            shown = panel.bank;
            if (auto *p = getParentComponent())
                p->repaint(getBounds().expanded(BLOOM_REACH));
        }
    }

private:
    Panel &panel;
    int shown = -1;
};

/* --------------------------------------------------------------------------------- the LCD --- */
class Lcd : public juce::Component, public juce::SettableTooltipClient, public EmissivePainter
{
public:
    explicit Lcd(Panel &pn) : panel(pn)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Click: patch list. Wheel: previous / next");
        setRepaintsOnMouseActivity(true);
    }
    void paintEmissive(juce::Graphics &g, float frameScale) const override
    {
        // The glow's dots snap to the frame's pixels, as paint()'s do, so the two line up.
        drawLcd(g, getLocalBounds().toFloat(), panel.lcdLine(0), panel.lcdLine(1), false, true, frameScale);
    }
    void paint(juce::Graphics &g) override
    {
        drawLcd(g, getLocalBounds().toFloat(), panel.lcdLine(0, isMouseOver()), panel.lcdLine(1), isMouseOver());
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (!isMenuTrigger(e))
            panel.patchMenu(getScreenBounds());
    }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) override
    {
        if (!panel.proc.extendedSettings().scrollWheelEnabled)
            return;
        int d = w.deltaY > 0 ? -1 : w.deltaY < 0 ? 1 : 0;
        if (d)
            panel.stepPatch(d);
    }

private:
    Panel &panel;
};

/* ------------------------------------------------------------------------------ the LFO LED --- */
/* above RATE, as on the SH-01A: lit by the LFO's upper half, as bright as it is high */
class LfoLed : public juce::Component, public Panel::Live, public EmissivePainter
{
public:
    explicit LfoLed(Panel &pn) : panel(pn) { setInterceptsMouseClicks(false, false); }
    void paintEmissive(juce::Graphics &g, float) const override
    {
        drawLed(g, getLocalBounds().toFloat().withSizeKeepingCentre(0.42f * P, 0.2f * P), shown, true);
    }
    void paint(juce::Graphics &g) override
    {
        drawLed(g, getLocalBounds().toFloat().withSizeKeepingCentre(0.42f * P, 0.2f * P), shown);
    }
    void poll() override
    {
        float v = std::round(juce::jlimit(0.0f, 1.0f, panel.proc.lfoNow.load()) * 24.0f) / 24.0f;   /* (no repaint for a hair's change) */
        if (std::abs(v - shown) > 1e-6f) {
            shown = v;
            if (auto *p = getParentComponent())
                p->repaint(getBounds().expanded(BLOOM_REACH));
        }
    }

private:
    Panel &panel;
    float shown = -1.0f;
};

/* a box blur along one axis, inside area only (its edges clamp) */
void blurAxis(juce::Image &src, juce::Image &dst, int radius, bool horizontal, juce::Rectangle<int> area)
{
    const int x0 = area.getX(), x1 = area.getRight() - 1, y0 = area.getY(), y1 = area.getBottom() - 1;
    const int win = radius * 2 + 1;
    juce::Image::BitmapData srcData(src, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData dstData(dst, juce::Image::BitmapData::readWrite);
    if (horizontal) {
        for (int y = y0; y <= y1; ++y) {
            const auto *row = reinterpret_cast<const juce::PixelARGB *>(srcData.getLinePointer(y));
            auto *out = reinterpret_cast<juce::PixelARGB *>(dstData.getLinePointer(y));
            int accR = 0, accG = 0, accB = 0;
            for (int i = -radius; i <= radius; ++i) {
                const auto &px = row[std::clamp(x0 + i, x0, x1)];
                accR += px.getRed();
                accG += px.getGreen();
                accB += px.getBlue();
            }
            for (int x = x0; x <= x1; ++x) {
                out[x].setARGB(255, (juce::uint8)((accR + win / 2) / win), (juce::uint8)((accG + win / 2) / win), (juce::uint8)((accB + win / 2) / win));
                const auto &removePx = row[std::clamp(x - radius, x0, x1)];
                const auto &addPx = row[std::clamp(x + radius + 1, x0, x1)];
                accR += addPx.getRed() - removePx.getRed();
                accG += addPx.getGreen() - removePx.getGreen();
                accB += addPx.getBlue() - removePx.getBlue();
            }
        }
        return;
    }
    for (int x = x0; x <= x1; ++x) {
        int accR = 0, accG = 0, accB = 0;
        for (int i = -radius; i <= radius; ++i) {
            const auto *row = reinterpret_cast<const juce::PixelARGB *>(srcData.getLinePointer(std::clamp(y0 + i, y0, y1)));
            accR += row[x].getRed();
            accG += row[x].getGreen();
            accB += row[x].getBlue();
        }
        for (int y = y0; y <= y1; ++y) {
            auto *out = reinterpret_cast<juce::PixelARGB *>(dstData.getLinePointer(y));
            out[x].setARGB(255, (juce::uint8)((accR + win / 2) / win), (juce::uint8)((accG + win / 2) / win), (juce::uint8)((accB + win / 2) / win));
            const auto *removeRow = reinterpret_cast<const juce::PixelARGB *>(srcData.getLinePointer(std::clamp(y - radius, y0, y1)));
            const auto *addRow = reinterpret_cast<const juce::PixelARGB *>(srcData.getLinePointer(std::clamp(y + radius + 1, y0, y1)));
            accR += addRow[x].getRed() - removeRow[x].getRed();
            accG += addRow[x].getGreen() - removeRow[x].getGreen();
            accB += addRow[x].getBlue() - removeRow[x].getBlue();
        }
    }
}

void compositeBloom(juce::Image &frame, const juce::Image &bloom, float gain, juce::Rectangle<int> area)
{
    const int fw = frame.getWidth(), fh = frame.getHeight(), bw = bloom.getWidth(), bh = bloom.getHeight();
    juce::Image::BitmapData frameData(frame, juce::Image::BitmapData::readWrite);
    juce::Image::BitmapData bloomData(bloom, juce::Image::BitmapData::readOnly);
    for (int y = area.getY(); y < area.getBottom(); ++y) {
        auto *frameRow = reinterpret_cast<juce::PixelARGB *>(frameData.getLinePointer(y));
        const float sy = (float(y) + 0.5f) * float(bh) / float(fh) - 0.5f;
        const int y0 = std::clamp((int)std::floor(sy), 0, bh - 1);
        const int y1 = std::min(y0 + 1, bh - 1);
        const float fy = std::clamp(sy - std::floor(sy), 0.0f, 1.0f);
        const auto *row0 = reinterpret_cast<const juce::PixelARGB *>(bloomData.getLinePointer(y0));
        const auto *row1 = reinterpret_cast<const juce::PixelARGB *>(bloomData.getLinePointer(y1));
        for (int x = area.getX(); x < area.getRight(); ++x) {
            const float sx = (float(x) + 0.5f) * float(bw) / float(fw) - 0.5f;
            const int x0 = std::clamp((int)std::floor(sx), 0, bw - 1);
            const int x1 = std::min(x0 + 1, bw - 1);
            const float fx = std::clamp(sx - std::floor(sx), 0.0f, 1.0f);
            const float w00 = (1.0f - fx) * (1.0f - fy), w10 = fx * (1.0f - fy), w01 = (1.0f - fx) * fy, w11 = fx * fy;
            const float br = row0[x0].getRed() * w00 + row0[x1].getRed() * w10 + row1[x0].getRed() * w01 + row1[x1].getRed() * w11;
            const float bg = row0[x0].getGreen() * w00 + row0[x1].getGreen() * w10 + row1[x0].getGreen() * w01 + row1[x1].getGreen() * w11;
            const float bb = row0[x0].getBlue() * w00 + row0[x1].getBlue() * w10 + row1[x0].getBlue() * w01 + row1[x1].getBlue() * w11;
            if (br + bg + bb < 36.0f)
                continue;
            frameRow[x].setARGB(255, (juce::uint8)std::min(255, frameRow[x].getRed() + (int)(br * gain)),
                                (juce::uint8)std::min(255, frameRow[x].getGreen() + (int)(bg * gain)),
                                (juce::uint8)std::min(255, frameRow[x].getBlue() + (int)(bb * gain)));
        }
    }
}

/* a part of the panel (panel units) in an image the panel's size scaled, a pixel over for rounding */
juce::Rectangle<int> panelAreaIn(const juce::Image &img, juce::Rectangle<int> area)
{
    const auto s = juce::AffineTransform::scale((float)img.getWidth() / (float)Am01Panel::W, (float)img.getHeight() / (float)Am01Panel::H);
    return area.toFloat().transformedBy(s).getSmallestIntegerContainer().expanded(1).getIntersection(img.getBounds());
}

/* Two short passes, lamps only. Panel paint stays matte: the orange caps and silkscreen are not emitters.
 * Only area (panel units: the part being painted) is bloomed, from the lamps within BLOOM_REACH of it. */
void addEmissiveBloom(juce::Image &frame, juce::Image &bloomSrc, juce::Image &bloomTmp, const juce::Component &panel, juce::Rectangle<int> area)
{
    const int bw = std::max(1, frame.getWidth() / 2), bh = std::max(1, frame.getHeight() / 2);
    if (bloomSrc.getWidth() != bw || bloomSrc.getHeight() != bh) {
        bloomSrc = juce::Image(juce::Image::ARGB, bw, bh, true);
        bloomTmp = juce::Image(juce::Image::ARGB, bw, bh, true);
    }
    const auto bloomArea = panelAreaIn(bloomSrc, area.expanded(BLOOM_REACH)), frameArea = panelAreaIn(frame, area);
    if (bloomArea.isEmpty() || frameArea.isEmpty())
        return;
    const struct Pass { int radius; float gain; } passes[] = {{2, 0.28f}, {1, 0.62f}};
    for (const auto &pass : passes) {
        bloomSrc.clear(bloomArea, juce::Colours::black);
        {
            juce::Graphics emitters(bloomSrc);
            emitters.reduceClipRegion(bloomArea);
            emitters.addTransform(juce::AffineTransform::scale((float)bw / (float)Am01Panel::W, (float)bh / (float)Am01Panel::H));
            for (int i = 0; i < panel.getNumChildComponents(); ++i) {
                auto *c = panel.getChildComponent(i);
                if (c == nullptr || !c->isVisible() || !c->getBounds().intersects(area.expanded(BLOOM_REACH)))
                    continue;
                auto *lamp = dynamic_cast<EmissivePainter *>(c);
                if (lamp == nullptr)
                    continue;
                juce::Graphics::ScopedSaveState saved(emitters);
                emitters.addTransform(juce::AffineTransform::translation((float)c->getX(), (float)c->getY()));
                lamp->paintEmissive(emitters, (float)frame.getWidth() / (float)Am01Panel::W);
            }
        }
        blurAxis(bloomSrc, bloomTmp, pass.radius, true, bloomArea);
        blurAxis(bloomTmp, bloomSrc, pass.radius, false, bloomArea);
        blurAxis(bloomSrc, bloomTmp, pass.radius, true, bloomArea);
        blurAxis(bloomTmp, bloomSrc, pass.radius, false, bloomArea);
        compositeBloom(frame, bloomSrc, pass.gain, frameArea);
    }
}
} // namespace

/* ============================================================================ the panel === */
template <class T, class... A> T *Panel::add(A &&...a)
{
    auto c = std::make_unique<T>(std::forward<A>(a)...);
    T *raw = c.get();
    addAndMakeVisible(*raw);
    if (auto *lv = dynamic_cast<Live *>(raw))
        live.push_back(lv);
    parts.push_back(std::move(c));
    return raw;
}

Panel::Am01Panel(Am01Processor &p) : proc(p)
{
    amui::printScale = 1.15f;
    setLookAndFeel(&look);
    setSize(W, H);
    bank = juce::jmax(0, proc.getCurrentProgram()) / 8;
    setPanelColour(panelcolour::saved("OpenAM-01"));
    build();
    timerCallback();
    startTimerHz(30);
}
Panel::~Am01Panel()
{
    stopTimer();
    if (dialog != nullptr)
        delete dialog.getComponent();
    setLookAndFeel(nullptr);
}

void Panel::touch(int p)
{
    shownParam = p;
    msg.clear();
    shownAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
}
void Panel::message(const juce::String &m)
{
    msg = m;
    shownParam = -1;
    shownAt = juce::Time::getMillisecondCounterHiRes() * 0.001;
}

juce::String Panel::lcdLine(int row, bool pointedAt) const
{
    auto pad = [](juce::String a, const juce::String &b) {     /* a left, b right, in twenty characters */
        a = a.substring(0, juce::jmax(0, 19 - b.length()));
        return a + juce::String::repeatedString(" ", juce::jmax(1, 20 - a.length() - b.length())) + b;
    };
    if (row == 0) {
        juce::String name = proc.programName() + (proc.edited() ? "*" : "") + (pointedAt ? " v" : "");   /* (v: a click lists the patches) */
        return pad(name, PARAMS[P_ASSIGN].choice[proc.value(P_ASSIGN)]);
    }
    double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (msg.isNotEmpty() && now - shownAt < SHOW_FOR + 0.8)
        return msg.substring(0, 20);
    if (shownParam >= 0 && now - shownAt < SHOW_FOR) {
        char t[32];
        paramText(shownParam, proc.value(shownParam), t, sizeof t);
        return pad(juce::String(PARAMS[shownParam].name).toUpperCase(), t);
    }
    if (proc.keyTransArmed.load())
        return "KEY TRANS: A KEY...";
    if (proc.loadingNow.load())
        return pad("LOAD", "STEP " + juce::String(proc.seqLengthNow.load() + 1) + "/100");
    if (proc.value(P_SEQ_PLAY) && proc.seqStepNow.load() >= 0)
        return pad("SEQ PLAY", juce::String(proc.seqStepNow.load() + 1) + "/" + juce::String(proc.seqLengthNow.load()));
    /* at rest: the tempo, and at the right the arpeggio while it is on (its mode and scale, ARP when it fits), else the
     * key transposition, else POLY's voice pool (MONO, UNISON and CHORD play a stack of their own) */
    juce::String right;
    if (proc.value(P_ASSIGN) == AS_POLY)
        right = juce::String(POLY_VOICES[proc.value(P_VOICES)]) + " VOICES";
    if (proc.value(P_ASSIGN) == AS_UNISON)
        right = juce::String(proc.value(P_UNISON_VOICES)) + (proc.value(P_UNISON_POLY) ? "V POLY" : "V MONO");
    const int kt = proc.keyTransNow.load();
    if (kt != 0)
        right = (kt > 0 ? "KEY+" : "KEY") + juce::String(kt);
    const bool arp = proc.value(P_ARP) != ARP_OFF;
    if (arp)
        right = juce::String(PARAMS[P_ARP].choice[proc.value(P_ARP)]) + " " + PARAMS[P_ARP_SCALE].choice[proc.value(P_ARP_SCALE)];
    if (arp && right.length() < 9)
        right = "ARP " + right;
    return pad(juce::String((int)std::lround(proc.bpmNow.load())) + " BPM", right);
}

void Panel::setPanelColour(int c)
{
    colour = c;
    col::panel = col::faces[c];
    background = {};                             /* (drawn again in the new colour) */
    repaint();
}

void Panel::stepPatch(int d)
{
    const int n = proc.programCount();
    gotoProgram(((proc.getCurrentProgram() + d) % n + n) % n);
}

void Panel::gotoProgram(int index)
{
    if (index < 0 || index >= proc.programCount())
        return;
    proc.setCurrentProgram(index);
    bank = index / 8;
    msg.clear();
    shownParam = -1;
}

void Panel::patchMenu(juce::Rectangle<int> screen)
{
    enum { WRITE = 100000, IMPORT, FOLDER };
    juce::PopupMenu m;
    const int cur = proc.getCurrentProgram();
    m.addSectionHeader("ALAN M");
    for (int b = 0; b * 8 < NFACTORY; b++) {
        juce::PopupMenu sub;
        for (int i = b * 8; i < juce::jmin(NFACTORY, b * 8 + 8); i++)
            sub.addItem(i + 1, proc.getProgramName(i), true, i == cur);
        m.addSubMenu("BANK " + juce::String(b + 1), sub, true, nullptr, cur >= b * 8 && cur < b * 8 + 8);
    }
    if (!proc.userPrograms.empty()) {
        m.addSectionHeader("USER PATCHES");
        for (int i = NFACTORY; i < proc.programCount(); i++)
            m.addItem(i + 1, proc.getProgramName(i), true, i == cur);
    }
    m.addSeparator();
    m.addItem(WRITE, "WRITE...");
    m.addItem(IMPORT, "IMPORT .PRM / .ZIP...");
    m.addItem(FOLDER, "OPEN THE PATCH FOLDER");
    juce::Component::SafePointer<Panel> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(screen).withMinimumWidth(260), [self](int r) {
        if (!self)
            return;
        if (r == WRITE)
            self->writeDialog();
        else if (r == IMPORT)
            self->importPatches();
        else if (r == FOLDER)
            pfio::open(Am01Processor::patchFolder());
        else if (r > 0)
            self->gotoProgram(r - 1);
    });
}

void Panel::setupMenu(juce::Rectangle<int> screen)
{
    enum { COLOUR = 900, PANIC = 1000, KT_CLEAR, CC_MAP };
    juce::PopupMenu m;
    auto choices = [this, &m](int p, const juce::String &title) {
        juce::PopupMenu sub;
        for (int v = PARAMS[p].lo; v <= PARAMS[p].hi; v++) {
            char t[32];
            paramText(p, v, t, sizeof t);
            sub.addItem((p + 1) * 100 + v - PARAMS[p].lo + 1, t, true, proc.value(p) == v);
        }
        char t[32];
        paramText(p, proc.value(p), t, sizeof t);
        m.addSubMenu(title + ": " + juce::String(t), sub);
    };
    choices(P_NOISE_MODE, "NOISE MODE");
    choices(P_LFO_MODE, "LFO MODE");
    choices(P_VOICES, "POLY VOICES");
    choices(P_HOST_SYNC, "HOST SYNC");
    choices(P_QUALITY, "QUALITY");
    juce::PopupMenu colours;
    for (int c = 0; c < panelcolour::NAMES.size(); c++)
        colours.addItem(COLOUR + c, panelcolour::NAMES[c], true, c == colour);
    m.addSubMenu("PANEL COLOUR: " + panelcolour::NAMES[colour], colours);
    m.addSeparator();
    m.addItem(KT_CLEAR, "KEY TRANSPOSE: OFF", proc.keyTransNow.load() != 0);
    m.addItem(CC_MAP, "MIDI CC MAPPING...");
    m.addItem(PANIC, "ALL NOTES OFF");
    juce::Component::SafePointer<Panel> self(this);
    menuOpen = true;
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(screen).withMinimumWidth(240), [self](int r) {
        if (self)
            self->menuOpen = false;
        if (!self || r <= 0)
            return;
        if (r == PANIC)
            self->proc.command(Am01Processor::C_PANIC);
        else if (r < PANIC && r >= COLOUR) {
            self->setPanelColour(r - COLOUR);
            panelcolour::save("OpenAM-01", r - COLOUR);
        } else if (r == KT_CLEAR) {
            self->proc.command(Am01Processor::C_KEY_TRANSPOSE, -1);
        } else if (r == CC_MAP) {
            self->proc.midiCc.showAllParametersMenu(*self->lcd);
        } else {
            int p = r / 100 - 1, v = r % 100 - 1 + PARAMS[p].lo;
            self->proc.setValue(p, v);
            self->touch(p);
        }
    });
}

void Panel::writeDialog()
{
    auto *w = new juce::AlertWindow("WRITE", "Save the current sound as an SH-01A .PRM file:",
                                    juce::MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel(&look);
    w->addTextEditor("name", proc.programName(), "Name");
    w->addButton("Write", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    pfio::addButtons(*w);   /* Folder, Import... */
    juce::Component::SafePointer<Panel> self(this);
    dialog = w;
    pdlg::showInside(*this, w);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, safeW = juce::Component::SafePointer<juce::AlertWindow>(w)](int r) {
                           if (self && pfio::handle(r, *self, Am01Processor::patchFolder(), ".PRM", "patch",
                                                    [self] { if (self) { self->proc.rescanUser(); self->repaint(); } }, true))
                               return;
                           if (self && safeW != nullptr && r == 1) {
                               int k = pdlg::checked(self->proc.writeProgram(safeW->getTextEditorContents("name")), *self);
                               if (k >= 0) {
                                   self->bank = k / 8;
                                   self->message("WRITTEN");
                               }
                           }
                       }),
                       true);
}

void Panel::importPatches()
{
    juce::Component::SafePointer<Panel> self(this);
    pfio::choose(*this, Am01Processor::patchFolder(), ".PRM", "patch", [self] {
        if (self) {
            self->proc.rescanUser();
            self->repaint();
        }
    }, true);
}

/* ------------------------------------------------------------------------------- the build --- */
void Panel::text(const juce::String &s, float x, float y, float size, float w)
{
    texts.push_back({s, juce::Rectangle<float>(w * P, 0.5f * P).withCentre({gx(x), gy(y)}), size, juce::Justification::centred});
}
void Panel::ink(float x0, float y0, float x1, float y1, float w) { lines.push_back({{gx(x0), gy(y0), gx(x1), gy(y1)}, w * P}); }

/* a slider: its slot, its cap (a main one with its stripe; none: a bender's), its name or symbol above it */
void Panel::fader(int p, float x, juce::Colour stripe, const juce::String &label, int icon)
{
    const bool bender = stripe.isTransparent();
    const float top = bender ? 6.15f : 2.62f, bottom = bender ? 7.1f : 4.53f, capW = bender ? 0.34f : 0.5f, capL = bender ? 0.46f : 1.14f;
    const float slotW = bender ? 0.25f : 0.46f;
    const float slotTop = gy(bender ? 5.98f : 2.22f), slotBot = gy(bender ? 7.27f : 4.93f);
    slots.push_back(juce::Rectangle<float>(slotW * P, slotBot - slotTop).withCentre({gx(x), (slotTop + slotBot) * 0.5f}));
    const float placeTop = gy(top - capL * 0.5f - 0.1f), placeBot = gy(bottom + capL * 0.5f + 0.35f);
    auto place = juce::Rectangle<float>(0.9f * P, placeBot - placeTop).withCentre({gx(x), (placeTop + placeBot) * 0.5f}).toNearestInt();
    auto travel = juce::Rectangle<float>(capW * P, (bottom - top) * P).withCentre({gx(x), gy((top + bottom) * 0.5f)});
    add<Fader>(*this, p, travel.translated((float)-place.getX(), (float)-place.getY()), stripe)->setBounds(place);
    if (icon >= 0)
        icons.push_back({juce::Rectangle<float>(0.34f * P, 0.21f * P).withCentre({gx(x), gy(1.71f)}), icon});
    else if (label.isNotEmpty())
        text(label, x, bender ? 5.68f : 1.77f, LABEL, 1.2f);
}

/* the scale lines across a row of sliders (xs: their axes), 0.04 off each slot and on past the outer ones; figures:
 * 10 5 0 at the left (-1) or the right (1) end, the 5 line short there to make room */
void Panel::scale(std::initializer_list<float> xs, bool bender, float outLeft, float outRight, int figures)
{
    const std::vector<float> x(xs);
    const float top = bender ? 6.15f : 2.62f, bottom = bender ? 7.1f : 4.53f, off = (bender ? 0.125f : 0.23f) + 0.04f;
    const int n = bender ? 7 : 11, mid = n / 2;
    for (int i = 0; i < n; i++) {
        const float y = top + (bottom - top) * (float)i / (float)(n - 1), w = i % mid == 0 ? 0.068f : 0.034f;
        const float cutL = figures < 0 && i == mid ? 0.18f : 0.0f, cutR = figures > 0 && i == mid ? 0.18f : 0.0f;
        ink(x.front() - off - outLeft + cutL, y, x.front() - off, y, w);
        for (size_t k = 0; k + 1 < x.size(); k++)
            ink(x[k] + off, y, x[k + 1] - off, y, w);
        ink(x.back() + off, y, x.back() + off + outRight - cutR, y, w);
    }
    if (figures == 0)
        return;
    const float outer = figures < 0 ? x.front() - off - outLeft : x.back() + off + outRight;
    const float mark = outer - (float)figures * 0.5f * (figures < 0 ? outLeft : outRight);
    text("10", mark, top - 0.15f, FIGURE, 0.5f);
    text("0", mark, bottom + 0.15f, FIGURE, 0.5f);
    text("5", outer - (float)figures * 0.07f, (top + bottom) * 0.5f, FIGURE, 0.3f);
}

/* a slide switch: upright in a housing as the SH-01A's (0.41 wide), or across with a metal cap (1.6 x 0.8: wider than
 * the unit's 1.06, so the cap's stops fall where the unit prints L and H); legends: an upright one's words, each its
 * height and the place a click on it picks */
void Panel::slide(int p, float x, float y, bool across, std::vector<int> order, std::vector<std::pair<float, int>> legends)
{
    const int n = PARAMS[p].hi - PARAMS[p].lo + 1;
    const float w = across ? 1.6f : 0.41f, h = across ? 0.8f : (n > 2 ? 0.78f : 0.58f);
    /* its bounds: the housing, the metal one's shadow and words under it, an upright one's words in a 0.75 column */
    const auto housing = juce::Rectangle<float>(w * P, h * P).withCentre({gx(x), gy(y)});
    auto area = housing;
    if (across)
        area = housing.expanded(0.15f * P).withBottom(gy(y + 0.72f));
    for (auto &l : legends)
        area = area.getUnion(juce::Rectangle<float>(0.75f * P, 0.32f * P).withCentre({gx(x), gy(l.first)}));
    const auto bounds = area.toNearestInt();
    for (auto &l : legends)
        l.first = gy(l.first) - (float)bounds.getY();
    add<Slide>(*this, p, across, std::move(order), housing.translated((float)-bounds.getX(), (float)-bounds.getY()), std::move(legends))
        ->setBounds(bounds);
}

/* a stepped knob, 1.24 across: its positions' names (RANGE) or symbols and words (WAVE FORM) on leaders from its rim;
 * degrees: where each name sits (the detents are even; the names make room, as on the unit) */
void Panel::stepped(int p, float x, float y, const juce::StringArray &labels, const float *degrees, const int *iconsOf)
{
    const float size = 1.24f * P, R = size * 0.5f;
    const juce::Point<float> c(gx(x), gy(y));
    add<Knob>(*this, proc.param(p), p, KnobKind::plain)->setBounds(juce::Rectangle<float>(size * 1.6f, size * 1.6f).withCentre(c).toNearestInt());
    for (int i = 0; i < labels.size(); i++) {
        const float a = juce::degreesToRadians(degrees[i]);
        if (iconsOf == nullptr) {
            lines.push_back({{c.getPointOnCircumference(R * 1.04f, a), c.getPointOnCircumference(R * 1.12f, a)}, 0.034f * P});
            texts.push_back({labels[i], juce::Rectangle<float>(0.6f * P, 0.4f * P).withCentre(c.getPointOnCircumference(R * 1.42f, a)), FIGURE,
                             juce::Justification::centred});
            continue;
        }
        /* a short leader off the rim, then 2 units on its word or symbol */
        const float end = R * 1.14f, ax = std::abs(std::sin(a)), ay = std::abs(std::cos(a));
        lines.push_back({{c.getPointOnCircumference(R * 1.05f, a), c.getPointOnCircumference(end, a)}, 0.034f * P});
        if (iconsOf[i] < 0) {
            const auto at = c.getPointOnCircumference(end + 2.0f / ax, a).translated(0.0f, -0.2f * P);
            texts.push_back({labels[i], juce::Rectangle<float>(0.8f * P, 0.4f * P).withPosition(at), FIGURE * 0.9f,
                             juce::Justification::centredLeft});
            continue;
        }
        /* (a symbol as the unit's: upright, two periods in 0.31 x 0.12, a 1.6 stroke; hw, hh: its half size with the stroke) */
        const float hw = 0.155f * P + 0.8f, hh = 0.06f * P + 0.8f;
        const auto at = c.getPointOnCircumference(end + 2.0f + hw * ax + hh * ay, a);
        icons.push_back({juce::Rectangle<float>(0.31f * P, 0.12f * P).withCentre(at), iconsOf[i], 1.6f});
    }
}

/* a pot with its printed scale (a bipolar one, TUNE: an arc) */
void Panel::pot(juce::RangedAudioParameter *param, int p, float x, float y, float size)
{
    auto kind = p >= 0 && PARAMS[p].lo < 0 ? KnobKind::bipolar : KnobKind::pot;
    const juce::Point<float> c(gx(x), gy(y));
    add<Knob>(*this, param, p, kind)->setBounds(juce::Rectangle<float>(size * 1.6f * P, size * 1.6f * P).withCentre(c).toNearestInt());
    dials.push_back({c, size * 0.5f * P, kind});
}

/* a key: its LED 0.69 above it, its name under it */
juce::Component *Panel::key(float x, float y, const juce::String &label, std::function<void()> press, std::function<float()> lit)
{
    auto *k = add<Key>(*this, std::move(press), std::move(lit));
    k->setBounds(juce::Rectangle<float>::leftTopRightBottom(gx(x) - 0.49f * P, gy(y) - 1.1f * P, gx(x) + 0.49f * P, gy(y) + KEY_BELOW).toNearestInt());
    if (label.isNotEmpty())
        text(label, x, y + 0.42f, LABEL, 1.1f);
    return k;
}

/* a group's name at x over its bracket: a rule from x0 to x1, a short tick up at each end */
void Panel::group(const juce::String &name, float x, float x0, float x1, float y)
{
    text(name, x, y - 0.23f, GROUP, 2.4f);
    ink(x0, y, x1, y);
    ink(x0, y - 0.08f, x0, y);
    ink(x1, y - 0.08f, x1, y);
}

void Panel::build()
{
    auto mapped = [](juce::Component *k, int p) { static_cast<Key *>(k)->ccId = PARAMS[p].id; };
    auto set = [this](int p, int v) { proc.setValue(p, v); touch(p); };
    auto toggle = [this, set](int p) { set(p, proc.value(p) ? 0 : 1); };
    auto is = [this](int p, int v) { return [this, p, v] { return proc.value(p) == v; }; };
    auto unlit = [](juce::Component *k) { static_cast<Key *>(k)->led = false; return static_cast<Key *>(k); };
    auto rule = [this](float x0, float y0, float x1, float y1) { rules.push_back({{gx(x0), gy(y0), gx(x1), gy(y1)}, 0.035f * P}); };
    auto icon = [this](int shape, float x, float y, float w, float h) {
        icons.push_back({juce::Rectangle<float>(w * P, h * P).withCentre({gx(x), gy(y)}), shape});
    };
    const float edge = ((float)W - EAR - X0) / (P * X_SCALE);   /* the face's right edge */
    const float keyHalf = KEY_W * 0.5f / P;

    /* ---- the ruled cells: the title band, the sections (VCA's body half its title's width), the unit's narrow last
     * cell, ASSIGN, WAVE FORM's box ---- */
    rule(0.0f, 0.0f, edge, 0.0f);
    rule(0.0f, 0.75f, edge, 0.75f);
    rule(0.0f, 5.5f, edge, 5.5f);
    for (float x : {1.42f, 6.21f, 10.92f, 16.52f, 17.94f, 21.68f})
        rule(x, 0.0f, x, 0.75f);
    for (float x : {1.42f, 6.21f, 10.92f, 16.88f, 21.68f})
        rule(x, 0.75f, x, 5.5f);
    rule(17.59f, 0.75f, 17.59f, 4.25f);              /* (VCA | ENV: below it, GATE's bracket) */
    rule(16.88f, 3.12f, 17.59f, 3.12f);              /* (VCA over the ENV trigger) */
    rule(0.0f, 0.0f, 0.0f, 7.62f);                   /* (the LFO cell's left rule, on down round WAVE FORM) */
    rule(0.0f, 7.62f, 2.62f, 7.62f);
    rule(2.62f, 5.5f, 2.62f, 7.62f);
    const char *names[] = {"LFO", "VCO", "SOURCE MIXER", "VCF", "VCA", "ENV", "ASSIGN"};
    const float cells[] = {0.0f, 1.42f, 6.21f, 10.92f, 16.52f, 17.94f, 21.68f, edge};
    for (int i = 0; i < 7; i++)
        titles.push_back({names[i], juce::Rectangle<float>::leftTopRightBottom(gx(cells[i]), gy(0.0f), gx(cells[i + 1]), gy(0.75f)), 0.0f,
                          juce::Justification::centred});

    /* ---- LFO: its LED, RATE ---- */
    add<LfoLed>(*this)->setBounds(juce::Rectangle<float>(P, 0.6f * P).withCentre({gx(0.7f), gy(1.29f)}).toNearestInt());
    fader(P_LFO_RATE, 0.7f, col::green, "RATE");
    scale({0.7f}, false, 0.26f, 0.26f, -1);

    /* ---- VCO: MOD, RANGE, PULSE WIDTH and its modulation (LFO top, MAN, ENV bottom) ---- */
    fader(P_VCO_MOD, 2.12f, col::orange, "MOD");
    scale({2.12f}, false, 0.26f, 0.11f);             /* (the ticks short beside RANGE's footages) */
    static const float rangeAt[NRANGE] = {-62.0f, -38.0f, -13.0f, 13.0f, 38.0f, 62.0f};
    stepped(P_VCO_RANGE, 3.54f, 3.47f, {"64'", "32'", "16'", "8'", "4'", "2'"}, rangeAt);
    text("RANGE", 3.54f, 1.77f);
    fader(P_VCO_PW, 4.97f, col::orange, "");
    text("PULSE\nWIDTH", 4.97f, 1.64f, LABEL, 1.2f);
    scale({4.97f}, false, 0.15f, 0.15f);
    icon(11, 5.84f, 1.71f, 0.34f, 0.21f);
    slide(P_VCO_PWM_SRC, 5.84f, 3.55f, false, {}, {{2.66f, PS_LFO}, {4.36f, PS_ENV}, {4.9f, PS_MAN}});
    text("LFO", 5.84f, 2.66f);
    icon(5, 5.84f, 2.95f, 0.34f, 0.15f);
    icon(8, 5.84f, 4.14f, 0.32f, 0.18f);
    text("ENV", 5.84f, 4.36f);
    text("MAN", 5.86f, 4.9f);
    ink(5.5f, 3.55f, 5.5f, 4.9f);
    ink(5.5f, 3.55f, 5.58f, 3.55f);
    ink(5.5f, 4.9f, 5.56f, 4.9f);

    /* ---- SOURCE MIXER: pulse, sawtooth, SUB OSC and its kind (1 OCT top, 2 OCT, 2 OCT narrow), NOISE ---- */
    fader(P_MIX_PULSE, 6.67f, col::green, "", 11);
    fader(P_MIX_SAW, 7.68f, col::green, "", 10);
    fader(P_MIX_SUB, 8.68f, col::green, "");
    text("SUB OSC", 9.12f, 1.77f);
    scale({6.67f, 7.68f, 8.68f}, false, 0.17f, 0.15f);
    slide(P_MIX_SUB_TYPE, 9.56f, 4.49f, false, {}, {{3.08f, ST_1OCT}, {3.84f, ST_2OCT}, {5.26f, ST_2OCT_PULSE}});
    text("1 OCT\nDOWN", 9.56f, 3.08f, FIGURE, 0.52f);   /* (set small and narrow, as on the unit) */
    icon(3, 9.56f, 3.47f, 0.3f, 0.15f);
    text("2 OCT\nDOWN", 9.56f, 3.84f, FIGURE, 0.52f);
    icon(6, 9.56f, 5.03f, 0.3f, 0.15f);
    text("2 OCT DOWN", 9.56f, 5.26f, FIGURE, 0.95f);
    ink(9.92f, 2.96f, 9.92f, 4.27f);                 /* (1 OCT: the top place; 2 OCT: the middle one) */
    ink(9.88f, 2.96f, 9.92f, 2.96f);
    ink(9.8f, 4.27f, 9.92f, 4.27f);
    ink(9.2f, 3.73f, 9.2f, 4.49f);
    ink(9.2f, 3.73f, 9.24f, 3.73f);
    ink(9.2f, 4.49f, 9.33f, 4.49f);
    fader(P_MIX_NOISE, 10.4f, col::green, "NOISE");
    scale({10.4f}, false, 0.12f, 0.17f);

    /* ---- VCF ---- */
    const int vcfParams[] = {P_VCF_FREQ, P_VCF_RES, P_VCF_ENV, P_VCF_MOD, P_VCF_KYBD, P_VCF_HPF};
    const char *vcfNames[] = {"FREQ", "RES", "ENV", "MOD", "KYBD", "HPF"};
    const float vcfX[] = {11.4f, 12.39f, 13.38f, 14.37f, 15.36f, 16.35f};
    for (int i = 0; i < 6; i++)
        fader(vcfParams[i], vcfX[i], col::orange, vcfNames[i]);
    scale({11.4f, 12.39f, 13.38f, 14.37f, 15.36f, 16.35f}, false, 0.17f, 0.17f);

    /* ---- VCA (ENV top, GATE) over the ENV trigger (GATE+TRIG top, GATE, LFO), as on the SH-01A ---- */
    const float vcaX = 17.235f;
    icon(8, vcaX, 1.52f, 0.32f, 0.18f);
    text("ENV", vcaX, 1.77f);
    slide(P_VCA_MODE, vcaX, 2.22f, false, {}, {{1.77f, VM_ENV}, {2.92f, VM_GATE}});
    icon(9, vcaX, 2.67f, 0.32f, 0.16f);
    text("GATE", vcaX, 2.92f, LABEL, 0.68f);
    text("GATE\n+\nTRIG", vcaX, 3.554f, LABEL, 0.68f);
    slide(P_ENV_TRIG, vcaX, 4.38f, false, {}, {{3.554f, ET_GATE_TRIG}, {4.94f, ET_LFO}, {5.2f, ET_GATE}});
    text("LFO", vcaX, 4.94f);
    ink(17.51f, 4.38f, 17.51f, 5.06f);
    ink(17.46f, 4.38f, 17.51f, 4.38f);
    text("GATE", 17.4f, 5.2f);                       /* (clear of the A cap and its shadow) */

    /* ---- ENV ---- */
    const char *envNames[] = {"A", "D", "S", "R"};
    const float envX[] = {18.07f, 19.07f, 20.06f, 21.06f};
    for (int i = 0; i < 4; i++)
        fader(P_ENV_A + i, envX[i], col::orange, envNames[i]);
    scale({18.07f, 19.07f, 20.06f, 21.06f}, false, 0.17f, 0.27f, 1);

    /* ---- ASSIGN: the assign mode; CHORD's voices on a bracket from CHORD ---- */
    const char *assignNames[] = {"MONO", "UNISON", "POLY", "CHORD"};
    const float assignX = (21.68f + edge) * 0.5f - 1.62f, chordX = assignX + 3.24f;   /* (the keys centred in the cell) */
    for (int i = 0; i < NASSIGN; i++)
        mapped(key(assignX + 1.08f * (float)i, 1.98f, assignNames[i], [set, i] { set(P_ASSIGN, i); }, is(P_ASSIGN, i)), P_ASSIGN);
    for (int v = 0; v < 3; v++) {
        int sw = P_CHORD2 + 2 * v, shift = sw + 1;
        const float x = assignX + 1.08f * (float)v;
        auto *k = static_cast<Key *>(key(x, 4.3f, "", [toggle, sw] { toggle(sw); }, is(sw, 1)));
        text(juce::String(v + 2), x, 3.9f, FIGURE, 0.5f);
        mapped(k, sw);
        k->secondaryCcId = PARAMS[shift].id;
        k->onDrag = [this, shift](int d) {           /* (dragged: the voice's key shift) */
            proc.setValue(shift, juce::jlimit(PARAMS[shift].lo, PARAMS[shift].hi, proc.value(shift) + d));
            touch(shift);
        };
    }
    group("CHORD VOICE", assignX + 1.08f, assignX - keyHalf, chordX, 5.0f);
    ink(chordX, 2.56f, chordX, 5.0f);

    /* ---- the common section, as on the SH-01A: WAVE FORM in its box, BENDER and MOD, TRANSPOSE, PORTAMENTO ---- */
    static const int lfoIcons[NLFOWAVE] = {1, 2, 0, 3, -1, -1};
    static const float lfoAt[NLFOWAVE] = {-78.0f, -54.0f, -28.0f, 27.0f, 45.0f, 72.0f};
    stepped(P_LFO_WAVE, 1.17f, 6.8f, {"", "", "", "", "RANDOM", "NOISE"}, lfoAt, lfoIcons);
    text("WAVE FORM", 1.17f, 5.66f, LABEL, 2.4f);
    fader(P_BEND_VCO, 3.03f, juce::Colours::transparentBlack, "VCO");
    fader(P_BEND_VCF, 4.18f, juce::Colours::transparentBlack, "VCF");
    fader(P_MOD_DEPTH, 5.31f, juce::Colours::transparentBlack, "MOD");
    scale({3.03f, 4.18f, 5.31f}, true, 0.15f, 0.2f, 1);
    ink(3.03f, 7.4f, 4.18f, 7.4f);
    ink(3.03f, 7.31f, 3.03f, 7.4f);
    ink(4.18f, 7.31f, 4.18f, 7.4f);
    ink(3.605f, 7.4f, 3.605f, 7.47f);
    text("BENDER", 3.605f, 7.62f);
    text("LFO", 5.15f, 7.55f);
    icon(5, 5.58f, 7.55f, 0.32f, 0.15f);
    /* (the caps' stops either side of the middle, as drawMetalSwitch puts them; AUTO and ON a little wider, evenly) */
    const float stop = 0.46f, apart = 0.62f;
    slide(P_OCTAVE, 2.38f, 9.61f, true);
    text("L", 2.38f - stop, 10.18f, LABEL, 0.4f);
    text("M", 2.38f, 10.18f, LABEL, 0.4f);
    text("H", 2.38f + stop, 10.18f, LABEL, 0.4f);
    text("TRANSPOSE", 2.38f, 10.77f, LABEL, 2.0f);
    slide(P_PORTA_MODE, 5.03f, 9.61f, true, {PM_AUTO, PM_OFF, PM_ON});
    text("AUTO", 5.03f - apart, 10.18f, LABEL, 0.55f);  /* (squeezed a little, as on the unit) */
    text("OFF", 5.03f, 10.18f, LABEL, 0.6f);
    text("ON", 5.03f + apart, 10.18f, LABEL, 0.5f);
    pot(proc.param(P_PORTA_TIME), P_PORTA_TIME, 7.25f, 9.61f, 1.3f);
    text("5", 7.25f, 8.54f, FIGURE, 0.4f);
    text("0", 6.56f, 10.43f, FIGURE, 0.4f);
    text("10", 7.94f, 10.43f, FIGURE, 0.4f);
    text("PORTAMENTO", 6.14f, 10.77f, LABEL, 2.0f);

    /* ---- MENU, the display (a backlit LCD where the SH-01A has its LED digits), VALUE, the name, TUNE ---- */
    auto *menuKey = static_cast<Key *>(key(7.25f, 6.535f, "MENU", {}, [this] { return menuOpen; }));
    menuKey->onPress = [this, menuKey] { setupMenu(menuKey->getScreenBounds()); };
    lcd = add<Lcd>(*this);
    lcd->setBounds(juce::Rectangle<float>((16.3f - 8.6f) * P, (7.235f - 5.675f) * P)
                       .withCentre({gx(12.45f), gy((5.675f + 7.235f) * 0.5f)})
                       .toNearestInt());
    add<Knob>(*this, [this](int d) { stepPatch(d); })
        ->setBounds(juce::Rectangle<float>(1.84f * P, 1.84f * P).withCentre({gx(17.22f), gy(6.445f)}).toNearestInt());
    text("VALUE", 17.22f, 7.255f);
    logo = juce::Rectangle<float>(5.6f * P, 60.0f).withCentre({gx(21.0f), gy(6.455f)});
    pot(proc.param(P_TUNE), P_TUNE, 24.82f, 6.505f, 0.88f);
    text("TUNE", 24.82f, 5.735f);

    /* ---- the patch keys under the display: PREV, NEXT, 1-8 over the function keys, BANK - and + ---- */
    const float keyX[] = {11.38f, 12.46f, 13.76f, 14.84f, 15.92f, 17.22f, 18.52f, 19.82f};
    for (int d : {-1, 1}) {
        const float x = d < 0 ? 9.0f : 10.08f;
        auto *k = unlit(key(x, 8.4f, "", [this, d] { stepPatch(d); }, [] { return false; }));
        k->arrow = d;
        k->repeats = true;
        text(d < 0 ? "PREV" : "NEXT", x, 8.88f, LABEL, 1.1f);   /* (on PATCH's and BANK's baseline) */
    }
    for (int i = 0; i < 8; i++) {
        key(keyX[i], 8.4f, "", [this, i] { gotoProgram(bank * 8 + i); }, [this, i] { return proc.getCurrentProgram() == bank * 8 + i; });
        text(juce::String(i + 1), keyX[i], 8.0f, FIGURE, 0.5f);
    }
    group("PATCH", (keyX[0] + keyX[7]) * 0.5f, keyX[0] - keyHalf, keyX[7] + keyHalf, 9.1f);
    unlit(key(21.12f, 8.4f, "", [this] {
              bank = bank > 0 ? bank - 1 : (proc.programCount() - 1) / 8;
              message("BANK " + juce::String(bank + 1));
          }, [] { return false; }))->sign = -1;
    unlit(key(22.2f, 8.4f, "", [this] {
              bank = bank < (proc.programCount() - 1) / 8 ? bank + 1 : 0;
              message("BANK " + juce::String(bank + 1));
          }, [] { return false; }))->sign = 1;
    add<BankLabel>(*this)->setBounds(juce::Rectangle<float>(0.85f * P, 0.5f * P).withCentre({gx(21.66f), gy(7.8f)}).toNearestInt());
    group("BANK", 21.66f, 21.12f - keyHalf, 22.2f + keyHalf, 9.1f);

    /* ---- the function keys; HOLD and KEY TRANSPOSE are LEGATO and REST while loading ---- */
    unlit(key(9.0f, 10.35f, "WRITE", [this] { writeDialog(); }, [] { return false; }));
    unlit(key(10.08f, 10.35f, "IMPORT", [this] { importPatches(); }, [] { return false; }));
    key(keyX[0], 10.35f, "LOAD", [this] {
            if (proc.loadingNow.load())
                proc.command(Am01Processor::C_LOAD, 0);
            else {
                proc.setValue(P_SEQ_PLAY, 0);
                proc.command(Am01Processor::C_LOAD, 1);
            }
        }, [this] { return proc.loadingNow.load(); });
    mapped(key(keyX[1], 10.35f, "PLAY", [toggle] { toggle(P_SEQ_PLAY); },
               [this] { return proc.value(P_SEQ_PLAY) != 0 && (proc.beatLed.load() || proc.seqLengthNow.load() == 0); }),
           P_SEQ_PLAY);
    const char *arpNames[] = {"DOWN", "U & D", "UP"};
    const int arpModes[] = {ARP_DOWN, ARP_UD, ARP_UP};
    for (int i = 0; i < 3; i++) {
        int mode = arpModes[i];
        mapped(key(keyX[2 + i], 10.35f, arpNames[i], [this, set, mode] { set(P_ARP, proc.value(P_ARP) == mode ? ARP_OFF : mode); },
                   is(P_ARP, mode)), P_ARP);
    }
    mapped(key(keyX[5], 10.35f, "HOLD", [this, toggle] {
                   if (proc.loadingNow.load())
                       proc.command(Am01Processor::C_LEGATO);
                   else
                       toggle(P_HOLD);
               }, is(P_HOLD, 1)), P_HOLD);
    key(keyX[6], 10.35f, "", [this] {
            if (proc.loadingNow.load())
                proc.command(Am01Processor::C_REST);
            else
                proc.command(Am01Processor::C_KEY_TRANSPOSE, proc.keyTransArmed.load() ? 0 : 1);
        }, [this] { return proc.keyTransArmed.load() ? proc.beatLed.load() : proc.keyTransNow.load() != 0; });
    text("KEY\nTRANSPOSE", keyX[6], 10.902f, LABEL, 1.6f);
    texts.push_back({"SEQUENCER", juce::Rectangle<float>(gx(keyX[0] - 0.36f), gy(11.43f) - 0.25f * P, 2.0f * P, 0.5f * P), GROUP,
                     juce::Justification::centredLeft});
    text("ARPEGGIO", keyX[3], 11.43f, GROUP, 2.0f);
    text("LEGATO", keyX[5], 11.443f);                /* (second functions: the key labels' size, on SEQUENCER's baseline) */
    text("REST", keyX[6], 11.443f);
    ink(keyX[0] - 0.43f, 10.77f, keyX[0] - 0.43f, 11.66f);   /* (the sequencer's bracket: LOAD, on to LEGATO and REST) */
    ink(keyX[0] - 0.43f, 10.77f, keyX[0] - 0.36f, 10.77f);
    ink(keyX[0] - 0.43f, 11.66f, keyX[6], 11.66f);
    ink(keyX[5], 11.6f, keyX[5], 11.66f);
    ink(keyX[6], 11.6f, keyX[6], 11.66f);
    mapped(key(21.12f, 10.35f, "2 OCT", [toggle] { toggle(P_ARP_RANGE); }, is(P_ARP_RANGE, 1)), P_ARP_RANGE);
    mapped(unlit(key(22.2f, 10.35f, "SCALE", [this, set] { set(P_ARP_SCALE, (proc.value(P_ARP_SCALE) + 1) % NSCALE); }, [] { return false; })),
           P_ARP_SCALE);
    group("ARP", 21.66f, 21.12f - keyHalf, 22.2f + keyHalf, 11.66f);

    /* ---- UNISON: poly unison key, analog unison key, voice count (2-24), detune (0-50 ct), stereo pan spread (0-100%) ---- */
    const float uniX0 = 23.02f - keyHalf, uniX1 = 26.59f + 0.39f, uniMid = (uniX0 + uniX1) * 0.5f;
    mapped(key(23.02f, 8.4f, "", [toggle] { toggle(P_UNISON_POLY); }, is(P_UNISON_POLY, 1)), P_UNISON_POLY);
    text("POLY", 23.02f, 8.88f, LABEL, 0.85f);
    auto *analogKey = static_cast<Key *>(key(
        23.86f, 8.4f, "",
        [this] {
            auto s = proc.extendedSettings();
            s.rt.unisonModel = (s.rt.unisonModel == 1) ? 2 : ((s.rt.unisonModel == 2) ? 0 : 1);
            proc.applyExtendedSettings(s);
            message(s.rt.unisonModel == 1 ? "UNISON: ANALOG (60%)"
                  : s.rt.unisonModel == 2 ? "UNISON: ANALOG FULL"
                                          : "UNISON: CLASSIC");
        },
        [this] { return proc.extendedSettings().rt.unisonModel > 0 ? 1.0f : 0.0f; }));
    analogKey->setComponentID("unison_analog");
    analogKey->setTitle("Analog Unison");
    analogKey->setDescription("Left-click: cycle Analog 60% / Full / Classic. Right-click: Body & Vintage.");
    analogKey->onMenu = [this](const juce::MouseEvent &e) {
        const auto ext = proc.extendedSettings();
        juce::PopupMenu m;
        m.addSectionHeader("Analog Unison Model");
        m.addItem(1, "Analog (60% detune - Default)", true, ext.rt.unisonModel == 1);
        m.addItem(2, "Analog (100% full detune)", true, ext.rt.unisonModel == 2);
        m.addItem(3, "Classic (digital)", true, ext.rt.unisonModel == 0);
        m.addSeparator();
        m.addSectionHeader("Fundamental Body Anchor");
        m.addItem(10, "100% (Full bass lock)", true, ext.rt.unisonBody >= 0.90f);
        m.addItem(11, "75%", true, ext.rt.unisonBody >= 0.65f && ext.rt.unisonBody < 0.90f);
        m.addItem(12, "50%", true, ext.rt.unisonBody >= 0.40f && ext.rt.unisonBody < 0.65f);
        m.addItem(13, "25%", true, ext.rt.unisonBody > 0.05f && ext.rt.unisonBody < 0.40f);
        m.addItem(14, "0% (Off)", true, ext.rt.unisonBody <= 0.05f);
        m.addSeparator();
        m.addSectionHeader("Analog Card Trim & Drift");
        m.addItem(20, "100% (Calibrated vintage)", true, ext.rt.unisonVintage >= 0.75f);
        m.addItem(21, "50%", true, ext.rt.unisonVintage > 0.15f && ext.rt.unisonVintage < 0.75f);
        m.addItem(22, "0% (Clean)", true, ext.rt.unisonVintage <= 0.15f);
        const auto sp = e.getScreenPosition();
        juce::Component::SafePointer<Panel> self(this);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({sp.x, sp.y, 1, 1}), [self](int choice) {
            if (self == nullptr || choice == 0)
                return;
            auto cur = self->proc.extendedSettings();
            switch (choice) {
            case 1: cur.rt.unisonModel = 1; break;
            case 2: cur.rt.unisonModel = 2; break;
            case 3: cur.rt.unisonModel = 0; break;
            case 10: cur.rt.unisonBody = 1.0f; break;
            case 11: cur.rt.unisonBody = 0.75f; break;
            case 12: cur.rt.unisonBody = 0.50f; break;
            case 13: cur.rt.unisonBody = 0.25f; break;
            case 14: cur.rt.unisonBody = 0.0f; break;
            case 20: cur.rt.unisonVintage = 1.0f; break;
            case 21: cur.rt.unisonVintage = 0.5f; break;
            case 22: cur.rt.unisonVintage = 0.0f; break;
            default: break;
            }
            self->proc.applyExtendedSettings(cur);
            self->message(cur.rt.unisonModel == 1 ? "UNISON: ANALOG (60%)"
                        : cur.rt.unisonModel == 2 ? "UNISON: ANALOG FULL"
                                                  : "UNISON: CLASSIC");
            self->repaint();
        });
    };
    text("ANALOG", 23.86f, 8.88f, LABEL, 0.96f);
    pot(proc.param(P_UNISON_VOICES), P_UNISON_VOICES, 24.75f, 8.15f, 0.66f);
    text("VOICES", 24.75f, 8.88f, LABEL, 0.96f);
    pot(proc.param(P_UNISON_DETUNE), P_UNISON_DETUNE, 25.67f, 8.15f, 0.66f);
    text("DETUNE", 25.67f, 8.88f, LABEL, 0.96f);
    pot(proc.param(P_UNISON_SPREAD), P_UNISON_SPREAD, 26.59f, 8.15f, 0.66f);
    text("SPREAD", 26.59f, 8.88f, LABEL, 0.96f);
    ink(uniX0, 9.1f, uniX1, 9.1f);
    ink(uniX0, 9.02f, uniX0, 9.1f);
    ink(uniX1, 9.02f, uniX1, 9.1f);
    ink(uniMid, 9.1f, uniMid, 9.17f);
    text("UNISON", uniMid, 9.35f, GROUP, 2.0f);

    /* ---- TEMPO and VOLUME, below UNISON ---- */
    pot(proc.param(P_TEMPO), P_TEMPO, 23.9f, 10.48f, 1.0f);
    text("TEMPO", 23.9f, 11.43f);
    pot(proc.apvts.getParameter("volume"), -1, 25.85f, 10.48f, 1.0f);
    text("VOLUME", 25.85f, 11.43f);

    add<Sh01Wheel>(*this, PITCH_SLOT, true)->setComponentID("wheel:pitch");
    add<Sh01Wheel>(*this, MOD_SLOT, false)->setComponentID("wheel:mod");
    add<Sh01Keyboard>(proc.keyboardState, KB_WELL)->setComponentID("keyboard:sh01");
}

/* ------------------------------------------------------------------------------- painting --- */
void Panel::paintBackground(juce::Graphics &g, float sc)
{
    drawPanelFace(g, {EAR, 0.0f, (float)W - 2.0f * EAR, UPPER_H}, sc);
    drawKeyboardDeck(g, {EAR, UPPER_H, (float)W - 2.0f * EAR, (float)H - UPPER_H}, PITCH_SLOT, MOD_SLOT, KB_WELL, sc);
    drawRackEar(g, {0.0f, 0.0f, EAR, (float)H}, sc);
    drawRackEar(g, {(float)W - EAR, 0.0f, EAR, (float)H}, sc);
    drawLcdWindow(g, lcd->getBounds().toFloat());
    for (auto &r : rules)
        drawRule(g, r.l, r.w, col::panel.withMultipliedBrightness(0.8f));
    for (auto &l : lines)
        drawRule(g, l.l, l.w, col::legend);
    for (auto &s : slots)
        drawSliderSlot(g, s);
    for (auto &d : dials)
        drawKnobScale(g, d.c, d.r, d.kind);
    for (auto &t : titles)
        drawTitle(g, t.s, t.r, 0.627f * P);
    for (auto &t : texts)
        drawLegend(g, t.s, t.r, t.size, t.j);
    g.setColour(col::legend);
    for (auto &ic : icons)
        drawWaveIcon(g, ic.r, ic.shape, ic.thick);
    drawLogo(g, logo, sc);
}

void Panel::paint(juce::Graphics &g)
{
    float sc = g.getInternalContext().getPhysicalPixelScaleFactor();   /* (it includes the panel's transform) */
    if (background.isNull() || std::abs(sc - backgroundScale) > 0.01f) {
        backgroundScale = sc;
        background = juce::Image(juce::Image::RGB, juce::jmax(1, (int)std::ceil(W * sc)), juce::jmax(1, (int)std::ceil(H * sc)), true);
        juce::Graphics bg(background);
        bg.addTransform(juce::AffineTransform::scale(sc));
        paintBackground(bg, sc);
    }
    if (litFrame_.getWidth() != background.getWidth() || litFrame_.getHeight() != background.getHeight())
        litFrame_ = juce::Image(juce::Image::ARGB, background.getWidth(), background.getHeight(), false);
    const auto area = g.getClipBounds();   /* (a knob's or a lamp's repaint: light only that part) */
    {
        juce::Graphics frame(litFrame_);
        frame.reduceClipRegion(panelAreaIn(litFrame_, area));
        frame.drawImageAt(background, 0, 0);
    }
    addEmissiveBloom(litFrame_, bloomSrc_, bloomTmp_, *this, area);
    const int srcH = juce::jlimit(1, litFrame_.getHeight(), (int)std::lround((float)visiblePanelHeight() * backgroundScale));
    g.drawImage(litFrame_, 0, 0, getWidth(), getHeight(), 0, 0, litFrame_.getWidth(), srcH);
}

void Panel::timerCallback()
{
    const int cur = proc.getCurrentProgram();
    if (cur != shownProgram) {                   /* (changed from outside: a program change, the host) */
        shownProgram = cur;
        bank = cur / 8;
    }
    for (auto *l : live)
        l->poll();
    juce::String l0 = lcdLine(0), l1 = lcdLine(1);
    if (l0 != shownLines[0] || l1 != shownLines[1]) {
        shownLines[0] = l0;
        shownLines[1] = l1;
        repaint(lcd->getBounds().expanded(BLOOM_REACH));
    }
}

void Panel::setKeyboardDeckVisible(bool visible)
{
    if (!visible)
        cancelPerformanceDrag();
    keyboardDeckVisible_ = visible;
    for (const char *id : {"wheel:pitch", "wheel:mod", "keyboard:sh01"}) {
        if (auto *c = findChildWithID(id))
            c->setVisible(visible);
    }
    setSize(W, visiblePanelHeight());
    repaint();
}

void Panel::cancelPerformanceDrag()
{
    for (const char *id : {"wheel:pitch", "wheel:mod"})
        if (auto *w = dynamic_cast<Sh01Wheel *>(findChildWithID(id)))
            w->cancelDrag();
    if (auto *kb = dynamic_cast<Sh01Keyboard *>(findChildWithID("keyboard:sh01")))
        kb->cancelDrag();
}

/* ============================================================================== the editor === */
Am01Editor::Am01Editor(Am01Processor &p) : AudioProcessorEditor(&p), proc(p), panel(p)
{
    // Keep Am01Panel as child 0 so OpenAm01Shot finds it via getChildComponent(0).
    addAndMakeVisible(panel);

    suite::SuiteToolbar::Callbacks tcb;
    tcb.onOpenBrowser = [this] { toggleBrowser(); };
    tcb.onPrevPatch = [this] { panel.stepPatch(-1); };
    tcb.onNextPatch = [this] { panel.stepPatch(1); };
    tcb.onUndo = [this] { proc.undo(); };
    tcb.onRedo = [this] { proc.redo(); };
    tcb.onSelectAb = [this](int slot) { proc.selectAbSlot(slot); };
    tcb.onCopyAb = [this] { proc.copyAbSlot(); };
    tcb.onPanic = [this] {
        panel.cancelPerformanceDrag();
        proc.command(Am01Processor::C_PANIC);
    };
    tcb.onMasterVolumeChanged = [this](float db) {
        auto s = proc.extendedSettings();
        s.rt.masterVolumeDb = db;
        proc.applyExtendedSettings(s);
    };
    tcb.onLimiterModeChanged = [this](int mode) {
        auto s = proc.extendedSettings();
        s.rt.limiterMode = mode;
        proc.applyExtendedSettings(s);
    };
    tcb.onMasterLockToggled = [this](bool locked) {
        auto s = proc.extendedSettings();
        s.rt.lockMasterSection = locked;
        proc.applyExtendedSettings(s);
    };
    tcb.onTogglePostFx = [this] {
        auto s = proc.extendedSettings();
        s.rt.postFx.enabled = !s.rt.postFx.enabled;
        proc.applyExtendedSettings(s);
    };
    tcb.onZoomSelected = [this](float scale) { applyScale(scale); };
    tcb.onToggleKeyboard = [this] { toggleKeyboard(); };
    tcb.onOpenSettings = [this] { toggleSettings(); };
    tcb.onRenderWav = [this] { return proc.renderPreviewWav(); };
    tcb.onRenderMidi = [this] { return proc.renderArpSeqMidiFile(); };

    toolbar_ = std::make_unique<suite::SuiteToolbar>(std::move(tcb), true, true, true);
    addAndMakeVisible(*toolbar_);
    addAndMakeVisible(hoverBar_);

    setWantsKeyboardFocus(proc.extendedSettings().qwertyCaptureEnabled);
    panel.setKeyboardDeckVisible(proc.extendedSettings().keyboardVisible);
    hoverBar_.setVisible(proc.extendedSettings().hoverBarEnabled);
    syncThemeAndChrome();

    const double W = Am01Panel::W;
    const double H = (double)panel.visiblePanelHeight();
    auto area = juce::Rectangle<int>(0, 0, 1920, 1080);
    if (auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        area = d->userArea;
    const int chromeH = kTopBarH + (hoverBar_.isVisible() ? kBottomBarH : 0);
    double fit = juce::jlimit(0.4, 1.6, juce::jmin((area.getWidth() - 40) / W, (area.getHeight() - 90 - chromeH) / H));
    const double keptScale = (double)proc.uiScale.load();
    const bool keptSet = proc.uiScaleSet;
    setResizable(true, true);
    setResizeLimits((int)(W * 0.4), (int)(H * 0.4) + chromeH, (int)(W * juce::jmax(0.5, 2.0)), (int)(H * juce::jmax(0.5, 2.0)) + chromeH);
    double s = keptSet ? keptScale : winsize::last("OpenAM-01", juce::jmin(fit, 0.75));
    s = juce::jlimit(0.4, fit, s);
    sized = true;
    setSize((int)std::lround(W * s), totalHeightForScale((float)s));
    if (toolbar_ != nullptr)
        toolbar_->setZoomPercent((int)std::lround(s * 100.0));
    timerCallback();
    startTimerHz(30);
}

Am01Editor::~Am01Editor()
{
    stopTimer();
    fileChooser_.reset();
}

int Am01Editor::totalHeightForScale(float scale) const noexcept
{
    const int chromeH = kTopBarH + (hoverBar_.isVisible() ? kBottomBarH : 0);
    return (int)std::lround((double)panel.visiblePanelHeight() * (double)scale) + chromeH;
}

void Am01Editor::applyScale(float scale)
{
    const double W = Am01Panel::W;
    const double H = (double)panel.visiblePanelHeight();
    const int chromeH = kTopBarH + (hoverBar_.isVisible() ? kBottomBarH : 0);
    double s = (double)scale;
    if (scale <= 0.0f) {
        auto area = juce::Rectangle<int>(0, 0, 1920, 1080);
        if (auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            area = d->userArea;
        s = juce::jlimit(0.4, 2.0, juce::jmin((area.getWidth() - 40) / W, (area.getHeight() - 90 - chromeH) / H));
    }
    s = juce::jlimit(0.4, 2.0, s);
    setSize((int)std::lround(W * s), totalHeightForScale((float)s));
}

void Am01Editor::paint(juce::Graphics &g)
{
    g.fillAll(juce::Colour(0xff14161a));
}

void Am01Editor::resized()
{
    const int w = getWidth();
    const int h = getHeight();
    if (toolbar_ != nullptr) {
        // The toolbar controls need 853 px. A narrower editor scales the toolbar down. The layout height stays 30 px,
        // so the button labels keep their font size.
        const float barScale = std::min(1.0f, (float)std::max(1, w) / 853.0f);
        toolbar_->setBounds(0, 0, juce::roundToInt((float)w / barScale), kTopBarH);
        toolbar_->setTransform(juce::AffineTransform::scale(barScale));
    }
    const int bottomH = hoverBar_.isVisible() ? kBottomBarH : 0;
    if (bottomH > 0)
        hoverBar_.setBounds(0, h - bottomH, w, bottomH);

    const int availH = std::max(1, h - kTopBarH - bottomH);
    const float sx = (float)w / (float)Am01Panel::W;
    const float sy = (float)availH / (float)panel.visiblePanelHeight();
    const float s = std::min(sx, sy);
    const float drawW = (float)Am01Panel::W * s;
    const float drawH = (float)panel.visiblePanelHeight() * s;
    const float ox = std::floor(((float)w - drawW) * 0.5f);
    const float oy = (float)kTopBarH + std::floor(((float)availH - drawH) * 0.5f);
    panel.setBounds(0, 0, Am01Panel::W, panel.visiblePanelHeight());
    panel.setTransform(juce::AffineTransform::scale(s).translated(ox, oy));

    const auto overlayBounds = juce::Rectangle<int>(10, kTopBarH + 6, std::max(100, w - 20), std::max(100, availH - 12));
    if (browser_ != nullptr && browser_->isVisible())
        browser_->setBounds(overlayBounds);
    if (settings_ != nullptr && settings_->isVisible())
        settings_->setBounds(overlayBounds);

    if (!sized)
        return;
    if (toolbar_ != nullptr)
        toolbar_->setZoomPercent((int)std::lround(s * 100.0f));
    proc.uiScale = s;
    proc.uiScaleSet = true;
    winsize::remember("OpenAM-01", (double)s);
}

void Am01Editor::syncThemeAndChrome()
{
    const auto theme = suite::ToolbarTheme::forTheme(proc.extendedSettings().theme, juce::Colour(0xff4da3ff));
    if (toolbar_ != nullptr)
        toolbar_->setTheme(theme);
    hoverBar_.setTheme(theme);
    if (browser_ != nullptr)
        browser_->setTheme(theme);
    if (settings_ != nullptr)
        settings_->setTheme(theme);
    tooltips.setEnabledState(proc.extendedSettings().tooltipsEnabled);
}

void Am01Editor::timerCallback()
{
    if (toolbar_ != nullptr) {
        toolbar_->setPatchDisplay(proc.programName(), proc.edited());
        toolbar_->setUndoState(proc.canUndo(), proc.canRedo());
        toolbar_->setAbState(proc.activeAbSlot());
        const auto &rt = proc.extendedSettings().rt;
        toolbar_->setMasterState(rt.masterVolumeDb, rt.limiterMode, rt.lockMasterSection);
        toolbar_->setPostFxActive(rt.postFx.enabled);
        toolbar_->setKeyboardVisibleState(panel.isKeyboardDeckVisible());
        toolbar_->updateTelemetry(proc.peakL.load(std::memory_order_relaxed),
                                  proc.peakR.load(std::memory_order_relaxed),
                                  proc.limiterGrDb.load(std::memory_order_relaxed),
                                  proc.clipHold.exchange(false, std::memory_order_relaxed),
                                  proc.voicesNow.load(std::memory_order_relaxed),
                                  proc.cpuPercent.load(std::memory_order_relaxed));
    }
    updateHoverInfo();
}

void Am01Editor::updateHoverInfo()
{
    if (!hoverBar_.isVisible())
        return;
    if (proc.midiCc.isLearning()) {
        hoverBar_.setInfo(proc.midiCc.learningDisplayName(), "", -1, false, true,
                          "Listening for incoming MIDI CC (Esc or click banner to cancel)");
        return;
    }
    auto *under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    if (under == nullptr || !isParentOf(under)) {
        hoverBar_.clearInfo();
        return;
    }
    for (auto *c = under; c != nullptr && c != this; c = c->getParentComponent()) {
        const auto id = c->getComponentID();
        if (auto *p = proc.apvts.getParameter(id)) {
            const float val = proc.midiCc.valueFor(id);
            const auto fmt = p->getText(p->convertTo0to1(val), 48);
            const int cc = proc.midiCc.assignment(id);
            const bool locked = proc.midiCc.isLocked(id);
            hoverBar_.setInfo(p->getName(64), fmt, cc, locked, false, c->getDescription());
            return;
        }
        if (id == "unison_analog") {
            const int m = proc.extendedSettings().rt.unisonModel;
            const juce::String val = m == 1 ? "Analog (60%)" : (m == 2 ? "Analog Full" : "Classic");
            hoverBar_.setInfo("Unison Model", val, -1, false, false, c->getDescription());
            return;
        }
    }
    hoverBar_.clearInfo();
}

bool Am01Editor::keyPressed(const juce::KeyPress &key)
{
    if (dynamic_cast<juce::TextEditor *>(juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;
    if (key == juce::KeyPress::escapeKey) {
        if (proc.midiCc.isLearning()) { proc.midiCc.cancelLearn(); return true; }
        if (browser_ != nullptr && browser_->isVisible()) { browser_->setVisible(false); return true; }
        if (settings_ != nullptr && settings_->isVisible()) { settings_->setVisible(false); return true; }
        panel.cancelPerformanceDrag();
        proc.command(Am01Processor::C_PANIC);
        return true;
    }
    if ((browser_ != nullptr && browser_->isVisible()) || (settings_ != nullptr && settings_->isVisible()))
        return false;
    if (key.getModifiers().isCommandDown() && !key.getModifiers().isAltDown()) {
        if (key.getKeyCode() == 'z' || key.getKeyCode() == 'Z') {
            if (key.getModifiers().isShiftDown()) {
                proc.redo();
                return true;
            }
            proc.undo();
            return true;
        }
        if (key.getKeyCode() == 'y' || key.getKeyCode() == 'Y') {
            proc.redo();
            return true;
        }
    }
    return false;
}

bool Am01Editor::isInterestedInFileDrag(const juce::StringArray &files)
{
    for (const auto &f : files) {
        const auto ext = juce::File(f).getFileExtension().toLowerCase();
        if (ext == ".prm" || ext == ".fxp" || ext == ".zip" || ext == ".scl" || ext == ".tun" || ext == ".kbm")
            return true;
    }
    return false;
}

void Am01Editor::filesDropped(const juce::StringArray &files, int, int)
{
    for (const auto &path : files)
        proc.importPatchFile(juce::File(path));
    if (browser_ != nullptr)
        browser_->reload();
}

void Am01Editor::toggleKeyboard()
{
    const bool next = !panel.isKeyboardDeckVisible();
    auto s = proc.extendedSettings();
    s.keyboardVisible = next;
    proc.applyExtendedSettings(s);
    panel.setKeyboardDeckVisible(next);
    const float curScale = std::clamp(proc.uiScale.load(), 0.4f, 2.0f);
    setSize((int)std::lround((double)Am01Panel::W * (double)curScale), totalHeightForScale(curScale));
}

void Am01Editor::toggleBrowser()
{
    if (settings_ != nullptr)
        settings_->setVisible(false);
    if (browser_ == nullptr) {
        suite::PatchBrowserComponent::Callbacks cb;
        cb.onLoadPatch = [this](const suite::PatchRecord &rec) { proc.loadPatchRecord(rec); };
        cb.onAutoAudition = [this] { proc.triggerAutoAudition(); };
        cb.onStopAudition = [this] { proc.stopAutoAudition(); };
        cb.onSavePatch = [this](const juce::String &name, const juce::String &) {
            proc.writeProgram(name);
            if (browser_ != nullptr) browser_->reload();
        };
        cb.onSavePatchAs = cb.onSavePatch;
        cb.onRevertPatch = [this] { proc.revertPatch(); };
        cb.onInitPatch = [this] { proc.initPatch(); };
        cb.onMutatePatch = [this](float amt) { proc.mutatePatch(amt); };
        cb.onCopyPatch = [this] { proc.copyPatchClipboard(); };
        cb.onPastePatch = [this] { proc.pastePatchClipboard(); };
        cb.onImportFiles = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Import OpenAM-01 Patch / Pack", juce::File(), "*.PRM;*.prm;*.fxp;*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::canSelectMultipleItems,
                [safe = juce::Component::SafePointer<Am01Editor>(this)](const juce::FileChooser &fc) {
                    if (safe == nullptr)
                        return;
                    for (const auto &f : fc.getResults()) safe->proc.importPatchFile(f);
                    if (safe->browser_ != nullptr) safe->browser_->reload();
                });
        };
        cb.onExportSyx = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export OpenAM-01 .PRM", juce::File(), "*.PRM");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [safe = juce::Component::SafePointer<Am01Editor>(this)](const juce::FileChooser &fc) {
                    if (safe == nullptr)
                        return;
                    if (fc.getResult() != juce::File()) safe->proc.exportCurrentPatchPrm(fc.getResult());
                });
        };
        cb.exportSyxLabel = "Exp .PRM";
        cb.onExportZip = [this] {
            fileChooser_ = std::make_unique<juce::FileChooser>("Export OpenAM-01 Pack (.zip)", juce::File(), "*.zip");
            fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                [safe = juce::Component::SafePointer<Am01Editor>(this)](const juce::FileChooser &fc) {
                    if (safe == nullptr)
                        return;
                    if (fc.getResult() != juce::File()) safe->proc.exportPatchPackZip(fc.getResult());
                });
        };
        cb.onCreateUserBank = [this](const juce::String &n) { proc.createUserBank(n); if (browser_) browser_->reload(); };
        cb.onRenameUserBank = [this](const juce::String &id, const juce::String &n) { proc.renameUserBank(id, n); if (browser_) browser_->reload(); };
        cb.onDuplicateUserBank = [this](const juce::String &id) { proc.duplicateUserBank(id); if (browser_) browser_->reload(); };
        cb.onDeleteUserBank = [this](const juce::String &id) { proc.deleteUserBank(id); if (browser_) browser_->reload(); };
        cb.onRescan = [this] { proc.rescanUser(); };
        cb.onClose = [this] { resized(); };

        browser_ = std::make_unique<suite::PatchBrowserComponent>(proc.patchManager(), std::move(cb));
        addChildComponent(*browser_);
        syncThemeAndChrome();
    }
    const bool show = !browser_->isVisible();
    if (show) {
        proc.refreshPatchBanks();
        browser_->reload();
    }
    browser_->setVisible(show);
    if (show)
        browser_->toFront(true);
    resized();
}

void Am01Editor::toggleSettings()
{
    if (browser_ != nullptr)
        browser_->setVisible(false);
    const bool show = settings_ == nullptr || !settings_->isVisible();
    if (show) {
        suite::HardwareRomInfo hw;
        hw.isHardwareEmulator = false;
        suite::ExtendedSettingsDialog::Callbacks cb;
        cb.onSettingsChanged = [this](const suite::ExtendedSettings &s) {
            const bool kbChanged = (s.keyboardVisible != panel.isKeyboardDeckVisible());
            proc.applyExtendedSettings(s);
            setWantsKeyboardFocus(s.qwertyCaptureEnabled);
            hoverBar_.setVisible(s.hoverBarEnabled);
            syncThemeAndChrome();
            if (kbChanged) {
                panel.setKeyboardDeckVisible(s.keyboardVisible);
                const int chromeH = kTopBarH + (hoverBar_.isVisible() ? kBottomBarH : 0);
                const double W = Am01Panel::W;
                const double H = (double)panel.visiblePanelHeight();
                setResizeLimits((int)(W * 0.4), (int)(H * 0.4) + chromeH, (int)(W * 2.0), (int)(H * 2.0) + chromeH);
                const float curScale = std::clamp(proc.uiScale.load(), 0.4f, 2.0f);
                setSize((int)std::lround(W * (double)curScale), totalHeightForScale(curScale));
                return;
            }
            resized();
        };
        cb.onSaveDefaults = [this] { proc.extendedSettings().saveDefaults("OpenAM-01"); };
        cb.onLoadScala = [this](const juce::File &f) { proc.loadScalaFiles(f); };
        cb.onLoadKbm = [this](const juce::File &f) {
            if (proc.extendedSettings().sclFilePath.isNotEmpty())
                proc.loadScalaFiles(juce::File(proc.extendedSettings().sclFilePath), f);
        };
        cb.onLoadTun = [this](const juce::File &f) { proc.loadTunFile(f); };
        cb.onResetTuning = [this] { proc.resetMicrotuning(); };
        cb.onSaveCcProfile = [this](const juce::File &f) { proc.midiCc.saveProfile(f); };
        cb.onLoadCcProfile = [this](const juce::File &f) { proc.midiCc.loadProfile(f); };
        cb.onClose = [this] { resized(); };

        // OpenAM-01 does not read these settings.
        suite::ExtendedSettingsCapabilities caps;
        caps.showSafetyBuffer = false;
        caps.showTurboMidi = false;
        caps.showMulticore = false;
        caps.showOpenGl = false;
        caps.showMacros = false;
        caps.showAuthenticDac = false;
        caps.hasPanelQuality = true;
        settings_ = std::make_unique<suite::ExtendedSettingsDialog>(
            proc.extendedSettings(), &proc.midiCc, &proc.mtsClient(), hw, std::move(cb), "OpenAM-01", std::move(caps));
        addChildComponent(*settings_);
        syncThemeAndChrome();
    }
    settings_->setVisible(show);
    if (show)
        settings_->toFront(true);
    resized();
}
