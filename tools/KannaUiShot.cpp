// Renders the real Kanna editor (same sources as the plug-in) to PNG while feeding audio, and runs
// interaction tests on it, so the GUI can be checked without a DAW or a window.
// usage: KannaUiShot out_prefix [settle ms]
// exit code 0 = every check passed and every PNG was written (and read back)
// The tests compare geometry and order, not pixels (fonts and anti-aliasing differ between systems).
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "../Source/PluginEditor.h"
#include "../Source/PluginProcessor.h"
#include "DrawnText.h"

using namespace juce;
using namespace kanna;

static void say (const String& s) { std::cout << s.toStdString() << std::endl; }

#if JUCE_WINDOWS
std::vector<std::string> kannaToolArguments();   // tools/KannaToolArgs.cpp: the command line as UTF-8 (main()'s argv is in the system code page)
void* kannaLockFile (const char* utf8Path);      // ... and a file held so that nobody else can open it
void kannaUnlockFile (void*);
#endif

// the processor's clock in the reset() tests below: they move it on themselves
static uint32 testNowMs = 0;
static uint32 testClock() { return testNowMs; }

// The Mac's font is wider than the one the window is laid out with. Where this runs with Malgun Gothic, the texts are
// also tried with letters that much wider; on a Mac its own font is what is tried.
#if JUCE_MAC
static constexpr float kWiderFont = 1.0f;
#else
static constexpr float kWiderFont = 1.12f;
#endif

static Image snapshot (Component& c)
{
    return c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
}

// Writes the component as a PNG and reads the file back. False, with the reason in 'error', when that did not
// work (a folder that does not exist, no rights, a full disk); the caller counts it as a failed check.
static bool savePng (Component& c, const File& f, String& error)
{
    const auto img = snapshot (c);
    {
        FileOutputStream os (f);
        if (! os.openedOk())
        {
            error = "cannot open the file: " + os.getStatus().getErrorMessage().trim();
            return false;
        }
        os.setPosition (0);
        if (const auto r = os.truncate(); r.failed())
        {
            error = "cannot empty the old file: " + r.getErrorMessage().trim();
            return false;
        }
        PNGImageFormat png;
        const bool written = png.writeImageToStream (img, os);
        os.flush();
        if (! written || os.getStatus().failed())
        {
            error = "writing failed: " + (os.getStatus().failed() ? os.getStatus().getErrorMessage().trim() : String ("PNG encoder"));
            return false;
        }
    }
    const auto back = ImageFileFormat::loadFrom (f);
    if (back.getWidth() != img.getWidth() || back.getHeight() != img.getHeight())
    {
        error = "the file does not read back as a " + String (img.getWidth()) + "x" + String (img.getHeight()) + " image";
        return false;
    }
    return true;
}

// Voice-like test signal: harmonic source with a gliding pitch, syllable envelope, a little noise.
static AudioBuffer<float> makeSignal (double sr, double seconds)
{
    const int n = (int) (sr * seconds);
    AudioBuffer<float> b (2, n);
    double ph = 0.0;
    Random rng (7);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double f0 = 180.0 + 40.0 * std::sin (2.0 * MathConstants<double>::pi * 0.4 * t);
        ph += 2.0 * MathConstants<double>::pi * f0 / sr;
        double v = 0.0;
        for (int k = 1; k <= 40; ++k)
            v += std::sin (k * ph) / std::pow ((double) k, 0.8);
        const double syl = 0.6 + 0.4 * (0.5 * (1.0 - std::cos (2.0 * MathConstants<double>::pi * std::fmod (t, 0.5) / 0.5)));
        const float s = (float) (0.12 * v * syl) + 0.004f * (rng.nextFloat() - 0.5f);
        b.setSample (0, i, s);
        b.setSample (1, i, s * 0.9f);
    }
    return b;
}

struct GestureCounter : AudioProcessorParameter::Listener
{
    void parameterValueChanged (int, float) override {}
    void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    int begins = 0, ends = 0;
};

static void collectLabels (Component& c, Array<Label*>& out)
{
    for (auto* ch : c.getChildren())
    {
        if (auto* l = dynamic_cast<Label*> (ch))
            out.add (l);
        collectLabels (*ch, out);
    }
}

// A window that exists only in memory. Mouse events sent to it travel the whole way JUCE takes with a real
// window (which component is under the pointer, click counting, the mouse listeners of the parents), so the
// test also notices when the editor's own wiring is missing.
struct FakePeer : ComponentPeer
{
    explicit FakePeer (Component& c) : ComponentPeer (c, 0) {}
    void* getNativeHandle() const override                              { return nullptr; }
    void setVisible (bool) override                                     {}
    void setTitle (const String&) override                              {}
    void setBounds (const Rectangle<int>& b, bool) override             { bounds = b; }
    Rectangle<int> getBounds() const override                           { return bounds; }
    Point<float> localToGlobal (Point<float> p) override                { return p + bounds.getPosition().toFloat(); }
    Point<float> globalToLocal (Point<float> p) override                { return p - bounds.getPosition().toFloat(); }
    using ComponentPeer::localToGlobal;
    using ComponentPeer::globalToLocal;
    void setMinimised (bool) override                                   {}
    bool isMinimised() const override                                   { return false; }
    bool isShowing() const override                                     { return true; }
    void setFullScreen (bool) override                                  {}
    bool isFullScreen() const override                                  { return false; }
    void setIcon (const Image&) override                                {}
    bool contains (Point<int> p, bool) const override                   { return bounds.withZeroOrigin().contains (p); }
    OptionalBorderSize getFrameSizeIfPresent() const override           { return {}; }
    BorderSize<int> getFrameSize() const override                       { return {}; }
    bool setAlwaysOnTop (bool) override                                 { return true; }
    void toFront (bool) override                                        {}
    void toBehind (ComponentPeer*) override                             {}
    bool isFocused() const override                                     { return false; }
    void grabFocus() override                                           {}
    void repaint (const Rectangle<int>&) override                       { ++repaints; }
    void performAnyPendingRepaintsNow() override                        {}
    void setAlpha (float) override                                      {}
    StringArray getAvailableRenderingEngines() override                 { return { "none" }; }
    void textInputRequired (Point<int>, TextInputTarget&) override      {}
    Rectangle<int> bounds;
    int repaints = 0;                                                   // how often something in the window asked to be drawn again
};

struct Stage : Component
{
    ComponentPeer* createNewPeer (const DesktopWindowOptions&) override { return new FakePeer (*this); }
};

static int typedValueAndWheelTests();     // at the end of this file

int main ([[maybe_unused]] int argc, [[maybe_unused]] char* argv[])
{
    ScopedJuceInitialiser_GUI init;
    StringArray args;
   #if JUCE_WINDOWS
    for (const auto& s : kannaToolArguments())
        args.add (String::fromUTF8 (s.c_str()));
   #else
    for (int i = 0; i < argc; ++i)
        args.add (String::fromUTF8 (argv[i]));
   #endif
    if (args.size() < 2) { say ("usage: KannaUiShot out_prefix [settle ms]"); return 1; }
    const String prefix = args[1];

    // the settings the test saves go to a temp file, never to the user's real settings
    const File realSettings = ThemeManager::getSettingsFile();
    const bool realExisted = realSettings.existsAsFile();
    const Time realTime = realSettings.getLastModificationTime();
    say ("real settings file (not touched): " + realSettings.getFullPathName());
    const File testRoot = File::getSpecialLocation (File::tempDirectory)
                              .getChildFile ("KannaUiShot_" + String::toHexString (Random::getSystemRandom().nextInt64()));
    testRoot.createDirectory();
    ThemeManager::setSettingsFileForTesting (testRoot.getChildFile ("Kanna.settings"));
    // the screen of the machine that runs this test must not decide how large the windows are
    KannaAudioProcessorEditor::setScreenAreaForTesting ({ 0, 0, 10000, 10000 });

    const double sr = 48000.0;
    const int block = 512;
    auto signal = makeSignal (sr, 6.0);
    const int len = signal.getNumSamples();

    auto proc = std::make_unique<KannaAudioProcessor>();
    proc->setPlayConfigDetails (2, 2, sr, block);
    proc->prepareToPlay (sr, block);
    GestureCounter gestures;
    for (auto* p : proc->getParameters())
        p->addListener (&gestures);

    std::unique_ptr<AudioProcessorEditor> edOwner (proc->createEditor());
    auto* ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
    auto* view = &ed->getView();

    int audioPos = 0;
    auto runAudio = [&] (double seconds)
    {
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        const int total = (int) (seconds * sr);
        for (int done = 0; done < total; done += block)
        {
            if (audioPos + block > len) audioPos = 0;
            for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, signal, c, audioPos, block);
            proc->processBlock (buf, midi);
            audioPos += block;
            MessageManager::getInstance()->runDispatchLoopUntil (block * 1000 / (int) sr);   // the editor's timer runs in step
        }
    };
    // how long the message loop runs after each action; "KannaUiShot prefix 5" squeezes it to show that nothing
    // depends on timers having had time to fire (a slow or busy machine)
    const int settleMs = args.size() > 2 ? jmax (1, args[2].getIntValue()) : 60;
    auto settle = [&] { MessageManager::getInstance()->runDispatchLoopUntil (settleMs); view->runTimerNow(); };
    auto param = [&] (const String& id) { return proc->apvts.getParameter (id); };
    auto setP = [&] (const String& id, float v) { auto* p = param (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    auto get = [&] (const String& id) { auto* p = param (id); return p->convertFrom0to1 (p->getValue()); };

    int fails = 0;
    auto check = [&] (const String& what, float got, float want, float tol)
    {
        const bool ok = std::abs (got - want) <= tol;
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what + ": got " + String (got, 3) + ", want " + String (want, 3));
    };
    auto check1 = [&] (const String& what, bool ok) { check (what, ok ? 1.0f : 0.0f, 1.0f, 0.0f); };
    // a screenshot that could not be written counts as a failed check (and so sets the exit code)
    auto shot = [&] (const String& suffix)
    {
        const File f (prefix + suffix);
        String error;
        if (savePng (*ed, f, error))
            say ("wrote " + f.getFullPathName() + " (" + String (ed->getWidth()) + "x" + String (ed->getHeight()) + ")");
        else
        {
            ++fails;
            say ("  FAIL could not write " + f.getFullPathName() + ": " + error);
        }
    };
    auto sameColour = [] (Colour a, Colour b)
    {
        return std::abs ((int) a.getRed() - (int) b.getRed()) <= 2 && std::abs ((int) a.getGreen() - (int) b.getGreen()) <= 2
            && std::abs ((int) a.getBlue() - (int) b.getBlue()) <= 2;
    };

    auto src = Desktop::getInstance().getMainMouseSource();
    int64 clock = Time::currentTimeMillis();
    auto mk = [&] (Component& c, Point<float> pos, Point<float> down, int clicks, bool dragged, ModifierKeys mods)
    {
        const Time t (++clock);      // every event its own time
        return MouseEvent (src, pos, mods, MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation,
                           MouseInputSource::defaultRotation, MouseInputSource::defaultTiltX, MouseInputSource::defaultTiltY,
                           &c, &c, t, down, t, clicks, dragged);
    };
    const ModifierKeys left (ModifierKeys::leftButtonModifier);
    // The events go straight to the control and then to the editor's mouse listener, in the order JUCE
    // delivers a real event (the control first). Nothing here runs the message loop.
    auto dragRaw = [&] (Component& c, Point<float> a, Point<float> b, ModifierKeys mods)
    {
        c.mouseDown (mk (c, a, a, 1, false, mods));
        view->mouseDown (mk (c, a, a, 1, false, mods));
        for (int s = 1; s <= 8; ++s)
            c.mouseDrag (mk (c, a + (b - a) * ((float) s / 8.0f), a, 1, true, mods));
        c.mouseUp (mk (c, b, a, 1, true, mods));
        view->mouseUp (mk (c, b, a, 1, true, mods));
    };
    auto clickRaw = [&] (Component& c, Point<float> a, ModifierKeys mods, int clicks = 1)
    {
        c.mouseDown (mk (c, a, a, clicks, false, mods));
        view->mouseDown (mk (c, a, a, clicks, false, mods));
        c.mouseUp (mk (c, a, a, clicks, false, mods));
        view->mouseUp (mk (c, a, a, clicks, false, mods));
    };
    auto doubleClickRaw = [&] (Component& c, Point<float> a)
    {
        clickRaw (c, a, left, 1);
        clickRaw (c, a, left, 2);
        c.mouseDoubleClick (mk (c, a, a, 2, false, left));
        view->mouseDoubleClick (mk (c, a, a, 2, false, left));
    };
    // n clicks in quick succession on one spot, as JUCE delivers them: from the second on the click count is
    // 2, 3 ... and a mouseDoubleClick follows each mouse-up
    auto fastClicks = [&] (Component& c, Point<float> a, int n)
    {
        for (int k = 1; k <= n; ++k)
        {
            clickRaw (c, a, left, k);
            if (k >= 2)
            {
                c.mouseDoubleClick (mk (c, a, a, k, false, left));
                view->mouseDoubleClick (mk (c, a, a, k, false, left));
            }
        }
    };
    auto wheelRaw = [&] (Component& c, float delta, bool smooth = false, bool inertial = false)
    {
        MouseWheelDetails w;
        w.deltaX = 0.0f;
        w.deltaY = delta;
        w.isReversed = false;
        w.isSmooth = smooth;
        w.isInertial = inertial;
        const auto centre = c.getLocalBounds().toFloat().getCentre();
        c.mouseWheelMove (mk (c, centre, centre, 0, false, ModifierKeys()), w);
    };
    auto typeInto = [&] (ValueBox& v, const String& text)
    {
        v.showEditor();
        if (auto* te = v.getCurrentTextEditor())
            te->setText (text, false);
        v.hideEditor (false);       // what Enter does
    };
    auto centreOf = [] (Component& c) { return c.getLocalBounds().toFloat().getCentre(); };
    auto press = [&] (Button& b) { if (b.isEnabled() && b.onClick) b.onClick(); };
    auto deg = [] (float radians) { return radians * 180.0f / MathConstants<float>::pi; };
    // one notch of a mouse wheel, the size JUCE reports on this system
   #if JUCE_MAC
    const float notch = 10.0f / 256.0f;             // juce_NSViewComponentPeer_mac.mm: a wheel without precise deltas
   #else
    const float notch = 0.5f * 120.0f / 256.0f;     // juce_Windowing_windows.cpp: one notch (WHEEL_DELTA 120) = 0.234
   #endif

    say ("interaction tests (editor " + String (ed->getWidth()) + "x" + String (ed->getHeight()) + ", settle " + String (settleMs) + " ms):");

    // ================================================================ U14 nothing is redrawn at rest; the first open
    {
        settle();
        check1 ("V1 first open, nothing saved: the Simple view, its half of the switch lit",
                view->getShownView() == ViewId::Simple && view->simpleButton.getToggleState() && ! view->fullButton.getToggleState());
        check1 ("first open: the hint bar says what the plug-in does", view->hintLabel.getText() == MainView::defaultHint (ViewId::Simple));
        shot ("_first_open.png");
        for (auto v : { ViewId::Simple, ViewId::Full })
        {
            if (v == ViewId::Full)
                press (view->fullButton);
            check1 ("V1 the switch: " + String (viewName (v)), view->getShownView() == v && view->simpleButton.getToggleState() == (v == ViewId::Simple)
                                                                    && view->fullButton.getToggleState() == (v == ViewId::Full));
            for (int k = 0; k < 5; ++k)
                view->runTimerNow();
            const int before = getRedrawCount();
            for (int k = 0; k < 100; ++k)
            {
                MessageManager::getInstance()->runDispatchLoopUntil (1);
                view->runTimerNow();
            }
            check ("U14 " + String (viewName (v)) + ", no audio, no cut: redraws of moving parts in 100 timer ticks", (float) (getRedrawCount() - before), 0.0f, 0.0f);
        }
        // from here on the Full view (V2 ... below test the Simple one)
        check1 ("first open: Sakura theme", currentTheme() == ThemeId::Sakura);
        check1 ("first open: Undo and Redo greyed out", ! view->undoButton.isEnabled() && ! view->redoButton.isEnabled());
        check1 ("Full: default hint in the hint bar", view->hintLabel.getText() == MainView::defaultHint (ViewId::Full));
        check1 ("version in the hint bar", view->versionLabel.getText() == "Kanna " JucePlugin_VersionString);
        // nothing in the window keeps the keyboard after a click (Enter would press a button instead of reaching the host)
        int keep = 0;
        for (auto* c : view->getChildren())
            if (c->getWantsKeyboardFocus())
                ++keep;
        check ("no button, knob, lever or value box wants the keyboard focus", (float) keep, 0.0f, 0.0f);
        for (int b = 0; b < kNumBands; ++b)
            check ("first open: lamp " + String (b) + " off", view->module (b).lamp.getBrightness(), 0.0f, 0.0f);
    }
    for (int b = 0; b < kNumBands; ++b)
        view->module (b).selector.setAnimationForTesting (false);

    // ================================================================ U3 / U4 the CUT knob and its scale
    {
        auto& m = view->low;
        const float start = 225.0f;      // 7 o'clock, in degrees clockwise from 12
        setP (pid::lowCut, 0.0f);   settle();
        check ("U3 CUT 0 dB: pointer at 7 o'clock (deg)", deg (m.cut.getPointerAngle()), start, 0.5f);
        setP (pid::lowCut, 12.0f);  settle();
        check ("U3 CUT 12 dB: pointer at 5 o'clock (deg)", deg (m.cut.getPointerAngle()), start + 270.0f, 0.5f);
        setP (pid::lowCut, 4.0f);   settle();
        check ("U3 CUT 4 dB: pointer at 12 o'clock (deg)", deg (m.cut.getPointerAngle()), 360.0f, 0.5f);
        doubleClickRaw (m.cut, centreOf (m.cut));
        check ("U3 double-click = 0 dB", get (pid::lowCut), 0.0f, 0.0f);
        typeInto (m.value, "6");
        check ("U3 typed 6 = 6 dB of cut", get (pid::lowCut), 6.0f, 0.001f);
        check1 ("U3 ... shown as -6.0 dB", m.value.getText() == "-6.0 dB");
        typeInto (m.value, "-3.5");
        check ("U3 typed -3.5 = 3.5 dB of cut", get (pid::lowCut), 3.5f, 0.001f);
        typeInto (m.value, "0");
        check1 ("U3 0 dB is shown as 0.0 dB", m.value.getText() == "0.0 dB");
        typeInto (view->harmValue, "150");
        check ("typed Harmonics 150", get (pid::harm), 150.0f, 0.01f);
        check1 ("  shown as 150 %", view->harmValue.getText() == "150 %");
        typeInto (view->outputValue, "1.5");
        check ("typed Output 1.5", get (pid::output), 1.5f, 0.001f);
        check1 ("  shown as +1.5 dB", view->outputValue.getText() == "+1.5 dB");
        // something that is not a number changes nothing
        for (const char* junk : { "", "abc", " ", "-", "dB" })
        {
            typeInto (view->harmValue, junk);
            check ("typed \"" + String (junk) + "\" into Harmonics: still 150", get (pid::harm), 150.0f, 0.01f);
            check1 ("  and the box shows the value again", view->harmValue.getText() == "150 %");
        }
        setP (pid::lowCut, 5.0f);
        typeInto (m.value, "");
        check ("an emptied CUT box changes nothing", get (pid::lowCut), 5.0f, 0.001f);
        typeInto (m.value, "x");
        check ("a letter in the CUT box changes nothing", get (pid::lowCut), 5.0f, 0.001f);
        check1 ("  and the box shows -5.0 dB again", m.value.getText() == "-5.0 dB");
        typeInto (m.value, "0 dB");
        check ("typed 0 dB is still a value", get (pid::lowCut), 0.0f, 0.0f);
        // a comma is a decimal point; the minus sign of a text editor is one too
        typeInto (m.value, "3,5");
        check ("typed 3,5 into LOW CUT = 3.5 dB", get (pid::lowCut), 3.5f, 0.001f);
        typeInto (view->outputValue, "-0,5");
        check ("typed -0,5 into OUTPUT = -0.5 dB", get (pid::output), -0.5f, 0.001f);
        typeInto (view->outputValue, String::charToString ((juce_wchar) 0x2212) + "3.5 dB");
        check ("typed U+2212 3.5 dB into OUTPUT = -3.5 dB", get (pid::output), -3.5f, 0.001f);
        typeInto (view->harmValue, "50,5");
        check ("typed 50,5 into HARMONICS = 50.5 %", get (pid::harm), 50.5f, 0.01f);
        typeInto (m.boostValue, "1,5");
        check ("typed 1,5 into LOW BOOST = 1.5 dB", get (pid::lowBoost), 1.5f, 0.001f);
        setP (pid::lowBoost, 0.0f);
        // automation moves the parameter while a value for it is being typed: the box stays open and the typed value counts
        m.value.showEditor();
        if (auto* te = m.value.getCurrentTextEditor())
            te->setText ("4.2", false);
        setP (pid::lowCut, 9.0f);
        settle();
        check1 ("LOW CUT moved by the host while a value is typed: the text box stays",
                m.value.isBeingEdited() && m.value.getCurrentTextEditor()->getText() == "4.2");
        m.value.hideEditor (false);
        check ("  ... Enter: the typed value", get (pid::lowCut), 4.2f, 0.001f);
        check1 ("  ... in the box", m.value.getText() == "-4.2 dB");
        m.value.showEditor();
        if (auto* te = m.value.getCurrentTextEditor())
            te->setText ("1", false);
        setP (pid::lowCut, 8.0f);
        m.value.hideEditor (true);       // what Esc does
        settle();
        check ("  ... Esc: the host's value stays", get (pid::lowCut), 8.0f, 0.001f);
        check1 ("  ... and is shown", m.value.getText() == "-8.0 dB");
        setP (pid::lowCut, 0.0f);
        doubleClickRaw (view->harmKnob, centreOf (view->harmKnob));
        doubleClickRaw (view->outputKnob, centreOf (view->outputKnob));
        check ("double-click HARMONICS = 100 %", get (pid::harm), 100.0f, 0.0f);
        check ("double-click OUTPUT = 0 dB", get (pid::output), 0.0f, 0.0f);
        check ("OUTPUT 0 dB: pointer at 12 o'clock (deg)", deg (view->outputKnob.getPointerAngle()), 360.0f, 0.5f);

        const float want[] = { 0.0f, 56.3f, 87.2f, 112.6f, 135.0f, 174.4f, 209.0f, 240.7f, 270.0f };
        float worst = 0.0f;
        for (int k = 0; k < 9; ++k)
            worst = jmax (worst, std::abs (deg (cutAngle ((float) kCutNumbers[k])) - start - want[k]));
        check ("U4 the nine engraved numbers sit at the taper's angles (worst error, deg)", worst, 0.0f, 0.5f);
        settle();
    }

    // ================================================================ U15 the BOOST knob and its scale (as the CUT knob)
    {
        const float start = 225.0f;
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& m = view->module (b);
            const auto& id = boostId (b);
            const String name (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH");
            setP (id, 0.0f);   settle();
            check ("U15 " + name + " BOOST 0 dB: pointer at 7 o'clock (deg)", deg (m.boost.getPointerAngle()), start, 0.5f);
            check1 ("  shown as 0.0 dB", m.boostValue.getText() == "0.0 dB");
            setP (id, 6.0f);   settle();
            check ("U15 " + name + " BOOST 6 dB: pointer at 5 o'clock (deg)", deg (m.boost.getPointerAngle()), start + 270.0f, 0.5f);
            setP (id, 2.0f);   settle();
            check ("U15 " + name + " BOOST 2 dB: pointer at 12 o'clock (deg)", deg (m.boost.getPointerAngle()), 360.0f, 0.5f);
            check1 ("  shown as +2.0 dB", m.boostValue.getText() == "+2.0 dB");
            doubleClickRaw (m.boost, centreOf (m.boost));
            check ("U15 " + name + " BOOST double-click = 0 dB", get (id), 0.0f, 0.0f);
        }
        auto& m = view->low;
        typeInto (m.boostValue, "3.5");
        check ("U15 typed 3.5 = 3.5 dB of boost", get (pid::lowBoost), 3.5f, 0.001f);
        check1 ("U15 ... shown as +3.5 dB", m.boostValue.getText() == "+3.5 dB");
        typeInto (m.boostValue, "+2");
        check ("U15 typed +2 = 2 dB", get (pid::lowBoost), 2.0f, 0.001f);
        typeInto (m.boostValue, "-1.5");
        check ("U15 typed -1.5 = 1.5 dB (the amount, as in the CUT box)", get (pid::lowBoost), 1.5f, 0.001f);
        typeInto (m.boostValue, "9");
        check ("U15 typed 9 = the top, 6 dB", get (pid::lowBoost), 6.0f, 0.0f);
        check1 ("U15 ... shown as +6.0 dB", m.boostValue.getText() == "+6.0 dB");
        typeInto (m.boostValue, "2.5 dB");
        for (const char* junk : { "", "abc", "-", "dB" })
        {
            typeInto (m.boostValue, junk);
            check ("U15 typed \"" + String (junk) + "\" into BOOST: still 2.5 dB", get (pid::lowBoost), 2.5f, 0.001f);
        }
        check1 ("U15 ... and the box shows +2.5 dB again", m.boostValue.getText() == "+2.5 dB");
        typeInto (m.boostValue, "0");
        check1 ("U15 0 dB is shown as 0.0 dB", m.boostValue.getText() == "0.0 dB");

        // the scale: a line every half dB where the CUT scale has twice that cut, numbers 0 ... 6 around the knob
        float worst = 0.0f;
        for (int half = 0; half <= 12; ++half)
            worst = jmax (worst, std::abs (deg (boostAngle (0.5f * (float) half)) - deg (cutAngle ((float) half))));
        check ("U15 the BOOST scale: each half dB at the angle of twice that cut on the CUT scale (worst error, deg)", worst, 0.0f, 0.01f);
        const float want[] = { 0.0f, 87.2f, 135.0f, 174.4f, 209.0f, 240.7f, 270.0f };
        worst = 0.0f;
        for (int k = 0; k < 7; ++k)
            worst = jmax (worst, std::abs (deg (boostAngle ((float) kBoostNumbers[k])) - start - want[k]));
        check ("U15 the seven BOOST numbers sit at the taper's angles (worst error, deg)", worst, 0.0f, 0.5f);
        (void) snapshot (*ed);       // draws the panel: its lettering is logged
        int found = 0, captions = 0;
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto c = view->module (b).boost.getBounds().toFloat().getCentre();
            const auto box = view->module (b).boostValue.getBounds().toFloat();
            for (int db : kBoostNumbers)
                for (const auto& r : engraveLog())
                    if (r.text == String (db)
                        && r.ink.getCentre().getDistanceFrom (c + Point<float> (std::sin (boostAngle ((float) db)), -std::cos (boostAngle ((float) db))) * geo::kSmallNumberRadius) < 1.0f)
                    {
                        ++found;
                        break;
                    }
            for (const auto& r : engraveLog())
                if (r.text == "BOOST dB" && std::abs (r.ink.getCentreX() - box.getCentreX()) < 1.0f && r.ink.getY() >= box.getBottom())
                    ++captions;
        }
        check ("U15 the numbers 0 ... 6 are engraved around each BOOST knob (21 of 21)", (float) found, 21.0f, 0.0f);
        check ("U15 \"BOOST dB\" under each BOOST value box", (float) captions, 3.0f, 0.0f);

        // drag, Ctrl (Mac: Cmd) + drag and a wheel notch turn the BOOST knob as far as they turn the CUT knob
        auto prop = [] (PointerKnob& k) { return (float) k.valueToProportionOfLength (k.getValue()); };
        auto turn = [&] (PointerKnob& k, const String& id, int how)      // 0 drag, 1 fine drag, 2 wheel notch
        {
            auto* q = param (id);
            q->setValueNotifyingHost (0.25f);
            settle();
            const float p0 = prop (k);
            const auto c = centreOf (k);
            if (how == 2)
            {
                clock += 1000;
                wheelRaw (k, notch);
            }
            else
            {
                dragRaw (k, c, c + Point<float> (0.0f, -40.0f),
                         how == 0 ? left : ModifierKeys (ModifierKeys::leftButtonModifier | ModifierKeys::commandModifier));
            }
            return prop (k) - p0;
        };
        float moved[2][3];
        for (int k = 0; k < 2; ++k)
            for (int how = 0; how < 3; ++how)
                moved[k][how] = turn (k == 0 ? view->mid.cut : view->mid.boost, k == 0 ? pid::midCut : pid::midBoost, how);
        say ("    from a quarter of the travel, CUT / BOOST: drag 40 px " + String (moved[0][0], 4) + " / " + String (moved[1][0], 4)
             + ", Ctrl + drag 40 px " + String (moved[0][1], 4) + " / " + String (moved[1][1], 4)
             + ", one wheel notch " + String (moved[0][2], 4) + " / " + String (moved[1][2], 4) + " of the travel");
        check ("U15 a 40 px drag turns BOOST as far as CUT (of the travel)", moved[1][0], moved[0][0], 0.003f);
        check ("U15 ... 40 / 250 of the travel", moved[1][0], 40.0f / 250.0f, 0.003f);
        for (int k = 0; k < 2; ++k)
            check ("U15 Ctrl + drag 40 px on " + String (k == 0 ? "CUT" : "BOOST") + ": a tenth of that", moved[k][1], 40.0f / 2500.0f, 0.002f);
        // ... however the mouse delivers it, and with the key pressed in the middle of a drag: slower from there on, no jump
        const ModifierKeys fine (ModifierKeys::leftButtonModifier | ModifierKeys::commandModifier);
        for (int k = 0; k < 2; ++k)
        {
            auto& kn = k == 0 ? view->mid.cut : view->mid.boost;
            const String name (k == 0 ? "CUT" : "BOOST");
            auto pixelByPixel = [&] (int fineFrom)
            {
                param (k == 0 ? pid::midCut : pid::midBoost)->setValueNotifyingHost (0.25f);
                settle();
                const auto a = centreOf (kn);
                const float p0 = prop (kn);
                float last = p0, largest = 0.0f;
                kn.mouseDown (mk (kn, a, a, 1, false, fineFrom == 0 ? fine : left));
                for (int j = 1; j <= 40; ++j)
                {
                    kn.mouseDrag (mk (kn, a + Point<float> (0.0f, (float) -j), a, 1, true, j > fineFrom ? fine : left));
                    largest = jmax (largest, std::abs (prop (kn) - last));
                    last = prop (kn);
                }
                kn.mouseUp (mk (kn, a + Point<float> (0.0f, -40.0f), a, 1, true, left));
                return std::pair<float, float> { prop (kn) - p0, largest };
            };
            check ("U15 " + name + ": Ctrl + drag in 40 events of one pixel: the same", pixelByPixel (0).first, 40.0f / 2500.0f, 0.002f);
            const auto mid = pixelByPixel (20);
            check ("U15 " + name + ": 20 px, then 20 px with Ctrl pressed", mid.first, 20.0f / 250.0f + 20.0f / 2500.0f, 0.003f);
            check1 ("U15 " + name + ": ... without a jump (largest step " + String (mid.second, 4) + ")", mid.second <= 0.007f);
        }
        // far past the end stop, then Ctrl: the knob comes back at once, not after ten times the way past it
        {
            auto& kn = view->mid.cut;
            param (pid::midCut)->setValueNotifyingHost (0.25f);
            settle();
            const auto a = centreOf (kn);
            kn.mouseDown (mk (kn, a, a, 1, false, left));
            kn.mouseDrag (mk (kn, a + Point<float> (0.0f, -400.0f), a, 1, true, left));
            check ("U15 a drag of 400 px: at the end", prop (kn), 1.0f, 0.0f);
            kn.mouseDrag (mk (kn, a + Point<float> (0.0f, -360.0f), a, 1, true, fine));
            check ("U15 ... 40 px back with Ctrl: a tenth of 40 px below it", prop (kn), 1.0f - 40.0f / 2500.0f, 0.002f);
            kn.mouseUp (mk (kn, a + Point<float> (0.0f, -360.0f), a, 1, true, fine));
        }
        check ("U15 one wheel notch turns BOOST as far as CUT", moved[1][2], moved[0][2], 0.003f);
        setP (pid::midCut, 0.0f);
        setP (pid::midBoost, 0.0f);
        setP (pid::lowBoost, 0.0f);
        settle();
    }

    // ================================================================ U5 / U6 selectors and curve glyphs
    {
        auto& s = view->low.selector;
        for (int i : { 2, 0, 1 })
        {
            clickRaw (s, s.numberCentre (i), left);
            check ("U5 LOW: click the number " + selectorText (Low, i), get (pid::lowFreq), (float) i, 0.0f);
            check ("  pointer at its stop (deg)", s.getShownAngleDeg(), selectorAngleDeg (3, i), 0.01f);
        }
        clickRaw (s, s.knobCentre(), left);
        check ("U5 click the knob: next position", get (pid::lowFreq), 2.0f, 0.0f);
        clickRaw (s, s.knobCentre(), left);
        check ("U5 ... and round to the first", get (pid::lowFreq), 0.0f, 0.0f);
        clickRaw (s, s.knobCentre(), ModifierKeys (ModifierKeys::leftButtonModifier | ModifierKeys::shiftModifier));
        check ("U5 Shift-click: the other way (to the last)", get (pid::lowFreq), 2.0f, 0.0f);
        clickRaw (s, s.knobCentre(), ModifierKeys (ModifierKeys::leftButtonModifier | ModifierKeys::shiftModifier));
        check ("U5 Shift-click again", get (pid::lowFreq), 1.0f, 0.0f);
        dragRaw (s, s.knobCentre(), s.knobCentre() + Point<float> (0.0f, -StepSelector::kDragPixelsPerStep), left);
        check ("U5 drag up 24 px: one position up", get (pid::lowFreq), 2.0f, 0.0f);
        dragRaw (s, s.knobCentre(), s.knobCentre() + Point<float> (0.0f, 2.0f * StepSelector::kDragPixelsPerStep), left);
        check ("U5 drag down 48 px: two positions down", get (pid::lowFreq), 0.0f, 0.0f);
        wheelRaw (s, 0.5f);
        check ("U5 wheel up: one position up", get (pid::lowFreq), 1.0f, 0.0f);
        wheelRaw (s, -0.5f);
        check ("U5 wheel down: one position down", get (pid::lowFreq), 0.0f, 0.0f);

        // clicking quickly: every click counts (JUCE reports the second one as a double-click)
        fastClicks (s, s.knobCentre(), 2);
        check ("U5 two quick clicks on the knob: two positions on (400 Hz)", get (pid::lowFreq), 2.0f, 0.0f);
        fastClicks (s, s.knobCentre(), 3);
        check ("U5 three quick clicks: three on, round to 400 Hz", get (pid::lowFreq), 2.0f, 0.0f);
        fastClicks (s, s.knobCentre(), 4);
        check ("U5 four quick clicks: 60 Hz", get (pid::lowFreq), 0.0f, 0.0f);
        fastClicks (s, s.numberCentre (2), 2);
        check ("U5 a number double-clicked: that number (400 Hz)", get (pid::lowFreq), 2.0f, 0.0f);
        fastClicks (s, s.numberCentre (1), 2);
        check ("U5 ... 250 double-clicked: 250 Hz", get (pid::lowFreq), 1.0f, 0.0f);
        clickRaw (s, s.numberCentre (0), left);

        // a trackpad sends one swipe as many small steps and goes on after the fingers lift: one swipe = one position
        clock += 1000;
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, 0.01f, true);
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, 0.01f, true, true);        // the coasting after the swipe
        check ("U5 one trackpad swipe (40 small steps + coasting): one position, not to the end", get (pid::lowFreq), 1.0f, 0.0f);
        clock += 1000;
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, 0.01f, true);
        check ("U5 a second swipe: the next position", get (pid::lowFreq), 2.0f, 0.0f);
        clock += 1000;
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, -0.01f, true);
        check ("U5 a swipe the other way: one back", get (pid::lowFreq), 1.0f, 0.0f);
        for (int k = 0; k < 20; ++k)
            wheelRaw (s, -0.01f, true, true);       // still coasting ...
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, -0.01f, true);             // ... when the fingers come down for the next swipe
        check ("U5 a swipe started while the last one still coasts: one more back", get (pid::lowFreq), 0.0f, 0.0f);
        clock += 1000;
        for (int k = 0; k < 40; ++k)
            wheelRaw (s, 0.01f, true);
        check ("U5 and forward again", get (pid::lowFreq), 1.0f, 0.0f);
       #if ! JUCE_MAC
        clock += 1000;
        for (int k = 0; k < 30; ++k)
            wheelRaw (s, 0.05f);                    // a precision touchpad on Windows: fractions of a notch, not marked smooth
        check ("U5 fractions of a wheel notch in a run: one position", get (pid::lowFreq), 2.0f, 0.0f);
        clock += 1000;
        for (int k = 0; k < 30; ++k)
            wheelRaw (s, -0.05f);
        check ("U5 ... and one back", get (pid::lowFreq), 1.0f, 0.0f);
       #endif
        clock += 1000;
        for (int k = 0; k < 3; ++k)
            wheelRaw (s, 0.002f, true);
        check ("U5 a touch too small to be a swipe: nothing", get (pid::lowFreq), 1.0f, 0.0f);
        clock += 1000;
        wheelRaw (s, 0.01f, true, true);
        check ("U5 coasting that arrives from a scroll elsewhere: nothing", get (pid::lowFreq), 1.0f, 0.0f);
        clock += 1000;
        wheelRaw (s, -0.5f);
        check ("U5 a mouse wheel notch after that: one position", get (pid::lowFreq), 0.0f, 0.0f);

        // a notch of the size this system reports (the 0.5 above is bigger than either): two quick notches = two positions
        clock += 1000;
        wheelRaw (s, notch);
        clock += 30;
        wheelRaw (s, notch);
        check ("U5 two quick wheel notches of " + String (notch, 4) + ": two positions (400 Hz)", get (pid::lowFreq), 2.0f, 0.0f);
        clock += 30;
        wheelRaw (s, -notch);
        clock += 30;
        wheelRaw (s, -notch);
        check ("U5 ... and two back (60 Hz)", get (pid::lowFreq), 0.0f, 0.0f);
       #if ! JUCE_MAC
        // a fast flick on a touchpad: fractions of a notch with a few steps of a whole notch or more in the middle
        clock += 1000;
        for (const float d : { 0.03f, 0.05f, 0.08f, 0.25f, 0.35f, 0.3f, 0.12f, 0.05f, 0.02f })
            wheelRaw (s, d);
        check ("U5 a touchpad flick with notch-sized steps in it: still one position", get (pid::lowFreq), 1.0f, 0.0f);
        clock += 1000;
        for (const float d : { -0.03f, -0.05f, -0.08f, -0.25f, -0.35f, -0.3f, -0.12f, -0.05f, -0.02f })
            wheelRaw (s, d);
        check ("U5 ... and one back", get (pid::lowFreq), 0.0f, 0.0f);
       #endif

        auto& h = view->high.selector;
        check ("U5 HIGH has two positions", (float) h.getNumPositions(), 2.0f, 0.0f);
        clickRaw (h, h.numberCentre (0), left);
        check ("U5 HIGH: click 5k", get (pid::highFreq), 0.0f, 0.0f);
        check ("  pointer at -35 deg", h.getShownAngleDeg(), -35.0f, 0.01f);
        clickRaw (h, h.knobCentre(), left);
        check ("U5 HIGH: click the knob -> 10k", get (pid::highFreq), 1.0f, 0.0f);
        check ("  pointer at +35 deg", h.getShownAngleDeg(), 35.0f, 0.01f);
        clickRaw (h, h.knobCentre(), left);
        check ("U5 HIGH: and round to 5k", get (pid::highFreq), 0.0f, 0.0f);
        fastClicks (h, h.knobCentre(), 2);
        check ("U5 HIGH: two quick clicks = there and back (5k)", get (pid::highFreq), 0.0f, 0.0f);
        clickRaw (h, h.numberCentre (1), left);
        check ("U5 HIGH: click 10k", get (pid::highFreq), 1.0f, 0.0f);

        check ("U6 LOW 60: shelf glyph", (float) view->low.glyph.getKind(), kLow60IsShelf ? 0.0f : 1.0f, 0.0f);
        setP (pid::lowFreq, 1.0f);
        check ("U6 LOW 250: bell glyph", (float) view->low.glyph.getKind(), 1.0f, 0.0f);
        setP (pid::lowFreq, 2.0f);
        check ("U6 LOW 400: bell glyph", (float) view->low.glyph.getKind(), 1.0f, 0.0f);
        check ("U6 MID: bell glyph", (float) view->mid.glyph.getKind(), 1.0f, 0.0f);
        check ("U6 HIGH: high-shelf glyph", (float) view->high.glyph.getKind(), 2.0f, 0.0f);
        setP (pid::lowFreq, 0.0f);
        settle();
    }

    // ================================================================ U7 lamps, U8 meter
    {
        check ("U7 lamp: no cut, no harmonics = off", JewelLamp::targetFor (0.0f, -120.0f, false), 0.0f, 0.0f);
        check ("U7 lamp: 6 dB cut, no signal = dim (0.12)", JewelLamp::targetFor (6.0f, -120.0f, false), 0.12f, 1.0e-6f);
        check ("U7 lamp: 6 dB cut, harmonics at -30 dBFS = full", JewelLamp::targetFor (6.0f, -30.0f, false), 1.0f, 1.0e-6f);
        check ("U7 lamp: bypassed = off", JewelLamp::targetFor (6.0f, -30.0f, true), 0.0f, 0.0f);
        auto& lamp = view->mid.lamp;
        float lum[3];
        const float levels[3] = { 0.0f, 0.12f, 1.0f };
        for (int k = 0; k < 3; ++k)
        {
            lamp.setBrightnessForTesting (levels[k]);
            const auto img = snapshot (lamp);
            const auto c = img.getPixelAt (img.getWidth() / 2, img.getHeight() / 2 + 2);
            lum[k] = c.getPerceivedBrightness();
        }
        lamp.setBrightnessForTesting (0.0f);
        say ("    lens brightness off / dim / full: " + String (lum[0], 3) + " / " + String (lum[1], 3) + " / " + String (lum[2], 3));
        check1 ("U7 the lens is drawn brighter in that order", lum[0] < lum[1] && lum[1] < lum[2]);

        check ("U8 needle at -60 dB (deg)", NeedleMeter::angleFor (NeedleMeter::proportionFor (-80.0f, -20.0f, false)), -48.0f, 0.01f);
        check ("U8 needle at -40 dB (deg)", NeedleMeter::angleFor (NeedleMeter::proportionFor (-60.0f, -20.0f, false)), 0.0f, 0.01f);
        check ("U8 needle at -20 dB (deg)", NeedleMeter::angleFor (NeedleMeter::proportionFor (-40.0f, -20.0f, false)), 48.0f, 0.01f);
        check ("U8 output under -70 dBFS: needle at rest (deg)", NeedleMeter::angleFor (NeedleMeter::proportionFor (-75.0f, -71.0f, false)), -48.0f, 0.01f);
        check ("U8 bypassed: needle at rest (deg)", NeedleMeter::angleFor (NeedleMeter::proportionFor (-40.0f, -20.0f, true)), -48.0f, 0.01f);
        // the 1 % mark of the lower scale is where -40 dB is on the upper one: the middle
        const float onePercentDb = 20.0f * std::log10 (1.0f / 100.0f);
        check ("U8 1 % on the lower scale = -40 dB on the upper (deg)",
               NeedleMeter::angleFor ((onePercentDb - geo::kMeterMinDb) / (geo::kMeterMaxDb - geo::kMeterMinDb)), 0.0f, 0.01f);
    }

    // ================================================================ U8 the numbers of the lower scale are never under the needle at their own mark
    {
        (void) snapshot (*ed);       // draws the panel: the meter's lettering is logged
        const auto& nums = meterPercentLog();
        check ("U8 five numbers on the % scale", (float) nums.size(), 5.0f, 0.0f);
        const Point<float> pivot (geo::kPivotX, geo::kPivotY);
        auto needleAt = [&] (float angleDeg)
        {
            const float a = angleDeg * MathConstants<float>::pi / 180.0f;
            const Point<float> dir (std::sin (a), -std::cos (a));
            return Line<float> (pivot + dir * (geo::kPivotCover - 2.0f), pivot + dir * geo::kNeedleLength);
        };
        // the needle is 2 px wide and has a shadow 2 / 2.5 px down to the right
        auto touches = [&] (Rectangle<float> text, float angleDeg)
        {
            const auto n = needleAt (angleDeg);
            const Line<float> shadow (n.getStart() + Point<float> (2.0f, 2.5f), n.getEnd() + Point<float> (2.0f, 2.5f));
            return text.expanded (1.5f).intersects (n) || text.expanded (1.5f).intersects (shadow);
        };
        bool restClear = true, ownClear = true, inFace = true;
        const auto face = Rectangle<float> (geo::kMeterX, geo::kMeterY, geo::kMeterW, geo::kMeterH).reduced (4.0f);
        for (const auto& r : nums)
        {
            restClear = restClear && ! touches (r.text, geo::kNeedleMinDeg);
            ownClear = ownClear && ! touches (r.text, r.markDeg);
            inFace = inFace && face.contains (r.text);
            say ("    % number at " + String (r.markDeg, 1) + " deg: " + r.text.toString());
        }
        check1 ("U8 the needle at rest covers no number of the % scale", restClear);
        check1 ("U8 the needle on a % mark does not cover that mark's number", ownClear);
        check1 ("U8 the % numbers are inside the meter's face", inFace);
        check ("U8 the first % mark is where the needle rests (deg)", nums.empty() ? 0.0f : nums.front().markDeg, geo::kNeedleMinDeg, 0.01f);
    }

    // ================================================================ U11 undo at once, U12 undo steps (no timer, no message loop)
    {
        for (const auto& id : { pid::lowCut, pid::midCut, pid::highCut })
            setP (id, 0.0f);
        settle();
        proc->beginUserAction();
        proc->undoManager.clearUndoHistory();
        view->refreshUndoButtons();
        auto& knob = view->low.cut;
        const auto c = centreOf (knob);

        dragRaw (knob, c, c + Point<float> (0.0f, -60.0f), left);
        const float first = get (pid::lowCut);
        check1 ("U11 a drag up on LOW CUT cuts (" + String (first, 2) + " dB)", first > 0.5f);
        check1 ("U11 Undo is lit the moment the drag ends (no timer has run)", view->undoButton.isEnabled());
        dragRaw (knob, c, c + Point<float> (0.0f, -50.0f), left);
        const float second = get (pid::lowCut);
        check1 ("U11 a second drag goes on from there (" + String (second, 2) + " dB)", second > first + 0.5f);
        press (view->undoButton);
        check ("U11 Undo once: the value after the first drag", get (pid::lowCut), first, 0.001f);
        check1 ("U11 ... and Redo is lit", view->redoButton.isEnabled());
        press (view->undoButton);
        check ("U11 Undo twice: the value before both", get (pid::lowCut), 0.0f, 0.0f);
        check1 ("U11 ... and nothing left to undo", ! view->undoButton.isEnabled());
        press (view->redoButton);
        press (view->redoButton);
        check ("U12 Redo twice: both drags again", get (pid::lowCut), second, 0.001f);
        check ("U11 the knob shows it", (float) knob.getValue(), second, 0.01f);

        // typed value
        typeInto (view->mid.value, "5");
        check ("U12 typed value", get (pid::midCut), 5.0f, 0.001f);
        check1 ("U12 ... Undo lit at once", view->undoButton.isEnabled());
        press (view->undoButton);
        check ("U12 ... one Undo takes it back", get (pid::midCut), 0.0f, 0.0f);
        check ("U12 ... and leaves the drag before it alone", get (pid::lowCut), second, 0.001f);
        press (view->redoButton);
        check ("U12 ... Redo", get (pid::midCut), 5.0f, 0.001f);

        // double-click reset
        doubleClickRaw (view->mid.cut, centreOf (view->mid.cut));
        check ("U12 double-click reset", get (pid::midCut), 0.0f, 0.0f);
        check1 ("U12 ... Undo lit at once", view->undoButton.isEnabled());
        press (view->undoButton);
        check ("U12 ... one Undo takes it back", get (pid::midCut), 5.0f, 0.001f);

        // selector click
        auto& sel = view->mid.selector;
        clickRaw (sel, sel.numberCentre (2), left);
        check ("U12 selector click", get (pid::midFreq), 2.0f, 0.0f);
        press (view->undoButton);
        check ("U12 ... one Undo takes it back", get (pid::midFreq), 0.0f, 0.0f);
        check ("U12 ... and nothing else", get (pid::midCut), 5.0f, 0.001f);
        // a drag across two positions is one step
        dragRaw (sel, sel.knobCentre(), sel.knobCentre() + Point<float> (0.0f, -2.0f * StepSelector::kDragPixelsPerStep - 2.0f), left);
        check ("U12 selector dragged across two positions", get (pid::midFreq), 2.0f, 0.0f);
        press (view->undoButton);
        check ("U12 ... one Undo takes both back", get (pid::midFreq), 0.0f, 0.0f);

        // lever
        clickRaw (view->lever, view->lever.leverCentre(), left);
        check ("U12 lever down = bypass", get (pid::bypass), 1.0f, 0.0f);
        check1 ("  the lever shows it", ! view->lever.isIn());
        press (view->undoButton);
        check ("U12 ... one Undo takes it back", get (pid::bypass), 0.0f, 0.0f);

        // wheel: a run on one control is one step, separate from the step before, a new one on another control
        const float beforeWheel = get (pid::highCut);
        clickRaw (sel, sel.numberCentre (1), left);                 // the step before the wheel run
        for (int k = 0; k < 3; ++k)
            wheelRaw (view->high.cut, 0.3f);
        const float wheeled = get (pid::highCut);
        check1 ("U12 three wheel steps on HIGH CUT cut (" + String (wheeled, 2) + " dB)", wheeled > beforeWheel + 0.1f);
        check1 ("U12 ... Undo lit at once", view->undoButton.isEnabled());
        for (int k = 0; k < 2; ++k)
            wheelRaw (view->harmKnob, -0.3f);
        const float harmWheeled = get (pid::harm);
        check1 ("U12 two wheel steps on HARMONICS (" + String (harmWheeled, 1) + " %)", harmWheeled < 99.0f);
        press (view->undoButton);
        check ("U12 Undo: the HARMONICS run only", get (pid::harm), 100.0f, 0.0f);
        check ("U12 ... HIGH CUT still wheeled", get (pid::highCut), wheeled, 0.001f);
        press (view->undoButton);
        check ("U12 Undo: the whole HIGH CUT run", get (pid::highCut), beforeWheel, 0.001f);
        check ("U12 ... the click before it still in place", get (pid::midFreq), 1.0f, 0.0f);
        press (view->undoButton);
        check ("U12 Undo: the click before the wheel run", get (pid::midFreq), 0.0f, 0.0f);
        press (view->redoButton);
        press (view->redoButton);
        press (view->redoButton);
        check ("U12 Redo x3: HIGH CUT back", get (pid::highCut), wheeled, 0.001f);
        check ("U12 Redo x3: HARMONICS back", get (pid::harm), harmWheeled, 0.01f);

        // BOOST: a drag, a typed value, a double-click and a run of wheel steps are one undo step each, as on CUT
        {
            auto& bk = view->high.boost;
            const float cutBefore = get (pid::highCut);
            dragRaw (bk, centreOf (bk), centreOf (bk) + Point<float> (0.0f, -50.0f), left);
            const float dragged = get (pid::highBoost);
            check1 ("U16 a drag up on HIGH BOOST boosts (" + String (dragged, 2) + " dB)", dragged > 0.3f);
            check1 ("U16 ... Undo lit the moment the drag ends", view->undoButton.isEnabled());
            typeInto (view->high.boostValue, "4.5");
            check ("U16 typed 4.5 into HIGH BOOST", get (pid::highBoost), 4.5f, 0.001f);
            doubleClickRaw (bk, centreOf (bk));
            check ("U16 double-click HIGH BOOST = 0 dB", get (pid::highBoost), 0.0f, 0.0f);
            for (int k = 0; k < 3; ++k)
                wheelRaw (bk, 0.3f);
            const float bWheeled = get (pid::highBoost);
            check1 ("U16 three wheel steps on HIGH BOOST (" + String (bWheeled, 2) + " dB)", bWheeled > 0.1f);
            press (view->undoButton);
            check ("U16 Undo: the whole wheel run", get (pid::highBoost), 0.0f, 0.0f);
            press (view->undoButton);
            check ("U16 Undo: the double-click", get (pid::highBoost), 4.5f, 0.001f);
            press (view->undoButton);
            check ("U16 Undo: the typed value", get (pid::highBoost), dragged, 0.001f);
            press (view->undoButton);
            check ("U16 Undo: the drag", get (pid::highBoost), 0.0f, 0.0f);
            check ("U16 ... HIGH CUT untouched all along", get (pid::highCut), cutBefore, 0.001f);
            for (int k = 0; k < 4; ++k)
                press (view->redoButton);
            check ("U16 Redo x4: the wheel run again", get (pid::highBoost), bWheeled, 0.001f);
        }
        check1 ("U10 every gesture that began has ended (" + String (gestures.begins) + " / " + String (gestures.ends) + ")",
                gestures.begins > 20 && gestures.begins == gestures.ends);
        settle();
    }

    // ================================================================ U18 the TUBE lever: on in a new instance, a click is one undo step,
    // its lamp is lit while it is up and the plug-in is not bypassed
    {
        auto& tl = view->tubeLever;
        settle();
        check ("U18 a new instance: TUBE on", get (pid::tube), 1.0f, 0.0f);
        check1 ("U18 ... the TUBE lever up and its lamp lit", tl.isUp() && tl.isLampLit());
        proc->beginUserAction();
        proc->undoManager.clearUndoHistory();
        view->refreshUndoButtons();
        const int g0 = gestures.begins;
        clickRaw (tl, tl.leverCentre(), left);
        check ("U18 a click on the TUBE lever: TUBE off", get (pid::tube), 0.0f, 0.0f);
        check1 ("U18 ... the lever down, its lamp out", ! tl.isUp() && ! tl.isLampLit());
        check1 ("U18 ... one gesture, begun and ended", gestures.begins == g0 + 1 && gestures.ends == gestures.begins);
        check1 ("U18 ... Undo lit at once", view->undoButton.isEnabled());
        press (view->undoButton);
        check ("U18 one Undo: TUBE on again", get (pid::tube), 1.0f, 0.0f);
        check1 ("U18 ... the lever up, and nothing left to undo", tl.isUp() && ! view->undoButton.isEnabled());
        press (view->redoButton);
        check ("U18 Redo: off", get (pid::tube), 0.0f, 0.0f);
        clickRaw (tl, tl.leverCentre(), left);
        check ("U18 a second click: on", get (pid::tube), 1.0f, 0.0f);
        press (view->undoButton);
        press (view->undoButton);
        check ("U18 two Undos: the two clicks back (on, as it started)", get (pid::tube), 1.0f, 0.0f);

        // the lamp as drawn: brighter lit than out
        auto lampLum = [&]
        {
            const auto img = snapshot (tl);
            const auto c = tl.lampCentre().toInt();
            return img.getPixelAt (c.x, c.y + 2).getPerceivedBrightness();
        };
        const float lit = lampLum();
        setP (pid::bypass, 1.0f);
        check1 ("U18 bypassed: the TUBE lever stays up, its lamp goes out (at once, no timer)", tl.isUp() && ! tl.isLampLit());
        const float outLum = lampLum();
        say ("    TUBE lamp brightness lit / out: " + String (lit, 3) + " / " + String (outLum, 3));
        check1 ("U18 ... the lamp is drawn darker when out", outLum < lit - 0.1f);
        setP (pid::bypass, 0.0f);
        check1 ("U18 ... back in: lit again", tl.isUp() && tl.isLampLit());
        setP (pid::tube, 0.0f);
        check1 ("U18 the host switches TUBE off: lever down, lamp out", ! tl.isUp() && ! tl.isLampLit());
        setP (pid::tube, 1.0f);
        check1 ("U18 ... and on: up, lit", tl.isUp() && tl.isLampLit());

        // the two levers are separate
        clickRaw (view->lever, view->lever.leverCentre(), left);
        check1 ("U18 the IN lever down: Bypass on, TUBE still on, the TUBE lever still up", get (pid::bypass) == 1.0f && get (pid::tube) == 1.0f && tl.isUp());
        press (view->undoButton);
        check1 ("U18 ... one Undo: Bypass off, TUBE on", get (pid::bypass) == 0.0f && get (pid::tube) == 1.0f);
        check1 ("U18 the IN lever and the TUBE lever are different controls on the same row",
                &tl != &view->lever && std::abs (tl.getBounds().getCentreY() - view->lever.getBounds().getCentreY()) == 0
                    && tl.getBounds().getCentreX() < view->lever.getBounds().getCentreX());
        settle();
    }

    // ================================================================ U20 Undo holds what is done in the window, not what the host changes
    {
        auto startAfresh = [&]
        {
            for (auto* p : proc->getParameters())
                p->setValueNotifyingHost (p->getDefaultValue());
            settle();
            proc->beginUserAction();
            proc->undoManager.clearUndoHistory();
            view->refreshUndoButtons();
        };
        auto& knob = view->low.cut;
        const auto c = centreOf (knob);
        auto units = [&] { return proc->undoManager.getNumberOfUnitsTakenUpByStoredCommands(); };

        startAfresh();
        setP (pid::output, 3.0f);
        setP (pid::bypass, 1.0f);
        settle();
        check1 ("U20 the host sets Output and Bypass: nothing to undo", ! view->undoButton.isEnabled() && ! proc->undoManager.canUndo());

        startAfresh();
        dragRaw (knob, c, c + Point<float> (0.0f, -60.0f), left);
        const float dragged = get (pid::lowCut);
        setP (pid::bypass, 1.0f);
        setP (pid::midCut, 4.0f);
        settle();
        const int b0 = gestures.begins, e0 = gestures.ends;
        press (view->undoButton);
        check ("U20 a drag, then the host sets Bypass and MID CUT; Undo: the drag back", get (pid::lowCut), 0.0f, 0.0f);
        check ("U20 ... Bypass as the host left it", get (pid::bypass), 1.0f, 0.0f);
        check ("U20 ... MID CUT too", get (pid::midCut), 4.0f, 0.001f);
        check1 ("U20 ... Undo sends the host no gesture (as before)", gestures.begins == b0 && gestures.ends == e0);
        setP (pid::harm, 50.0f);
        settle();
        check1 ("U20 ... the host moves on: Redo stays lit", view->redoButton.isEnabled());
        press (view->redoButton);
        check ("U20 ... Redo: the drag again", get (pid::lowCut), dragged, 0.001f);
        check ("U20 ... HARMONICS as the host left it", get (pid::harm), 50.0f, 0.01f);

        startAfresh();
        knob.mouseDown (mk (knob, c, c, 1, false, left));
        view->mouseDown (mk (knob, c, c, 1, false, left));
        knob.mouseDrag (mk (knob, c + Point<float> (0.0f, -30.0f), c, 1, true, left));
        setP (pid::output, 5.0f);
        settle();
        knob.mouseDrag (mk (knob, c + Point<float> (0.0f, -60.0f), c, 1, true, left));
        knob.mouseUp (mk (knob, c + Point<float> (0.0f, -60.0f), c, 1, true, left));
        view->mouseUp (mk (knob, c + Point<float> (0.0f, -60.0f), c, 1, true, left));
        press (view->undoButton);
        check ("U20 the host sets Output in the middle of a drag; Undo: the drag back", get (pid::lowCut), 0.0f, 0.0f);
        check ("U20 ... Output as the host left it", get (pid::output), 5.0f, 0.001f);

        // a state loaded while a knob is held down: what it changed is not part of the knob's move
        startAfresh();
        setP (pid::lowCut, 6.0f);
        MemoryBlock held;
        proc->getStateInformation (held);
        setP (pid::lowCut, 0.0f);
        settle();
        knob.mouseDown (mk (knob, c, c, 1, false, left));
        view->mouseDown (mk (knob, c, c, 1, false, left));
        proc->setStateInformation (held.getData(), (int) held.getSize());
        settle();
        knob.mouseUp (mk (knob, c, c, 1, false, left));
        view->mouseUp (mk (knob, c, c, 1, false, left));
        check ("U20 a state loaded while LOW CUT is held: its value", get (pid::lowCut), 6.0f, 0.001f);
        check1 ("U20 ... the knob let go: nothing to undo", ! view->undoButton.isEnabled() && ! proc->undoManager.canUndo());

        startAfresh();
        dragRaw (knob, c, c + Point<float> (0.0f, -60.0f), left);
        typeInto (view->mid.value, "5");
        for (int k = 0; k < 20; ++k)
        {
            setP (pid::output, (float) (k % 7) - 3.0f);
            settle();
        }
        press (view->undoButton);
        setP (pid::output, -7.0f);
        settle();
        check ("U20 two edits, then automation without a pause; Undo: the second", get (pid::midCut), 0.0f, 0.0f);
        press (view->undoButton);
        check ("U20 ... Undo: the first", get (pid::lowCut), 0.0f, 0.0f);
        check1 ("U20 ... nothing left to undo", ! view->undoButton.isEnabled());

        startAfresh();
        dragRaw (knob, c, c + Point<float> (0.0f, -60.0f), left);
        const int before = units();
        for (int k = 0; k < 1000; ++k)
        {
            setP (k % 2 == 0 ? pid::output : pid::harm, (float) (k % 11));
            if (k % 100 == 0)
                settle();
        }
        settle();
        check ("U20 1000 changes by the host, two parameters in turn: the undo history has not grown", (float) (units() - before), 0.0f, 0.0f);

        // Alt + click resets a knob as it goes down: a step of its own
        startAfresh();
        setP (pid::midCut, 6.0f);
        settle();
        dragRaw (knob, c, c + Point<float> (0.0f, -60.0f), left);
        clickRaw (view->mid.cut, centreOf (view->mid.cut), ModifierKeys (ModifierKeys::leftButtonModifier | ModifierKeys::altModifier));
        check ("U20 a drag on LOW CUT, then Alt + click on MID CUT: its default", get (pid::midCut), 0.0f, 0.0f);
        press (view->undoButton);
        check ("U20 ... one Undo: MID CUT back", get (pid::midCut), 6.0f, 0.001f);
        check1 ("U20 ... the drag still there", get (pid::lowCut) > 0.5f);
        press (view->undoButton);
        check ("U20 ... a second Undo: the drag", get (pid::lowCut), 0.0f, 0.0f);

        // a click that changes nothing is no step, and leaves Redo alone
        clickRaw (knob, c, left);
        check1 ("U20 ... a click on a knob that moves nothing: no step, Redo still lit", ! view->undoButton.isEnabled() && view->redoButton.isEnabled());
        startAfresh();
    }

    // ================================================================ U21 a window opened after loud audio; NaN in a state or from a host
    {
        auto p2 = std::make_unique<KannaAudioProcessor>();
        p2->setPlayConfigDetails (2, 2, sr, block);
        p2->prepareToPlay (sr, block);
        auto set2 = [&] (const String& id, float v) { auto* q = p2->apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        auto text2 = [&] (const String& id) { return p2->apvts.getParameter (id)->getCurrentValueAsText(); };
        int pos = 0;
        auto feed = [&] (int blocks)
        {
            AudioBuffer<float> buf (2, block);
            MidiBuffer midi;
            float peak = 0.0f;
            for (int k = 0; k < blocks; ++k, pos = (pos + block) % (len - block))
            {
                for (int ch = 0; ch < 2; ++ch)
                    buf.copyFrom (ch, 0, signal, ch, pos, block);
                p2->processBlock (buf, midi);
                peak = buf.getMagnitude (0, block);
                if (! std::isfinite (peak))
                    return -1.0f;
            }
            return peak;
        };
        set2 (pid::lowFreq, 1.0f);
        set2 (pid::lowCut, 9.0f);
        feed (100);
        {
            std::unique_ptr<AudioProcessorEditor> e2 (p2->createEditor());
            auto& v2 = dynamic_cast<KannaAudioProcessorEditor*> (e2.get())->getView();
            for (int k = 0; k < 5; ++k)
            {
                v2.runTimerNow();
                Thread::sleep (5);
            }
            check1 ("U21 a window opened after loud audio: the needle at rest, no reading", ! v2.meter.hasReading() && v2.meter.getAngleDeg() == NeedleMeter::angleFor (0.0f));
            check1 ("U21 ... LOW's lamp no brighter than for a cut without a signal", v2.low.lamp.getBrightness() <= 0.12f);
            feed (1);
            v2.runTimerNow();
            check1 ("U21 ... the next block: a reading", v2.meter.hasReading());
        }

        MemoryBlock mb;
        p2->getStateInformation (mb);
        auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        int planted = 0;
        for (auto* e : xml->getChildByName ("KANNA")->getChildWithTagNameIterator ("PARAM"))
            if (StringArray { pid::lowCut, pid::midBoost, pid::harm, pid::output, pid::tube }.contains (e->getStringAttribute ("id")))
            {
                e->setAttribute ("value", "nan");
                ++planted;
            }
        AudioProcessor::copyXmlToBinary (*xml, mb);
        check ("U21 a state with NaN for five parameters (values planted)", (float) planted, 5.0f, 0.0f);
        p2->setStateInformation (mb.getData(), (int) mb.getSize());
        const String texts = text2 (pid::lowCut) + ", " + text2 (pid::midBoost) + ", " + text2 (pid::harm) + ", " + text2 (pid::output) + ", " + text2 (pid::tube)
                             + ", " + text2 (pid::lowFreq);
        check1 ("U21 ... the five at their defaults (TUBE off, as for a state without it), the others as saved: " + texts,
                texts == "0.0 dB, 0.0 dB, 100 %, 0.0 dB, Off, 250 Hz");
        check1 ("U21 ... there is sound", feed (50) > 0.01f);
        MemoryBlock again;
        p2->getStateInformation (again);
        check1 ("U21 ... the state saved again holds no NaN",
                ! AudioProcessor::getXmlFromBinary (again.getData(), (int) again.getSize())->toString().containsIgnoreCase ("nan"));
        for (const auto& id : { pid::midCut, pid::highBoost, pid::harm, pid::output })
            p2->apvts.getRawParameterValue (id)->store (std::numeric_limits<float>::quiet_NaN());
        check1 ("U21 NaN set by a host: still sound", feed (50) > 0.01f);
    }

    // ================================================================ U11 / U12 / U5 again, the way JUCE itself delivers the mouse
    // (through a window that exists only in memory: nothing above calls the editor's handlers for it)
    {
        for (const auto& id : { pid::lowCut, pid::midCut, pid::highCut })
            setP (id, 0.0f);
        setP (pid::lowFreq, 0.0f);
        setP (pid::bypass, 0.0f);
        settle();
        proc->beginUserAction();
        proc->undoManager.clearUndoHistory();
        view->refreshUndoButtons();

        Stage stage;
        stage.setSize (ed->getWidth(), ed->getHeight());
        stage.addAndMakeVisible (*ed);
        stage.setVisible (true);
        stage.addToDesktop (0);
        auto* peer = stage.getPeer();
        check1 ("the editor sits in a window without a screen", dynamic_cast<FakePeer*> (peer) != nullptr);
        if (peer != nullptr)
        {
            const auto type = MouseInputSource::InputSourceType::mouse;
            auto in = [&] (Component& c, Point<float> p) { return stage.getLocalPoint (&c, p); };
            auto send = [&] (Point<float> p, bool down, int msLater = 1)
            {
                clock += msLater;
                peer->handleMouseEvent (type, p, down ? left : ModifierKeys(), MouseInputSource::defaultPressure,
                                        MouseInputSource::defaultOrientation, clock);
            };
            auto realClick = [&] (Component& c, Point<float> p, int msLater)
            {
                send (in (c, p), false, msLater);
                send (in (c, p), true);
                send (in (c, p), false);
            };
            auto realDrag = [&] (Component& c, Point<float> a, Point<float> b)
            {
                send (in (c, a), false, 2000);
                send (in (c, a), true);
                for (int s = 1; s <= 8; ++s)
                    send (in (c, a + (b - a) * ((float) s / 8.0f)), true);
                send (in (c, b), false);
            };

            auto& knob = view->low.cut;
            const auto c = centreOf (knob);
            realDrag (knob, c, c + Point<float> (0.0f, -60.0f));
            const float first = get (pid::lowCut);
            check1 ("U11 real mouse: a drag up on LOW CUT cuts (" + String (first, 2) + " dB)", first > 0.5f);
            check1 ("U11 real mouse: Undo is lit the moment the button comes up (no timer has run)", view->undoButton.isEnabled());
            realDrag (knob, c, c + Point<float> (0.0f, -50.0f));
            const float second = get (pid::lowCut);
            check1 ("U11 real mouse: a second drag goes on (" + String (second, 2) + " dB)", second > first + 0.5f);
            press (view->undoButton);
            check ("U11 real mouse: Undo once = after the first drag (each click is its own step)", get (pid::lowCut), first, 0.001f);
            press (view->undoButton);
            check ("U11 real mouse: Undo twice = before both", get (pid::lowCut), 0.0f, 0.0f);

            auto& bk = view->mid.boost;
            realDrag (bk, centreOf (bk), centreOf (bk) + Point<float> (0.0f, -40.0f));
            const float boosted = get (pid::midBoost);
            check1 ("U16 real mouse: a drag up on MID BOOST boosts (" + String (boosted, 2) + " dB)", boosted > 0.3f);
            check1 ("U16 real mouse: ... Undo lit the moment the button comes up", view->undoButton.isEnabled());
            press (view->undoButton);
            check ("U16 real mouse: ... one Undo takes it back", get (pid::midBoost), 0.0f, 0.0f);

            auto& s = view->low.selector;
            realClick (s, s.knobCentre(), 2000);
            check ("U5 real mouse: a click on the selector's knob = next position", get (pid::lowFreq), 1.0f, 0.0f);
            realClick (s, s.knobCentre(), 40);          // 40 ms later: JUCE calls it a double-click
            check ("U5 real mouse: a second click right after it = the next again (400 Hz)", get (pid::lowFreq), 2.0f, 0.0f);
            realClick (s, s.knobCentre(), 40);
            check ("U5 real mouse: and a third = round to 60 Hz", get (pid::lowFreq), 0.0f, 0.0f);
            press (view->undoButton);
            check ("U12 real mouse: Undo takes back one click of the three", get (pid::lowFreq), 2.0f, 0.0f);
            realClick (s, s.numberCentre (1), 2000);
            realClick (s, s.numberCentre (1), 40);
            check ("U5 real mouse: a number double-clicked = that number (250 Hz)", get (pid::lowFreq), 1.0f, 0.0f);

            realClick (view->tubeLever, view->tubeLever.leverCentre(), 2000);
            check ("U18 real mouse: a click on the TUBE lever = TUBE off", get (pid::tube), 0.0f, 0.0f);
            check1 ("U18 real mouse: ... Undo lit at once", view->undoButton.isEnabled());
            press (view->undoButton);
            check ("U18 real mouse: ... one Undo: on again", get (pid::tube), 1.0f, 0.0f);

            realClick (view->lever, view->lever.leverCentre(), 2000);
            check ("U12 real mouse: lever down = bypass", get (pid::bypass), 1.0f, 0.0f);
            check1 ("U12 real mouse: ... Undo lit at once", view->undoButton.isEnabled());
            press (view->undoButton);
            check ("U12 real mouse: ... one Undo takes it back", get (pid::bypass), 0.0f, 0.0f);
            check ("U12 real mouse: ... and nothing else", get (pid::lowFreq), 1.0f, 0.0f);

            // the wheel the same way: the time JUCE puts on each step is what tells one run of steps from the next
            auto realWheel = [&] (Component& c, Point<float> p, float dy, bool smooth, bool inertial, int msLater)
            {
                clock += msLater;
                MouseWheelDetails w;
                w.deltaX = 0.0f;
                w.deltaY = dy;
                w.isReversed = false;
                w.isSmooth = smooth;
                w.isInertial = inertial;
                peer->handleMouseWheel (type, in (c, p), clock, w);
            };
            realClick (s, s.numberCentre (0), 2000);
            realWheel (s, s.knobCentre(), notch, false, false, 2000);
            realWheel (s, s.knobCentre(), notch, false, false, 30);
            check ("U5 real mouse: two quick wheel notches = two positions (400 Hz)", get (pid::lowFreq), 2.0f, 0.0f);
            check1 ("U12 real mouse: ... Undo lit at once", view->undoButton.isEnabled());
            press (view->undoButton);
            check ("U12 real mouse: ... one Undo takes back the run of notches", get (pid::lowFreq), 0.0f, 0.0f);
            for (int k = 0; k < 40; ++k)
                realWheel (s, s.knobCentre(), 0.01f, true, false, k == 0 ? 2000 : 10);
            for (int k = 0; k < 30; ++k)
                realWheel (s, s.knobCentre(), 0.01f, true, true, 10);         // coasting after the fingers lift
            check ("U5 real mouse: one trackpad swipe and its coasting = one position", get (pid::lowFreq), 1.0f, 0.0f);
            for (int k = 0; k < 40; ++k)
                realWheel (s, s.knobCentre(), 0.01f, true, false, k == 0 ? 2000 : 10);
            check ("U5 real mouse: the next swipe = the next position", get (pid::lowFreq), 2.0f, 0.0f);
            send ({ -50.0f, -50.0f }, false, 2000);     // the pointer leaves

            // the settings menu, shown inside this window: drawn with the editor's look, in the theme's colours
            for (int theme : { 2, 1 })
            {
                view->settingsMenuChosen (theme);
                settle();
                const int children = stage.getNumChildComponents();
                view->createSettingsMenu().showMenuAsync (PopupMenu::Options().withParentComponent (&stage).withTargetComponent (&view->gearButton), [] (int) {});
                auto* menu = stage.getNumChildComponents() == children + 1 ? stage.getChildComponent (children) : nullptr;
                const String name (theme == 2 ? "Dark" : "Sakura");
                check1 ("U22 " + name + ": the settings menu opens (in this window)", menu != nullptr);
                if (menu != nullptr)
                {
                    check1 ("U22 " + name + ": ... with the editor's look", &menu->getLookAndFeel() == &ed->getLookAndFeel());
                    check1 ("U22 " + name + ": ... in the theme's colours", menu->findColour (PopupMenu::backgroundColourId) == pal().popupBg
                                                                               && currentTheme() == (theme == 2 ? ThemeId::Dark : ThemeId::Sakura));
                    // every line of it, the version too: how large, how well it stands out, cut off or squeezed
                    Image bare (Image::RGB, menu->getWidth(), menu->getHeight(), true, SoftwareImageType());
                    TextSpy spy (bare, 1.0f, false);
                    {
                        Graphics g (spy);
                        menu->paintEntireComponent (g, false);
                    }
                    float em = 100.0f, weakest = 100.0f;
                    bool whole = true;
                    for (const auto& line : spy.texts)
                    {
                        em = jmin (em, line.em);
                        weakest = jmin (weakest, contrastBehind (bare, line.box, line.colour));
                        whole = whole && ! line.cutOff && ! line.squeezed;
                    }
                    check1 ("U22 " + name + ": ... its " + String ((int) spy.texts.size()) + " lines at 13 em px or more (" + String (em, 1) + "), at 4.5 : 1 or more ("
                                + String (weakest, 2) + "), none cut off or squeezed",
                            spy.texts.size() == 10 && em >= 13.0f && weakest >= 4.5f && whole);
                }
                PopupMenu::dismissAllActiveMenus();
                settle();
            }
            {
                auto menu = view->createSettingsMenu();
                String last;
                bool lastEnabled = true;
                for (PopupMenu::MenuItemIterator it (menu); it.next();)
                {
                    last = it.getItem().text;
                    lastEnabled = it.getItem().isEnabled;
                }
                check1 ("U22 the menu's last line is the version, not to be chosen (" + last + ")", last == "Kanna " JucePlugin_VersionString && ! lastEnabled);
            }
        }
        stage.removeFromDesktop();
        stage.removeChildComponent (ed);
        setP (pid::lowFreq, 0.0f);
        settle();
    }

    // ================================================================ U10 the panel follows the host
    {
        setP (pid::lowCut, 7.5f);
        setP (pid::midFreq, 2.0f);
        setP (pid::highFreq, 0.0f);
        setP (pid::harm, 60.0f);
        setP (pid::output, -3.0f);
        setP (pid::bypass, 1.0f);
        setP (pid::midBoost, 2.5f);
        settle();
        check ("U10 host sets MID BOOST: knob", (float) view->mid.boost.getValue(), 2.5f, 0.01f);
        check1 ("U10 ... value box", view->mid.boostValue.getText() == "+2.5 dB");
        setP (pid::midBoost, 0.0f);
        check ("U10 host sets LOW CUT: knob", (float) view->low.cut.getValue(), 7.5f, 0.01f);
        check1 ("U10 ... value box", view->low.value.getText() == "-7.5 dB");
        check ("U10 host sets MID 1.2k: selector", (float) view->mid.selector.getIndex(), 2.0f, 0.0f);
        check ("U10 host sets HIGH 5k: selector", (float) view->high.selector.getIndex(), 0.0f, 0.0f);
        check ("U10 host sets Harmonics: knob", (float) view->harmKnob.getValue(), 60.0f, 0.05f);
        check1 ("U10 ... value box", view->harmValue.getText() == "60 %");
        check ("U10 host sets Output: knob", (float) view->outputKnob.getValue(), -3.0f, 0.01f);
        check1 ("U10 ... value box", view->outputValue.getText() == "-3.0 dB");
        check1 ("U10 host sets Bypass: lever down", ! view->lever.isIn());
        setP (pid::tube, 0.0f);
        check1 ("U10 host sets TUBE off: the TUBE lever down", ! view->tubeLever.isUp());
        setP (pid::tube, 1.0f);
        check1 ("U10 ... and on: up", view->tubeLever.isUp());
        setP (pid::bypass, 0.0f);
        settle();
        check1 ("U10 ... and up again", view->lever.isIn());
    }

    // ================================================================ U13 hints
    {
        check1 ("U13 hint: LOW CUT", view->hintFor (&view->low.cut).startsWith ("LOW CUT"));
        for (int b = 0; b < kNumBands; ++b)
        {
            const auto h = view->hintFor (&view->module (b).value);
            check1 ("U13 hint: " + String (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH") + " CUT value box says what a double-click on it does (type a value)",
                    h.startsWith (String (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH") + " CUT") && h.contains (ko (u8"입력"))
                        && ! h.contains (ko (u8"더블클릭 = 0")) && ! h.contains (ko (u8"드래그")));
        }
        for (auto* v : { &view->harmValue, &view->outputValue })
        {
            const auto h = view->hintFor (v);
            check1 ("U13 hint: " + String (v == &view->harmValue ? "HARMONICS" : "OUTPUT") + " value box: type a value, not the knob's reset",
                    h.contains (ko (u8"입력")) && ! h.contains (ko (u8"더블클릭 =")));
        }
        check1 ("U13 hint: the knobs keep theirs (double-click = 0 / 100 % / 0 dB)",
                view->hintFor (&view->low.cut).contains (ko (u8"더블클릭 = 0")) && view->hintFor (&view->harmKnob).contains (ko (u8"더블클릭 = 100 %"))
                    && view->hintFor (&view->outputKnob).contains (ko (u8"더블클릭 = 0 dB")));
        check1 ("U13 hint: HIGH CUT tells where its harmonics come from", view->hintFor (&view->high.cut).contains (ko (u8"바로 아래 소리")));
        for (int b = 0; b < kNumBands; ++b)
        {
            const String name (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH");
            const auto k = view->hintFor (&view->module (b).boost), v = view->hintFor (&view->module (b).boostValue);
            check1 ("U13 hint: " + name + " BOOST: what it does, that it makes no harmonics, double-click = 0, the fine drag",
                    k.startsWith (name + " BOOST") && k.contains ("0 ~ 6 dB") && k.contains (ko (u8"배음을 만들지 않습니다"))
                        && k.contains (ko (u8"더블클릭 = 0")) && k.contains (ko (u8"드래그 = 미세 조절")));
            check1 ("U13 hint: " + name + " BOOST value box: type a value, not the knob's reset",
                    v.startsWith (name + " BOOST") && v.contains (ko (u8"입력")) && ! v.contains (ko (u8"더블클릭 = 0")) && ! v.contains (ko (u8"드래그")));
            check1 ("U13 hint: " + name + " selector says it sets the frequency of CUT and BOOST",
                    view->hintFor (&view->module (b).selector).contains (ko (u8"CUT·BOOST 공통")));
        }
        check1 ("U13 hint: LOW selector", view->hintFor (&view->low.selector).contains ("60 Hz"));
        check1 ("U13 hint: MID selector", view->hintFor (&view->mid.selector).contains ("1.2 kHz"));
        check1 ("U13 hint: HIGH selector", view->hintFor (&view->high.selector).contains ("10 kHz"));
        check1 ("U13 hint: lamp", view->hintFor (&view->low.lamp).contains (ko (u8"꺼집니다")));
        check1 ("U13 hint: HARMONICS knob", view->hintFor (&view->harmKnob).contains ("100 %"));
        check1 ("U13 hint: OUTPUT knob", view->hintFor (&view->outputKnob).startsWith ("OUTPUT"));
        check1 ("U13 hint: IN lever", view->hintFor (&view->lever).startsWith ("IN"));
        {
            const auto h = view->hintFor (&view->tubeLever);
            check1 ("U13 hint: TUBE lever: what it is (the tube's own harmonics), that they come without a cut and grow with the level, "
                    "and that projects of 1.1 and before open with it off",
                    h.startsWith ("TUBE") && h.contains (ko (u8"진공관 기본 배음")) && h.contains (ko (u8"깎지 않아도"))
                        && h.contains (ko (u8"소리가 클수록")) && h.contains (ko (u8"1.1 이하")) && h.contains (ko (u8"꺼진 채")));
        }
        check1 ("U13 hint: HARMONICS says it leaves TUBE's harmonics alone", view->hintFor (&view->harmKnob).contains (ko (u8"TUBE 배음은 바꾸지 않음")));
        check1 ("U13 hint: the meter says TUBE's harmonics are in its reading", view->hintFor (&view->meter).contains (ko (u8"TUBE 포함")));
        check1 ("U13 hint: Undo / Redo / gear", view->hintFor (&view->undoButton).isNotEmpty() && view->hintFor (&view->redoButton).isNotEmpty()
                                                 && view->hintFor (&view->gearButton).contains ("Sakura"));
        check1 ("U13 hint: the panel itself = the default text", view->hintFor (view) == MainView::defaultHint (ViewId::Full));
        const auto win = view->low.cut.getProperties()["hint"].toString();
        check1 ("U13 Windows names the Ctrl key", keyNames (win, false).contains ("Ctrl"));
        check1 ("U13 a Mac shows Cmd instead", keyNames (win, true).contains ("Cmd") && ! keyNames (win, true).contains ("Ctrl"));
       #if JUCE_MAC
        check1 ("U13 this build (macOS) shows Cmd", view->hintFor (&view->low.cut).contains ("Cmd"));
       #else
        check1 ("U13 this build (Windows) shows Ctrl", view->hintFor (&view->low.cut).contains ("Ctrl"));
       #endif
    }

    // ================================================================ pictures with audio running; live lamps and needle
    // LOW 250: cut 5 and boost 2 dB; MID 700: cut 3 dB; HIGH 10k: boost 3.5 dB only (no harmonics, its lamp stays off)
    setP (pid::lowFreq, 1.0f);
    setP (pid::lowCut, 5.0f);
    setP (pid::lowBoost, 2.0f);
    setP (pid::midFreq, 1.0f);
    setP (pid::midCut, 3.0f);
    setP (pid::midBoost, 0.0f);
    setP (pid::highFreq, 1.0f);
    setP (pid::highCut, 0.0f);
    setP (pid::highBoost, 3.5f);
    setP (pid::harm, 100.0f);
    setP (pid::output, 0.0f);
    runAudio (3.0);
    view->runTimerNow();
    {
        const float lowLamp = view->low.lamp.getBrightness(), highLamp = view->high.lamp.getBrightness();
        say ("    live: LOW lamp " + String (lowLamp, 2) + ", MID lamp " + String (view->mid.lamp.getBrightness(), 2) + ", HIGH lamp "
             + String (highLamp, 2) + ", needle " + String (view->meter.getAngleDeg(), 1) + " deg, harmonics "
             + String (proc->harmTotalDb.load() - proc->outDb.load(), 1) + " dB under the output");
        check1 ("U7 live: a band that cuts lights its lamp", lowLamp > 0.12f);
        check ("U7 live: a band that only boosts (HIGH, cut 0 dB, boost 3.5 dB) stays off: a boost makes no harmonics", highLamp, 0.0f, 0.0f);
        check ("  ... and the processor reports no harmonics from it (dBFS)", proc->harmDb[High].load(), -120.0f, 0.0f);
        check1 ("U8 live: the needle is off its rest", view->meter.getAngleDeg() > -47.0f);
        const auto hint = view->hintFor (&view->meter);
        say ("    meter hint: " + hint);
        check1 ("U13 the meter's hint carries the reading in dB and %", hint.contains (" dB (") && hint.endsWith (" %)"));
        // the reading is the added harmonics against the output (what Widgets.cpp computes), and the hint says so
        const String underOut (proc->harmTotalDb.load() - proc->outDb.load(), 1);
        check1 ("U13 ... the reading is the harmonics against the output (" + underOut + " dB), and the hint says it is relative to the output",
                hint.contains (ko (u8"출력 대비")) && ! hint.contains (ko (u8"원음")) && hint.contains (": " + underOut + " dB ("));
    }
    shot ("_sakura.png");
    {
        String error;
        const bool wrote = savePng (*ed, testRoot.getChildFile ("no such folder").getChildFile ("x.png"), error);
        check1 ("a screenshot that cannot be written is reported, not counted as written (" + error + ")", ! wrote && error.isNotEmpty());
    }

    // ================================================================ U2 nothing squeezed, nothing cut off, nothing small
    // (sizes in em px, what a text program calls a size, not JUCE's font height: that is 1.33 times as much here)
    for (float stretch : { 1.0f, kWiderFont })
    {
        setFontStretchForTesting (stretch);
        const auto stored = proc->apvts.copyState();
        edOwner.reset();
        edOwner.reset (proc->createEditor());
        ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
        view = &ed->getView();
        (void) snapshot (*ed);
        float worstFit = 1.0e9f, minEm = 1.0e9f;
        String worstText;
        for (const auto& r : engraveLog())
        {
            if (r.boxWidth - r.neededWidth < worstFit)
            {
                worstFit = r.boxWidth - r.neededWidth;
                worstText = r.text;
            }
            minEm = jmin (minEm, uiFont (r.fontHeight).getHeightInPoints());
        }
        say ("    " + String ((int) engraveLog().size()) + " pieces of lettering; tightest \"" + worstText + "\" with " + String (worstFit, 1) + " px to spare");
        check1 ("U2 every piece of lettering has the room it needs", engraveLog().size() > 60 && worstFit >= 0.0f);

        Array<Label*> labels;
        collectLabels (*view, labels);
        bool unsqueezed = true;
        for (auto* l : labels)
        {
            unsqueezed = unsqueezed && l->getMinimumHorizontalScale() == 1.0f;
            minEm = jmin (minEm, l->getFont().getHeightInPoints());
        }
        check1 ("U2 no label may be squeezed sideways (" + String (labels.size()) + " labels)", labels.size() == 10 && unsqueezed);

        auto fits = [] (Label& l, const String& text)
        {
            const float room = (float) l.getWidth() - (float) (l.getBorderSize().getLeftAndRight());
            return GlyphArrangement::getStringWidth (l.getFont(), text) <= room;
        };
        check1 ("U2 value boxes hold their longest text", fits (view->low.value, "-12.0 dB") && fits (view->harmValue, "200.0 %")
                                                           && fits (view->outputValue, "+12.0 dB") && fits (view->low.boostValue, "+6.0 dB"));
        StringArray hints { MainView::defaultHint (ViewId::Full), MainView::defaultHint (ViewId::Simple),
                            view->hintFor (&view->meter).upToFirstOccurrenceOf (": ", true, false) + "-59.9 dB (0.10 %)" };
        std::function<void (Component&)> gather = [&] (Component& c)
        {
            for (const char* kind : { "hint", "rowHint" })
                if (c.getProperties().contains (kind))
                    for (bool mac : { false, true })
                        hints.addIfNotAlreadyThere (keyNames (c.getProperties()[kind].toString(), mac));
            for (auto* ch : c.getChildren())
                gather (*ch);
        };
        gather (*view);
        float longest = 0.0f;
        String longestText;
        for (const auto& h : hints)
        {
            const float w = GlyphArrangement::getStringWidth (view->hintLabel.getFont(), h);
            if (w > longest)
            {
                longest = w;
                longestText = h;
            }
        }
        say ("    " + String (hints.size()) + " hint texts; the longest needs " + String (longest, 0) + " of " + String (view->hintLabel.getWidth()) + " px");
        check1 ("U2 every hint fits the hint bar (Windows and Mac wording)", hints.size() >= 38 && longest <= (float) view->hintLabel.getWidth());
        check1 ("U2 the version fits its corner", fits (view->versionLabel, view->versionLabel.getText()));
        auto& lf = ed->getLookAndFeel();
        const auto buttonFont = lf.getTextButtonFont (view->undoButton, view->undoButton.getHeight());
        check1 ("U2 Undo / Redo / Simple / Full (5) fit their buttons", GlyphArrangement::getStringWidth (buttonFont, "Undo") <= (float) view->undoButton.getWidth() - 6.0f
                                                     && GlyphArrangement::getStringWidth (buttonFont, "Redo") <= (float) view->redoButton.getWidth() - 6.0f
                                                     && GlyphArrangement::getStringWidth (buttonFont, "Simple") <= (float) view->simpleButton.getWidth() - 6.0f
                                                     && GlyphArrangement::getStringWidth (buttonFont, "Full (5)") <= (float) view->fullButton.getWidth() - 6.0f);
        minEm = jmin (minEm, buttonFont.getHeightInPoints(), lf.getPopupMenuFont().getHeightInPoints());
        check1 ("U2 smallest text anywhere: 12.5 em px or more (" + String (minEm, 2) + ")", minEm >= 12.5f);
        say ("    (letters at " + String (roundToInt (100.0f * stretch)) + " % of their width)");
        check1 ("U2 ... the window opened again: the same settings", proc->apvts.copyState().isEquivalentTo (stored));
    }
    setFontStretchForTesting (1.0f);
    edOwner.reset();
    edOwner.reset (proc->createEditor());
    ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
    view = &ed->getView();
    settle();

    // ================================================================ U17 the layout: nothing clipped, nothing on top of anything else
    // Every control inside the window; no two controls overlapping; no two pieces of lettering overlapping (the text's
    // own width, the font's full height); no lettering on a value box, button, label, lamp, the lever or a knob's head
    // (the circle its pointer sweeps; the selectors' dots too); nothing across a groove between the sections or into
    // the rack ears. Run at every UI scale and in both views, in the window's own pixels.
    auto checkLayout = [&] (const String& where)
    {
        const bool simple = view->getShownView() == ViewId::Simple;
        (void) snapshot (*ed);       // the panel is drawn for this scale: its lettering is logged
        struct Part { Component* c; String name; bool solid; };
        std::vector<Part> parts;
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& m = view->module (b);
            const String n (b == Low ? "LOW " : b == Mid ? "MID " : "HIGH ");
            parts.push_back ({ &m.cut, n + "CUT knob", false });
            parts.push_back ({ &m.value, n + "CUT value", true });
            parts.push_back ({ &m.selector, n + "selector", simple });
            parts.push_back ({ &m.boost, n + "BOOST knob", false });
            parts.push_back ({ &m.boostValue, n + "BOOST value", true });
            parts.push_back ({ &m.lamp, n + "lamp", false });
            parts.push_back ({ &m.glyph, n + "curve", true });
        }
        for (const auto& [c, n, solid] : { std::make_tuple ((Component*) &view->meter, "meter", false),
                                            std::make_tuple ((Component*) &view->harmKnob, "HARMONICS knob", false),
                                            std::make_tuple ((Component*) &view->outputKnob, "OUTPUT knob", false),
                                            std::make_tuple ((Component*) &view->harmValue, "HARMONICS value", true),
                                            std::make_tuple ((Component*) &view->outputValue, "OUTPUT value", true),
                                            std::make_tuple ((Component*) &view->lever, "IN lever", false),
                                            std::make_tuple ((Component*) &view->tubeLever, "TUBE lever", false),
                                            std::make_tuple ((Component*) &view->undoButton, "Undo", true),
                                            std::make_tuple ((Component*) &view->redoButton, "Redo", true),
                                            std::make_tuple ((Component*) &view->simpleButton, "Simple", true),
                                            std::make_tuple ((Component*) &view->fullButton, "Full", true),
                                            std::make_tuple ((Component*) &view->gearButton, "gear", true),
                                            std::make_tuple ((Component*) &view->hintLabel, "hint bar", true),
                                            std::make_tuple ((Component*) &view->versionLabel, "version", true) })
            parts.push_back ({ c, n, solid });
        parts.erase (std::remove_if (parts.begin(), parts.end(), [] (const Part& p) { return ! p.c->isVisible(); }), parts.end());

        const auto t = view->getTransform();
        auto px = [&] (Rectangle<float> r) { return r.transformedBy (t); };      // logical -> the window's pixels
        const float s = t.getScaleFactor();
        auto gap = [] (Rectangle<float> a, Rectangle<float> b)
        {
            const float dx = jmax (0.0f, jmax (a.getX() - b.getRight(), b.getX() - a.getRight()));
            const float dy = jmax (0.0f, jmax (a.getY() - b.getBottom(), b.getY() - a.getBottom()));
            return a.intersects (b) ? -1.0f : std::sqrt (dx * dx + dy * dy);
        };
        auto gapToCircle = [] (Rectangle<float> r, Point<float> c, float radius)
        {
            const Point<float> q (jlimit (r.getX(), r.getRight(), c.x), jlimit (r.getY(), r.getBottom(), c.y));
            return q.getDistanceFrom (c) - radius;
        };

        // what is drawn solid, in logical pixels: rectangles and circles
        std::vector<std::pair<String, Rectangle<float>>> solidRects;
        std::vector<std::tuple<String, Point<float>, float>> circles;
        for (const auto& p : parts)
            if (p.solid)
                solidRects.push_back ({ p.name, p.c->getBounds().toFloat() });
        for (auto* k : { &view->low.cut, &view->mid.cut, &view->high.cut, &view->low.boost, &view->mid.boost, &view->high.boost,
                         &view->harmKnob, &view->outputKnob })
            if (k->isVisible())
                circles.push_back ({ "a knob's head", k->getBounds().toFloat().getCentre(), (float) k->getProperties()["headRadius"] });
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& sel = view->module (b).selector;
            auto& lamp = view->module (b).lamp;
            circles.push_back ({ "a lamp", lamp.getBounds().toFloat().getCentre(), lamp.getRadius() * geo::kLampRing });
            if (simple)
                continue;           // a row of buttons there: solid as a whole
            const auto c = sel.getPosition().toFloat() + sel.knobCentre();
            circles.push_back ({ "a selector's head", c, geo::kSelectorRadius });
            for (int i = 0; i < sel.getNumPositions(); ++i)
            {
                const float a = selectorAngleDeg (sel.getNumPositions(), i) * MathConstants<float>::pi / 180.0f;
                circles.push_back ({ "a selector's dot", c + Point<float> (std::sin (a), -std::cos (a)) * geo::kSelectorDotRadius, 4.5f });
            }
        }
        for (auto* lv : { &view->lever, &view->tubeLever })
        {
            if (! lv->isVisible())
                continue;
            const String name (lv == &view->lever ? "the IN lever" : "the TUBE lever");
            const auto c = lv->getPosition().toFloat() + lv->leverCentre();
            const float k = lv->getScale();
            circles.push_back ({ name + "'s nut", c, 11.0f * k });
            solidRects.push_back ({ name, Rectangle<float> (c.x - 5.0f * k, c.y - 24.0f * k, 10.0f * k, 48.0f * k) });
            circles.push_back ({ name + "'s lamp", lv->getPosition().toFloat() + lv->lampCentre(), 6.0f * k * geo::kLampRing });
        }
        // the grooves between the sections, and the rack ears
        std::vector<Rectangle<float>> grooves;
        for (int b = 1; b <= kNumBands; ++b)
            grooves.push_back ({ geo::kModuleLeft + (simple ? geo::simple::kModuleWidth : geo::kModuleWidth) * (float) b - 0.5f, geo::kGrooveTop,
                                 2.0f, geo::kGrooveBottom - geo::kGrooveTop });
        const Rectangle<float> inside (geo::kEarWidth, 0.0f, (float) geo::kWidth - 2.0f * geo::kEarWidth, (float) geo::kBodyHeight);

        StringArray problems;
        float tightText = 1.0e9f, tightSolid = 1.0e9f;
        String tightTextWhat, tightSolidWhat;
        const auto window = ed->getLocalBounds().toFloat();
        for (const auto& p : parts)
            if (! window.contains (px (p.c->getBounds().toFloat())))
                problems.add (p.name + " outside the window");
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto a = parts[i].c->getBounds().toFloat();
            for (size_t j = i + 1; j < parts.size(); ++j)
                if (px (a).intersects (px (parts[j].c->getBounds().toFloat()))
                    && ! (parts[i].c == &view->simpleButton && parts[j].c == &view->fullButton))       // (the switch: the halves share a line)
                    problems.add (parts[i].name + " overlaps " + parts[j].name);
            if (parts[i].c != &view->hintLabel && parts[i].c != &view->versionLabel)
            {
                if (! inside.contains (a))
                    problems.add (parts[i].name + " in the rack ears or under the hint bar");
                for (const auto& g : grooves)
                    if (a.intersects (g) && parts[i].c != &view->meter)
                        problems.add (parts[i].name + " across a groove");
            }
        }
        const auto& log = engraveLog();
        for (size_t i = 0; i < log.size(); ++i)
        {
            const auto ink = px (log[i].ink);
            for (size_t j = i + 1; j < log.size(); ++j)
            {
                const float d = gap (ink, px (log[j].ink)) / s;
                if (d < 0.0f)
                    problems.add ("\"" + log[i].text + "\" overlaps \"" + log[j].text + "\"");
                else if (d < tightText)
                {
                    tightText = d;
                    tightTextWhat = "\"" + log[i].text + "\" and \"" + log[j].text + "\"";
                }
            }
            for (const auto& [name, r] : solidRects)
            {
                const float d = gap (ink, px (r)) / s;
                if (d < 0.0f)
                    problems.add ("\"" + log[i].text + "\" on " + name);
                else if (d < tightSolid)
                {
                    tightSolid = d;
                    tightSolidWhat = "\"" + log[i].text + "\" and " + name;
                }
            }
            for (const auto& [name, c, radius] : circles)
            {
                const float d = gapToCircle (ink, c.transformedBy (t), radius * s) / s;
                if (d < 0.0f)
                    problems.add ("\"" + log[i].text + "\" on " + name);
                else if (d < tightSolid)
                {
                    tightSolid = d;
                    tightSolidWhat = "\"" + log[i].text + "\" and " + name;
                }
            }
            if (! inside.contains (log[i].ink))
                problems.add ("\"" + log[i].text + "\" in the rack ears or under the hint bar");
            for (const auto& g : grooves)
                if (log[i].ink.intersects (g))
                    problems.add ("\"" + log[i].text + "\" across a groove");
        }
        say ("    " + where + ": " + String ((int) parts.size()) + " controls, " + String ((int) log.size()) + " pieces of lettering; tightest: "
             + tightTextWhat + " " + String (tightText, 1) + " px apart, " + tightSolidWhat + " " + String (tightSolid, 1) + " px apart (logical)");
        for (int k = 0; k < jmin (8, problems.size()); ++k)
            say ("      " + problems[k]);
        check1 ("U17 " + where + ": nothing clipped, overlapping or across a groove (" + String (problems.size()) + " problems)",
                problems.isEmpty() && parts.size() == (simple ? 26u : 35u) && log.size() > (simple ? 55u : 90u));
    };

    // ================================================================ U1 / U9 themes and scales
    {
        const auto m = view->createSettingsMenu();
        String s;
        for (PopupMenu::MenuItemIterator it (m); it.next();)
            s << (it.getItem().isSectionHeader ? "#" : "") << it.getItem().text << (it.getItem().isTicked ? "*" : "") << "|";
        say ("    menu: " + s);
        check1 ("U9 settings menu: Theme (Sakura ticked), UI Scale (100 % ticked), the version",
                s == "#Theme|Sakura*|Dark||#UI Scale|75 %|100 %*|125 %|150 %|200 %||Kanna " JucePlugin_VersionString "|");

        const auto platePixel = [&] { return snapshot (*ed).getPixelAt (540, 250); };
        const auto sakuraPixel = platePixel();
        check ("U1 Sakura at 100 %: width", (float) ed->getWidth(), 1176.0f, 0.0f);
        check ("U1 Sakura at 100 %: height", (float) ed->getHeight(), 544.0f, 0.0f);

        const int sizes[5][2] = { { 882, 408 }, { 1176, 544 }, { 1470, 680 }, { 1764, 816 }, { 2352, 1088 } };
        for (int i : { 0, 2, 3, 4, 1 })
        {
            view->settingsMenuChosen (10 + i);
            settle();
            const auto img = snapshot (*ed);
            check1 ("U9 scale " + String (roundToInt (kScales[i] * 100.0f)) + " %: " + String (sizes[i][0]) + " x " + String (sizes[i][1]),
                    ed->getWidth() == sizes[i][0] && ed->getHeight() == sizes[i][1] && img.getWidth() == sizes[i][0] && img.getHeight() == sizes[i][1]);
            check ("  the same proportions (width / height)", (float) ed->getWidth() / (float) ed->getHeight(), 1176.0f / 544.0f, 0.0001f);
            checkLayout ("Full, scale " + String (roundToInt (kScales[i] * 100.0f)) + " %");
            press (view->simpleButton);
            check1 ("V1 ... the Simple view has the same window size", ed->getWidth() == sizes[i][0] && ed->getHeight() == sizes[i][1]);
            checkLayout ("Simple, scale " + String (roundToInt (kScales[i] * 100.0f)) + " %");
            press (view->fullButton);
            if (i == 0) shot ("_sakura_75.png");
            if (i == 4) shot ("_sakura_200.png");
        }
        {
            juce::SharedResourcePointer<ThemeManager> tm;
            check ("U9 the scale is saved", tm->getScale(), 1.0f, 0.0f);
        }

        view->settingsMenuChosen (2);
        settle();
        const auto darkPixel = platePixel();
        check1 ("U9 Dark: the panel changes colour", currentTheme() == ThemeId::Dark && ! sameColour (darkPixel, sakuraPixel)
                                                      && darkPixel.getPerceivedBrightness() < 0.2f && sakuraPixel.getPerceivedBrightness() > 0.7f);
        check1 ("U9 Dark is saved", ThemeManager::loadSaved() == ThemeId::Dark);
        runAudio (2.0);
        view->runTimerNow();
        shot ("_dark.png");
        view->settingsMenuChosen (10);
        settle();
        shot ("_dark_75.png");
        view->settingsMenuChosen (14);
        settle();
        shot ("_dark_200.png");

        // a new window comes up as it was left: Dark, 200 %
        edOwner.reset();
        edOwner.reset (proc->createEditor());
        ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
        view = &ed->getView();
        settle();
        check1 ("U9 reopened: Dark at 200 %, the Full view", view->getShownView() == ViewId::Full && currentTheme() == ThemeId::Dark && ed->getWidth() == 2352 && ed->getHeight() == 1088
                                               && snapshot (*ed).getPixelAt (1080, 500).getPerceivedBrightness() < 0.2f);
        view->settingsMenuChosen (11);
        view->settingsMenuChosen (1);
        settle();
        check1 ("U9 back to Sakura at 100 %", currentTheme() == ThemeId::Sakura && ed->getWidth() == 1176 && ed->getHeight() == 544
                                                     && sameColour (platePixel(), sakuraPixel));
        check1 ("U9 the settings went to the test folder", testRoot.getChildFile ("Kanna.settings").existsAsFile());
        check1 ("U9 ... and the real settings file was not touched",
                realSettings.existsAsFile() == realExisted && (! realExisted || realSettings.getLastModificationTime() == realTime));
        testRoot.getChildFile ("Kanna.settings").replaceWithText ("not a settings file");
        check1 ("damaged settings file -> Sakura", ThemeManager::loadSaved() == ThemeId::Sakura);
        edOwner.reset();
        edOwner.reset (proc->createEditor());
        ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
        view = &ed->getView();
        settle();
        check1 ("V1 damaged settings file -> the Simple view at 100 %", view->getShownView() == ViewId::Simple && ed->getWidth() == 1176);
    }

    // ================================================================ V the Simple view
    // The window is the one just opened: Simple, 100 %, Sakura, nothing saved.
    const File settingsFile = ThemeManager::getSettingsFile();
    auto savedValue = [&] (const String& key)
    {
        if (const auto xml = parseXML (settingsFile))
            for (auto* e : xml->getChildWithTagNameIterator ("VALUE"))
                if (e->getStringAttribute ("name") == key)
                    return e->getStringAttribute ("val");
        return String();
    };
    auto reopen = [&]
    {
        edOwner.reset();
        edOwner.reset (proc->createEditor());
        ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
        view = &ed->getView();
        for (int b = 0; b < kNumBands; ++b)
            view->module (b).selector.setAnimationForTesting (false);
        settle();
    };
    auto allToDefault = [&]
    {
        for (auto* p : proc->getParameters())
            p->setValueNotifyingHost (p->getDefaultValue());
        settle();
    };
    auto bandName = [] (int b) { return String (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH"); };

    // ---------------------------------------------------------------- V2 each of its controls, and the display after the host
    {
        reopen();
        allToDefault();
        check1 ("V2 only what the Simple view needs is there: no BOOST, HARMONICS amount or TUBE",
                view->getShownView() == ViewId::Simple && ! view->low.boost.isVisible() && ! view->mid.boostValue.isVisible() && ! view->high.boost.isVisible()
                    && ! view->harmKnob.isVisible() && ! view->harmValue.isVisible() && ! view->tubeLever.isVisible()
                    && view->low.cut.isVisible() && view->high.value.isVisible() && view->mid.selector.isRow() && view->meter.isVisible()
                    && view->outputKnob.isVisible() && view->outputValue.isVisible() && view->lever.isVisible());
        struct K { PointerKnob& knob; ValueBox& box; juce::String id, typed; float value; juce::String shown, byHost; };
        for (const auto& k : { K { view->low.cut, view->low.value, pid::lowCut, "6.5", 6.5f, "-6.5 dB", "-9.0 dB" },
                               K { view->mid.cut, view->mid.value, pid::midCut, "-3,5", 3.5f, "-3.5 dB", "-9.0 dB" },
                               K { view->high.cut, view->high.value, pid::highCut, "12 dB", 12.0f, "-12.0 dB", "-9.0 dB" },
                               K { view->outputKnob, view->outputValue, pid::output, "-2.5", -2.5f, "-2.5 dB", "+9.0 dB" } })
        {
            const auto c = centreOf (k.knob);
            const String name = "V2 " + k.id + ": ";
            dragRaw (k.knob, c, c + Point<float> (0.0f, -40.0f), left);
            const float dragged = get (k.id);
            check1 (name + "a drag up turns it (" + String (dragged, 2) + " dB)", dragged > 0.3f);
            wheelRaw (k.knob, notch);
            // (as far as this system's notch goes: a Mac's is a sixth of the one on Windows)
            check (name + "a wheel notch turns it further (" + String (get (k.id), 2) + " dB), of the travel",
                   (float) (k.knob.valueToProportionOfLength (get (k.id)) - k.knob.valueToProportionOfLength (dragged)), (float) PointerKnob::kWheelTravel * notch, 0.001f);
            check1 (name + "... Undo lit", view->undoButton.isEnabled());
            doubleClickRaw (k.knob, c);
            check (name + "double-click = its default", get (k.id), 0.0f, 0.0f);
            typeInto (k.box, k.typed);
            check (name + "\"" + k.typed + "\" typed", get (k.id), k.value, 0.001f);
            check1 (name + "... shown as " + k.shown, k.box.getText() == k.shown);
            setP (k.id, 9.0f);
            settle();
            check (name + "moved by the host: the knob follows", (float) k.knob.getValue(), 9.0f, 0.01f);
            check1 (name + "... and its value box (" + k.box.getText() + ")", k.box.getText() == k.byHost);
        }
        for (int b = 0; b < kNumBands; ++b)
        {
            auto& s = view->module (b).selector;
            const String name = "V2 " + bandName (b) + " frequency: ";
            const int last = s.getNumPositions() - 1;
            bool clicks = true;
            for (int i : { last, 0, 1, last })
            {
                clickRaw (s, s.numberCentre (i), left);
                clicks = clicks && get (freqId (b)) == (float) i && s.getIndex() == i;
            }
            check1 (name + "each button chooses its frequency", clicks);
            fastClicks (s, s.numberCentre (0), 2);
            check (name + "a button double-clicked = that button", get (freqId (b)), 0.0f, 0.0f);
            dragRaw (s, s.numberCentre (0), s.numberCentre (last), left);
            check (name + "a drag along the row ends on the button under the mouse", get (freqId (b)), (float) last, 0.0f);
            dragRaw (s, s.numberCentre (0), s.numberCentre (0).translated (0.0f, 200.0f), left);
            check (name + "a press let go below the row: nothing chosen", get (freqId (b)), (float) last, 0.0f);
            setP (freqId (b), 0.0f);
            dragRaw (s, s.numberCentre (last), s.numberCentre (last).translated (3.0f, -9.0f), left);
            check (name + "a press with a shaky hand counts", get (freqId (b)), (float) last, 0.0f);
            wheelRaw (s, -notch);
            check (name + "a wheel notch = the next one down", get (freqId (b)), (float) (last - 1), 0.0f);
            press (view->undoButton);
            check (name + "... Undo takes it back", get (freqId (b)), (float) last, 0.0f);
            setP (freqId (b), 0.0f);
            check (name + "moved by the host: the row follows", (float) s.getIndex(), 0.0f, 0.0f);
        }
        clickRaw (view->lever, view->lever.leverCentre(), left);
        check1 ("V2 a click on the IN lever: bypass, lamp out", get (pid::bypass) == 1.0f && ! view->lever.isUp() && ! view->lever.isLampLit());
        clickRaw (view->lever, view->lever.leverCentre(), left);
        check1 ("V2 ... and another: in circuit again", get (pid::bypass) == 0.0f && view->lever.isLampLit());
        check1 ("V2 hints: the cut knob, the row of frequencies (as buttons), OUTPUT, IN, the meter",
                view->hintFor (&view->low.cut).startsWith ("LOW CUT") && view->hintFor (&view->low.selector).startsWith (ko (u8"LOW 주파수"))
                    && ! view->hintFor (&view->low.selector).contains (ko (u8"노브")) && view->hintFor (&view->high.selector).startsWith (ko (u8"HIGH 주파수"))
                    && view->hintFor (&view->outputKnob).startsWith ("OUTPUT") && view->hintFor (&view->lever).startsWith ("IN")
                    && view->hintFor (&view->meter).startsWith ("HARMONICS") && view->hintFor (view) == MainView::defaultHint (ViewId::Simple));
    }

    // ---------------------------------------------------------------- V3 what only the Full view shows is never hidden silently
    {
        allToDefault();
        const String plain = view->hintFor (&view->fullButton);
        auto shows = [&] (const String& what, const String& label, const String& list)
        {
            view->runTimerNow();
            const auto hint = view->hintFor (&view->fullButton);
            const String want = list.isEmpty() ? plain : ko (u8"Full에서 바꾼 설정 ") + label.retainCharacters ("0123456789") + ko (u8"개: ") + list;
            check1 ("V3 " + what + ": " + view->fullButton.getButtonText() + (list.isEmpty() ? String() : " / " + hint),
                    view->fullButton.getButtonText() == label && hint == want);
        };
        check1 ("V3 the hints of the two halves say what each shows", view->hintFor (&view->simpleButton).startsWith ("Simple") && plain.startsWith ("Full ")
                                                                        && plain.contains ("BOOST") && plain.contains ("HARMONICS") && plain.contains ("TUBE"));
        shows ("everything at its default", "Full", {});
        for (const auto& id : { pid::lowCut, pid::midCut, pid::highCut })
            setP (id, 6.0f);
        setP (pid::lowFreq, 2.0f);
        setP (pid::midFreq, 1.0f);
        setP (pid::highFreq, 0.0f);
        setP (pid::output, -4.0f);
        setP (pid::bypass, 1.0f);
        shows ("what the Simple view has itself does not count (cuts, frequencies, OUTPUT, IN)", "Full", {});
        allToDefault();
        for (int b = 0; b < kNumBands; ++b)
        {
            setP (boostId (b), 2.0f + (float) b);
            shows (bandName (b) + " BOOST", "Full (1)", bandName (b) + " BOOST +" + String (2 + b) + ".0 dB");
            setP (boostId (b), 0.04f);
            shows ("a " + bandName (b) + " BOOST that reads 0.0 dB", "Full", {});
            setP (boostId (b), 0.0f);
        }
        setP (pid::harm, 50.0f);
        shows ("HARMONICS 50 % and no cut (nothing for it to scale)", "Full", {});
        setP (pid::midCut, 3.0f);
        shows ("... with a cut", "Full (1)", "HARMONICS 50 %");
        setP (pid::harm, 100.0f);
        shows ("... at 100 % again", "Full", {});
        setP (pid::tube, 0.0f);
        shows ("TUBE off (on is its default)", "Full (1)", ko (u8"TUBE 꺼짐"));
        for (int b = 0; b < kNumBands; ++b)
            setP (boostId (b), 6.0f);
        setP (pid::harm, 199.9f);
        shows ("all of them", "Full (5)", ko (u8"LOW BOOST +6.0 dB, MID BOOST +6.0 dB, HIGH BOOST +6.0 dB, HARMONICS 199.9 %, TUBE 꺼짐"));
        for (float stretch : { 1.0f, kWiderFont })
        {
            setFontStretchForTesting (stretch);
            const float w = GlyphArrangement::getStringWidth (uiFont (geo::kBarFont), view->hintFor (&view->fullButton));
            check1 ("V3 ... that list fits the hint bar, letters at " + String (roundToInt (100.0f * stretch)) + " % of their width (" + String (w, 0) + " of "
                        + String (view->hintLabel.getWidth()) + " px)", w <= (float) view->hintLabel.getWidth());
        }
        setFontStretchForTesting (1.0f);
        const float needs = GlyphArrangement::getStringWidth (view->hintLabel.getFont(), view->hintFor (&view->fullButton));
        check1 ("V3 ... the longest list fits the hint bar (" + String (needs, 0) + " of " + String (view->hintLabel.getWidth()) + " px)", needs <= (float) view->hintLabel.getWidth());
        setP (pid::bypass, 1.0f);
        shows ("... with IN down as well (that lever is in the Simple view)", "Full (5)",
               ko (u8"LOW BOOST +6.0 dB, MID BOOST +6.0 dB, HIGH BOOST +6.0 dB, HARMONICS 199.9 %, TUBE 꺼짐"));
        // the Full view shows them itself: no number there (and at once, without waiting for the timer)
        press (view->fullButton);
        check1 ("V3 the Full view itself: the button reads Full (" + view->fullButton.getButtonText() + "), its hint has no list",
                view->fullButton.getButtonText() == "Full" && view->hintFor (&view->fullButton) == plain);
        view->runTimerNow();
        check1 ("V3 ... also after the timer", view->fullButton.getButtonText() == "Full");
        press (view->simpleButton);
        check1 ("V3 ... back in Simple: " + view->fullButton.getButtonText(), view->fullButton.getButtonText() == "Full (5)" && view->hintFor (&view->fullButton) != plain);
        allToDefault();
        shows ("back at the defaults", "Full", {});
    }

    // ---------------------------------------------------------------- V1 the switch: saved, restored, followed; nothing but the view changes
    {
        press (view->fullButton);
        check1 ("V1 Full is saved (\"" + savedValue ("view") + "\")", savedValue ("view") == "Full");
        reopen();
        check1 ("V1 ... and the next window opens with it", view->getShownView() == ViewId::Full && view->low.boost.isVisible());
        view->settingsMenuChosen (2);
        view->settingsMenuChosen (12);
        press (view->simpleButton);
        check1 ("V1 Simple is saved; theme and scale stay in the file", savedValue ("view") == "Simple" && savedValue ("theme") == "Dark" && savedValue ("scale") == "1.25");
        reopen();
        check1 ("V1 ... and restored, all three", view->getShownView() == ViewId::Simple && currentTheme() == ThemeId::Dark && ed->getWidth() == 1470);
        view->settingsMenuChosen (1);
        view->settingsMenuChosen (11);

        // a second instance follows at once, either way
        {
            auto otherProc = std::make_unique<KannaAudioProcessor>();
            std::unique_ptr<AudioProcessorEditor> otherEd (otherProc->createEditor());
            auto& other = dynamic_cast<KannaAudioProcessorEditor*> (otherEd.get())->getView();
            press (view->fullButton);
            check1 ("V1 a second window follows at once", other.getShownView() == ViewId::Full && other.harmKnob.isVisible() && other.fullButton.getToggleState());
            press (other.simpleButton);
            check1 ("V1 ... and the first one follows it", view->getShownView() == ViewId::Simple && ! view->harmKnob.isVisible() && view->simpleButton.getToggleState());
        }

        // no parameter, no undo step, no "the session changed", nothing in the session
        struct Host : AudioProcessorListener
        {
            void audioProcessorParameterChanged (AudioProcessor*, int, float) override { ++calls; }
            void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override { ++calls; }
            void audioProcessorParameterChangeGestureBegin (AudioProcessor*, int) override { ++calls; }
            void audioProcessorParameterChangeGestureEnd (AudioProcessor*, int) override { ++calls; }
            int calls = 0;
        } host;
        proc->undoManager.clearUndoHistory();
        typeInto (view->low.value, "4");
        MemoryBlock before, after;
        proc->getStateInformation (before);
        proc->addListener (&host);
        for (int k = 0; k < 20; ++k)
            clickRaw (k % 2 == 0 ? view->fullButton : view->simpleButton, { 10.0f, 10.0f }, left);
        for (int k = 0; k < 21; ++k)
            press (k % 2 == 0 ? view->fullButton : view->simpleButton);
        settle();
        proc->removeListener (&host);
        proc->getStateInformation (after);
        check ("V1 switched 21 times: calls the host gets (parameters, gestures, \"changed\")", (float) host.calls, 0.0f, 0.0f);
        check1 ("V1 ... the session is the same, byte for byte", before == after);
        press (view->undoButton);
        check ("V1 ... Undo takes back the edit made before (no step of its own)", get (pid::lowCut), 0.0f, 0.0f);
        check1 ("V1 ... and there is nothing more to undo", ! view->undoButton.isEnabled());

        // a UI scale that is not one
        for (const char* text : { "abc", "nan", "-1", "0", "1e9" })
        {
            edOwner.reset();
            settingsFile.replaceWithText ("<PROPERTIES><VALUE name=\"scale\" val=\"" + String (text) + "\"/><VALUE name=\"view\" val=\"Full\"/></PROPERTIES>");
            reopen();
            check1 ("U9 settings file with the UI scale \"" + String (text) + "\": 100 % (" + String (ed->getWidth()) + " x " + String (ed->getHeight()) + ")",
                    ed->getWidth() == 1176 && ed->getHeight() == 544 && view->getShownView() == ViewId::Full);
        }

        // damaged, half-right and read-only settings files
        for (const char* text : { "", "not a settings file", "<PROPERTIES><VALUE name=\"view\" val=\"Banana\"/></PROPERTIES>", "<PROPERTIES><VALUE name=\"view\"/>" })
        {
            edOwner.reset();
            settingsFile.replaceWithText (text);
            reopen();
            const bool simple = view->getShownView() == ViewId::Simple;
            press (view->fullButton);
            reopen();
            check1 ("V1 settings file \"" + String (text).substring (0, 45) + "\": Simple, and a choice is saved again", simple && view->getShownView() == ViewId::Full);
        }
        settingsFile.setReadOnly (true);
        const auto start = Time::getMillisecondCounterHiRes();
        press (view->simpleButton);
        view->settingsMenuChosen (2);
        const double took = Time::getMillisecondCounterHiRes() - start;
        check1 ("V1 a settings file that cannot be written: view and theme change all the same", view->getShownView() == ViewId::Simple && view->mid.selector.isRow()
                                                                                                    && currentTheme() == ThemeId::Dark);
        check1 ("V1 ... without the window standing still (" + String (took, 1) + " ms for two clicks; a second for each before 1.3.0)", took < 400.0);
        view->settingsMenuChosen (1);
        settingsFile.setReadOnly (false);
        press (view->fullButton);
        reopen();
        check1 ("V1 ... writable again: saved", view->getShownView() == ViewId::Full);
    }

    // ---------------------------------------------------------------- V7 switching in the middle of something
    {
        allToDefault();
        auto typing = [] (ValueBox& box, const String& text)
        {
            box.showEditor();
            if (auto* te = box.getCurrentTextEditor())
                te->setText (text, false);
        };
        typing (view->low.value, "7.5");
        press (view->simpleButton);
        check1 ("V7 a value being typed when the view changes is applied, the text box closed", get (pid::lowCut) == 7.5f && ! view->low.value.isBeingEdited()
                                                                                                    && view->low.value.getText() == "-7.5 dB");
        press (view->fullButton);
        typing (view->mid.boostValue, "1.5");
        press (view->simpleButton);
        check1 ("V7 ... also in a box the other view does not have", get (pid::midBoost) == 1.5f && ! view->mid.boostValue.isBeingEdited() && ! view->mid.boostValue.isVisible());
        allToDefault();

        // the mouse stays where it is on the screen while another window switches the view: the knob moves away under it
        auto& knob = view->low.cut;
        auto dragOver = [&] (PointerKnob& k, bool switching)
        {
            press (view->fullButton);
            const int b0 = gestures.begins, e0 = gestures.ends;
            const auto down = view->getLocalPoint (&k, centreOf (k));
            auto at = [&] (float dy) { return k.getLocalPoint (view, down.translated (0.0f, dy)); };
            k.mouseDown (mk (k, at (0), at (0), 1, false, left));
            view->mouseDown (mk (k, at (0), at (0), 1, false, left));
            k.mouseDrag (mk (k, at (-30), at (0), 1, true, left));
            const float half = get (k.getParameter()->getParameterID());
            if (switching)
                press (view->simpleButton);
            const bool still = get (k.getParameter()->getParameterID()) == half;
            k.mouseDrag (mk (k, at (-50), at (0), 1, true, left));
            k.mouseUp (mk (k, at (-50), at (0), 1, true, left));
            view->mouseUp (mk (k, at (-50), at (0), 1, true, left));
            const float value = get (k.getParameter()->getParameterID());
            const bool balanced = gestures.begins == b0 + 1 && gestures.ends == e0 + 1;
            press (view->undoButton);
            return std::make_tuple (value, still && balanced && get (k.getParameter()->getParameterID()) == 0.0f);
        };
        const auto [plainDrag, plainOk] = dragOver (knob, false);
        const auto [switchedDrag, switchedOk] = dragOver (knob, true);
        check ("V7 LOW CUT dragged while the view changes: the same value as without (dB)", switchedDrag, plainDrag, 0.01f);
        check1 ("V7 ... nothing jumps, one gesture, one Undo", plainOk && switchedOk);
        const auto [boostDrag, boostOk] = dragOver (view->mid.boost, true);
        check1 ("V7 MID BOOST dragged while the view that has it goes away (" + String (boostDrag, 2) + " dB): one gesture, one Undo", boostDrag > 0.3f && boostOk);
        press (view->fullButton);
        {
            auto& s = view->low.selector;
            const auto on = s.knobCentre();
            const auto where = view->getLocalPoint (&s, on);
            s.mouseDown (mk (s, on, on, 1, false, left));
            view->mouseDown (mk (s, on, on, 1, false, left));
            press (view->simpleButton);
            const auto now = s.getLocalPoint (view, where);
            s.mouseDrag (mk (s, now, now, 1, true, left));
            s.mouseUp (mk (s, now, now, 1, false, left));
            check ("V7 a press on the selector's knob, let go over the row of buttons: nothing chosen", get (pid::lowFreq), 0.0f, 0.0f);
            clickRaw (s, s.numberCentre (1), left);
            check ("V7 ... the next click counts", get (pid::lowFreq), 1.0f, 0.0f);
        }

        // the way JUCE delivers the mouse, through the window that exists only in memory
        allToDefault();
        Stage stage;
        stage.setSize (ed->getWidth(), ed->getHeight());
        stage.addAndMakeVisible (*ed);
        stage.setVisible (true);
        stage.addToDesktop (0);
        if (auto* peer = dynamic_cast<FakePeer*> (stage.getPeer()))
        {
            const auto type = MouseInputSource::InputSourceType::mouse;
            auto send = [&] (Component& c, Point<float> p, bool down, int msLater = 1)
            {
                clock += msLater;
                peer->handleMouseEvent (type, stage.getLocalPoint (&c, p), down ? left : ModifierKeys(), MouseInputSource::defaultPressure,
                                        MouseInputSource::defaultOrientation, clock);
            };
            auto realClick = [&] (Component& c, Point<float> p)
            {
                send (c, p, false, 2000);
                send (c, p, true);
                send (c, p, false);
            };
            realClick (view->fullButton, centreOf (view->fullButton));
            check1 ("V1 real mouse: one click on Full", view->getShownView() == ViewId::Full);
            realClick (view->simpleButton, centreOf (view->simpleButton));
            check1 ("V1 real mouse: one click on Simple", view->getShownView() == ViewId::Simple);
            auto& s = view->mid.selector;
            realClick (s, s.numberCentre (2));
            check ("V2 real mouse: a click on 1.2k", get (pid::midFreq), 2.0f, 0.0f);
            check1 ("V2 real mouse: ... Undo lit at once", view->undoButton.isEnabled());
            press (view->undoButton);
            check ("V2 real mouse: ... one Undo", get (pid::midFreq), 0.0f, 0.0f);
            send (s, s.numberCentre (0), false, 2000);
            send (s, s.numberCentre (0), true);
            for (int k = 1; k <= 8; ++k)
                send (s, s.numberCentre (0) + (s.numberCentre (2) - s.numberCentre (0)) * ((float) k / 8.0f), true);
            send (s, s.numberCentre (2), false);
            check ("V2 real mouse: a drag along the row", get (pid::midFreq), 2.0f, 0.0f);
            press (view->undoButton);
            check ("V2 real mouse: ... one Undo takes back the whole drag", get (pid::midFreq), 0.0f, 0.0f);
            // a value typed, then a click on the other view without Enter: both happen
            view->high.value.showEditor();
            if (auto* te = view->high.value.getCurrentTextEditor())
                te->setText ("2.5", false);
            realClick (view->fullButton, centreOf (view->fullButton));
            check1 ("V7 real mouse: a value typed, then one click on Full: applied and switched", get (pid::highCut) == 2.5f && view->getShownView() == ViewId::Full);
            allToDefault();
            // the settings menu open while another window switches the view
            view->createSettingsMenu().showMenuAsync (PopupMenu::Options().withParentComponent (&stage).withTargetComponent (&view->gearButton), [] (int) {});
            press (view->simpleButton);
            settle();
            press (view->fullButton);
            PopupMenu::dismissAllActiveMenus();
            settle();
            check1 ("V7 the settings menu open while the view changes: nothing happens to either", view->getShownView() == ViewId::Full);
            send (*view, { 600.0f, 60.0f }, false, 2000);       // the mouse over an empty part of the panel
            for (auto v : { ViewId::Simple, ViewId::Full })
            {
                press (v == ViewId::Simple ? view->simpleButton : view->fullButton);
                settle();
                peer->performAnyPendingRepaintsNow();
                for (int k = 0; k < 5; ++k)
                    view->runTimerNow();
                const int start = peer->repaints;
                for (int k = 0; k < 100; ++k)
                    view->runTimerNow();
                check ("V6 " + String (viewName (v)) + " at rest: parts of the window asked to be drawn again in 100 timer ticks", (float) (peer->repaints - start), 0.0f, 0.0f);
            }
        }
        stage.removeFromDesktop();
        stage.removeChildComponent (ed);

        // the window closed right after the click, with nothing in between
        const int b0 = gestures.begins, e0 = gestures.ends;
        press (view->simpleButton);
        edOwner.reset();
        reopen();
        press (view->fullButton);
        edOwner.reset();
        reopen();
        check1 ("V7 the window closed right after a switch: it opens as chosen last, no gesture left open", view->getShownView() == ViewId::Full && gestures.begins - b0 == gestures.ends - e0);
    }

    // ================================================================ W what the window of 1.2.1 got wrong (each of these failed before it was mended)
    // ---------------------------------------------------------------- W1 a rest of 0.7 s ends a run of wheel steps; the fine wheel; the displays between
    // bursts of audio. In a window of its own, whose processor and displays go by the test's clocks
    {
        auto p2 = std::make_unique<KannaAudioProcessor>();
        testNowMs = 5000000;
        p2->setClockForTesting (&testClock);
        const int longBlock = 16384;
        p2->setPlayConfigDetails (2, 2, sr, longBlock);
        p2->prepareToPlay (sr, longBlock);
        std::unique_ptr<AudioProcessorEditor> e2 (p2->createEditor());
        auto& v2 = dynamic_cast<KannaAudioProcessorEditor*> (e2.get())->getView();
        for (int b = 0; b < kNumBands; ++b)
            v2.module (b).selector.setAnimationForTesting (false);
        auto value2 = [&] (const String& id) { auto* p = p2->apvts.getParameter (id); return p->convertFrom0to1 (p->getValue()); };
        auto set2 = [&] (const String& id, float v) { auto* p = p2->apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
        auto later = [&] (int ms) { testNowMs += (uint32) ms; clock += ms; };
        struct W { Component& c; String id, name; float start, step; };
        for (const auto& w : { W { v2.low.cut, pid::lowCut, "LOW CUT", 4.0f, notch }, W { v2.high.boost, pid::highBoost, "HIGH BOOST", 2.0f, notch },
                               W { v2.outputKnob, pid::output, "OUTPUT", 0.0f, -notch }, W { v2.mid.selector, pid::midFreq, "MID's selector", 0.0f, notch } })
        {
            set2 (w.id, w.start);
            later (5000);
            wheelRaw (w.c, w.step);
            const bool one = w.id == pid::midFreq;          // (three positions: one step before the rest, one after)
            for (int gap : { 300, 699 })
                if (! one)
                {
                    later (gap);
                    wheelRaw (w.c, w.step);
                }
            const float first = value2 (w.id);
            later (700);
            wheelRaw (w.c, w.step);
            later (one ? 0 : 100);
            if (! one)
                wheelRaw (w.c, w.step);
            const float second = value2 (w.id);
            v2.undoButton.onClick();
            check ("W1 " + w.name + ": wheel steps, 0.7 s of rest, more of them; Undo = back to the rest", value2 (w.id), first, 0.001f);
            v2.undoButton.onClick();
            check ("W1 ... Undo again = back to the start", value2 (w.id), w.start, 0.001f);
            v2.redoButton.onClick();
            v2.redoButton.onClick();
            check1 ("W1 ... Redo twice = both runs (" + String (first, 2) + ", " + String (second, 2) + ")", value2 (w.id) == second && std::abs (second - first) > 0.05f
                                                                                                                 && std::abs (first - w.start) > 0.05f);
        }

        // ... a slow swipe is no rest, though it takes many of its messages (one every 0.4 s here) until the knob goes a step further
        {
            set2 (pid::lowCut, 0.0f);
            later (5000);
            for (int j = 0; j < 80; ++j)
            {
                later (400);
                wheelRaw (v2.low.cut, 0.5f / 256.0f, true);
            }
            const float swiped = value2 (pid::lowCut);
            v2.undoButton.onClick();
            check1 ("W1 a slow swipe over LOW CUT, to " + String (swiped, 2) + " dB: one Undo takes all of it back (" + String (value2 (pid::lowCut), 2) + ")",
                    swiped > 0.015f && value2 (pid::lowCut) == 0.0f);
        }

        // a notch in one message, or in the many small ones of a touchpad or a fine wheel: the same way (a Mac marks those as smooth)
        struct F { PointerKnob& k; String id; float from; };
        const bool ownWheel = macWheel;
        for (const bool mac : { false, true })
        for (const auto& f : { F { v2.low.cut, pid::lowCut, 0.0f }, F { v2.mid.cut, pid::midCut, 8.0f }, F { v2.low.boost, pid::lowBoost, 0.0f },
                               F { v2.harmKnob, pid::harm, 100.0f }, F { v2.outputKnob, pid::output, -6.0f } })
        {
            macWheel = mac;
            const float interval = f.id == pid::harm ? 0.1f : 0.01f;
            float got[4] = {};
            const int parts[4] = { 1, 8, 40, 120 };
            for (int k = 0; k < 4; ++k)
            {
                set2 (f.id, f.from);
                later (5000);
                for (int j = 0; j < parts[k]; ++j)
                {
                    later (15);
                    wheelRaw (f.k, 0.5f * 120.0f / 256.0f / (float) parts[k], k > (mac ? 0 : 1));
                }
                got[k] = value2 (f.id);
            }
            say ("    " + String (mac ? "a Mac's wheel, " : "") + f.id + " from " + String (f.from, 1) + ", one wheel notch in 1 / 8 / 40 / 120 messages: " + String (got[0], 2) + " / " + String (got[1], 2)
                 + " / " + String (got[2], 2) + " / " + String (got[3], 2));
            check1 ("W5 " + f.id + ": a wheel notch in many small messages goes as far as in one", got[0] > f.from + 2.0f * interval
                        && std::abs (got[1] - got[0]) <= 1.01f * interval && std::abs (got[2] - got[0]) <= 1.01f * interval && std::abs (got[3] - got[0]) <= 1.01f * interval);
            for (int j = 0; j < 120; ++j)
            {
                later (1);
                wheelRaw (f.k, -0.5f / 256.0f, true);
            }
            check ("W5 " + f.id + ": ... and as far back", value2 (f.id), f.from, 1.01f * interval);
            if (mac)
            {
                // a mouse's wheel turned slowly: a Mac sends a tenth of a line for a notch then, less than a step of the value. It is one all the same
                for (const float up : { 1.0f, -1.0f })
                {
                    const float start = value2 (f.id);
                    int moves = 0;
                    for (int j = 0; j < 10; ++j)
                    {
                        later (100);
                        const float before = value2 (f.id);
                        wheelRaw (f.k, up / 256.0f);
                        moves += (value2 (f.id) - before) * up > 0.0f ? 1 : 0;
                    }
                    check1 ("W5 " + f.id + ": a Mac's mouse wheel turned slowly " + (up > 0.0f ? "up" : "down") + ", " + String (moves) + " of ten notches moved it, "
                                + String (start, 2) + " to " + String (value2 (f.id), 2), moves == 10 && std::abs (value2 (f.id) - start) < 21.0f * interval);
                }
            }
        }
        macWheel = ownWheel;
        {
            set2 (pid::output, 0.0f);
            later (5000);
            auto wheelNow = [&] (bool sameTime)
            {
                if (sameTime)
                    --clock;                    // (mk gives every event a time of its own)
                MouseWheelDetails w;
                w.deltaX = 0.0f;
                w.deltaY = -notch;
                w.isReversed = w.isSmooth = w.isInertial = false;
                const auto c = centreOf (v2.outputKnob);
                v2.outputKnob.mouseWheelMove (mk (v2.outputKnob, c, c, 1, false, {}), w);
                return value2 (pid::output);
            };
            const float once = wheelNow (false);
            check1 ("W5 the same notch delivered twice (one time stamp) counts once", once < 0.0f && wheelNow (true) == once);
            check ("W5 ... the next one again", wheelNow (false), 2.0f * once, 0.02f);
        }

        // displays: blocks of 16384 samples (341 ms at 48 kHz), a steady tone, the window's tick every 33 ms
        {
            for (auto* p : p2->getParameters())
                p->setValueNotifyingHost (p->getDefaultValue());
            set2 (pid::midFreq, 1.0f);
            set2 (pid::midCut, 6.0f);
            double now = 1.0e7, nextBlock = now;
            int64 pos = 0;
            auto run = [&] (double ms, int size)            // size 0: no audio; returns the lowest and the highest angle of the needle, and of MID's lamp
            {
                float lo = 1.0e9f, hi = -1.0e9f, dim = 1.0e9f, bright = -1.0e9f;
                AudioBuffer<float> buf (2, jmax (1, size));
                MidiBuffer midi;
                for (const double end = now + ms; now < end; now += 1000.0 / 30.0)
                {
                    if (size == 0)
                        nextBlock = now;
                    for (; size > 0 && nextBlock <= now; nextBlock += 1000.0 * size / sr)
                    {
                        for (int i = 0; i < size; ++i, ++pos)
                            for (int c = 0; c < 2; ++c)
                                buf.setSample (c, i, 0.25f * (float) std::sin (2.0 * MathConstants<double>::pi * 700.0 * (double) pos / sr));
                        p2->processBlock (buf, midi);
                    }
                    v2.tick (now);
                    lo = jmin (lo, v2.meter.getAngleDeg());
                    hi = jmax (hi, v2.meter.getAngleDeg());
                    dim = jmin (dim, v2.mid.lamp.getBrightness());
                    bright = jmax (bright, v2.mid.lamp.getBrightness());
                }
                return std::array<float, 4> { lo, hi, dim, bright };
            };
            run (4000.0, longBlock);
            const auto steady = run (6000.0, longBlock);
            check1 ("K3 a steady tone in blocks 341 ms apart: the needle stands still (" + String (steady[0], 1) + " to " + String (steady[1], 1) + " deg)",
                    steady[1] - steady[0] <= 1.0f && steady[0] > geo::kNeedleMinDeg + 10.0f);
            check1 ("K3 ... and so does the lamp (" + String (steady[2], 2) + " to " + String (steady[3], 2) + ")", steady[3] - steady[2] <= 0.03f && steady[2] > 0.2f);
            run (3000.0, 0);
            check ("K3 ... the audio stops: at rest within 3 s", v2.meter.getAngleDeg(), geo::kNeedleMinDeg, 0.01f);
            run (3000.0, 512);
            check1 ("K3 blocks of 512: the needle is up", v2.meter.getAngleDeg() > geo::kNeedleMinDeg + 10.0f);
            run (1000.0, 0);
            check ("K3 ... the audio stops: at rest within 1 s, as before", v2.meter.getAngleDeg(), geo::kNeedleMinDeg, 0.01f);
            run (10000.0, 0);
            run (300.0, 512);
            run (1200.0, 0);
            check ("K3 a stop of 10 s is no gap between two blocks: 0.3 s of audio, at rest within 1.2 s", v2.meter.getAngleDeg(), geo::kNeedleMinDeg, 0.01f);
        }
    }

    // ---------------------------------------------------------------- W2 the digits and signs of a Korean or Japanese keyboard in every value box
    {
        allToDefault();
        struct T { ValueBox& box; String id; const char* text; float want; };
        for (const auto& t : { T { view->low.value, pid::lowCut, u8"\uff13.\uff15", 3.5f }, T { view->mid.value, pid::midCut, u8"\uff14", 4.0f },
                               T { view->high.value, pid::highCut, u8"\uff11\uff12 dB", 12.0f }, T { view->low.boostValue, pid::lowBoost, u8"\uff0b\uff12", 2.0f },
                               T { view->mid.boostValue, pid::midBoost, u8"\uff11\uff0c\uff15", 1.5f }, T { view->high.boostValue, pid::highBoost, u8"\uff16", 6.0f },
                               T { view->harmValue, pid::harm, u8"\uff15\uff10\uff05", 50.0f }, T { view->outputValue, pid::output, u8"\uff0d\uff13", -3.0f } })
        {
            typeInto (t.box, ko (t.text));
            check ("W2 full-width \"" + ko (t.text) + "\" typed for " + t.id, get (t.id), t.want, 0.001f);
        }
        allToDefault();
    }

    // ---------------------------------------------------------------- W3 the right and the middle button change nothing; W4 nor does the wheel during a drag
    {
        const bool wasFull = view->getShownView() == ViewId::Full;
        press (view->fullButton);
        allToDefault();
        Stage stage;
        stage.setSize (ed->getWidth(), ed->getHeight());
        stage.addAndMakeVisible (*ed);
        stage.setVisible (true);
        stage.addToDesktop (0);
        if (auto* peer = dynamic_cast<FakePeer*> (stage.getPeer()))
        {
            const auto type = MouseInputSource::InputSourceType::mouse;
            auto send = [&] (Component& c, Point<float> p, ModifierKeys mods, int msLater = 1)
            {
                clock += msLater;
                peer->handleMouseEvent (type, stage.getLocalPoint (&c, p), mods, MouseInputSource::defaultPressure, MouseInputSource::defaultOrientation, clock);
            };
            int menus = 0;
            const auto openMenu = view->gearButton.onClick;
            view->gearButton.onClick = [&] { ++menus; };         // (a real menu would open on the screen)
            auto all = [&]
            {
                MemoryBlock mb;
                proc->getStateInformation (mb);
                return mb.toBase64Encoding() + viewName (view->getShownView()) + String (menus) + "/" + String (gestures.begins) + "/" + String (gestures.ends)
                       + (view->high.value.isBeingEdited() ? " typing" : "");
            };
            StringArray reacted;
            // a click, a double-click and a drag with that button
            auto touch = [&] (const String& name, ModifierKeys button, Component& c, Point<float> at, Point<float> by)
            {
                const auto before = all();
                for (int rest : { 2000, 2000, 40 })
                {
                    send (c, at, {}, rest);
                    send (c, at, button);
                    send (c, at, {});
                }
                send (c, at, {}, 2000);
                send (c, at, button);
                for (int k = 1; k <= 8; ++k)
                    send (c, at + by * ((float) k / 8.0f), button);
                send (c, at + by, {});
                if (all() != before)
                    reacted.add (name);
            };
            auto touchAll = [&] (ModifierKeys button)
            {
                reacted.clear();
                press (view->fullButton);
                allToDefault();
                typeInto (view->mid.value, "4");         // both Undo and Redo have something to do
                typeInto (view->mid.value, "5");
                press (view->undoButton);
                const Point<float> up (0.0f, -40.0f);
                touch ("Undo", button, view->undoButton, centreOf (view->undoButton), {});
                touch ("Redo", button, view->redoButton, centreOf (view->redoButton), {});
                touch ("gear", button, view->gearButton, centreOf (view->gearButton), {});
                touch ("CUT", button, view->low.cut, centreOf (view->low.cut), up);
                touch ("BOOST", button, view->mid.boost, centreOf (view->mid.boost), up);
                touch ("HARMONICS", button, view->harmKnob, centreOf (view->harmKnob), up);
                touch ("OUTPUT", button, view->outputKnob, centreOf (view->outputKnob), up);
                touch ("selector's knob", button, view->low.selector, view->low.selector.knobCentre(), up);
                touch ("selector's number", button, view->mid.selector, view->mid.selector.numberCentre (2), {});
                touch ("IN", button, view->lever, view->lever.leverCentre(), {});
                touch ("TUBE", button, view->tubeLever, view->tubeLever.leverCentre(), {});
                touch ("value box", button, view->high.value, centreOf (view->high.value), {});
                view->high.value.hideEditor (true);
                touch ("Simple", button, view->simpleButton, centreOf (view->simpleButton), {});
                press (view->simpleButton);
                touch ("row", button, view->mid.selector, view->mid.selector.numberCentre (1), { 60.0f, 0.0f });
                touch ("Full", button, view->fullButton, centreOf (view->fullButton), {});
                press (view->fullButton);
                return reacted;
            };
            const auto byLeft = touchAll (left);
            check ("W3 the left button: every one of these controls answers (" + byLeft.joinIntoString (", ") + ")", (float) byLeft.size(), 15.0f, 0.0f);
            for (int button : { ModifierKeys::rightButtonModifier, ModifierKeys::middleButtonModifier })
            {
                const auto by = touchAll (ModifierKeys (button));
                check1 ("W3 the " + String (button == ModifierKeys::rightButtonModifier ? "right" : "middle") + " button changes nothing ("
                            + (by.isEmpty() ? String ("none answers") : by.joinIntoString (", ")) + ")", by.isEmpty());
            }
            // the right button pressed on top of the left one, and the left one let go first: the drag ends as one gesture
            allToDefault();
            const int b0 = gestures.begins, e0 = gestures.ends;
            auto& k = view->low.cut;
            const auto c = centreOf (k);
            send (k, c, {}, 2000);
            send (k, c, left);
            send (k, c.translated (0.0f, -30.0f), left);
            send (k, c.translated (0.0f, -40.0f), ModifierKeys (ModifierKeys::leftButtonModifier | ModifierKeys::rightButtonModifier));
            send (k, c.translated (0.0f, -40.0f), ModifierKeys (ModifierKeys::rightButtonModifier));
            send (k, c.translated (0.0f, -40.0f), {});
            check1 ("W3 a drag with the right button pressed on the way and let go last: one gesture, begun and ended", get (pid::lowCut) > 0.3f && gestures.begins == b0 + 1
                                                                                                                            && gestures.ends == e0 + 1);
            view->gearButton.onClick = openMenu;
            send (*view, { 600.0f, 60.0f }, {}, 2000);
        }
        stage.removeFromDesktop();
        stage.removeChildComponent (ed);

        auto dragWithWheel = [&] (Component& c, const String& id, Point<float> from, Point<float> by, bool wheel)
        {
            allToDefault();
            proc->undoManager.clearUndoHistory();
            const int b0 = gestures.begins, e0 = gestures.ends;
            c.mouseDown (mk (c, from, from, 1, false, left));
            view->mouseDown (mk (c, from, from, 1, false, left));
            c.mouseDrag (mk (c, from + by, from, 1, true, left));
            const float before = get (id);
            const int open = gestures.begins - gestures.ends;
            bool still = true;
            for (int k = 0; wheel && k < 2; ++k)
            {
                MouseWheelDetails w;
                w.deltaX = 0.0f;
                w.deltaY = -notch;
                w.isReversed = w.isSmooth = w.isInertial = false;
                clock += 300;
                c.mouseWheelMove (mk (c, from + by, from, 1, true, left), w);
                still = still && get (id) == before && gestures.begins - gestures.ends == open;
            }
            c.mouseDrag (mk (c, from + by + Point<float> (0.0f, -1.0f), from, 1, true, left));
            c.mouseUp (mk (c, from + by + Point<float> (0.0f, -1.0f), from, 1, true, left));
            view->mouseUp (mk (c, from + by + Point<float> (0.0f, -1.0f), from, 1, true, left));
            const float value = get (id);
            const int begun = gestures.begins - b0, ended = gestures.ends - e0;
            press (view->undoButton);
            return std::make_tuple (value, still, begun == ended ? begun : -1, get (id));
        };
        for (auto v : { ViewId::Full, ViewId::Simple })
        {
            press (v == ViewId::Full ? view->fullButton : view->simpleButton);
            auto& k = view->low.cut;
            auto& s = view->mid.selector;
            struct D { Component& c; String id, name; Point<float> from, by; };
            for (const auto& d : { D { k, pid::lowCut, "LOW CUT", centreOf (k), { 0.0f, -40.0f } },
                                   D { s, pid::midFreq, "MID's frequency", v == ViewId::Full ? s.knobCentre() : s.numberCentre (0),
                                       v == ViewId::Full ? Point<float> (0.0f, -50.0f) : s.numberCentre (2) - s.numberCentre (0) } })
            {
                const auto [plain, plainStill, plainGestures, plainBack] = dragWithWheel (d.c, d.id, d.from, d.by, false);
                const auto [value, still, count, back] = dragWithWheel (d.c, d.id, d.from, d.by, true);
                check1 ("W4 " + String (viewName (v)) + ": the wheel turned while " + d.name + " is dragged does nothing (" + String (value, 2) + ", without it " + String (plain, 2) + ")",
                        still && plainStill && value == plain && count == plainGestures && back == 0.0f && plainBack == 0.0f);
            }
        }
        press (wasFull ? view->fullButton : view->simpleButton);
        allToDefault();
        proc->undoManager.clearUndoHistory();
    }

    // ---------------------------------------------------------------- W6 Ctrl, Cmd and Shift: each is the fine drag, on every knob
    {
        press (view->fullButton);
        for (auto* k : { &view->low.cut, &view->high.boost, &view->harmKnob, &view->outputKnob })
            for (const auto& [key, name] : { std::make_pair ((int) ModifierKeys::ctrlModifier, "Ctrl"), std::make_pair ((int) ModifierKeys::commandModifier, "Cmd"),
                                             std::make_pair ((int) ModifierKeys::shiftModifier, "Shift") })
            {
                k->getParameter()->setValueNotifyingHost (0.25f);
                settle();
                const float from = (float) k->valueToProportionOfLength (k->getValue());
                const auto c = centreOf (*k);
                dragRaw (*k, c, c.translated (0.0f, -40.0f), ModifierKeys (ModifierKeys::leftButtonModifier | key));
                check ("W6 " + k->getParameter()->getParameterID() + ": " + name + " + drag 40 px = a tenth of it", (float) k->valueToProportionOfLength (k->getValue()) - from,
                       40.0f / 2500.0f, 0.002f);

                // the wheel too: ten notches with the key go as far as one without
                auto notches = [&] (int count, ModifierKeys mods, bool sideways)
                {
                    k->getParameter()->setValueNotifyingHost (0.25f);
                    settle();
                    const float before = (float) k->valueToProportionOfLength (k->getValue());
                    MouseWheelDetails w;
                    w.deltaX = sideways ? 0.5f * 120.0f / 256.0f : 0.0f;
                    w.deltaY = sideways ? 0.0f : 0.5f * 120.0f / 256.0f;
                    w.isReversed = w.isSmooth = w.isInertial = false;
                    for (int n = 0; n < count; ++n)
                        k->mouseWheelMove (mk (*k, c, c, 0, false, mods), w);
                    return (float) k->valueToProportionOfLength (k->getValue()) - before;
                };
                check ("W6 ... " + String (name) + " + ten notches of the wheel = one without it", notches (10, ModifierKeys (key), false), notches (1, {}, false), 0.002f);
                if (key == ModifierKeys::shiftModifier)
                    check ("W6 ... the same as a Mac sends it, sideways", notches (10, ModifierKeys (key), true), notches (1, {}, false), 0.002f);
            }
        allToDefault();
    }

    // ---------------------------------------------------------------- W7 a hint for everything, also for what is only engraved: names, captions, scales
    {
        for (auto v : { ViewId::Simple, ViewId::Full })
        {
            press (v == ViewId::Simple ? view->simpleButton : view->fullButton);
            (void) snapshot (*ed);
            const String none = MainView::defaultHint (v), where = "W7 " + String (viewName (v)) + ": ";
            StringArray without;
            int texts = 0;
            for (const auto& r : engraveLog())
                if (r.text != "KANNA" && r.text != "CUT EQUALIZER" && ! view->meter.getBounds().toFloat().contains (r.ink.getCentre()))
                {
                    ++texts;
                    if (view->hintFor (view->controlAt (r.ink.getCentre())) == none)
                        without.addIfNotAlreadyThere (r.text);
                }
            check1 (where + "a hint over every name, caption and number (" + String (texts) + " of them; without: " + without.joinIntoString (", ").substring (0, 120) + ")",
                    without.isEmpty() && texts > (v == ViewId::Simple ? 45 : 80));
            without.clear();
            for (auto* c : view->getChildren())
                if (c->isVisible() && c != &view->hintLabel && c != &view->versionLabel)
                {
                    bool mouse = false, below = false;
                    c->getInterceptsMouseClicks (mouse, below);
                    if (view->hintFor (mouse ? c : view->controlAt (c->getBounds().toFloat().getCentre())) == none)
                        without.add (c->getName() + " at " + c->getPosition().toString());
                }
            check1 (where + "... and over every control, lamp and curve (without: " + without.joinIntoString (", ") + ")", without.isEmpty());
            // the right one: each name and caption belongs to the control next to it
            struct N { String text; int which; String starts; };       // which: the how-manieth from the left
            const String cut (" CUT"), freq (ko (u8" 주파수"));
            const auto names = v == ViewId::Simple
                ? std::vector<N> { { "LOW", 0, "LOW" + cut }, { "MID", 0, "MID" + cut }, { "HIGH", 0, "HIGH" + cut }, { ko (u8"저음 깎기"), 0, "LOW" + cut },
                                   { ko (u8"고음 깎기"), 0, "HIGH" + cut }, { ko (u8"깎을 주파수 (Hz)"), 0, "LOW" + freq }, { ko (u8"깎을 주파수 (Hz)"), 2, "HIGH" + freq },
                                   { ko (u8"깎은 만큼 더해진 배음"), 0, ko (u8"HARMONICS — 출력 대비") }, { "HARMONICS", 0, ko (u8"HARMONICS — 출력 대비") },
                                   { "OUTPUT", 0, "OUTPUT" }, { ko (u8"나가는 크기"), 0, "OUTPUT" }, { "IN", 0, "IN" },
                                   { ko (u8"끄면 원음 그대로"), 0, "IN" }, { "-12", 0, "OUTPUT" }, { "+12", 0, "OUTPUT" } }
                : std::vector<N> { { "LOW", 0, "LOW" + cut }, { "HIGH", 0, "HIGH" + cut }, { "CUT dB", 1, "MID" + cut }, { "BOOST dB", 0, "LOW BOOST" }, { "BOOST dB", 2, "HIGH BOOST" },
                                   { "Hz", 0, "LOW" + freq }, { "Hz", 1, "MID" + freq }, { "SHELF", 0, "HIGH" + freq }, { "HARMONICS", 0, ko (u8"HARMONICS — 깎은") }, { "HARMONICS", 1, ko (u8"HARMONICS — 출력 대비") }, { "200", 0, ko (u8"HARMONICS — 깎은") },
                                   { "OUTPUT", 0, "OUTPUT" }, { "-12", 0, "OUTPUT" }, { "TUBE", 0, "TUBE" }, { "IN", 0, "IN" } };
            StringArray wrong;
            for (const auto& n : names)
            {
                std::vector<Point<float>> found;
                for (const auto& r : engraveLog())
                    if (r.text == n.text && ! view->meter.getBounds().toFloat().contains (r.ink.getCentre()))
                        found.push_back (r.ink.getCentre());
                std::sort (found.begin(), found.end(), [] (Point<float> a, Point<float> b) { return a.x < b.x; });
                const auto hint = n.which < (int) found.size() ? view->hintFor (view->controlAt (found[(size_t) n.which])) : String ("not there");
                if (! hint.startsWith (n.starts))
                    wrong.add (n.text + ": " + hint.substring (0, 24));
            }
            check1 (where + "... of the control they belong to (" + wrong.joinIntoString (" | ") + ")", wrong.isEmpty());
        }

        // the way JUCE delivers the mouse: resting on a caption, and on the same place after the view has changed under it
        press (view->simpleButton);
        Stage stage;
        stage.setSize (ed->getWidth(), ed->getHeight());
        stage.addAndMakeVisible (*ed);
        stage.setVisible (true);
        stage.addToDesktop (0);
        if (auto* peer = dynamic_cast<FakePeer*> (stage.getPeer()))
        {
            auto moveTo = [&] (Point<float> p)
            {
                clock += 100;
                peer->handleMouseEvent (MouseInputSource::InputSourceType::mouse, stage.getLocalPoint (view, p), {}, MouseInputSource::defaultPressure,
                                        MouseInputSource::defaultOrientation, clock);
                view->runTimerNow();
                return view->hintLabel.getText();
            };
            const Point<float> onCaption (geo::simple::moduleCentre (Mid), geo::simple::kRowCaptionTop + 0.5f * geo::simple::kCaptionHeight);
            const auto told = moveTo (onCaption);
            check1 ("W7 real mouse on the caption under MID's buttons: the hint bar tells about them (" + told.substring (0, 10) + ")", told.startsWith (ko (u8"MID 주파수")));
            check1 ("W7 real mouse on MID's knob: the knob's hint", moveTo (view->getLocalPoint (&view->mid.cut, centreOf (view->mid.cut))).startsWith ("MID CUT"));
            check1 ("W7 real mouse on the panel's title: what the plug-in does", moveTo ({ 200.0f, 40.0f }) == MainView::defaultHint (ViewId::Simple));
        }
        stage.removeFromDesktop();
        stage.removeChildComponent (ed);
        press (view->fullButton);
    }

    // ---------------------------------------------------------------- W8 one failed read of the settings file changes nothing on the screen, and loses nothing
    {
        view->settingsMenuChosen (2);
        view->settingsMenuChosen (12);
        press (view->simpleButton);
        settingsFile.replaceWithText ("<PROPERTIES><VALUE name=\"theme\" val=\"Da");        // half written
        press (view->fullButton);
        check1 ("W8 the settings file damaged while a window is open, then Full chosen: the window as it was, in the Full view",
                view->getShownView() == ViewId::Full && currentTheme() == ThemeId::Dark && ed->getWidth() == 1470);
        reopen();
        check1 ("W8 ... and saved whole: the next window opens Dark, 125 %, Full (" + savedValue ("theme") + ", " + savedValue ("scale") + ", " + savedValue ("view") + ")",
                view->getShownView() == ViewId::Full && currentTheme() == ThemeId::Dark && ed->getWidth() == 1470);
       #if JUCE_WINDOWS
        void* locked = kannaLockFile (settingsFile.getFullPathName().toRawUTF8());
        reopen();
        check1 ("W8 a window opened while another program holds the settings file: as the last one was, not Sakura at 100 %",
                locked != nullptr && view->getShownView() == ViewId::Full && currentTheme() == ThemeId::Dark && ed->getWidth() == 1470);
        kannaUnlockFile (locked);
        reopen();
        check1 ("W8 ... let go: the same", view->getShownView() == ViewId::Full && currentTheme() == ThemeId::Dark && ed->getWidth() == 1470);

        // the first window of a host: nothing is known from before
        auto state = [&] { return String (themeName (currentTheme())) + ", " + String (ed->getWidth()) + " px, " + viewName (view->getShownView()); };
        auto readAgain = [&] { SharedResourcePointer<ThemeManager>()->readAgain(); return state(); };
        ThemeManager::setSettingsFileForTesting (settingsFile);
        locked = kannaLockFile (settingsFile.getFullPathName().toRawUTF8());
        reopen();
        const auto held = state(), stillHeld = readAgain();
        kannaUnlockFile (locked);
        const auto letGo = readAgain();
        check1 ("W8 the first window while the file is held: " + held + ", a second later the same; the file let go: " + letGo,
                held == "Sakura, 1176 px, Simple" && stillHeld == held && letGo == "Dark, 1470 px, Full");

        // ... and something chosen in it before the file could be read: nothing of what the file holds is lost
        ThemeManager::setSettingsFileForTesting (settingsFile);
        locked = kannaLockFile (settingsFile.getFullPathName().toRawUTF8());
        reopen();
        kannaUnlockFile (locked);
        view->settingsMenuChosen (13);
        const auto chosen = savedValue ("theme") + ", " + savedValue ("scale") + ", " + savedValue ("view");
        const auto then = readAgain();
        check1 ("W8 ... 150 % chosen before the file was read again: saved " + chosen + ", then " + then, chosen == "Dark, 1.5, Full" && then == "Dark, 1764 px, Full");
        ThemeManager::setSettingsFileForTesting (settingsFile);
        locked = kannaLockFile (settingsFile.getFullPathName().toRawUTF8());
        reopen();
        view->settingsMenuChosen (10);
        const auto kept = state();
        kannaUnlockFile (locked);
        const auto later1 = readAgain();
        check1 ("W8 ... 75 % chosen while it is still held: " + kept + ", later " + later1 + "; in the file " + savedValue ("theme") + ", " + savedValue ("scale")
                    + ", " + savedValue ("view"),
                kept == "Sakura, 882 px, Simple" && later1 == kept && savedValue ("theme") == "Dark" && savedValue ("scale") == "1.5" && savedValue ("view") == "Full");
       #endif
        view->settingsMenuChosen (1);
        view->settingsMenuChosen (11);
    }

    // ---------------------------------------------------------------- W9 no window larger than the screen; the choice stays and counts again on a larger one
    {
        struct S { Rectangle<int> area; int menu; int w, h; const char* what; };
        const Rectangle<int> large (0, 0, 10000, 10000);
        for (const auto& s : { S { { 0, 0, 1920, 1040 }, 14, 1911, 884, "200 % on 1920 x 1040" }, S { { 0, 0, 1536, 824 }, 13, 1470, 680, "150 % on 1536 x 824 (a laptop at 125 %)" },
                               S { { -1280, 0, 1280, 680 }, 14, 1176, 544, "200 % on 1280 x 680" }, S { { 0, 0, 1024, 600 }, 11, 882, 408, "100 % on 1024 x 600" },
                               S { { 0, 0, 800, 600 }, 10, 735, 340, "75 % on 800 x 600" }, S { { 0, 0, 200, 100 }, 11, 588, 272, "100 % on 200 x 100" },
                               S { { 0, 0, 1920, 1040 }, 12, 1470, 680, "125 % on 1920 x 1040: it fits" }, S { {}, 14, 2352, 1088, "200 %, the screen not known" } })
        {
            KannaAudioProcessorEditor::setScreenAreaForTesting (large);
            view->settingsMenuChosen (s.menu);
            const auto chosen = savedValue ("scale");
            KannaAudioProcessorEditor::setScreenAreaForTesting (s.area);
            reopen();
            const auto whole = ed->getLocalArea (view, view->getLocalBounds());
            check1 ("W9 " + String (s.what) + ": the window opens at " + String (ed->getWidth()) + " x " + String (ed->getHeight()) + ", all of the panel in it",
                    ed->getWidth() == s.w && ed->getHeight() == s.h && whole == ed->getLocalBounds() && savedValue ("scale") == chosen);
            KannaAudioProcessorEditor::setScreenAreaForTesting (large);
            reopen();
            check1 ("W9 ... on a larger screen as chosen", ed->getWidth() == roundToInt (1176.0f * kScales[s.menu - 10]));
        }
        KannaAudioProcessorEditor::setScreenAreaForTesting ({ 0, 0, 1920, 1040 });
        view->settingsMenuChosen (14);
        String ticked;
        const auto menu = view->createSettingsMenu();
        for (PopupMenu::MenuItemIterator it (menu); it.next();)
            if (it.getItem().isTicked)
                ticked = it.getItem().text;
        check1 ("W9 200 % chosen on 1920 x 1040: the window grows to " + String (ed->getWidth()) + " x " + String (ed->getHeight()) + ", the menu says so (" + ticked + ")",
                ed->getWidth() == 1911 && ed->getHeight() == 884 && ticked.startsWith ("200 %") && ticked.length() > 5);
        KannaAudioProcessorEditor::setScreenAreaForTesting (large);
        view->settingsMenuChosen (11);
        check1 ("W9 100 % again", ed->getWidth() == 1176 && ed->getHeight() == 544);
    }

    // ---------------------------------------------------------------- W10 the letters stand in the middle of their line on a Mac too, whose font has them
    // higher in it. (Arial has them where the Mac's font has: here it stands in for it)
    {
        // the middle of what is drawn of "H0" under the middle of its box, in parts of the font's height (lift: drawn that much higher, in em)
        auto belowMiddle = [] (const Font& f, float lift = 0.0f)
        {
            Image img (Image::RGB, 300, 200, true, SoftwareImageType());
            {
                Graphics g (img);
                g.fillAll (Colours::white);
                g.setColour (Colours::black);
                g.setFont (f);
                g.addTransform (AffineTransform::translation (0.0f, -lift * f.getHeightInPoints()));
                g.drawText ("H0", 0, 0, 300, 200, Justification::centred, false);
            }
            int top = 200, bottom = 0;
            for (int y = 0; y < 200; ++y)
                for (int x = 0; x < 300; ++x)
                    if (img.getPixelAt (x, y).getBrightness() < 0.5f)
                    {
                        top = jmin (top, y);
                        bottom = jmax (bottom, y + 1);
                    }
            return (0.5f * (float) (top + bottom) - 100.0f) / f.getHeight();
        };
        const Font other (FontOptions ("Arial", 100.0f, Font::bold));
        const auto centred = withCapitalsCentred (other, capitalOf (other));
        const float own = belowMiddle (uiFont (100.0f, true)), raw = belowMiddle (other), after = belowMiddle (centred);
        say ("    the middle of the capitals under the middle of the line, in parts of its height: the window's font " + String (own, 3) + ", Arial " + String (raw, 3)
             + ", centred " + String (after, 3));
        check ("W10 the window's font: capitals and digits in the middle of a line", own, 0.048f, 0.012f);
        check1 ("W10 another font (Arial): higher up as it comes, as Malgun Gothic when centred, no larger, no wider", raw < 0.03f && std::abs (after - 0.048f) <= 0.012f
                    && centred.getHeight() == other.getHeight() && std::abs (centred.getHeightInPoints() - other.getHeightInPoints()) < 0.01f
                    && std::abs (GlyphArrangement::getStringWidth (centred, "HARMONICS") - GlyphArrangement::getStringWidth (other, "HARMONICS")) < 0.1f);
        check ("W10 ... and what is Malgun Gothic's already stays where it is", belowMiddle (withCapitalsCentred (uiFont (100.0f), capitalOf (uiFont (100.0f)))),
               belowMiddle (uiFont (100.0f)), 0.006f);
        // the Mac's font (Apple SD Gothic Neo) has its capitals 0.04 em above the baseline
        for (const float lift : { 0.04f, -0.04f })
            check ("W10 capitals that stand " + String (lift, 2) + " em above the baseline: as far down as the others",
                   belowMiddle (withCapitalsCentred (other, capitalOf (other).translated (0.0f, -lift)), lift), 0.048f, 0.012f);
    }

    // ---------------------------------------------------------------- V4 every text that is drawn, measured: how large it is (em px), how well
    // it stands out against the picture behind it, that none is cut off, squeezed or over another (tools/DrawnText.h)
    {
        struct Seen { DrawnText t; String kind; };
        auto kindOf = [] (const String& s)
        {
            if (StringArray { "KANNA", "LOW", "MID", "HIGH", "HARMONICS", "OUTPUT", "TUBE", "IN" }.contains (s))
                return String ("name");
            if (s.containsOnly ("0123456789.+-k%") || s == "dB")
                return String ("number");
            for (auto c = s.getCharPointer(); ! c.isEmpty(); ++c)
                if (*c >= 0xac00)
                    return String ("caption");
            return String ("other");
        };
        // the window is drawn once more, part by part, by a context that writes the texts down and leaves them out of the picture
        float stretch = 1.0f;
        auto drawnTexts = [&] (float scale)
        {
            Image bare (Image::RGB, roundToInt ((float) geo::kWidth * scale), roundToInt ((float) geo::kHeight * scale), true, SoftwareImageType());
            std::vector<Seen> all;
            {
                TextSpy spy (bare, scale, false, stretch);
                Graphics g (spy);
                g.addTransform (AffineTransform::scale (scale));
                auto take = [&] (std::function<String (const String&)> kind)
                {
                    dropEdges (spy.texts);
                    for (const auto& t : spy.texts)
                        all.push_back ({ t, kind (t.text) });
                    spy.texts.clear();
                };
                drawFaceplate (g, pal(), view->getShownView());
                take (kindOf);
                for (auto* c : view->getChildren())
                    if (c->isVisible())
                    {
                        {
                            Graphics::ScopedSaveState state (g);
                            g.reduceClipRegion (c->getBounds());
                            g.setOrigin (c->getPosition());
                            c->paintEntireComponent (g, false);
                        }
                        const bool value = dynamic_cast<ValueBox*> (c) != nullptr || dynamic_cast<StepSelector*> (c) != nullptr;
                        take ([&] (const String&) { return String (value ? "value" : c == &view->hintLabel ? "hint" : ! c->isEnabled() ? "greyed" : "other"); });
                    }
            }
            for (auto& s : all)
                s.t.contrast = contrastBehind (bare, s.t.box * scale, s.t.colour);
            return all;
        };
        auto widest = [&] (bool on)
        {
            allToDefault();
            proc->undoManager.clearUndoHistory();
            if (on)
            {
                for (int b = 0; b < kNumBands; ++b)
                {
                    setP (cutId (b), 12.0f);
                    setP (boostId (b), 6.0f);
                }
                setP (pid::harm, 199.9f);
                setP (pid::tube, 0.0f);
                typeInto (view->outputValue, "-12");        // (an edit: Undo is lit)
            }
            view->runTimerNow();
        };
        for (auto v : { ViewId::Simple, ViewId::Full })
            for (int theme : { 1, 2 })
            {
                press (v == ViewId::Simple ? view->simpleButton : view->fullButton);
                view->settingsMenuChosen (theme);
                const bool simple = v == ViewId::Simple;
                const String where = "V4 " + String (viewName (v)) + ", " + themeName (currentTheme());
                std::map<String, float> smallest, weakest;
                std::map<String, String> weakestText;
                StringArray thin, clipped, over;
                int count = 0;
                for (bool wide : { false, true })
                {
                    widest (wide);
                    const auto texts = drawnTexts (1.0f);
                    count = (int) texts.size();
                    for (const auto& [t, kind] : texts)
                    {
                        if (! smallest.count (kind) || t.em < smallest[kind])
                            smallest[kind] = t.em;
                        const String group = kind == "greyed" ? "greyed" : "text";
                        if (! weakest.count (group) || t.contrast < weakest[group])
                        {
                            weakest[group] = t.contrast;
                            weakestText[group] = t.text;
                        }
                        if (simple && (kind == "name" || kind == "value") && ! t.bold)
                            thin.add (t.text);
                    }
                }
                String line = "    " + where + " (" + String (count) + " texts, smallest in em px at 100 %):";
                for (const auto& [kind, h] : smallest)
                    line << " " << kind << " " << String (h, 2) << ",";
                say (line + " lowest contrast " + String (weakest["text"], 2) + " (" + weakestText["text"] + "), greyed out " + String (weakest["greyed"], 2));
                auto least = [&] (const char* kind, float px) { return smallest.count (kind) && smallest[kind] >= px - 0.01f; };
                check1 (where + ": sizes in em px (" + (simple ? "names 18, values 20, captions and hint bar 15, numbers and the rest 13"
                                                                : "names and values 14, hint bar 15, numbers and the rest 12.5") + " or more)",
                        simple ? least ("name", 18.0f) && least ("value", 20.0f) && least ("caption", 15.0f) && least ("hint", 15.0f)
                                     && least ("number", 13.0f) && least ("other", 13.0f) && least ("greyed", 13.0f)
                               : least ("name", 14.0f) && least ("value", 14.0f) && least ("hint", 15.0f) && least ("number", 12.5f)
                                     && least ("other", 12.5f) && least ("greyed", 12.5f));
                check1 (where + ": names and values in bold (" + thin.joinIntoString (", ") + ")", thin.isEmpty());
                check1 (where + ": every text at 4.5 : 1 or more against what is behind it", weakest["text"] >= 4.5f);
                check1 (where + ": a greyed out button's text at 3 : 1 or more", weakest["greyed"] >= 3.0f);
                for (int k = 0; k < 2 * (int) std::size (kScales); ++k)
                {
                    const float scale = kScales[k % (int) std::size (kScales)];
                    if (const float wide = k < (int) std::size (kScales) ? 1.0f : kWiderFont; wide != stretch)
                    {
                        stretch = wide;                 // the second time round
                        setFontStretchForTesting (stretch);
                        reopen();
                        view->runTimerNow();
                    }
                    const auto texts = drawnTexts (scale);
                    for (size_t i = 0; i < texts.size(); ++i)
                    {
                        const auto& a = texts[i].t;
                        if (a.cutOff || a.squeezed)
                            clipped.add (a.text + " (" + String (scale, 2) + ")");
                        for (size_t j = i + 1; j < texts.size(); ++j)
                            if (a.box.intersects (texts[j].t.box))
                                over.add (a.text + " / " + texts[j].t.text + " (" + String (scale, 2) + ")");
                    }
                }
                stretch = 1.0f;
                setFontStretchForTesting (stretch);
                reopen();
                check1 (where + ": at every UI scale, also with a wider font, no text cut off or squeezed (" + clipped.joinIntoString (", ").substring (0, 200) + ")", clipped.isEmpty());
                check1 (where + ": ... and none over another (" + over.joinIntoString (", ").substring (0, 200) + ")", over.isEmpty());

                // the lines and shapes that say something, in the picture at 200 %: each against what lies next to it
                {
                    allToDefault();
                    setP (pid::lowCut, 4.0f);           // the pointer at 12 o'clock
                    view->settingsMenuChosen (14);
                    settle();
                    const auto lit = snapshot (*ed);
                    setP (pid::bypass, 1.0f);
                    settle();
                    const auto out = snapshot (*ed);
                    setP (pid::bypass, 0.0f);
                    auto at = [] (const Image& img, Point<float> p) { return img.getPixelAt (roundToInt (p.x * 2.0f), roundToInt (p.y * 2.0f)); };
                    const auto knob = view->low.cut.getBounds().toFloat().getCentre();
                    const float R = view->low.cut.getProperties()["headRadius"], k = R / geo::kCutRadius;
                    const auto pivot = simple ? Point<float> (geo::simple::kMeterX, geo::simple::kMeterY)
                                                    + Point<float> (geo::kPivotX - geo::kMeterX, geo::kPivotY - geo::kMeterY) * geo::simple::kMeterScale
                                              : Point<float> (geo::kPivotX, geo::kPivotY);
                    const float ms = simple ? geo::simple::kMeterScale : 1.0f, a = geo::kNeedleMinDeg * MathConstants<float>::pi / 180.0f;
                    auto onNeedle = [&] (float radius, float aside) { return pivot + Point<float> (std::sin (a), -std::cos (a)) * (radius * ms) + Point<float> (std::cos (a), std::sin (a)) * aside; };
                    const auto lamp = view->lever.getPosition().toFloat() + view->lever.lampCentre();
                    std::vector<std::pair<String, float>> shapes;
                    shapes.push_back ({ "the knob's pointer line", contrastOf (at (lit, knob.translated (0.0f, -0.67f * R)), at (lit, knob.translated (0.11f * R, -0.67f * R))) });
                    shapes.push_back ({ "a line of its scale", contrastOf (at (lit, knob.translated (0.0f, -63.5f * k)), at (lit, knob.translated (6.0f, -63.5f * k))) });
                    shapes.push_back ({ "the needle", contrastOf (at (lit, onNeedle (62.0f, 0.0f)), at (lit, onNeedle (62.0f, -5.0f))) });
                    shapes.push_back ({ "IN's lamp, lit against out", contrastOf (at (lit, lamp), at (out, lamp)) });
                    shapes.push_back ({ "IN's lamp, lit against its rim", contrastOf (at (lit, lamp), at (lit, lamp.translated (6.5f * view->lever.getScale(), 0.0f))) });
                    // a chosen button against the one next to it: the strongest edge met on the way across the border (its outline)
                    auto edgeBetween = [&] (Rectangle<float> chosen, Rectangle<float> next)
                    {
                        const float border = chosen.getX() < next.getX() ? 0.5f * (chosen.getRight() + next.getX()) : 0.5f * (chosen.getX() + next.getRight());
                        const float y = chosen.getY() + 6.0f, away = chosen.getX() < next.getX() ? 1.0f : -1.0f;
                        const auto beside = at (lit, { border + 8.0f * away, y });
                        float edge = 0.0f;
                        for (float x = -4.0f; x <= 4.0f; x += 0.5f)
                            edge = jmax (edge, contrastOf (at (lit, { border + x, y }), beside));
                        return edge;
                    };
                    {
                        auto& on = simple ? view->simpleButton : view->fullButton;
                        auto& other = simple ? view->fullButton : view->simpleButton;
                        shapes.push_back ({ "the chosen half of the switch against the other", edgeBetween (on.getBounds().toFloat(), other.getBounds().toFloat()) });
                        check1 (where + ": the chosen half of the switch: pink with dark letters on Sakura, green with white ones on Dark",
                                pal().light ? pal().onBg.getHue() > 0.9f && pal().onBg.getPerceivedBrightness() > 0.75f && pal().onText.getPerceivedBrightness() < 0.35f
                                            : std::abs (pal().onBg.getHue() - 0.4f) < 0.06f && pal().onText == Colours::white);
                    }
                    {
                        // the lever stands up: the strongest edge met on the way from its middle out to the panel, against the panel
                        const auto mid = view->lever.getPosition().toFloat() + view->lever.leverCentre() + Point<float> (0.0f, -12.0f * view->lever.getScale());
                        const float half = 4.4f * view->lever.getScale();
                        float edge = 0.0f;
                        for (float x = 0.0f; x <= half + 1.0f; x += 0.5f)
                            edge = jmax (edge, contrastOf (at (lit, mid.translated (-x, 0.0f)), at (lit, mid.translated (-half - 5.0f, 0.0f))));
                        shapes.push_back ({ "the IN lever against the panel", edge });
                    }
                    if (simple)
                    {
                        auto& s = view->mid.selector;       // 500 Hz is chosen
                        const auto origin = s.getPosition().toFloat();
                        shapes.push_back ({ "the chosen frequency against the next", edgeBetween (s.buttonBounds (0) + origin, s.buttonBounds (1) + origin) });
                    }
                    float least3 = 100.0f;
                    line = "    " + where + ":";
                    for (const auto& [what, c] : shapes)
                    {
                        line << " " << what << " " << String (c, 1) << ",";
                        least3 = jmin (least3, c);
                    }
                    say (line.dropLastCharacters (1));
                    check1 (where + ": lines and shapes that say something at 3 : 1 or more", least3 >= 3.0f);
                    if (simple)
                    {
                        auto& s = view->mid.selector;
                        float worst = 100.0f;
                        for (int i : { 0, 1 })                  // the chosen one, another
                            for (bool down : { false, true })
                            {
                                const auto e = mk (s, s.numberCentre (i), s.numberCentre (i), 1, false, down ? left : ModifierKeys());
                                if (down) s.mouseDown (e);
                                else      s.mouseMove (e);
                                const auto fill = at (snapshot (*ed), s.getPosition().toFloat() + s.buttonBounds (i).getTopLeft() + Point<float> (8.0f, 7.0f));
                                worst = jmin (worst, contrastOf (fill, i == 0 ? pal().onText : pal().wellText));
                                s.mouseExit (e);
                            }
                        check1 (where + ": the text of a button under the mouse, and pressed, at 4.5 : 1 or more (" + String (worst, 2) + ")", worst >= 4.5f);

                        auto& box = view->mid.value;
                        box.showEditor();
                        float typed = 0.0f, frame = 0.0f;
                        if (auto* te = box.getCurrentTextEditor())
                        {
                            const auto bg = te->findColour (TextEditor::backgroundColourId);
                            const auto marked = bg.overlaidWith (te->findColour (TextEditor::highlightColourId));
                            typed = jmin (contrastOf (te->findColour (TextEditor::textColourId), bg), contrastOf (te->findColour (TextEditor::highlightedTextColourId), marked));
                            frame = contrastOf (te->findColour (TextEditor::focusedOutlineColourId), bg);
                        }
                        box.hideEditor (true);
                        check1 (where + ": typing a value: the text, marked or not, at 4.5 : 1 or more (" + String (typed, 2) + "), the frame at 3 : 1 or more ("
                                    + String (frame, 2) + ")", typed >= 4.5f && frame >= 3.0f);
                    }
                    view->settingsMenuChosen (11);
                }
            }
        view->settingsMenuChosen (1);
        allToDefault();
        proc->undoManager.clearUndoHistory();
    }

    // ---------------------------------------------------------------- V8 pictures with audio running (the ones in docs/ are the 200 % ones)
    {
        setP (pid::lowFreq, 1.0f);
        setP (pid::lowCut, 5.0f);
        setP (pid::midFreq, 1.0f);
        setP (pid::midCut, 3.0f);
        setP (pid::highCut, 2.0f);
        press (view->simpleButton);
        auto play = [&]         // every picture shows the same moment of the audio
        {
            audioPos = 0;
            runAudio (1.0);
            view->runTimerNow();
        };
        for (int theme : { 1, 2 })
        {
            view->settingsMenuChosen (theme);
            const String name = "_simple_" + String (themeName (currentTheme())).toLowerCase();
            for (int scale : { 10, 14, 11 })
            {
                view->settingsMenuChosen (scale);
                play();
                check1 ("V8 live: the needle is off its rest, LOW's lamp is lit", view->meter.getAngleDeg() > -47.0f && view->low.lamp.getBrightness() > 0.12f);
                shot (name + (scale == 10 ? "_75.png" : scale == 14 ? "_200.png" : ".png"));
            }
            setP (pid::lowBoost, 2.0f);
            setP (pid::highBoost, 3.5f);
            setP (pid::tube, 0.0f);
            play();
            shot (name + "_full_3.png");
            setP (pid::tube, 1.0f);
            press (view->fullButton);
            view->settingsMenuChosen (14);
            play();
            shot ("_full_" + String (themeName (currentTheme())).toLowerCase() + "_200.png");
            view->settingsMenuChosen (11);
            press (view->simpleButton);
            for (const auto& id : { pid::lowBoost, pid::highBoost })
                setP (id, 0.0f);
        }
        view->settingsMenuChosen (1);
        allToDefault();
        proc->undoManager.clearUndoHistory();
    }

    // ================================================================ closing the window in the middle of a drag
    {
        const int b0 = gestures.begins, e0 = gestures.ends;
        auto& knob = view->mid.cut;
        const auto c = centreOf (knob);
        knob.mouseDown (mk (knob, c, c, 1, false, left));
        view->mouseDown (mk (knob, c, c, 1, false, left));
        knob.mouseDrag (mk (knob, c + Point<float> (0.0f, -20.0f), c, 1, true, left));
        check1 ("a drag is under way (gesture open)", gestures.begins == b0 + 1 && gestures.ends == e0);
        edOwner.reset();
        check1 ("the window closed mid-drag: the gesture is ended", gestures.begins == b0 + 1 && gestures.ends == e0 + 1);
        edOwner.reset (proc->createEditor());
        ed = dynamic_cast<KannaAudioProcessorEditor*> (edOwner.get());
        view = &ed->getView();
        settle();
    }

    // ================================================================ state
    {
        setP (pid::lowFreq, 2.0f);
        setP (pid::lowCut, 3.3f);
        setP (pid::midFreq, 1.0f);
        setP (pid::midCut, 7.7f);
        setP (pid::highFreq, 0.0f);
        setP (pid::highCut, 11.0f);
        setP (pid::harm, 137.0f);
        setP (pid::output, -4.5f);
        setP (pid::bypass, 1.0f);
        setP (pid::lowBoost, 1.25f);
        setP (pid::midBoost, 4.4f);
        setP (pid::highBoost, 6.0f);
        setP (pid::tube, 0.0f);         // on in a new instance: off makes its round trip mean something
        MemoryBlock mb;
        proc->getStateInformation (mb);
        auto proc2 = std::make_unique<KannaAudioProcessor>();
        proc2->setStateInformation (mb.getData(), (int) mb.getSize());
        int mism = 0, count = 0;
        for (auto* p : proc->getParameters())
            if (auto* a = dynamic_cast<RangedAudioParameter*> (p))
            {
                ++count;
                if (std::abs (a->getValue() - proc2->apvts.getParameter (a->paramID)->getValue()) > 1.0e-6f)
                    ++mism;
            }
        check ("M26 thirteen parameters", (float) count, 13.0f, 0.0f);
        check ("M26 state round trip mismatches (boosts and TUBE included)", (float) mism, 0.0f, 0.0f);
        check ("M26 ... TUBE off loaded into an instance where it was on", proc2->apvts.getParameter (pid::tube)->getValue(), 0.0f, 0.0f);

        // a state without some of the parameters loads them at their defaults, whatever the instance had before
        auto xml = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        check1 ("M26 state is KannaState version 1", xml != nullptr && xml->hasTagName ("KannaState") && xml->getIntAttribute ("version") == 1);
        int removed = 0;
        if (xml != nullptr)
            if (auto* st = xml->getChildByName (proc->apvts.state.getType()))
                for (auto* id : { "harm", "highCut", "midFreq" })
                    for (auto* e = st->getFirstChildElement(); e != nullptr; e = e->getNextElement())
                        if (e->getStringAttribute ("id") == id)
                        {
                            st->removeChildElement (e, true);
                            ++removed;
                            break;
                        }
        check ("M26 a state with three parameters missing built", (float) removed, 3.0f, 0.0f);
        MemoryBlock old;
        if (xml != nullptr)
            AudioProcessor::copyXmlToBinary (*xml, old);
        proc2->setStateInformation (old.getData(), (int) old.getSize());      // proc2 still has 137 %, 11 dB, 700 Hz
        auto get2 = [&] (const String& id) { auto* p = proc2->apvts.getParameter (id); return p->convertFrom0to1 (p->getValue()); };
        check ("M26 missing Harmonics -> 100 %", get2 (pid::harm), 100.0f, 1.0e-4f);
        check ("M26 missing High Cut -> 0 dB", get2 (pid::highCut), 0.0f, 0.0f);
        check ("M26 missing Mid Freq -> 500 Hz", get2 (pid::midFreq), 0.0f, 0.0f);
        check ("M26 the rest loads", get2 (pid::lowCut), 3.3f, 1.0e-3f);
        check ("M26 ... TUBE as saved (off)", get2 (pid::tube), 0.0f, 0.0f);
        // a state without TUBE is one saved by 1.0 or 1.1: TUBE goes off, also where it was on
        {
            auto noTube = AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
            bool found = false;
            if (noTube != nullptr)
                if (auto* st = noTube->getChildByName (proc->apvts.state.getType()))
                    for (auto* e = st->getFirstChildElement(); e != nullptr; e = e->getNextElement())
                        if (e->getStringAttribute ("id") == pid::tube)
                        {
                            st->removeChildElement (e, true);
                            found = true;
                            break;
                        }
            MemoryBlock withoutTube;
            if (noTube != nullptr)
                AudioProcessor::copyXmlToBinary (*noTube, withoutTube);
            auto* q = proc2->apvts.getParameter (pid::tube);
            q->setValueNotifyingHost (1.0f);
            proc2->setStateInformation (withoutTube.getData(), (int) withoutTube.getSize());
            check1 ("M26 a state without TUBE (as 1.0 / 1.1 saved them), loaded where TUBE was on: TUBE off", found && get2 (pid::tube) == 0.0f);
            check ("M26 ... the rest as saved", get2 (pid::midBoost), 4.4f, 1.0e-3f);
            q->setValueNotifyingHost (1.0f);
            proc2->setStateInformation (mb.getData(), (int) mb.getSize());
            check ("M26 ... and a state that has TUBE (off) loads it as saved", get2 (pid::tube), 0.0f, 0.0f);
        }
        {
            auto fresh = std::make_unique<KannaAudioProcessor>();
            check ("M26 a new instance has TUBE on", fresh->apvts.getParameter (pid::tube)->getValue(), 1.0f, 0.0f);
        }
        proc2->setStateInformation ("garbage", 7);
        check ("M26 a damaged state changes nothing", get2 (pid::lowCut), 3.3f, 1.0e-3f);

        // a state written by Kanna 1.0.0: the text its getStateInformation() wrote (the one in tests/data, which its VST3
        // saved), stored the way AudioProcessor::copyXmlToBinary stores it. Loaded where the boosts are up: they go to 0 dB.
        {
            const String old100 ("<?xml version=\"1.0\" encoding=\"UTF-8\"?> <KannaState version=\"1\"><KANNA>"
                                 "<PARAM id=\"bypass\" value=\"0.0\"/><PARAM id=\"harm\" value=\"137.0\"/>"
                                 "<PARAM id=\"highCut\" value=\"11.0\"/><PARAM id=\"highFreq\" value=\"0.0\"/>"
                                 "<PARAM id=\"lowCut\" value=\"3.299999952316284\"/><PARAM id=\"lowFreq\" value=\"2.0\"/>"
                                 "<PARAM id=\"midCut\" value=\"7.699999809265137\"/><PARAM id=\"midFreq\" value=\"1.0\"/>"
                                 "<PARAM id=\"output\" value=\"-4.5\"/></KANNA></KannaState>");
            MemoryBlock v100;
            {
                MemoryOutputStream os (v100, false);
                os.writeInt (0x21324356);       // "VC2!"
                os.writeInt ((int) old100.getNumBytesAsUTF8());
                os.write (old100.toRawUTF8(), old100.getNumBytesAsUTF8());
                os.writeByte (0);
            }
            auto proc3 = std::make_unique<KannaAudioProcessor>();
            for (const auto* id : { &pid::lowBoost, &pid::midBoost, &pid::highBoost })
            {
                auto* q = proc3->apvts.getParameter (*id);
                q->setValueNotifyingHost (q->convertTo0to1 (5.0f));
            }
            proc3->apvts.getParameter (pid::tube)->setValueNotifyingHost (1.0f);
            proc3->setStateInformation (v100.getData(), (int) v100.getSize());
            auto get3 = [&] (const String& id) { auto* q = proc3->apvts.getParameter (id); return q->convertFrom0to1 (q->getValue()); };
            check1 ("M26 a Kanna 1.0.0 state (" + String ((int) v100.getSize()) + " bytes, as tests/data holds it) loads: the nine as saved",
                    get3 (pid::lowFreq) == 2.0f && std::abs (get3 (pid::lowCut) - 3.3f) < 1.0e-3f && get3 (pid::midFreq) == 1.0f
                        && std::abs (get3 (pid::midCut) - 7.7f) < 1.0e-3f && get3 (pid::highFreq) == 0.0f
                        && std::abs (get3 (pid::highCut) - 11.0f) < 1.0e-3f && std::abs (get3 (pid::harm) - 137.0f) < 1.0e-3f
                        && std::abs (get3 (pid::output) + 4.5f) < 1.0e-3f && get3 (pid::bypass) == 0.0f);
            check1 ("M26 ... and every BOOST at 0 dB (they were at 5 dB before)",
                    get3 (pid::lowBoost) == 0.0f && get3 (pid::midBoost) == 0.0f && get3 (pid::highBoost) == 0.0f);
            check1 ("M26 ... and TUBE off (it was on before)", get3 (pid::tube) == 0.0f);
            check1 ("M26 ... and nothing to undo", ! proc3->undoManager.canUndo());
        }

        // a state written by Kanna 1.1.0: the text its getStateInformation() wrote into tests/data/state_1.1.0_vst3.bin
        // (saved by the public 1.1.0 Windows VST3 through KannaHost). Loaded where TUBE is on: the twelve as saved, TUBE off.
        {
            const String old110 ("<?xml version=\"1.0\" encoding=\"UTF-8\"?> <KannaState version=\"1\"><KANNA>"
                                 "<PARAM id=\"bypass\" value=\"0.0\"/><PARAM id=\"harm\" value=\"85.0\"/>"
                                 "<PARAM id=\"highBoost\" value=\"4.199999809265137\"/><PARAM id=\"highCut\" value=\"6.599999904632568\"/>"
                                 "<PARAM id=\"highFreq\" value=\"1.0\"/><PARAM id=\"lowBoost\" value=\"1.5\"/>"
                                 "<PARAM id=\"lowCut\" value=\"5.199999809265137\"/><PARAM id=\"lowFreq\" value=\"1.0\"/>"
                                 "<PARAM id=\"midBoost\" value=\"3.299999952316284\"/><PARAM id=\"midCut\" value=\"2.399999856948853\"/>"
                                 "<PARAM id=\"midFreq\" value=\"2.0\"/><PARAM id=\"output\" value=\"2.5\"/></KANNA></KannaState>");
            MemoryBlock v110;
            {
                MemoryOutputStream os (v110, false);
                os.writeInt (0x21324356);       // "VC2!"
                os.writeInt ((int) old110.getNumBytesAsUTF8());
                os.write (old110.toRawUTF8(), old110.getNumBytesAsUTF8());
                os.writeByte (0);
            }
            auto proc4 = std::make_unique<KannaAudioProcessor>();
            proc4->apvts.getParameter (pid::tube)->setValueNotifyingHost (1.0f);
            proc4->setStateInformation (v110.getData(), (int) v110.getSize());
            auto get4 = [&] (const String& id) { auto* q = proc4->apvts.getParameter (id); return q->convertFrom0to1 (q->getValue()); };
            check1 ("M26 a Kanna 1.1.0 state (" + String ((int) v110.getSize()) + " bytes, as tests/data holds it) loads: the twelve as saved",
                    get4 (pid::lowFreq) == 1.0f && std::abs (get4 (pid::lowCut) - 5.2f) < 1.0e-3f && std::abs (get4 (pid::lowBoost) - 1.5f) < 1.0e-3f
                        && get4 (pid::midFreq) == 2.0f && std::abs (get4 (pid::midCut) - 2.4f) < 1.0e-3f && std::abs (get4 (pid::midBoost) - 3.3f) < 1.0e-3f
                        && get4 (pid::highFreq) == 1.0f && std::abs (get4 (pid::highCut) - 6.6f) < 1.0e-3f && std::abs (get4 (pid::highBoost) - 4.2f) < 1.0e-3f
                        && std::abs (get4 (pid::harm) - 85.0f) < 1.0e-3f && std::abs (get4 (pid::output) - 2.5f) < 1.0e-3f && get4 (pid::bypass) == 0.0f);
            check1 ("M26 ... and TUBE off (it was on before)", get4 (pid::tube) == 0.0f);
            check1 ("M26 ... and nothing to undo", ! proc4->undoManager.canUndo());
        }
    }

    // ================================================================ audio thread odds and ends through the real processor
    {
        // processBlock before prepareToPlay: the input goes through untouched
        auto fresh = std::make_unique<KannaAudioProcessor>();
        fresh->setPlayConfigDetails (2, 2, sr, block);
        AudioBuffer<float> buf (2, block);
        MidiBuffer midi;
        for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, signal, c, 0, block);
        fresh->processBlock (buf, midi);
        bool same = true;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block; ++i)
                same = same && buf.getSample (c, i) == signal.getSample (c, i);
        check1 ("processBlock before prepareToPlay passes the input through", same);

        // reset(): what was in the filters is gone
        auto* cut = fresh->apvts.getParameter (pid::lowCut);
        cut->setValueNotifyingHost (1.0f);
        fresh->prepareToPlay (sr, block);
        for (int k = 0; k < 20; ++k)
        {
            for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, signal, c, k * block, block);
            fresh->processBlock (buf, midi);
        }
        fresh->reset();
        buf.clear();
        fresh->processBlock (buf, midi);
        check ("after reset() silence in is silence out (peak)", buf.getMagnitude (0, block), 0.0f, 0.0f);
        check ("latency reported", (float) fresh->getLatencySamples(), 0.0f, 0.0f);
        check ("tail reported (s)", (float) fresh->getTailLengthSeconds(), 0.05f, 1.0e-6f);
        check1 ("double precision offered", fresh->supportsDoublePrecisionProcessing());
        check1 ("the host's bypass is the Bypass parameter", fresh->getBypassParameter() == fresh->apvts.getParameter (pid::bypass));
        // no presets; the one program a host can list (an Audio Unit lists it as a factory preset, and JUCE's wrapper
        // would call an empty name "Untitled") is called None
        check1 ("one program, named None (got " + String (fresh->getNumPrograms()) + ", \"" + fresh->getProgramName (0) + "\")",
                fresh->getNumPrograms() == 1 && fresh->getProgramName (0) == "None" && fresh->getCurrentProgram() == 0);
    }

    // ================================================================ M32 TUBE through the real processor (48 kHz, blocks of 512,
    // a 100 Hz tone at -6 dBFS, nothing cut): what it adds, its switch, HARMONICS, Bypass, the meters
    {
        const double fs = 48000.0;
        const int blk = 512;
        auto toneAt = [&] (int i) { return (float) (0.5 * std::sin (2.0 * MathConstants<double>::pi * 100.0 * i / fs)); };
        struct Run { std::vector<float> x, y; float harmTotalDb = -120.0f, bandDb[kNumBands] {}; };
        // 'blocks' blocks of the tone (or silence); hook (k) is called before block k (to switch things)
        auto run = [&] (bool tubeOn, int blocks, bool silent, std::function<void (KannaAudioProcessor&, int)> hook = {}, float harm = 100.0f)
        {
            Run r;
            auto p = std::make_unique<KannaAudioProcessor>();
            p->setPlayConfigDetails (2, 2, fs, blk);
            p->apvts.getParameter (pid::tube)->setValueNotifyingHost (tubeOn ? 1.0f : 0.0f);
            auto* hq = p->apvts.getParameter (pid::harm);
            hq->setValueNotifyingHost (hq->convertTo0to1 (harm));
            p->prepareToPlay (fs, blk);
            AudioBuffer<float> buf (2, blk);
            MidiBuffer midi;
            for (int k = 0; k < blocks; ++k)
            {
                if (hook)
                    hook (*p, k);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < blk; ++i)
                        buf.setSample (c, i, silent ? 0.0f : toneAt (k * blk + i));
                for (int i = 0; i < blk; ++i)
                    r.x.push_back (buf.getSample (0, i));
                p->processBlock (buf, midi);
                for (int i = 0; i < blk; ++i)
                    r.y.push_back (buf.getSample (0, i));
            }
            r.harmTotalDb = p->harmTotalDb.load();
            for (int b = 0; b < kNumBands; ++b)
                r.bandDb[b] = p->harmDb[b].load();
            return r;
        };
        auto same = [] (const Run& r, size_t from) { return std::equal (r.x.begin() + (long) from, r.x.end(), r.y.begin() + (long) from); };
        auto peakAdded = [] (const Run& r, size_t from, size_t to)
        {
            float m = 0.0f;
            for (size_t i = from; i < jmin (to, r.x.size()); ++i)
                m = jmax (m, std::abs (r.y[i] - r.x[i]));
            return m;
        };
        const auto at = [&] (double seconds) { return (size_t) std::lround (seconds * fs); };

        const auto quiet = run (true, 40, true);
        float peak = 0.0f;
        for (auto v : quiet.y)
            peak = jmax (peak, std::abs (v));
        check ("M32 TUBE on, silence in: silence out (peak)", peak, 0.0f, 0.0f);

        const auto on = run (true, 100, false);
        const auto off = run (false, 100, false);
        check1 ("M32 TUBE off, nothing cut: the output is the input bit for bit from the first sample", same (off, 0));
        double sumAdded = 0.0, sumTone = 0.0;
        for (size_t i = at (0.5); i < on.x.size(); ++i)
        {
            sumAdded += (double) (on.y[i] - on.x[i]) * (on.y[i] - on.x[i]);
            sumTone += (double) on.x[i] * on.x[i];
        }
        const double addedDb = 10.0 * std::log10 (jmax (1.0e-30, sumAdded / sumTone));
        say ("    TUBE on, 100 Hz at -6 dBFS, nothing cut: it adds " + String (addedDb, 1) + " dB against the tone (2nd -68.7, 3rd -75.1 dB in the design)");
        check1 ("M32 TUBE on, nothing cut: it adds its harmonics (" + String (addedDb, 1) + " dB against the tone, between -72 and -64 dB)",
                addedDb > -72.0 && addedDb < -64.0);
        check1 ("M32 ... the meter reads them (" + String (on.harmTotalDb, 1) + " dBFS) and every band's lamp level is none",
                on.harmTotalDb > -100.0f && on.bandDb[Low] == -120.0f && on.bandDb[Mid] == -120.0f && on.bandDb[High] == -120.0f);
        check1 ("M32 ... with TUBE off the meter reads nothing", off.harmTotalDb == -120.0f);

        // the switch: a 20 ms fade either way; off, and nothing is added from then on
        const int switchBlock = 47;          // 1.0 s
        const size_t sw = (size_t) switchBlock * blk;
        const auto goesOff = run (true, 100, false, [&] (KannaAudioProcessor& p, int k) { if (k == switchBlock) p.apvts.getParameter (pid::tube)->setValueNotifyingHost (0.0f); });
        const float before = peakAdded (goesOff, sw - at (0.02), sw), justAfter = peakAdded (goesOff, sw, sw + at (0.002));
        say ("    TUBE switched off: added peak in the 20 ms before " + String::formatted ("%.3g", (double) before) + ", in the first 2 ms after "
             + String::formatted ("%.3g", (double) justAfter));
        check1 ("M32 TUBE switched off while the tone runs: it fades (the first 2 ms still add over half of what was added before)",
                justAfter > 0.5f * before && before > 0.0f);
        check1 ("M32 ... and 21 ms after the switch the output is the input bit for bit", same (goesOff, sw + at (0.021)));
        const auto goesOn = run (false, 100, false, [&] (KannaAudioProcessor& p, int k) { if (k == switchBlock) p.apvts.getParameter (pid::tube)->setValueNotifyingHost (1.0f); });
        const float firstMs = peakAdded (goesOn, sw, sw + at (0.001)), later = peakAdded (goesOn, sw + at (0.03), sw + at (0.05));
        check1 ("M32 TUBE switched on: the input bit for bit up to the switch", same (goesOn, 0) == false && std::equal (goesOn.x.begin(), goesOn.x.begin() + (long) sw, goesOn.y.begin()));
        check1 ("M32 ... then it fades in (the first ms adds under a fifth of what it adds 30 ms on: " + String::formatted ("%.3g / %.3g", (double) firstMs, (double) later) + ")",
                firstMs < 0.2f * later && later > 0.0f);

        // HARMONICS changes the harmonics of the cuts only
        const auto h0 = run (true, 60, false, {}, 0.0f), h200 = run (true, 60, false, {}, 200.0f);
        check1 ("M32 TUBE on, nothing cut: HARMONICS 0 % and 200 % give the same output bit for bit", h0.y == h200.y);

        // Bypass with TUBE on: the input bit for bit once its fade is over
        const auto byp = run (true, 100, false, [&] (KannaAudioProcessor& p, int k) { if (k == switchBlock) p.getBypassParameter()->setValueNotifyingHost (1.0f); });
        check1 ("M32 TUBE on, Bypass switched on: 21 ms later the output is the input bit for bit", same (byp, sw + at (0.021)) && ! same (byp, 0));

        // a session saved by 1.0 / 1.1 (no TUBE in it; here every other parameter at its default) loaded after
        // prepareToPlay but before any audio, as some hosts do: TUBE is off from the first sample, no fade
        {
            auto src = std::make_unique<KannaAudioProcessor>();
            MemoryBlock st;
            src->getStateInformation (st);
            auto xml = AudioProcessor::getXmlFromBinary (st.getData(), (int) st.getSize());
            bool removed = false;
            if (xml != nullptr)
                if (auto* t = xml->getChildByName (src->apvts.state.getType()))
                    for (auto* e = t->getFirstChildElement(); e != nullptr; e = e->getNextElement())
                        if (e->getStringAttribute ("id") == pid::tube)
                        {
                            t->removeChildElement (e, true);
                            removed = true;
                            break;
                        }
            MemoryBlock old;
            if (xml != nullptr)
                AudioProcessor::copyXmlToBinary (*xml, old);
            const auto late = run (true, 20, false, [&] (KannaAudioProcessor& p, int k) { if (k == 0) p.setStateInformation (old.getData(), (int) old.getSize()); });
            check1 ("M32 a state without TUBE loaded after prepareToPlay, before any audio (TUBE was on): the output is the input bit for "
                    "bit from the first sample (no fade from on)", removed && same (late, 0));
        }
    }

    // ================================================================ M20b the host's bypass through the Audio Unit
    // When a host switches an Audio Unit's bypass property on, JUCE's wrapper (juce_audio_plugin_client_AU_1.mm,
    // JUCE 9.0.6) sets the Bypass parameter and then calls reset(), also while the audio runs. The same two calls
    // are made here, between two blocks. The processor runs on a test clock that moves on by one block's time
    // from one block to the next; "the next block N ms later" is a longer step of that clock.
    {
        auto cutSixDb = [] (KannaAudioProcessor& p)       // LOW 250 / MID 700 / HIGH 10k cut 6 dB, as M20
        {
            const std::pair<const String*, float> values[] = { { &pid::lowFreq, 1.0f }, { &pid::lowCut, 6.0f }, { &pid::midFreq, 1.0f },
                                                               { &pid::midCut, 6.0f }, { &pid::highFreq, 1.0f }, { &pid::highCut, 6.0f } };
            for (const auto& [id, v] : values)
            {
                auto* q = p.apvts.getParameter (*id);
                q->setValueNotifyingHost (q->convertTo0to1 (v));
            }
        };
        auto tone = [] (double fs, int i) { return (float) (0.25 * std::sin (2.0 * MathConstants<double>::pi * 300.0 * i / fs)); };

        struct Take { std::vector<float> x, y; int at = 0; };
        // A 300 Hz tone, amplitude 0.25, in blocks of blk. At preS seconds (on a block boundary) Bypass goes on,
        // with reset() right after it when withReset; the block after that comes gapMs after the one before
        // (0 = one block's time, as while audio runs). reprepare: prepareToPlay() again just before (no audio since).
        // silence: the input is silence from the switch on. resetBefore: reset() also before Bypass goes on, while
        // it is still off (as from a VST3 host's setProcessing (false)).
        auto take = [&] (double fs, int blk, double preS, double postS, bool withReset, uint32 gapMs,
                         bool silence = false, bool reprepare = false, bool resetBefore = false)
        {
            Take t;
            const int len = (int) std::lround ((preS + postS) * fs);
            t.at = (int) std::lround (preS * fs);
            for (int i = 0; i < len; ++i)
                t.x.push_back (silence && i >= t.at ? 0.0f : tone (fs, i));
            t.y.assign ((size_t) len, 0.0f);
            auto p = std::make_unique<KannaAudioProcessor>();
            p->setClockForTesting (&testClock);
            p->setPlayConfigDetails (2, 2, fs, blk);
            cutSixDb (*p);
            testNowMs = 1000000;
            p->prepareToPlay (fs, blk);
            AudioBuffer<float> buf;
            MidiBuffer midi;
            uint32 gap = 0;
            for (int pos = 0; pos < len;)
            {
                if (pos == t.at)
                {
                    if (reprepare)
                        p->prepareToPlay (fs, blk);
                    if (resetBefore)
                        p->reset();
                    p->getBypassParameter()->setValueNotifyingHost (1.0f);
                    if (withReset)
                        p->reset();
                    if (gapMs > 0)
                        gap = gapMs;
                }
                testNowMs += gap;
                int n = jmin (blk, len - pos);
                if (pos < t.at)
                    n = jmin (n, t.at - pos);
                buf.setSize (2, n, false, false, true);
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < n; ++i)
                        buf.setSample (c, i, t.x[(size_t) (pos + i)]);
                p->processBlock (buf, midi);
                for (int i = 0; i < n; ++i)
                    t.y[(size_t) (pos + i)] = buf.getSample (0, i);
                gap = (uint32) std::lround (1000.0 * n / fs);
                pos += n;
            }
            return t;
        };
        auto maxStep = [] (const std::vector<float>& v, int from, int to)
        {
            double m = 0.0;
            for (int i = jmax (1, from); i < jmin ((int) v.size(), to); ++i)
                m = jmax (m, (double) std::abs (v[(size_t) i] - v[(size_t) i - 1]));
            return m;
        };
        auto sameFrom = [] (const Take& t, int from)       // the output is the input, bit for bit, from 'from' on
        {
            for (size_t i = (size_t) from; i < t.x.size(); ++i)
                if (t.y[i] != t.x[i])
                    return false;
            return true;
        };

        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            const auto lever = take (fs, 512, 1.0, 0.6, false, 0);      // the parameter alone: IN lever, a VST3 host's bypass
            const auto au = take (fs, 512, 1.0, 0.6, true, 0);          // the parameter, then reset()
            const int w = (int) (0.04 * fs);
            const double stepTone = maxStep (au.x, au.at - w, au.at + w), stepAu = maxStep (au.y, au.at - w, au.at + w),
                         stepLever = maxStep (lever.y, lever.at - w, lever.at + w);
            const auto rate = String ((int) fs) + " Hz";
            say ("    " + rate + ": largest step within 40 ms of the switch: the tone " + String (stepTone, 5) + ", Bypass parameter "
                 + String (stepLever, 5) + ", parameter + reset() " + String (stepAu, 5));
            check1 ("M20b " + rate + ": Bypass on, then reset(), audio running (an Audio Unit's bypass property): no jump, largest step "
                        + String (stepAu / stepTone, 2) + " x the tone's own (at most 1.1)", stepAu <= 1.1 * stepTone);
            check1 ("  ... the same output as the Bypass parameter alone, sample for sample", au.y == lever.y);
            check1 ("  ... and 50 ms after the switch the output is the input bit for bit", sameFrom (au, au.at + (int) (0.05 * fs)));
        }

        {
            const auto quiet = take (48000.0, 512, 0.5, 0.2, true, 2000, true);
            float peak = 0.0f;
            for (size_t i = (size_t) quiet.at; i < quiet.y.size(); ++i)
                peak = jmax (peak, std::abs (quiet.y[i]));
            check ("M20b audio stopped for 2 s, Bypass on + reset(), then silence in: nothing of the earlier audio (peak)", peak, 0.0f, 0.0f);
            const auto again = take (48000.0, 512, 0.5, 0.2, true, 2000);
            check1 ("  ... the tone again: the input bit for bit from the first sample", sameFrom (again, again.at));
        }

        // where "ran on" ends: half a second more than one block of the size the host announced
        struct Edge { int blk; uint32 ranOnMs, stoppedMs; };
        for (const auto& e : { Edge { 512, 400, 600 }, Edge { 32768, 1000, 1300 } })
        {
            const auto on = take (48000.0, e.blk, 1.0, 0.5, true, e.ranOnMs);
            const auto off = take (48000.0, e.blk, 1.0, 0.5, true, e.stoppedMs);
            check1 ("M20b blocks of " + String (e.blk) + ", the next block " + String (e.ranOnMs) + " ms later (audio ran on): the 20 ms fade",
                    ! sameFrom (on, on.at) && sameFrom (on, on.at + 2400));
            check1 ("  ... " + String (e.stoppedMs) + " ms later (audio had stopped): the input bit for bit from the first sample",
                    sameFrom (off, off.at));
        }

        // reset() while Bypass is still off (JUCE's VST3 wrapper calls it from setProcessing (false)), and Bypass goes
        // on before the audio comes back (the lever, or automation where playback starts again). That reset() is
        // carried out however soon the next block comes, also when the Audio Unit wrapper's reset() follows the
        // switch: nothing of the earlier audio, the input from the first sample.
        {
            struct Stop { int blk; uint32 gapMs; bool resetAgain; };
            for (const auto& s : { Stop { 512, 300, false }, Stop { 512, 0, false }, Stop { 65536, 1500, false }, Stop { 512, 300, true } })
            {
                const auto quiet = take (48000.0, s.blk, 1.0, 0.3, s.resetAgain, s.gapMs, true, false, true);
                float peak = 0.0f;
                for (size_t i = (size_t) quiet.at; i < quiet.y.size(); ++i)
                    peak = jmax (peak, std::abs (quiet.y[i]));
                const auto tone = take (48000.0, s.blk, 1.0, 0.3, s.resetAgain, s.gapMs, false, false, true);
                check1 ("M20b reset() with Bypass off, then Bypass on" + String (s.resetAgain ? " and reset() again" : "") + ", blocks of "
                            + String (s.blk) + ", the next block " + (s.gapMs > 0 ? String (s.gapMs) + " ms later" : String ("at once"))
                            + ": nothing of the earlier audio (silence in: peak " + String::formatted ("%.3g", (double) peak)
                            + ", want 0) and the input bit for bit from the first sample",
                        peak == 0.0f && sameFrom (tone, tone.at));
            }
        }

        {
            const auto t = take (48000.0, 512, 0.5, 0.2, true, 0, false, true);
            check1 ("M20b prepareToPlay(), then Bypass on + reset() before any audio: carried out at once (the input from the first sample)",
                    sameFrom (t, t.at));
        }

        {
            // Bypass on and its fade long over: reset() empties the filters (then Bypass off over silence = silence)
            auto p = std::make_unique<KannaAudioProcessor>();
            p->setClockForTesting (&testClock);
            p->setPlayConfigDetails (2, 2, 48000.0, 512);
            cutSixDb (*p);
            p->getBypassParameter()->setValueNotifyingHost (1.0f);
            testNowMs = 2000000;
            p->prepareToPlay (48000.0, 512);
            AudioBuffer<float> buf (2, 512);
            MidiBuffer midi;
            auto run = [&] (int blocks, bool silent, float& peak)
            {
                for (int k = 0; k < blocks; ++k)
                {
                    testNowMs += 11;
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < 512; ++i)
                            buf.setSample (c, i, silent ? 0.0f : tone (48000.0, k * 512 + i));
                    p->processBlock (buf, midi);
                    peak = jmax (peak, buf.getMagnitude (0, 512));
                }
            };
            float peak = 0.0f;
            run (50, false, peak);
            p->reset();
            peak = 0.0f;
            run (1, true, peak);
            p->getBypassParameter()->setValueNotifyingHost (0.0f);
            run (20, true, peak);
            check1 ("M20b reset() with Bypass on and settled: carried out (Bypass off afterwards, silence in: peak "
                        + String::formatted ("%.3g", (double) peak) + ", want 0)", peak == 0.0f);
        }
    }

    fails += typedValueAndWheelTests();
    say (fails == 0 ? "INTERACTION TESTS: ALL PASS" : "INTERACTION TESTS: " + String (fails) + " FAILED");

    for (auto* p : proc->getParameters())
        p->removeListener (&gestures);
    edOwner.reset();
    proc.reset();
    testRoot.deleteRecursively();
    say ("test data folder removed: " + String (testRoot.exists() ? "NO" : "yes"));
    return fails == 0 ? 0 : 4;
}

// ==================================================================== typed values, runs of wheel steps (the processor's part)
/** Returns the number of failed checks. */
static int typedValueAndWheelTests()
{
    int fails = 0;
    auto check1 = [&] (const String& what, bool ok)
    {
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what);
    };
    auto checkText = [&] (const String& what, const String& got, const String& want)
    {
        const bool ok = got == want;
        if (! ok) ++fails;
        say (String (ok ? "  PASS " : "  FAIL ") + what + ": '" + got + "'" + (ok ? String() : ", want '" + want + "'"));
    };
    auto makeProc = []
    {
        auto p = std::make_unique<KannaAudioProcessor>();
        p->setClockForTesting (&testClock);
        p->setPlayConfigDetails (2, 2, 48000.0, 512);
        p->prepareToPlay (48000.0, 512);
        return p;
    };

    say ("typed values (what a value box and the host's text field make of them):");
    {
        auto p = makeProc();
        auto u = [] (const char* utf8) { return String::fromUTF8 (utf8); };
        struct Typed { const String& id; String text; const char* want; };
        const Typed list[] = {
            { pid::lowFreq, "250", "250 Hz" }, { pid::lowFreq, "250Hz", "250 Hz" }, { pid::lowFreq, "400", "400 Hz" }, { pid::lowFreq, "0.25 kHz", "250 Hz" },
            { pid::lowFreq, "60 Hz", "60 Hz" }, { pid::midFreq, "700", "700 Hz" }, { pid::midFreq, "1200", "1.2 kHz" }, { pid::midFreq, "1,200", "1.2 kHz" },
            { pid::midFreq, "1.2k", "1.2 kHz" }, { pid::midFreq, "1,2 kHz", "1.2 kHz" }, { pid::midFreq, "500", "500 Hz" }, { pid::highFreq, "10k", "10 kHz" },
            { pid::highFreq, "10000", "10 kHz" }, { pid::highFreq, "10", "10 kHz" }, { pid::highFreq, "5 kHz", "5 kHz" },
            { pid::lowCut, "3,5", "-3.5 dB" }, { pid::lowCut, "-3.5", "-3.5 dB" }, { pid::lowCut, "1/3", "-1.0 dB" }, { pid::lowCut, "99", "-12.0 dB" },
            { pid::midBoost, "-2.5", "+2.5 dB" }, { pid::midBoost, u ("\xef\xbc\x8b\xef\xbc\x92"), "+2.0 dB" },
            { pid::harm, "0,125", "0.1 %" }, { pid::harm, "1,000", "1 %" }, { pid::harm, "1,200.5", "200 %" }, { pid::harm, u ("\xef\xbc\x95\xef\xbc\x90\xef\xbc\x85"), "50 %" },
            { pid::output, "- 3", "-3.0 dB" }, { pid::output, u ("\xe2\x80\x94" "3"), "-3.0 dB" }, { pid::output, u ("\xef\xbc\x8d\xef\xbc\x93\xef\xbc\x8c\xef\xbc\x95"), "-3.5 dB" } };
        for (const auto& t : list)
        {
            auto* prm = p->apvts.getParameter (t.id);
            const auto v = plainValueForText (t.id, t.text);
            checkText (prm->getName (100) + " typed '" + t.text + "'", v.has_value() ? prm->getText (prm->convertTo0to1 (*v), 100) : String ("nothing"), t.want);
            const float host = prm->getValueForText (t.text);
            check1 ("  ... the same in the host's field", v.has_value() && host == prm->convertTo0to1 (*v));
        }
        for (const auto& id : { pid::lowFreq, pid::midFreq, pid::highFreq, pid::lowCut, pid::highBoost, pid::harm, pid::output })
        {
            auto* prm = p->apvts.getParameter (id);
            prm->setValueNotifyingHost (id == pid::highFreq ? 0.0f : 1.0f);         // not its default
            bool nothing = true;
            for (const char* junk : { "", "dB", "-", "xyz" })
                nothing = nothing && ! plainValueForText (id, junk).has_value() && prm->getValueForText (junk) == prm->getValue();
            check1 (prm->getName (100) + ": text without a number is no value; the host gets what it is set to (" + prm->getCurrentValueAsText() + ")", nothing);
        }
    }

    say ("runs of wheel steps (beginWheelAction):");
    {
        auto p = makeProc();
        testNowMs = 3000000;
        const int a = 0, b = 0;             // two controls
        auto step = [&] (const int& control, const String& id, float to, uint32 afterMs)
        {
            testNowMs += afterMs;
            p->beginWheelAction (&control);
            auto* prm = p->apvts.getParameter (id);
            prm->beginChangeGesture();
            prm->setValueNotifyingHost (prm->convertTo0to1 (to));
            prm->endChangeGesture();
        };
        auto shown = [&] (const String& id) { return p->apvts.getParameter (id)->getCurrentValueAsText(); };
        step (a, pid::lowCut, 1.0f, 5000);
        step (a, pid::lowCut, 2.0f, 100);
        step (a, pid::lowCut, 3.0f, 699);       // (each pause counts from the step before, not from the first)
        step (a, pid::lowCut, 4.0f, 700);
        step (a, pid::lowCut, 5.0f, 100);
        p->undo();
        checkText ("three steps, 0.7 s of rest, two steps; Undo: the second run", shown (pid::lowCut), "-3.0 dB");
        p->undo();
        checkText ("  ... Undo: the first", shown (pid::lowCut), "0.0 dB");
        check1 ("  ... nothing left to undo", ! p->undoManager.canUndo());
        p->redo();
        p->redo();
        checkText ("  ... Redo twice: both runs", shown (pid::lowCut), "-5.0 dB");
        step (a, pid::lowCut, 6.0f, 100);
        step (b, pid::harm, 50.0f, 100);
        step (a, pid::lowCut, 7.0f, 100);
        p->undo();
        checkText ("a wheel step on another control in between: a run of its own", shown (pid::lowCut) + " " + shown (pid::harm), "-6.0 dB 50 %");
        p->undo();
        checkText ("  ... and so is that one", shown (pid::lowCut) + " " + shown (pid::harm), "-6.0 dB 100 %");
        step (a, pid::lowCut, 8.0f, 5000);
        p->beginUserAction();                    // a click, a typed value ...
        step (a, pid::lowCut, 9.0f, 100);
        p->undo();
        checkText ("another user action in between ends the run", shown (pid::lowCut), "-8.0 dB");
        step (a, pid::lowCut, 5.0f, 100);
        p->undo();
        checkText ("a step right after an Undo is a step of its own", shown (pid::lowCut), "-8.0 dB");
    }
    return fails;
}
