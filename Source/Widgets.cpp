#include "Widgets.h"

namespace kanna
{

namespace
{
    constexpr float kPi = juce::MathConstants<float>::pi;
    int redraws = 0;

    juce::Point<float> polar (juce::Point<float> c, float radius, float angle)
    {
        return { c.x + radius * std::sin (angle), c.y - radius * std::cos (angle) };
    }
    float rad (float deg) { return deg * kPi / 180.0f; }

    float plainValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getValue()); }
    float defaultValue (juce::RangedAudioParameter* p) { return p->convertFrom0to1 (p->getDefaultValue()); }

    void drawLamp (juce::Graphics& g, juce::Point<float> c, float r, float brightness)
    {
        const auto& p = pal();
        const float b = juce::jlimit (0.0f, 1.0f, brightness);
        if (b > 0.01f)
        {
            const float gr = r * 2.3f;
            g.setGradientFill (juce::ColourGradient (p.lampOn.withAlpha (0.45f * b), c.x, c.y, p.lampOn.withAlpha (0.0f), c.x + gr, c.y, true));
            g.fillEllipse (c.x - gr, c.y - gr, gr * 2.0f, gr * 2.0f);
        }
        const float ring = r * geo::kLampRing, rim = r * geo::kLampRim;
        g.setColour (p.screwLo);
        g.fillEllipse (c.x - ring, c.y - ring, ring * 2.0f, ring * 2.0f);
        g.setColour (p.screwSlot.withAlpha (0.6f));
        g.drawEllipse (c.x - ring, c.y - ring, ring * 2.0f, ring * 2.0f, 0.8f);
        g.setColour (p.lampRim);        // dark: the lens stands out on a light panel as well, lit or not
        g.fillEllipse (c.x - rim, c.y - rim, rim * 2.0f, rim * 2.0f);
        const auto lens = p.lampOff.interpolatedWith (p.lampOn, b);
        g.setGradientFill (juce::ColourGradient (lens.brighter (0.25f + 0.35f * b), c.x - r * 0.3f, c.y - r * 0.4f,
                                                 lens.darker (0.25f), c.x + r * 0.6f, c.y + r, true));
        g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.35f + 0.3f * b));
        g.fillEllipse (c.x - r * 0.55f, c.y - r * 0.62f, r * 0.55f, r * 0.4f);
    }

    juce::Path makeGear (float cx, float cy, float outerR)
    {
        juce::Path gear;
        const int teeth = 8;
        const float innerR = outerR * 0.74f, holeR = outerR * 0.36f;
        const float step = juce::MathConstants<float>::twoPi / (float) teeth;
        for (int k = 0; k < teeth; ++k)
        {
            const float a = (float) k * step;
            const auto p0 = polar ({ cx, cy }, innerR, a - step * 0.30f);
            if (k == 0) gear.startNewSubPath (p0);
            else        gear.lineTo (p0);
            gear.lineTo (polar ({ cx, cy }, outerR, a - step * 0.17f));
            gear.lineTo (polar ({ cx, cy }, outerR, a + step * 0.17f));
            gear.lineTo (polar ({ cx, cy }, innerR, a + step * 0.30f));
        }
        gear.closeSubPath();
        gear.addEllipse (cx - holeR, cy - holeR, holeR * 2.0f, holeR * 2.0f);
        gear.setUsingNonZeroWinding (false);
        return gear;
    }
}

void redraw (juce::Component& c)
{
    ++redraws;
    c.repaint();
}

int getRedrawCount() noexcept { return redraws; }

//==============================================================================
PointerKnob::PointerKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, float headRadius, EditHooks& h)
    : param (state.getParameter (paramID)), hooks (h)
{
    jassert (param != nullptr);
    setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    setRotaryParameters (geo::kRotaryStart, geo::kRotaryEnd, true);
    setHeadRadius (headRadius);
    // the undo steps are the editor's (one per click, typed value or run of wheel steps), not the attachment's
    attachment = std::make_unique<juce::SliderParameterAttachment> (*param, *this, nullptr);
    setDoubleClickReturnValue (true, defaultValue (param));
    setPopupMenuEnabled (false);
    setVelocityModeParameters (1.0, 1, 0.0, false);     // (JUCE's Ctrl + drag hardly moves: see mouseDrag)
    onDragStart = [this] { dragging = true; };
    onDragEnd = [this] { dragging = false; };
}

PointerKnob::~PointerKnob()
{
    if (dragging)       // closed in the middle of a drag: the host must not be left with an open gesture
        param->endChangeGesture();
}

void PointerKnob::setHeadRadius (float r)
{
    getProperties().set ("headRadius", r);
    repaint();
}

namespace
{
    /** Ctrl, Cmd or Shift: a tenth of the movement. */
    bool isFine (const juce::MouseEvent& e) noexcept { return e.mods.isCommandDown() || e.mods.isCtrlDown() || e.mods.isShiftDown(); }

    /** How far the wheel was turned up. (With Shift down a Mac tells it as a turn to the side.) */
    float wheelUp (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) noexcept
    {
        const float d = w.deltaY == 0.0f && e.mods.isShiftDown() ? w.deltaX : w.deltaY;
        return w.isReversed ? -d : d;
    }
}

void PointerKnob::mouseDown (const juce::MouseEvent& e)
{
    // the undo step begins here, not when the editor hears of the click: Alt + click resets the knob right in
    // Slider::mouseDown
    held = ! isOtherButton (e);
    if (! held)
        return;
    if (hooks.begin) hooks.begin();
    downPos = fedPos = e.position;
    lastPos = inParent (e);
    downProportion = valueToProportionOfLength (getValue());
    juce::Slider::mouseDown (e);
}

// juce::Slider works the value out from the distance to where the mouse went down. It is handed a position that
// follows the mouse, by a tenth of each movement while Ctrl, Cmd or Shift is down: pressing the key or letting it go
// in the middle of a drag changes the speed from there on, and the knob never jumps. What a drag went past the end stop
// is dropped before a fine movement: at a tenth of the speed the way back over it would be ten times as long.
void PointerKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! held)
        return;
    const auto pos = inParent (e);
    const bool fine = isFine (e);
    if (fine)
    {
        const double range = getMouseDragSensitivity(), moved = (fedPos.x - downPos.x) + (downPos.y - fedPos.y);
        fedPos.y += (float) (moved - juce::jlimit (-downProportion * range, (1.0 - downProportion) * range, moved));
    }
    fedPos += (pos - lastPos) * (fine ? kFineDrag : 1.0f);
    lastPos = pos;
    juce::Slider::mouseDrag (e.withNewPosition (fedPos));
}

void PointerKnob::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (held, false))
        juce::Slider::mouseUp (e);
}

void PointerKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! isOtherButton (e))
        juce::Slider::mouseDoubleClick (e);
}

// (followed in the parent: another window can switch the view during the drag, and the knob is somewhere else then)
juce::Point<float> PointerKnob::inParent (const juce::MouseEvent& e) const
{
    auto* parent = getParentComponent();
    return parent != nullptr ? parent->getLocalPoint (this, e.position) : e.position;
}

// A wheel notch turns the knob as far as juce::Slider turns it, by a step of the value at least (a Mac sends less than that
// for a mouse's wheel turned slowly). The small messages of a touchpad or a fine wheel come to the same way in the end (the
// slider goes a step for each of them too, and ran away with them): how far they have got is kept in wheelProportion, the
// value follows from step to step.
void PointerKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const bool sideways = std::abs (w.deltaX) > std::abs (w.deltaY) && ! e.mods.isShiftDown();      // counts as well, as in juce::Slider
    const double turned = sideways ? (w.isReversed ? w.deltaX : -w.deltaX) : wheelUp (e, w);
    if (turned == 0.0 || e.mods.isAnyMouseButtonDown())
        return;
    const bool notch = macWheel ? ! w.isSmooth : std::abs (turned) >= (double) StepSelector::kNotchDelta;     // (as in StepSelector::mouseWheelMove)
    if (notch && e.eventTime == lastWheelTime)      // delivered twice, as juce::Slider has it
        return;
    lastWheelTime = e.eventTime;
    if (hooks.wheel) hooks.wheel (this);        // (for every message: one that does not move the knob yet is no rest)

    const double now = getValue();
    if (now != wheelValue)          // (moved in another way since, or never by the wheel)
        wheelProportion = valueToProportionOfLength (now);
    wheelProportion = juce::jlimit (0.0, 1.0, wheelProportion + kWheelTravel * turned * (isFine (e) ? kFineDrag : 1.0f));
    const auto range = getNormalisableRange();
    wheelValue = range.snapToLegalValue (proportionOfLengthToValue (wheelProportion));
    if (notch && wheelValue == now)
    {
        wheelValue = range.snapToLegalValue (now + (turned > 0.0 ? getInterval() : -getInterval()));
        wheelProportion = valueToProportionOfLength (wheelValue);
    }
    if (wheelValue == now)
        return;
    {
        const juce::Slider::ScopedDragNotification gesture (*this);
        setValue (wheelValue, juce::sendNotificationSync);
    }
    wheelValue = getValue();
    if (hooks.end) hooks.end();
}

float PointerKnob::getPointerAngle()
{
    return geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * (float) valueToProportionOfLength (getValue());
}

//==============================================================================
ValueBox::ValueBox (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, EditHooks& h)
    : param (state.getParameter (paramID)), hooks (h),
      attachment (*param, [this] (float) { refresh(); }, nullptr)
{
    setJustificationType (juce::Justification::centred);
    setFont (uiFont (geo::kValueFont, true));
    setMinimumHorizontalScale (1.0f);       // never squeezed sideways
    setEditable (false, true, false);
    setWantsKeyboardFocus (false);          // (setEditable switched it on; while a value is typed the text box has it)
    onTextChange = [this]
    {
        // something without a number in it (an emptied box, a slip of the keyboard) is not a value: nothing changes
        if (const auto value = plainValueForText (param->getParameterID(), getText()))
        {
            if (hooks.begin) hooks.begin();
            attachment.setValueAsCompleteGesture (*value);
            if (hooks.end) hooks.end();
        }
        refresh();
    };
    applyThemeColours();
    attachment.sendInitialUpdate();
}

void ValueBox::refresh()
{
    stale = isBeingEdited();
    if (stale)              // setText() would close the text box and lose what is being typed
        return;
    setText (param->getCurrentValueAsText(), juce::dontSendNotification);
}

void ValueBox::applyThemeColours()
{
    const auto& p = pal();
    setColour (juce::Label::backgroundColourId, p.wellBg);
    setColour (juce::Label::outlineColourId, p.wellLine);
    setColour (juce::Label::textColourId, p.wellText);
    setColour (juce::TextEditor::outlineColourId, p.wellLine);
}

//==============================================================================
StepSelector::StepSelector (juce::AudioProcessorValueTreeState& state, int bandIndex, EditHooks& h)
    : param (state.getParameter (freqId (bandIndex))), hooks (h), band (bandIndex), numPositions (kNumFreqs[bandIndex]),
      attachment (*param, [this] (float v) { shown (v); }, nullptr)
{
    index = juce::roundToInt (plainValue (param));
    shownDeg = selectorAngleDeg (numPositions, index);
    attachment.sendInitialUpdate();
}

juce::Point<float> StepSelector::knobCentre() const
{
    return { (float) getWidth() * 0.5f, (float) getHeight() - 32.0f };
}

juce::Rectangle<float> StepSelector::buttonBounds (int position) const
{
    // neighbours share the line between them
    const float w = ((float) getWidth() - 1.0f) / (float) numPositions;
    return { w * (float) position, 0.0f, w + 1.0f, (float) getHeight() };
}

int StepSelector::buttonAt (float x) const
{
    return juce::jlimit (0, numPositions - 1, (int) std::floor (x * (float) numPositions / (float) juce::jmax (1, getWidth())));
}

juce::Point<float> StepSelector::numberCentre (int position) const
{
    if (row)
        return buttonBounds (position).getCentre();
    return polar (knobCentre(), geo::kSelectorNumberRadius, rad (selectorAngleDeg (numPositions, position)));
}

void StepSelector::shown (float value)
{
    const int i = juce::jlimit (0, numPositions - 1, juce::roundToInt (value));
    if (i == index)
        return;
    index = i;
    const float to = selectorAngleDeg (numPositions, index);
    if (animate)
        speedDegPerS = std::abs (to - shownDeg) / 0.060f;       // there in 60 ms
    else
        shownDeg = to;
    redraw (*this);
}

void StepSelector::setRow (bool shouldBeRow)
{
    row = shouldBeRow;
    hovered = -1;
    pressed = false;
    pressIsOver = true;         // a press made on the other kind chooses nothing here
    shownDeg = selectorAngleDeg (numPositions, index);
    repaint();
}

void StepSelector::tick (float dt)
{
    const float to = selectorAngleDeg (numPositions, index);
    if (shownDeg == to)
        return;
    const float step = juce::jmax (1.0f, speedDegPerS * dt);
    shownDeg = shownDeg < to ? juce::jmin (to, shownDeg + step) : juce::jmax (to, shownDeg - step);
    redraw (*this);
}

void StepSelector::setAnimationForTesting (bool shouldAnimate)
{
    animate = shouldAnimate;
    if (! animate)
        shownDeg = selectorAngleDeg (numPositions, index);
}

void StepSelector::setIndex (int newIndex)
{
    attachment.setValueAsCompleteGesture ((float) juce::jlimit (0, numPositions - 1, newIndex));
}

void StepSelector::paint (juce::Graphics& g)
{
    const auto& p = pal();
    if (row)
    {
        g.setFont (uiFont (geo::simple::kValueFont, true));
        for (int pass = 0; pass < 2; ++pass)        // the chosen one last: its edge lies over its neighbours'
            for (int i = 0; i < numPositions; ++i)
                if ((i == index) == (pass == 1))
                {
                    drawRowButton (g, p, buttonBounds (i), i == 0, i == numPositions - 1, i == index, i == hovered, i == hovered && pressed);
                    g.setColour (i == index ? p.onText : p.wellText);
                    g.drawText (selectorText (band, i), buttonBounds (i), juce::Justification::centred, false);
                }
        return;
    }
    const auto c = knobCentre();
    for (int i = 0; i < numPositions; ++i)
    {
        const auto d = polar (c, geo::kSelectorDotRadius, rad (selectorAngleDeg (numPositions, i)));
        if (i == index)
        {
            g.setColour (p.lampRim);
            g.fillEllipse (d.x - 4.5f, d.y - 4.5f, 9.0f, 9.0f);
            g.setColour (p.lampOn);
            g.fillEllipse (d.x - 3.2f, d.y - 3.2f, 6.4f, 6.4f);
            continue;
        }
        g.setColour (p.inkDim.withAlpha (0.6f));
        g.fillEllipse (d.x - 2.0f, d.y - 2.0f, 4.0f, 4.0f);
    }
    drawPointerKnob (g, p, c, geo::kSelectorRadius, rad (shownDeg));
}

// (the value changes on mouse-up or while dragging, never on mouse-down: the editor starts the undo step
//  after a control has seen the mouse-down)
void StepSelector::mouseDown (const juce::MouseEvent& e)
{
    pressIsOver = isOtherButton (e);        // (such a press chooses nothing)
    if (pressIsOver)
        return;
    downIndex = index;
    moved = false;
    if (row)
        setHovered (buttonAt (e.position.x), true);
}

void StepSelector::mouseMove (const juce::MouseEvent& e)
{
    if (row)
        setHovered (buttonAt (e.position.x), false);
}

void StepSelector::mouseExit (const juce::MouseEvent&)
{
    if (row)
        setHovered (-1, false);
}

void StepSelector::setHovered (int button, bool isDown)
{
    if (button == hovered && isDown == pressed)
        return;
    hovered = button;
    pressed = isDown;
    redraw (*this);
}

void StepSelector::mouseDrag (const juce::MouseEvent& e)
{
    if (pressIsOver)
        return;
    if (row)
    {
        // along the row the button under the mouse is chosen; a press that stays on its button chooses on mouse-up
        const int under = buttonAt (e.position.x);
        if (under != buttonAt ((float) e.getMouseDownX()))
            moved = true;
        if (moved && under != index)
            setIndex (under);
        setHovered (under, true);
        return;
    }
    const float up = (float) (e.getMouseDownY() - e.y);
    if (std::abs (up) >= 4.0f)
        moved = true;
    const int steps = (int) (up / kDragPixelsPerStep);      // towards zero: 24 px for the first step either way
    const int wanted = juce::jlimit (0, numPositions - 1, downIndex + steps);
    if (wanted != index)
        setIndex (wanted);
}

void StepSelector::mouseUp (const juce::MouseEvent& e)
{
    if (pressIsOver)
        return;
    if (row)
    {
        const bool inside = getLocalBounds().toFloat().contains (e.position);
        if (! moved && inside)
            setIndex (buttonAt (e.position.x));
        setHovered (inside ? buttonAt (e.position.x) : -1, false);
        return;
    }
    // every click counts, also the second of two quick ones (which JUCE calls a double-click): clicking the
    // knob quickly steps on each time, and a number clicked twice is still that number
    if (moved || ! getLocalBounds().toFloat().contains (e.position))
        return;
    for (int i = 0; i < numPositions; ++i)
        if (juce::Rectangle<float> (44.0f, 22.0f).withCentre (numberCentre (i)).contains (e.position))
        {
            setIndex (i);
            return;
        }
    if (e.position.getDistanceFrom (knobCentre()) <= geo::kSelectorRadius + 8.0f)
        setIndex ((index + (e.mods.isShiftDown() ? numPositions - 1 : 1)) % numPositions);
}

// A wheel notch is one position. A trackpad (or a wheel that reports fractions of a notch) sends one swipe as
// a run of small steps and goes on coasting after the fingers have lifted: there one swipe is one position,
// taken once the swipe has gone far enough, and the coasting is ignored.
void StepSelector::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float delta = wheelUp (e, w);
    if (delta == 0.0f || e.mods.isAnyMouseButtonDown())
        return;

    // a pause, or fingers back on the trackpad while it still coasts, starts a new run of wheel steps
    const auto now = e.eventTime.toMilliseconds();
    if (std::abs (now - wheelLastMs) > kSwipeGapMs || (swipeCoasting && ! w.isInertial))
    {
        swipeSum = 0.0f;
        swipeDone = inSwipe = false;
    }
    wheelLastMs = now;
    swipeCoasting = w.isInertial;

    // a mouse wheel: on a Mac its steps are small too, but not "smooth". JUCE on Windows reports one notch as 0.234
    // (juce_Windowing_windows.cpp). Smaller steps are fractions of a notch there (a touchpad or a fine wheel) and are
    // taken as a swipe; once a run has had one, bigger steps in that run count with the swipe too
    const bool notch = ! w.isSmooth && (macWheel || (std::abs (w.deltaY) >= kNotchDelta && ! inSwipe));
    int direction = delta > 0.0f ? 1 : -1;
    if (! notch)
    {
        inSwipe = true;
        if (w.isInertial || swipeDone)
            return;
        swipeSum += delta;
        if (std::abs (swipeSum) < (w.isSmooth ? kSwipeSmooth : kSwipeCoarse))
            return;
        direction = swipeSum > 0.0f ? 1 : -1;
        swipeDone = true;
    }
    const int wanted = juce::jlimit (0, numPositions - 1, index + direction);
    if (wanted == index)
        return;
    if (hooks.wheel) hooks.wheel (this);
    setIndex (wanted);
    if (hooks.end) hooks.end();
}

//==============================================================================
CurveGlyph::CurveGlyph (juce::AudioProcessorValueTreeState& state, int bandIndex)
    : band (bandIndex),
      attachment (*state.getParameter (freqId (bandIndex)), [this] (float v)
      {
          const int i = juce::roundToInt (v);
          const int k = band == High ? 2 : (isShelf (band, i) ? 0 : 1);
          if (k != kind)
          {
              kind = k;
              redraw (*this);
          }
      }, nullptr)
{
    setInterceptsMouseClicks (false, false);
    attachment.sendInitialUpdate();
}

void CurveGlyph::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto path = curveGlyph (kind, getLocalBounds().toFloat());
    const juce::PathStrokeType stroke (2.2f * (float) getHeight() / geo::kGlyphHeight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (p.engraveHi);
    g.strokePath (path, stroke, juce::AffineTransform::translation (0.0f, p.engraveDy));
    g.setColour (p.ink);
    g.strokePath (path, stroke);
}

//==============================================================================
float JewelLamp::targetFor (float cutDb, float harmDb, bool bypassed) noexcept
{
    if (bypassed)
        return 0.0f;
    const float armed = cutDb > 0.05f ? 0.12f : 0.0f;
    const float sig = std::pow (juce::jlimit (0.0f, 1.0f, (harmDb + 70.0f) / 40.0f), 0.8f);
    return juce::jmax (armed, sig);      // no cut: nothing removed, no harmonics, off
}

void JewelLamp::setState (float cutDb, float harmDb, bool bypassed)
{
    target = targetFor (cutDb, harmDb, bypassed);
}

void JewelLamp::tick (float dt)
{
    if (brightness == target)
        return;
    const float tau = target > brightness ? 0.030f : 0.400f;
    float b = brightness + (1.0f - std::exp (-dt / tau)) * (target - brightness);
    if (std::abs (target - b) < 0.004f)
        b = target;
    if (std::abs (b - brightness) > 0.0f)
    {
        brightness = b;
        redraw (*this);
    }
}

void JewelLamp::paint (juce::Graphics& g)
{
    drawLamp (g, getLocalBounds().toFloat().getCentre(), radius, brightness);
}

//==============================================================================
float NeedleMeter::proportionFor (float harmTotalDb, float outDb, bool bypassed) noexcept
{
    if (bypassed || outDb < -70.0f)
        return 0.0f;
    return juce::jlimit (0.0f, 1.0f, ((harmTotalDb - outDb) - geo::kMeterMinDb) / (geo::kMeterMaxDb - geo::kMeterMinDb));
}

float NeedleMeter::angleFor (float proportion) noexcept
{
    return geo::kNeedleMinDeg + (geo::kNeedleMaxDeg - geo::kNeedleMinDeg) * juce::jlimit (0.0f, 1.0f, proportion);
}

void NeedleMeter::setLevels (float harmTotalDb, float outDb, bool bypassed)
{
    target = proportionFor (harmTotalDb, outDb, bypassed);
    reading = ! bypassed && outDb >= -70.0f && harmTotalDb > -119.0f;
    ratioDb = harmTotalDb - outDb;
}

void NeedleMeter::tick (float dt)
{
    if (shown == target)
        return;
    float s = shown + (1.0f - std::exp (-dt / 0.090f)) * (target - shown);
    if (std::abs (target - s) < 0.0015f)
        s = target;
    shown = s;
    redraw (*this);
}

void NeedleMeter::paint (juce::Graphics& g)
{
    const auto& p = pal();
    // the pivot is below the window: this component covers the meter's face
    const auto from = pivot - getPosition().toFloat();
    const float a = rad (getAngleDeg());
    const auto tip = polar (from, geo::kNeedleLength * scale, a), root = polar (from, (geo::kPivotCover - 2.0f) * scale, a);
    g.setColour (juce::Colours::black.withAlpha (0.18f));
    g.drawLine (root.x + 2.0f, root.y + 2.5f, tip.x + 2.0f, tip.y + 2.5f, 2.0f * scale);
    g.setColour (p.needle);
    g.drawLine (root.x, root.y, tip.x, tip.y, 2.4f * scale);
}

//==============================================================================
LeverSwitch::LeverSwitch (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, bool upWhenOnIn,
                          const juce::String& lampOffWhenOnID)
    : upWhenOn (upWhenOnIn),
      attachment (*state.getParameter (paramID), [this] (float v)
      {
          const bool u = (v > 0.5f) == upWhenOn;
          if (u != up)
          {
              up = u;
              redraw (*this);
          }
      }, nullptr)
{
    if (lampOffWhenOnID.isNotEmpty())
    {
        lampAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter (lampOffWhenOnID), [this] (float v)
        {
            const bool off = v > 0.5f;
            if (off != lampOff)
            {
                lampOff = off;
                redraw (*this);
            }
        }, nullptr);
        lampAttachment->sendInitialUpdate();
    }
    attachment.sendInitialUpdate();
}

void LeverSwitch::mouseUp (const juce::MouseEvent& e)
{
    if (std::exchange (held, false) && getLocalBounds().toFloat().contains (e.position))
        attachment.setValueAsCompleteGesture (up == upWhenOn ? 0.0f : 1.0f);      // the other position
}

void LeverSwitch::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto c = leverCentre();
    const float s = scale;

    // hex nut
    juce::Path nut;
    for (int k = 0; k < 6; ++k)
    {
        const auto pt = polar (c, 11.0f * s, rad (30.0f + 60.0f * (float) k));
        if (k == 0) nut.startNewSubPath (pt);
        else        nut.lineTo (pt);
    }
    nut.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillPath (nut, juce::AffineTransform::translation (0.0f, 1.5f * s));
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x, c.y - 11.0f * s, p.screwLo, c.x, c.y + 11.0f * s, false));
    g.fillPath (nut);
    g.setColour (p.leverLine);
    g.strokePath (nut, juce::PathStrokeType (0.9f * s));

    // lever: up or down
    const float dir = up ? -s : s;
    juce::Path lever;
    lever.startNewSubPath (c.x - 3.5f * s, c.y);
    lever.lineTo (c.x - 5.0f * s, c.y + dir * 20.0f);
    lever.quadraticTo (c.x, c.y + dir * 24.0f, c.x + 5.0f * s, c.y + dir * 20.0f);
    lever.lineTo (c.x + 3.5f * s, c.y);
    lever.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillPath (lever, juce::AffineTransform::translation (1.5f * s, 2.0f * s));
    g.setGradientFill (juce::ColourGradient (p.leverHi, c.x - 5.0f * s, c.y, p.leverLo, c.x + 5.0f * s, c.y, false));
    g.fillPath (lever);
    g.setColour (p.leverLine);
    g.strokePath (lever, juce::PathStrokeType (0.9f * s));
    g.setColour (p.screwLo);
    g.fillEllipse (c.x - 4.0f * s, c.y - 4.0f * s, 8.0f * s, 8.0f * s);

    drawLamp (g, lampCentre(), 6.0f * s, isLampLit() ? 1.0f : 0.0f);
}

//==============================================================================
void GearButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), over, down);
    const auto r = getLocalBounds().toFloat();
    g.setColour (pal().wellText.withAlpha (over || down ? 1.0f : 0.8f));
    g.fillPath (makeGear (r.getCentreX(), r.getCentreY(), juce::jmin (r.getWidth(), r.getHeight()) * 0.31f));
}

} // namespace kanna
