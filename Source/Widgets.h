#pragma once

#include <functional>
#include <limits>
#include <utility>

#include <juce_audio_processors/juce_audio_processors.h>

#include "Faceplate.h"

namespace kanna
{

/** How a control tells the editor about an edit that no mouse click frames (typed value, wheel), so that it
    becomes one undo step. */
struct EditHooks
{
    std::function<void()> begin, end;                   // begin(); change the parameter; end();
    std::function<void (juce::Component*)> wheel;       // before a wheel step on that control; then end()
};

/** The right or the middle mouse button: a press of it changes nothing. (Ctrl + click on a Mac is the left one: a fine drag.) */
inline bool isOtherButton (const juce::MouseEvent& e) noexcept { return e.mods.isRightButtonDown() || e.mods.isMiddleButtonDown(); }

/** A JUCE button that only the left mouse button presses. */
template <typename ButtonType>
class LeftClicked : public ButtonType
{
public:
    explicit LeftClicked (const juce::String& name) : ButtonType (name) {}
    void mouseDown (const juce::MouseEvent& e) override
    {
        held = ! isOtherButton (e);
        if (held)
            ButtonType::mouseDown (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (held) ButtonType::mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (std::exchange (held, false))
            ButtonType::mouseUp (e);
    }

private:
    bool held = false;
};

/** Repaints a moving part of the panel and counts it (the UI test checks that nothing is redrawn at rest). */
void redraw (juce::Component&);
int getRedrawCount() noexcept;

/** Whose wheel it is: a Mac marks what comes from a touchpad as smooth, on Windows a notch is known by its size.
    (The window test tries both on either.) */
#if JUCE_MAC
inline bool macWheel = true;
#else
inline bool macWheel = false;
#endif

//==============================================================================
/** CUT, BOOST, HARMONICS and OUTPUT: a pointer knob. Drag and wheel (with Ctrl, Cmd or Shift: a tenth of the way),
    double-click = default. */
class PointerKnob : public juce::Slider
{
public:
    PointerKnob (juce::AudioProcessorValueTreeState&, const juce::String& paramID, float headRadius, EditHooks&);
    ~PointerKnob() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    void setHeadRadius (float);
    static constexpr float kFineDrag = 0.1f;
    static constexpr double kWheelTravel = 0.15;        // of the knob's travel, for a wheel step of 1 (as juce::Slider)
    /** Angle of the pointer now, radians clockwise from 12 o'clock (7 o'clock = 1.25 pi). */
    float getPointerAngle();

private:
    juce::RangedAudioParameter* param = nullptr;
    EditHooks& hooks;
    bool dragging = false;                              // a gesture is open
    bool held = false;                                  // the left button went down on this knob
    double wheelProportion = 0.0, wheelValue = std::numeric_limits<double>::quiet_NaN();    // where the wheel has turned the knob to, and the value it showed there
    juce::Time lastWheelTime;
    juce::Point<float> inParent (const juce::MouseEvent&) const;
    juce::Point<float> downPos, lastPos, fedPos;        // the mouse (at the press; last, in the parent), and the position the slider is handed instead
    double downProportion = 0.0;                        // where the knob was at the press
    std::unique_ptr<juce::SliderParameterAttachment> attachment;
};

/** The number under a knob; double-click to type a value (Enter = apply, Esc = cancel). */
class ValueBox : public juce::Label
{
public:
    ValueBox (juce::AudioProcessorValueTreeState&, const juce::String& paramID, EditHooks&);
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (! isOtherButton (e)) juce::Label::mouseDoubleClick (e); }
    void applyThemeColours();
    juce::RangedAudioParameter* getParameter() const noexcept { return param; }
    /** The editor's tick: shows what the parameter became while a value was being typed. */
    void refreshIfStale() { if (stale && ! isBeingEdited()) refresh(); }

private:
    void refresh();

    juce::RangedAudioParameter* param = nullptr;
    bool stale = false;
    EditHooks& hooks;
    juce::ParameterAttachment attachment;
};

/** Frequency selector: a pointer knob with two or three stops. Click a number = that position, click the
    knob = next (Shift = previous; every click counts, however quick), drag up / down = one position per 24 px,
    wheel = one position per notch or per trackpad swipe.
    In the Simple view it is a row of buttons, one per frequency: click one, or drag along the row; the same wheel. */
class StepSelector : public juce::Component
{
public:
    StepSelector (juce::AudioProcessorValueTreeState&, int band, EditHooks&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    void setRow (bool shouldBeRow);
    bool isRow() const noexcept { return row; }
    void tick (float dtSeconds);
    void setAnimationForTesting (bool shouldAnimate);

    int getIndex() const noexcept { return index; }
    int getNumPositions() const noexcept { return numPositions; }
    float getShownAngleDeg() const noexcept { return shownDeg; }
    juce::Point<float> knobCentre() const;                 // in this component
    juce::Point<float> numberCentre (int position) const;     // of the engraved number, or of the button in the row
    juce::Rectangle<float> buttonBounds (int position) const;

    static constexpr float kDragPixelsPerStep = 24.0f;
    static constexpr float kNotchDelta = 0.2f;         // Windows: a wheel step this big is a whole notch (JUCE: 0.234), smaller ones are fractions
    static constexpr float kSwipeSmooth = 0.04f, kSwipeCoarse = 0.2f;   // how far a swipe goes before it counts
    static constexpr int kSwipeGapMs = 250;            // a pause this long ends a run of wheel steps

private:
    void setIndex (int newIndex);
    void shown (float value);
    void setHovered (int button, bool isDown);
    int buttonAt (float x) const;

    juce::RangedAudioParameter* param = nullptr;
    EditHooks& hooks;
    int band = 0, numPositions = 3, index = 0, downIndex = 0;
    float shownDeg = 0.0f, speedDegPerS = 0.0f;
    bool animate = true, moved = false;
    bool row = false, pressed = false, pressIsOver = false;
    int hovered = -1;                                  // the button of the row under the mouse
    float swipeSum = 0.0f;                             // trackpad: what the swipe under way has added up to
    juce::int64 wheelLastMs = 0;
    bool swipeDone = false, swipeCoasting = false, inSwipe = false;
    juce::ParameterAttachment attachment;
};

/** The small curve next to a band's name: the shape of the selected position (shelf or bell). */
class CurveGlyph : public juce::Component
{
public:
    CurveGlyph (juce::AudioProcessorValueTreeState&, int band);
    void paint (juce::Graphics&) override;
    int getKind() const noexcept { return kind; }      // 0 low shelf, 1 bell, 2 high shelf

private:
    int band = 0, kind = 1;
    juce::ParameterAttachment attachment;
};

/** A band's jewel lamp: dim when the band cuts, brighter with the harmonics it adds, off at 0 dB. */
class JewelLamp : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void setState (float cutDb, float harmDb, bool bypassed);
    void tick (float dtSeconds);
    float getBrightness() const noexcept { return brightness; }
    void setBrightnessForTesting (float b) { brightness = target = b; repaint(); }
    void setRadius (float r) { radius = r; repaint(); }
    float getRadius() const noexcept { return radius; }

    static float targetFor (float cutDb, float harmDb, bool bypassed) noexcept;

private:
    float brightness = 0.0f, target = 0.0f, radius = geo::kLampRadius;
};

/** Needle meter: added harmonics relative to the output, -60 .. -20 dB. Only the needle; the face is on the panel. */
class NeedleMeter : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void setLevels (float harmTotalDb, float outDb, bool bypassed);
    void tick (float dtSeconds);

    float getAngleDeg() const noexcept { return angleFor (shown); }
    bool hasReading() const noexcept { return reading; }
    float getRatioDb() const noexcept { return ratioDb; }
    void snapForTesting() { shown = target; repaint(); }
    /** Where the face on the panel has its pivot (in the parent) and how large it is drawn. */
    void setPivot (juce::Point<float> inParent, float faceScale) { pivot = inParent; scale = faceScale; repaint(); }

    static float proportionFor (float harmTotalDb, float outDb, bool bypassed) noexcept;
    static float angleFor (float proportion) noexcept;

private:
    float shown = 0.0f, target = 0.0f, ratioDb = -120.0f;
    juce::Point<float> pivot { geo::kPivotX, geo::kPivotY };
    float scale = 1.0f;
    bool reading = false;
};

/** A lever with its lamp, for an on / off parameter. IN: up = in circuit (Bypass off), down = bypassed. TUBE: up = on.
    A click toggles it. The lamp is lit while the lever is up and, if a second parameter is given (TUBE: Bypass),
    that parameter is off. */
class LeverSwitch : public juce::Component
{
public:
    /** upWhenOn: up while the parameter is on (TUBE), else while it is off (IN, on the Bypass parameter). */
    LeverSwitch (juce::AudioProcessorValueTreeState&, const juce::String& paramID, bool upWhenOn,
                 const juce::String& lampOffWhenOnID = {});
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { held = ! isOtherButton (e); }
    void mouseUp (const juce::MouseEvent&) override;
    bool isUp() const noexcept { return up; }
    bool isIn() const noexcept { return up; }               // the IN lever: in circuit
    bool isLampLit() const noexcept { return up && ! lampOff; }
    void setScale (float s) { scale = s; repaint(); }
    float getScale() const noexcept { return scale; }
    juce::Point<float> leverCentre() const { return { 30.0f * scale, (float) getHeight() * 0.5f }; }
    juce::Point<float> lampCentre() const { return leverCentre() + juce::Point<float> (kLampDx * scale, 0.0f); }
    static constexpr float kLampDx = 36.0f;

private:
    bool upWhenOn = false, up = true, lampOff = false, held = false;
    float scale = 1.0f;
    juce::ParameterAttachment attachment;
    std::unique_ptr<juce::ParameterAttachment> lampAttachment;
};

/** Settings (gear) button: theme and UI scale. */
class GearButton : public LeftClicked<juce::Button>
{
public:
    GearButton() : LeftClicked<juce::Button> ("Settings") {}
    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;
};

} // namespace kanna
