#pragma once

#include <vector>

#include "KannaLookAndFeel.h"
#include "Params.h"

namespace kanna
{

/** Where everything on the front panel sits, in logical pixels (the editor scales the whole view). */
namespace geo
{
    constexpr int kWidth = 1080, kHeight = 500, kBodyHeight = 466;      // body + hint bar
    constexpr float kEarWidth = 40.0f;

    constexpr float kModuleLeft = 64.0f, kModuleWidth = 220.0f;        // LOW, MID, HIGH side by side
    constexpr float kMeterLeft = 724.0f, kMeterRight = 1016.0f;
    constexpr float moduleCentre (int band) noexcept { return kModuleLeft + kModuleWidth * ((float) band + 0.5f); }
    constexpr float kGrooveTop = 80.0f, kGrooveBottom = 452.0f;

    constexpr float kNameTop = 82.0f, kNameHeight = 26.0f;             // band name row
    constexpr float kGlyphWidth = 28.0f, kGlyphHeight = 16.0f;
    constexpr float kLampInset = 30.0f, kLampY = 95.0f, kLampRadius = 7.0f;

    constexpr float kCutY = 204.0f, kCutRadius = 52.0f;                // CUT knob
    constexpr float kCutTickIn = 58.0f, kCutTickOut = 66.0f, kCutTickOutNumbered = 69.0f, kCutNumberRadius = 84.0f;
    constexpr float kRotaryStart = 3.9269908f, kRotaryEnd = 8.6393798f;   // 1.25 pi .. 2.75 pi: 7 o'clock to 5 o'clock
    constexpr float kValueTop = 290.0f, kValueWidth = 100.0f, kValueHeight = 26.0f;
    constexpr float kCutCaptionTop = 318.0f, kCutCaptionHeight = 16.0f;

    constexpr float kSelectorY = 402.0f, kSelectorRadius = 28.0f, kSelectorNumberRadius = 58.0f, kSelectorDotRadius = 40.0f;
    constexpr float kCaptionTop = 436.0f, kCaptionHeight = 18.0f;

    constexpr float kMeterX = 744.0f, kMeterY = 84.0f, kMeterW = 252.0f, kMeterH = 140.0f;   // needle meter window
    constexpr float kPivotX = 870.0f, kPivotY = 236.0f, kNeedleLength = 124.0f, kPivotCover = 30.0f;
    constexpr float kArcRadius = 118.0f, kDbNumberRadius = 138.0f, kPctArcRadius = 100.0f, kPctNumberRadius = 80.0f;
    constexpr float kNeedleMinDeg = -48.0f, kNeedleMaxDeg = 48.0f;
    constexpr float kMeterMinDb = -60.0f, kMeterMaxDb = -20.0f, kMeterHotDb = -26.0f;

    constexpr float kHarmX = 800.0f, kOutputX = 940.0f, kSmallKnobY = 300.0f, kSmallKnobRadius = 30.0f;
    constexpr float kSmallTickIn = 36.0f, kSmallTickOut = 43.0f, kSmallNumberRadius = 56.0f;
    constexpr float kSmallValueTop = 350.0f, kSmallValueWidth = 92.0f, kSmallValueHeight = 24.0f;
    constexpr float kSmallCaptionTop = 378.0f, kSmallCaptionHeight = 18.0f;
    constexpr float kLeverX = 870.0f, kLeverY = 428.0f;

    constexpr float kHintTop = 466.0f, kVersionWidth = 180.0f;
}

/** Angle of a selector position, in degrees from 12 o'clock: -45 / 0 / +45 (three) or -35 / +35 (two). */
constexpr float selectorAngleDeg (int numPositions, int index) noexcept
{
    return numPositions == 3 ? -45.0f + 45.0f * (float) index : -35.0f + 70.0f * (float) index;
}

/** Angle (radians, clockwise from 12 o'clock) of a cut on the CUT knob's scale. */
float cutAngle (float cutDb) noexcept;

/** The dB values with a number on the CUT scale. */
constexpr int kCutNumbers[] = { 0, 1, 2, 3, 4, 6, 8, 10, 12 };

/** Text of each selector position as engraved. */
juce::String selectorText (int band, int index);

/** Pointer ("chicken head") knob: a round skirt that stays put and a pointer that turns. */
void drawPointerKnob (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float angle);

/** A screw head with its slot at the given angle (degrees). */
void drawScrew (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float slotDeg);

/** Where the curve next to a band's name is drawn (the name follows it; the pair is centred on the module). */
juce::Rectangle<float> glyphBounds (int band);

/** The curve drawn next to a band's name: 0 = low shelf, 1 = bell, 2 = high shelf (all cutting). */
juce::Path curveGlyph (int kind, juce::Rectangle<float> box);

/** One piece of lettering on the panel and the room it has (for the UI test: nothing is squeezed or cut off). */
struct EngraveRecord
{
    juce::String text;
    float neededWidth = 0.0f, boxWidth = 0.0f, fontHeight = 0.0f;
};
std::vector<EngraveRecord>& engraveLog();

/** A number of the meter's lower (%) scale: where its digits are and the needle angle of its mark
    (for the UI test: the needle on a mark, or at rest, does not cover the number). */
struct MeterNumber
{
    juce::Rectangle<float> text;
    float markDeg = 0.0f;
};
std::vector<MeterNumber>& meterPercentLog();

/** Everything on the panel that never moves: plate, ears, grooves, screws, lettering, scales, the meter's face. */
void drawFaceplate (juce::Graphics&, const Palette&);

} // namespace kanna
