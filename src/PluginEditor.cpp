/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (FAKE5), AM-01 changes Alan Marcero */
#include "PluginEditor.h"
#include "PanelDialog.h"
#include "PatchFolderIO.h"
#include "WindowSize.h"

using namespace amui;
using namespace am;
using Panel = Am01Panel;

namespace
{
constexpr float TRACK_T = 124.0f, TRACK_B = 334.0f;   /* the sliders' travel (with its ends) */
constexpr float KEY_W = 46.0f, KEY_H = 34.0f;          /* a key's place (its face 36 x 24) */
constexpr double SHOW_FOR = 1.6;                       /* a touched control on the LCD: seconds */
constexpr float A0 = -2.62f, A1 = 2.62f;               /* a knob's travel, as Look's */

void setInt(juce::RangedAudioParameter *p, int v) { p->setValueNotifyingHost(p->convertTo0to1((float)v)); }

/* -------------------------------------------------------------------------------- a fader --- */
class Fader : public juce::Component, public Panel::Live
{
public:
    Fader(Panel &pn, int param) : panel(pn), p(param), q(pn.proc.param(param)) {}
    void paint(juce::Graphics &g) override { drawSliderCap(g, getLocalBounds().toFloat(), shown); }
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
        right = e.mods.isPopupMenu();
        if (right) {
            panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        startY = e.position.y;
        startV = panel.proc.value(p);
        q->beginChangeGesture();                 /* (the controller lets go; the host takes the value it had made) */
        setInt(q, startV);
        panel.touch(p);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (right || e.mods.isPopupMenu())
            return;
        const ParamDef &d = PARAMS[p];
        float travel = (TRACK_B - TRACK_T - 20.0f) * (e.mods.isShiftDown() ? 4.0f : 1.0f);
        setInt(q, juce::jlimit(d.lo, d.hi, startV + (int)std::lround((startY - e.position.y) / travel * (float)(d.hi - d.lo))));
        panel.touch(p);
    }
    void mouseUp(const juce::MouseEvent &) override
    {
        if (!right)
            q->endChangeGesture();
        right = false;
    }
    void mouseWheelMove(const juce::MouseEvent &e, const juce::MouseWheelDetails &w) override
    {
        int d = w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0;
        if (d == 0)
            return;
        int cur = panel.proc.value(p);
        q->beginChangeGesture();
        setInt(q, juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, cur + d * (e.mods.isShiftDown() ? 1 : 4)));
        q->endChangeGesture();
        panel.touch(p);
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu())
            return;
        q->beginChangeGesture();
        q->setValueNotifyingHost(q->getDefaultValue());
        q->endChangeGesture();
    }

private:
    Panel &panel;
    int p;
    juce::RangedAudioParameter *q;
    float shown = -1.0f, startY = 0.0f;
    int startV = 0;
    bool right = false;
};

/* --------------------------------------------------------------------------------- a knob --- */
/* a parameter's knob (a pot; plain: a stepped switch's), or an endless encoder (onTurn) */
class Knob : public juce::Component, public Panel::Live
{
public:
    Knob(Panel &pn, juce::RangedAudioParameter *param, int index, KnobKind k) : panel(pn), q(param), p(index), kind(k) {}
    Knob(Panel &pn, std::function<void(int)> turn) : panel(pn), onTurn(std::move(turn)), kind(KnobKind::encoder) {}

    void paint(juce::Graphics &g) override
    {
        float sc = g.getInternalContext().getPhysicalPixelScaleFactor();
        auto r = getLocalBounds().toFloat();
        if (body.isNull() || sc != bodyScale) {
            bodyScale = sc;
            body = juce::Image(juce::Image::ARGB, juce::jmax(1, (int)std::ceil(r.getWidth() * sc)), juce::jmax(1, (int)std::ceil(r.getHeight() * sc)), true);
            juce::Graphics bg(body);
            bg.addTransform(juce::AffineTransform::scale(sc));
            drawKnob(bg, r, kind == KnobKind::encoder ? KnobKind::plain : kind, kind != KnobKind::plain);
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
        right = e.mods.isPopupMenu();
        if (right) {
            if (q)
                panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        startY = e.position.y;
        acc = 0.0f;
        if (q) {
            startV = q->convertTo0to1(panel.proc.midiCc.valueFor(q->paramID));
            q->beginChangeGesture();
            q->setValueNotifyingHost(startV);
            if (p >= 0)
                panel.touch(p);
        }
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (right || e.mods.isPopupMenu())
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
        q->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, startV + dy / (fine ? 900.0f : 220.0f)));
        if (p >= 0)
            panel.touch(p);
    }
    void mouseUp(const juce::MouseEvent &) override
    {
        if (q && !right)
            q->endChangeGesture();
        right = false;
    }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) override
    {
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
        else
            q->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, q->convertTo0to1(cur) + (float)d * 0.01f));
        q->endChangeGesture();
        if (p >= 0)
            panel.touch(p);
    }
    void mouseDoubleClick(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu() || !q || kind == KnobKind::plain)
            return;
        q->beginChangeGesture();
        q->setValueNotifyingHost(q->getDefaultValue());
        q->endChangeGesture();
    }

private:
    void turn(int n)
    {
        if (onTurn) {
            onTurn(n);
            return;
        }
        int cur = panel.proc.value(p);
        q->beginChangeGesture();
        setInt(q, juce::jlimit(PARAMS[p].lo, PARAMS[p].hi, cur + n));
        q->endChangeGesture();
        panel.touch(p);
    }
    Panel &panel;
    juce::RangedAudioParameter *q = nullptr;
    int p = -1;
    std::function<void(int)> onTurn;
    KnobKind kind;
    float shown = -1.0f, startY = 0.0f, acc = 0.0f, startV = 0.0f, bodyScale = 0.0f;
    bool right = false;
    juce::Image body;
};

/* -------------------------------------------------------------------------- a slide switch --- */
class Slide : public juce::Component, public Panel::Live
{
public:
    Slide(Panel &pn, int param) : panel(pn), p(param), q(pn.proc.param(param)), n(PARAMS[param].hi - PARAMS[param].lo + 1) {}
    void paint(juce::Graphics &g) override { drawSwitch(g, getLocalBounds().toFloat(), n, shown); }
    void poll() override
    {
        int v = panel.proc.value(p) - PARAMS[p].lo;
        if (std::abs(v - shown) > 1e-6f) {
            shown = v;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu()) {
            panel.proc.midiCc.showMenu(q->paramID, *this);
            return;
        }
        q->beginChangeGesture();
        place(e.position.y);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu())
            place(e.position.y);
    }
    void mouseUp(const juce::MouseEvent &e) override
    {
        if (!e.mods.isPopupMenu())
            q->endChangeGesture();
    }

private:
    void place(float y)
    {
        float step = n > 1 ? ((float)getHeight() - 20.0f) / (float)(n - 1) : 1.0f;
        int pos = juce::jlimit(0, n - 1, (int)std::lround(((float)getHeight() - 10.0f - y) / step));
        setInt(q, PARAMS[p].lo + pos);
        panel.touch(p);
    }
    Panel &panel;
    int p;
    juce::RangedAudioParameter *q;
    int n, shown = -1;
};

/* --------------------------------------------------------------------------------- a key --- */
class Key : public juce::Component, public Panel::Live, private juce::Timer
{
public:
    Key(Panel &pn, std::function<void()> press, std::function<bool()> on) : onPress(std::move(press)), isOn(std::move(on)), panel(pn)
    {
        setRepaintsOnMouseActivity(true);
    }
    std::function<void()> onPress;
    std::function<bool()> isOn;
    std::function<void(int)> onDrag;                /* (a chord voice: dragged up or down, its shift) */
    juce::String ccId;                              /* the parameter a right click maps a controller to (none: no menu) */
    int arrow = 0;                                  /* a triangle on its face: -1 left, 1 right */
    bool repeats = false;                           /* held: pressed again and again (PREV, NEXT) */
    void paint(juce::Graphics &g) override
    {
        auto face = getLocalBounds().toFloat().withSizeKeepingCentre(36.0f, 24.0f);
        drawButton(g, face, lit, down, isMouseOver());
        if (arrow != 0) {
            auto c = face.getCentre().translated(0.0f, down ? 0.0f : -0.8f);
            juce::Path t;
            t.addTriangle(c.x - 4.0f * (float)arrow, c.y - 6.0f, c.x - 4.0f * (float)arrow, c.y + 6.0f, c.x + 6.0f * (float)arrow, c.y);
            g.setColour(col::legend.withAlpha(0.9f));
            g.fillPath(t);
        }
    }
    void poll() override
    {
        bool l = isOn ? isOn() : false;
        if (l != lit) {
            lit = l;
            repaint();
        }
    }
    void mouseDown(const juce::MouseEvent &e) override
    {
        if (e.mods.isPopupMenu()) {
            if (ccId.isNotEmpty())
                panel.proc.midiCc.showMenu(ccId, *this);
            return;
        }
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
        int steps = (int)((startY - e.position.y) / 10.0f);
        if (steps != dragged) {
            onDrag(steps - dragged);
            dragged = steps;
        }
    }
    void mouseUp(const juce::MouseEvent &) override
    {
        if (!down)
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
    bool lit = false, down = false;
    int dragged = 0;
    float startY = 0.0f;
};

/* ------------------------------------------------------------------------------ a ribbon --- */
/* C1: the pitch bend, back to the middle when let go; C2: the modulation, back to nothing. Both go to the engine as
 * a keyboard's would (the pitch wheel, controller 1). */
class Ribbon : public juce::Component, public Panel::Live
{
public:
    Ribbon(Panel &pn, bool pitch) : panel(pn), isPitch(pitch) {}
    void paint(juce::Graphics &g) override { drawRibbon(g, getLocalBounds().toFloat().reduced(3.0f), value, touched, isPitch); }
    void poll() override {}
    void mouseDown(const juce::MouseEvent &e) override
    {
        touched = true;
        mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent &e) override
    {
        value = juce::jlimit(0.0f, 1.0f, 1.0f - (e.position.y - 3.0f) / juce::jmax(1.0f, (float)getHeight() - 6.0f));
        send();
        repaint();
    }
    void mouseUp(const juce::MouseEvent &) override
    {
        touched = false;
        value = isPitch ? 0.5f : 0.0f;
        send();
        repaint();
    }

private:
    void send()
    {
        auto m = isPitch ? juce::MidiMessage::pitchWheel(1, juce::jlimit(0, 16383, (int)std::lround(value * 16383.0f)))
                         : juce::MidiMessage::controllerEvent(1, 1, juce::jlimit(0, 127, (int)std::lround(value * 127.0f)));
        m.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
        panel.proc.uiMidi.addMessageToQueue(m);
    }
    Panel &panel;
    bool isPitch, touched = false;
    float value = isPitch ? 0.5f : 0.0f;
};

/* ------------------------------------------------------------------------- the keys' bank --- */
/* the bank the patch keys 1-8 play from, always in sight (the SH-01A shows it only on its display) */
class BankLabel : public juce::Component, public Panel::Live
{
public:
    explicit BankLabel(Panel &pn) : panel(pn) { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics &g) override
    {
        drawLegend(g, "BANK " + juce::String(shown + 1), getLocalBounds().toFloat(), 11.0f, juce::Justification::centredRight, col::orange);
    }
    void poll() override
    {
        if (panel.bank != shown) {
            shown = panel.bank;
            repaint();
        }
    }

private:
    Panel &panel;
    int shown = -1;
};

/* --------------------------------------------------------------------------------- the LCD --- */
class Lcd : public juce::Component
{
public:
    explicit Lcd(Panel &pn) : panel(pn) {}
    void paint(juce::Graphics &g) override { drawLcd(g, getLocalBounds().toFloat().reduced(8.0f), panel.lcdLine(0), panel.lcdLine(1)); }
    void mouseDown(const juce::MouseEvent &) override { panel.patchMenu(getScreenBounds()); }
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) override
    {
        int d = w.deltaY > 0 ? -1 : w.deltaY < 0 ? 1 : 0;
        if (d)
            panel.stepPatch(d);
    }

private:
    Panel &panel;
};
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
    build();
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

juce::String Panel::lcdLine(int row) const
{
    auto pad = [](juce::String a, const juce::String &b) {     /* a left, b right, in twenty characters */
        a = a.substring(0, juce::jmax(0, 19 - b.length()));
        return a + juce::String::repeatedString(" ", juce::jmax(1, 20 - a.length() - b.length())) + b;
    };
    if (row == 0) {
        juce::String name = proc.programName() + (proc.edited() ? "*" : "");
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
    juce::String right = juce::String(POLY_VOICES[proc.value(P_VOICES)]) + " VOICES";
    int kt = proc.keyTransNow.load();
    juce::String left = juce::String((int)std::lround(proc.bpmNow.load())) + " BPM";
    if (kt != 0)
        left << (kt > 0 ? "  KEY+" : "  KEY") << kt;
    return pad(left, right);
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
    m.addSectionHeader("FACTORY");
    for (int b = 0; b * 8 < NFACTORY; b++) {
        juce::PopupMenu sub;
        for (int i = b * 8; i < juce::jmin(NFACTORY, b * 8 + 8); i++)
            sub.addItem(i + 1, proc.getProgramName(i), true, i == cur);
        m.addSubMenu("BANK " + juce::String(b + 1), sub, true, nullptr, cur >= b * 8 && cur < b * 8 + 8);
    }
    m.addSectionHeader("YOUR PATCHES");
    for (int i = NFACTORY; i < proc.programCount(); i++)
        m.addItem(i + 1, proc.getProgramName(i), true, i == cur);
    if (proc.userPrograms.empty())
        m.addItem(-1, "(WRITE keeps the sound; IMPORT takes .PRM files)", false, false);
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
    enum { PANIC = 1000, KT_CLEAR };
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
    m.addSeparator();
    m.addItem(KT_CLEAR, "KEY TRANSPOSE: OFF", proc.keyTransNow.load() != 0);
    m.addItem(PANIC, "ALL NOTES OFF");
    juce::Component::SafePointer<Panel> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(screen).withMinimumWidth(240), [self](int r) {
        if (!self || r <= 0)
            return;
        if (r == PANIC)
            self->proc.command(Am01Processor::C_PANIC);
        else if (r == KT_CLEAR) {
            self->proc.command(Am01Processor::C_KEY_TRANSPOSE, 1);   /* (armed, then middle C: off) */
            juce::MidiMessage on = juce::MidiMessage::noteOn(1, 60, (juce::uint8)100), off = juce::MidiMessage::noteOff(1, 60);
            on.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
            off.setTimeStamp(on.getTimeStamp() + 0.001);
            self->proc.uiMidi.addMessageToQueue(on);
            self->proc.uiMidi.addMessageToQueue(off);
        } else {
            int p = r / 100 - 1, v = r % 100 - 1 + PARAMS[p].lo;
            self->proc.setValue(p, v);
            self->touch(p);
        }
    });
}

void Panel::writeDialog()
{
    auto *w = new juce::AlertWindow("WRITE", "Keep the sound as a patch of your own (an SH-01A .PRM file):",
                                    juce::MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel(&look);
    w->addTextEditor("name", proc.programName(), "Name");
    w->addButton("Write", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    pfio::addButtons(*w);   /* Folder, Import... */
    juce::Component::SafePointer<Panel> self(this);
    dialog = w;
    pdlg::showInside(*this, w);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, w](int r) {
                           if (self && pfio::handle(r, *self, Am01Processor::patchFolder(), ".PRM", "patch",
                                                    [self] { if (self) { self->proc.rescanUser(); self->repaint(); } }, true))
                               return;
                           if (self && r == 1) {
                               int k = pdlg::checked(self->proc.writeProgram(w->getTextEditorContents("name")), *self);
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
void Panel::frame(float x0, float y0, float x1, float y1, const juce::String &title) { frames.push_back({{x0, y0, x1 - x0, y1 - y0}, title}); }
void Panel::text(const juce::String &s, float cx, float cy, float size, float w)
{
    texts.push_back({s, juce::Rectangle<float>(w, size * 1.6f).withCentre({cx, cy}), size, juce::Justification::centred});
}

void Panel::fader(int p, float x, const juce::String &label, int icon)
{
    auto track = juce::Rectangle<float>(x - 24.0f, TRACK_T, 48.0f, TRACK_B - TRACK_T);
    slots.push_back(track);
    add<Fader>(*this, p)->setBounds(track.toNearestInt());
    if (icon >= 0)
        icons.push_back({juce::Rectangle<float>(20.0f, 12.0f).withCentre({x, TRACK_B + 18.0f}), icon});
    else
        text(label, x, TRACK_B + 18.0f, 12.0f, 60.0f);
}

void Panel::slide(int p, float x, float y0, float y1, const juce::StringArray &labelsTopDown, bool labelsAround)
{
    add<Slide>(*this, p)->setBounds(juce::Rectangle<float>(x - 13.0f, y0, 26.0f, y1 - y0).toNearestInt());
    const int n = labelsTopDown.size();
    const float step = n > 1 ? (y1 - y0 - 20.0f) / (float)(n - 1) : 0.0f;
    for (int i = 0; i < n; i++) {
        if (labelsAround)                          /* (two: one over the slot, one under it) */
            text(labelsTopDown[i], x, i == 0 ? y0 - 12.0f : y1 + 12.0f, 11.5f, 60.0f);
        else
            texts.push_back({labelsTopDown[i], juce::Rectangle<float>(x + 15.0f, y0 + 10.0f + step * (float)i - 9.0f, 80.0f, 18.0f), 11.0f,
                             juce::Justification::centredLeft});
    }
}

void Panel::stepped(int p, float cx, float cy, const juce::String &label, const juce::StringArray &labels, const int *iconsOf)
{
    const float size = 56.0f;
    add<Knob>(*this, proc.param(p), p, KnobKind::plain)->setBounds(juce::Rectangle<float>(size, size).withCentre({cx, cy}).toNearestInt());
    const int n = labels.size();
    for (int i = 0; i < n; i++) {
        float a = A0 + (A1 - A0) * (float)i / (float)(n - 1);
        auto at = juce::Point<float>(cx, cy).getPointOnCircumference(size * 0.5f + 13.0f, a);
        if (iconsOf)
            icons.push_back({juce::Rectangle<float>(16.0f, 10.0f).withCentre(at), iconsOf[i]});
        else
            text(labels[i], at.x, at.y, 10.5f, 40.0f);
    }
    text(label, cx, cy + size * 0.5f + 46.0f, 12.0f, 80.0f);
}

void Panel::pot(juce::RangedAudioParameter *param, int p, float cx, float cy, float size, const juce::String &label)
{
    auto kind = p >= 0 && PARAMS[p].lo < 0 ? KnobKind::bipolar : KnobKind::pot;
    add<Knob>(*this, param, p, kind)->setBounds(juce::Rectangle<float>(size, size).withCentre({cx, cy}).toNearestInt());
    text(label, cx, cy + size * 0.5f + 12.0f, 12.0f, 90.0f);
}

juce::Component *Panel::key(float cx, float cy, const juce::String &label, std::function<void()> press, std::function<bool()> lit)
{
    auto *k = add<Key>(*this, std::move(press), std::move(lit));
    k->setBounds(juce::Rectangle<float>(KEY_W, KEY_H).withCentre({cx, cy}).toNearestInt());
    if (label.isNotEmpty())
        text(label, cx, cy + 28.0f, 10.5f, 70.0f);
    return k;
}

void Panel::build()
{
    auto mapped = [](juce::Component *k, int p) { static_cast<Key *>(k)->ccId = PARAMS[p].id; };
    auto set = [this](int p, int v) { proc.setValue(p, v); touch(p); };
    auto toggle = [this, set](int p) { set(p, proc.value(p) ? 0 : 1); };
    auto is = [this](int p, int v) { return [this, p, v] { return proc.value(p) == v; }; };

    /* ---- the left block: the ribbons, BENDER, MOD, PORTAMENTO, TRANSPOSE ---- */
    text("C1", 116.0f, 116.0f, 13.0f, 40.0f);
    text("C2", 172.0f, 116.0f, 13.0f, 40.0f);
    add<Ribbon>(*this, true)->setBounds(93, 132, 46, 470);
    add<Ribbon>(*this, false)->setBounds(149, 132, 46, 470);
    text("PITCH", 116.0f, 620.0f, 11.0f, 56.0f);
    text("MOD", 172.0f, 620.0f, 11.0f, 56.0f);
    frame(212, 96, 332, 400, "BENDER");
    fader(P_BEND_VCO, 248.0f, "VCO");
    fader(P_BEND_VCF, 300.0f, "VCF");
    frame(342, 96, 436, 400, "MOD");
    fader(P_MOD_DEPTH, 389.0f, "LFO");
    frame(212, 420, 372, 640, "PORTAMENTO");
    pot(proc.param(P_PORTA_TIME), P_PORTA_TIME, 252.0f, 518.0f, 58.0f, "TIME");
    slide(P_PORTA_MODE, 314.0f, 466.0f, 590.0f, {"ON", "AUTO", "OFF"});
    frame(382, 420, 436, 640, "OCT");
    slide(P_OCTAVE, 400.0f, 466.0f, 590.0f, {"H", "M", "L"});

    /* ---- the synth panel ---- */
    frame(456, 96, 606, 400, "LFO");
    fader(P_LFO_RATE, 482.0f, "RATE");
    static const int lfoIcons[NLFOWAVE] = {1, 2, 0, 3, 4, 7};
    stepped(P_LFO_WAVE, 556.0f, 212.0f, "WAVE", {"", "", "", "", "", ""}, lfoIcons);
    frame(616, 96, 900, 400, "VCO");
    fader(P_VCO_MOD, 650.0f, "MOD");
    stepped(P_VCO_RANGE, 728.0f, 212.0f, "RANGE", {"64'", "32'", "16'", "8'", "4'", "2'"});
    fader(P_VCO_PW, 805.0f, "PW");
    slide(P_VCO_PWM_SRC, 845.0f, 150.0f, 270.0f, {"LFO", "MAN", "ENV"});
    frame(910, 96, 1180, 400, "SOURCE MIXER");
    fader(P_MIX_PULSE, 942.0f, "", 6);
    fader(P_MIX_SAW, 988.0f, "", 1);
    fader(P_MIX_SUB, 1034.0f, "SUB OSC");
    slide(P_MIX_SUB_TYPE, 1072.0f, 150.0f, 270.0f, {"-1 OCT", "-2 OCT", "-2 PW"});
    fader(P_MIX_NOISE, 1150.0f, "NOISE");
    frame(1190, 96, 1430, 400, "VCF");
    fader(P_VCF_FREQ, 1222.0f, "FREQ");
    fader(P_VCF_RES, 1268.0f, "RES");
    fader(P_VCF_ENV, 1314.0f, "ENV");
    fader(P_VCF_MOD, 1360.0f, "MOD");
    fader(P_VCF_KYBD, 1406.0f, "KYBD");
    frame(1440, 96, 1510, 400, "VCA");
    slide(P_VCA_MODE, 1475.0f, 172.0f, 252.0f, {"ENV", "GATE"}, true);
    frame(1520, 96, 1846, 400, "ENV");
    fader(P_ENV_A, 1552.0f, "A");
    fader(P_ENV_D, 1598.0f, "D");
    fader(P_ENV_S, 1644.0f, "S");
    fader(P_ENV_R, 1690.0f, "R");
    slide(P_ENV_TRIG, 1730.0f, 150.0f, 270.0f, {"GATE+TRIG", "LFO", "GATE"});

    /* ---- the bottom row ---- */
    lcd = add<Lcd>(*this);
    lcd->setBounds(468, 436, 386, 104);
    add<Knob>(*this, [this](int d) { stepPatch(d); })
        ->setBounds(juce::Rectangle<float>(58.0f, 58.0f).withCentre({902.0f, 480.0f}).toNearestInt());
    text("VALUE", 902.0f, 522.0f, 12.0f, 80.0f);
    pot(proc.param(P_TEMPO), P_TEMPO, 982.0f, 480.0f, 58.0f, "TEMPO");
    pot(proc.param(P_TUNE), P_TUNE, 1062.0f, 480.0f, 58.0f, "TUNE");

    frame(1104, 430, 1254, 534, "SEQUENCER");
    key(1144.0f, 474.0f, "LOAD", [this] {
            if (proc.loadingNow.load())
                proc.command(Am01Processor::C_LOAD, 0);
            else {
                proc.setValue(P_SEQ_PLAY, 0);
                proc.command(Am01Processor::C_LOAD, 1);
            }
        }, [this] { return proc.loadingNow.load(); });
    mapped(key(1214.0f, 474.0f, "PLAY", [toggle] { toggle(P_SEQ_PLAY); },
               [this] { return proc.value(P_SEQ_PLAY) != 0 && (proc.beatLed.load() || proc.seqLengthNow.load() == 0); }),
           P_SEQ_PLAY);

    frame(1264, 430, 1564, 534, "ARPEGGIO");
    const char *arpNames[] = {"DOWN", "U&D", "UP"};
    const int arpModes[] = {ARP_DOWN, ARP_UD, ARP_UP};
    for (int i = 0; i < 3; i++) {
        int mode = arpModes[i];
        mapped(key(1298.0f + 56.0f * (float)i, 474.0f, arpNames[i], [this, set, mode] { set(P_ARP, proc.value(P_ARP) == mode ? ARP_OFF : mode); },
                   is(P_ARP, mode)), P_ARP);
    }
    mapped(key(1468.0f, 474.0f, "2 OCT", [toggle] { toggle(P_ARP_RANGE); }, is(P_ARP_RANGE, 1)), P_ARP_RANGE);
    mapped(key(1526.0f, 474.0f, "SCALE", [this, set] { set(P_ARP_SCALE, (proc.value(P_ARP_SCALE) + 1) % NSCALE); }, [] { return false; }),
           P_ARP_SCALE);

    frame(1574, 430, 1724, 534, "");
    text("LEGATO", 1612.0f, 512.0f, 9.5f, 70.0f);
    text("REST", 1686.0f, 512.0f, 9.5f, 70.0f);
    mapped(key(1612.0f, 470.0f, "HOLD", [this, toggle] {
                   if (proc.loadingNow.load())
                       proc.command(Am01Processor::C_LEGATO);
                   else
                       toggle(P_HOLD);
               }, is(P_HOLD, 1)), P_HOLD);
    key(1686.0f, 470.0f, "KEY TRANS", [this] {
            if (proc.loadingNow.load())
                proc.command(Am01Processor::C_REST);
            else
                proc.command(Am01Processor::C_KEY_TRANSPOSE, proc.keyTransArmed.load() ? 0 : 1);
        }, [this] { return proc.keyTransArmed.load() ? proc.beatLed.load() : proc.keyTransNow.load() != 0; });
    pot(proc.apvts.getParameter("volume"), -1, 1790.0f, 478.0f, 66.0f, "VOLUME");

    /* the second row: PREV, NEXT, WRITE, IMPORT, MENU under the LCD; the assign mode, the chord voices, BANK and the
     * patch keys. PREV and NEXT go through every patch, across the banks and round (held: on and on), where the
     * SH-01A has a bank knob and eight keys */
    for (int d : {-1, 1}) {
        auto *k = static_cast<Key *>(key(d < 0 ? 498.0f : 556.0f, 590.0f, d < 0 ? "PREV" : "NEXT", [this, d] { stepPatch(d); },
                                         [] { return false; }));
        k->arrow = d;
        k->repeats = true;
    }
    key(650.0f, 590.0f, "WRITE", [this] { writeDialog(); }, [] { return false; });
    key(720.0f, 590.0f, "IMPORT", [this] { importPatches(); }, [] { return false; });
    auto *menuKey = static_cast<Key *>(key(806.0f, 590.0f, "MENU", {}, [] { return false; }));
    menuKey->onPress = [this, menuKey] { setupMenu(menuKey->getScreenBounds()); };

    frame(876, 552, 1132, 646, "ASSIGN");
    const char *assignNames[] = {"MONO", "UNISON", "POLY", "CHORD"};
    for (int i = 0; i < NASSIGN; i++)
        mapped(key(910.0f + 62.0f * (float)i, 590.0f, assignNames[i], [set, i] { set(P_ASSIGN, i); }, is(P_ASSIGN, i)), P_ASSIGN);
    frame(1142, 552, 1312, 646, "CHORD VOICE");
    for (int v = 0; v < 3; v++) {
        int sw = P_CHORD2 + 2 * v, shift = sw + 1;
        auto *k = static_cast<Key *>(key(1180.0f + 52.0f * (float)v, 590.0f, juce::String(v + 2), [toggle, sw] { toggle(sw); }, is(sw, 1)));
        mapped(k, sw);
        k->onDrag = [this, shift](int d) {           /* (dragged: the voice's key shift) */
            proc.setValue(shift, juce::jlimit(PARAMS[shift].lo, PARAMS[shift].hi, proc.value(shift) + d));
            touch(shift);
        };
    }
    frame(1322, 552, 1846, 646, "PATCH");
    key(1352.0f, 590.0f, "BANK -", [this] {
            bank = bank > 0 ? bank - 1 : (proc.programCount() - 1) / 8;
            message("BANK " + juce::String(bank + 1));
        }, [] { return false; });
    for (int i = 0; i < 8; i++)
        key(1404.0f + 52.0f * (float)i, 590.0f, juce::String(i + 1), [this, i] { gotoProgram(bank * 8 + i); },
            [this, i] { return proc.getCurrentProgram() == bank * 8 + i; });
    add<BankLabel>(*this)->setBounds(1716, 555, 122, 16);
    key(1820.0f, 590.0f, "BANK +", [this] {
            bank = bank < (proc.programCount() - 1) / 8 ? bank + 1 : 0;
            message("BANK " + juce::String(bank + 1));
        }, [] { return false; });
}

/* ------------------------------------------------------------------------------- painting --- */
void Panel::paintBackground(juce::Graphics &g, float sc)
{
    const float ear = 60.0f;
    drawPanelFace(g, {ear, 0.0f, (float)W - 2.0f * ear, (float)H}, sc);
    drawRackEar(g, {0.0f, 0.0f, ear, (float)H});
    drawRackEar(g, {(float)W - ear, 0.0f, ear, (float)H});
    drawLogo(g, {88.0f, 20.0f, 330.0f, 66.0f});
    for (auto &f : frames)
        drawSection(g, f.r, f.title);
    for (auto &s : slots)
        drawSliderSlot(g, s);
    for (auto &t : texts)
        drawLegend(g, t.s, t.r, t.size, t.j);
    g.setColour(col::legend);
    for (auto &ic : icons)
        drawWaveIcon(g, ic.r, ic.shape, 1.5f);
}

void Panel::paint(juce::Graphics &g)
{
    float sc = g.getInternalContext().getPhysicalPixelScaleFactor() * std::sqrt(std::abs(getTransform().getDeterminant()));
    if (background.isNull() || std::abs(sc - backgroundScale) > 0.01f) {
        backgroundScale = sc;
        background = juce::Image(juce::Image::RGB, juce::jmax(1, (int)std::ceil(W * sc)), juce::jmax(1, (int)std::ceil(H * sc)), true);
        juce::Graphics bg(background);
        bg.addTransform(juce::AffineTransform::scale(sc));
        paintBackground(bg, sc);
    }
    g.drawImage(background, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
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
        lcd->repaint();
    }
}

/* ============================================================================== the editor === */
Am01Editor::Am01Editor(Am01Processor &p) : AudioProcessorEditor(&p), proc(p), panel(p)
{
    addAndMakeVisible(panel);
    panel.setBounds(0, 0, Am01Panel::W, Am01Panel::H);
    const double W = Am01Panel::W, H = Am01Panel::H;
    /* the window: never larger than the screen it opens on; the first time as large as it comfortably allows, after
     * that as it was left (FAKE5's) */
    auto area = juce::Rectangle<int>(0, 0, 1920, 1080);
    if (auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        area = d->userArea;
    double fit = juce::jlimit(0.4, 1.6, juce::jmin((area.getWidth() - 40) / W, (area.getHeight() - 90) / H));
    const double keptScale = (double)proc.uiScale.load();
    const bool keptSet = proc.uiScaleSet;
    setResizable(true, true);
    setResizeLimits((int)(W * 0.4), (int)(H * 0.4), (int)(W * juce::jmax(0.5, fit)), (int)(H * juce::jmax(0.5, fit)));
    getConstrainer()->setFixedAspectRatio(W / H);
    double s = keptSet ? keptScale : winsize::last("OpenAM-01", juce::jmin(fit, 0.75));
    s = juce::jlimit(0.4, fit, s);
    sized = true;
    setSize((int)std::lround(W * s), (int)std::lround(H * s));
}

void Am01Editor::resized()
{
    float s = (float)getWidth() / (float)Am01Panel::W;
    panel.setTransform(juce::AffineTransform::scale(s));
    if (!sized)
        return;
    proc.uiScale = s;
    proc.uiScaleSet = true;
    winsize::remember("OpenAM-01", (double)s);
}
