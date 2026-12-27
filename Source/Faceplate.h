#pragma once

#include <vector>

#include "KannaLookAndFeel.h"
#include "Params.h"

namespace kanna
{

/** Where everything on the front panel sits, in logical pixels (the editor scales the whole view). */
namespace geo
{
    constexpr float kEarWidth = 40.0f;
    constexpr float kModuleLeft = 64.0f, kModuleWidth = 252.0f;        // LOW, MID, HIGH side by side
    constexpr float kMeterLeft = kModuleLeft + 3.0f * kModuleWidth;    // the meter section, 292 wide
    constexpr float kMeterRight = kMeterLeft + 292.0f;
    constexpr float moduleCentre (int band) noexcept { return kModuleLeft + kModuleWidth * ((float) band + 0.5f); }

    // body + hint bar; both multiples of 4, so every UI scale (75 / 125 / 150 %) comes out in whole pixels
    constexpr int kWidth = 1176, kHeight = 544, kBodyHeight = 510;
    static_assert ((float) kWidth == kMeterRight + 24.0f + kEarWidth, "the panel ends 24 px after the meter section, then the ear");
    static_assert (kWidth % 4 == 0 && kHeight % 4 == 0, "whole pixels at every UI scale");
    constexpr float kGrooveTop = 80.0f, kGrooveBottom = (float) kBodyHeight - 14.0f;

    // the lettering's font heights (uiFont: 17 = 12.8 em px, 19 = 14.3, 20 = 15)
    constexpr float kNameFont = 24.0f, kSmallNameFont = 19.0f;         // LOW, MID, HIGH; HARMONICS, OUTPUT, TUBE, IN
    constexpr float kCutNumberFont = 18.0f, kSmallNumberFont = 17.0f, kSelectorFont = 18.0f, kMeterFont = 17.0f;
    constexpr float kCaptionFont = 17.0f, kSubtitleFont = 18.0f;       // CUT dB, BOOST dB, Hz; CUT EQUALIZER
    constexpr float kValueFont = 20.0f, kSmallValueFont = 19.0f, kButtonFont = 19.0f, kBarFont = 20.0f, kVersionFont = 18.0f;

    constexpr float kNameTop = 82.0f, kNameHeight = 26.0f;             // band name row
    constexpr float kGlyphWidth = 28.0f, kGlyphHeight = 16.0f;
    constexpr float kLampInset = 30.0f, kLampY = 95.0f, kLampRadius = 7.0f;
    constexpr float kLampRim = 1.16f, kLampRing = 1.32f;                // of any lamp's radius: the dark rim, the metal ring

    constexpr float kCutY = 204.0f, kCutRadius = 52.0f;                // CUT knob
    constexpr float kCutTickIn = 58.0f, kCutTickOut = 66.0f, kCutTickOutNumbered = 69.0f, kCutNumberRadius = 85.0f;
    constexpr float kRotaryStart = 3.9269908f, kRotaryEnd = 8.6393798f;   // 1.25 pi .. 2.75 pi: 7 o'clock to 5 o'clock
    constexpr float kValueTop = 290.0f, kValueWidth = 100.0f, kValueHeight = 26.0f;
    constexpr float kCutCaptionTop = 317.0f, kCutCaptionHeight = 18.0f;

    // the row under it: the frequency selector on the left, BOOST on the right (offsets from the module's centre)
    constexpr float kSelectorDx = -56.0f, kBoostDx = 58.0f;
    constexpr float kSelectorY = 402.0f, kSelectorRadius = 28.0f, kSelectorNumberRadius = 62.0f, kSelectorDotRadius = 40.0f;
    constexpr float kCaptionTop = 436.0f, kCaptionHeight = 18.0f;
    constexpr float kBoostY = kSelectorY, kBoostRadius = 30.0f;        // BOOST: a knob like HARMONICS / OUTPUT
    constexpr float kBoostValueTop = kBoostY + 50.0f, kBoostCaptionTop = kBoostY + 78.0f;

    constexpr float kMeterX = kMeterLeft + 20.0f, kMeterY = 84.0f, kMeterW = 252.0f, kMeterH = 140.0f;   // needle meter window
    constexpr float kPivotX = kMeterX + 0.5f * kMeterW, kPivotY = 236.0f, kNeedleLength = 124.0f, kPivotCover = 30.0f;
    constexpr float kArcRadius = 118.0f, kDbNumberRadius = 138.0f, kPctArcRadius = 100.0f, kPctNumberRadius = 80.0f;
    constexpr float kMeterNameTop = 228.0f, kMeterNameHeight = 20.0f;
    constexpr float kNeedleMinDeg = -48.0f, kNeedleMaxDeg = 48.0f;
    constexpr float kMeterMinDb = -60.0f, kMeterMaxDb = -20.0f, kMeterHotDb = -26.0f;

    constexpr float kHarmX = kMeterLeft + 76.0f, kOutputX = kMeterLeft + 216.0f, kSmallKnobY = 316.0f, kSmallKnobRadius = 30.0f;
    constexpr float kSmallTickIn = 36.0f, kSmallTickOut = 43.0f, kSmallNumberRadius = 56.0f;
    constexpr float kSmallValueTop = kSmallKnobY + 50.0f, kSmallValueWidth = 92.0f, kSmallValueHeight = 24.0f;
    constexpr float kSmallCaptionTop = kSmallKnobY + 78.0f, kSmallCaptionHeight = 18.0f;
    // the bottom row: a lever under each knob, TUBE under HARMONICS and IN under OUTPUT; each has its name to the
    // left and its lamp to the right
    constexpr float kTubeLeverX = kHarmX, kLeverX = kOutputX, kLeverY = 460.0f;
    constexpr float kLeverNameRight = 26.0f;                            // the name ends this far left of the lever

    constexpr float kHintTop = (float) kBodyHeight, kVersionWidth = 110.0f;

    // header, the same in both views: Undo, Redo, Simple | Full, gear
    constexpr int kButtonTop = 26, kButtonHeight = 32, kGearX = kWidth - 100, kSwitchWidth = 176, kSwitchX = kGearX - 12 - kSwitchWidth;
    constexpr int kRedoX = kSwitchX - 12 - 64, kUndoX = kRedoX - 8 - 64;

    /** The Simple view: the three CUT knobs with their frequencies as a row of buttons, the meter, OUTPUT and IN. Each is
        the Full view's control at another place and scale. */
    namespace simple
    {
        constexpr float kModuleWidth = 244.0f, kMeterLeft = kModuleLeft + 3.0f * kModuleWidth;
        constexpr float moduleCentre (int band) noexcept { return kModuleLeft + kModuleWidth * ((float) band + 0.5f); }

        constexpr float kNameFont = 28.0f, kSmallNameFont = 24.0f, kCaptionFont = 20.0f;
        constexpr float kNumberFont = 19.0f, kSmallNumberFont = 18.0f, kValueFont = 27.0f;      // (kValueFont: the frequencies too)
        constexpr float kCaptionHeight = 22.0f;

        constexpr float kNameTop = 80.0f, kNameHeight = 30.0f, kGlyphScale = 1.2f, kNameCaptionTop = 109.0f;
        constexpr float kLampY = 97.0f, kLampRadius = 8.5f;
        constexpr float kCutY = 251.0f, kCutScale = 1.2f;
        constexpr float kValueTop = 346.0f, kValueWidth = 132.0f, kValueHeight = 36.0f;
        constexpr float kRowTop = 409.0f, kRowWidth = 212.0f, kRowHeight = 46.0f, kRowCaptionTop = 466.0f;

        constexpr float kMeterX = kMeterLeft + 16.0f, kMeterY = 84.0f, kMeterScale = 296.0f / kMeterW;
        constexpr float kMeterNameTop = 251.0f, kMeterNameHeight = 24.0f;       // under it: its name and, beside that, what it shows
        constexpr float kOutputX = kMeterLeft + 98.0f, kOutputY = 351.0f, kOutputScale = 1.15f;
        constexpr float kOutputValueTop = 407.0f, kOutputValueWidth = 120.0f, kOutputValueHeight = 33.0f;
        constexpr float kLeverPairX = kMeterLeft + 240.0f, kLeverY = 381.0f, kLeverScale = 1.7f;   // the lever and its lamp, centred here
        constexpr float kSmallNameTop = 441.0f, kSmallNameHeight = 24.0f;
    }
}

/** Angle of a selector position, in degrees from 12 o'clock: -45 / 0 / +45 (three) or -35 / +35 (two). */
constexpr float selectorAngleDeg (int numPositions, int index) noexcept
{
    return numPositions == 3 ? -45.0f + 45.0f * (float) index : -35.0f + 70.0f * (float) index;
}

/** Angle (radians, clockwise from 12 o'clock) of a cut on the CUT knob's scale. */
float cutAngle (float cutDb) noexcept;
/** Angle of a boost on the BOOST knob's scale: the same as twice that cut on the CUT scale. */
float boostAngle (float boostDb) noexcept;

/** The dB values with a number on the CUT scale. */
constexpr int kCutNumbers[] = { 0, 1, 2, 3, 4, 6, 8, 10, 12 };
/** The BOOST scale: a line every half dB, a number every dB (0 ... 6). */
constexpr int kBoostNumbers[] = { 0, 1, 2, 3, 4, 5, 6 };

/** Text of each selector position as engraved. */
juce::String selectorText (int band, int index);

/** Pointer ("chicken head") knob: a round skirt that stays put and a pointer that turns. */
void drawPointerKnob (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float angle);

/** A screw head with its slot at the given angle (degrees). */
void drawScrew (juce::Graphics&, const Palette&, juce::Point<float> centre, float radius, float slotDeg);

/** Where the curve next to a band's name is drawn (the name follows it; the pair is centred on the module). */
juce::Rectangle<float> glyphBounds (int band, ViewId = ViewId::Full);

/** The curve drawn next to a band's name: 0 = low shelf, 1 = bell, 2 = high shelf (all cutting). */
juce::Path curveGlyph (int kind, juce::Rectangle<float> box);

/** One piece of lettering on the panel and the room it has (for the UI test: nothing is squeezed, cut off or
    covered). 'ink' is where the text itself is: its width, the font's height, placed in its box as drawn. */
struct EngraveRecord
{
    juce::String text;
    float neededWidth = 0.0f, boxWidth = 0.0f, fontHeight = 0.0f;
    juce::Rectangle<float> ink;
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

/** One button of a row of connected ones (the frequencies of the Simple view, Simple | Full). */
void drawRowButton (juce::Graphics&, const Palette&, juce::Rectangle<float> bounds, bool first, bool last, bool chosen, bool over, bool down);

/** Everything on the panel that never moves: plate, ears, grooves, screws, lettering, scales, the meter's face. */
void drawFaceplate (juce::Graphics&, const Palette&, ViewId);

} // namespace kanna
