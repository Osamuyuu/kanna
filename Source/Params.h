#pragma once

#include <optional>

#include <juce_audio_processors/juce_audio_processors.h>

namespace kanna
{

namespace pid
{
    inline const juce::String lowFreq  { "lowFreq" };
    inline const juce::String lowCut   { "lowCut" };
    inline const juce::String midFreq  { "midFreq" };
    inline const juce::String midCut   { "midCut" };
    inline const juce::String highFreq { "highFreq" };
    inline const juce::String highCut  { "highCut" };
    inline const juce::String harm     { "harm" };
    inline const juce::String output   { "output" };
    inline const juce::String bypass   { "bypass" };
    // added in Kanna 1.1
    inline const juce::String lowBoost  { "lowBoost" };
    inline const juce::String midBoost  { "midBoost" };
    inline const juce::String highBoost { "highBoost" };
    // added in Kanna 1.2: the tube stage's own harmonics (on in a new instance, off in a session saved before 1.2)
    inline const juce::String tube { "tube" };
}

constexpr int kNumBands = 3;
enum BandId { Low = 0, Mid = 1, High = 2 };

constexpr float kCutMaxDb = 12.0f;      // deepest cut of every band
constexpr float kCutCentreDb = 4.0f;    // cut at the middle of the knob's travel
constexpr bool kLow60IsShelf = true;    // false: LOW 60 Hz is a bell (Q 0.7) like 250 / 400
constexpr float kBoostMaxDb = 6.0f;     // highest boost of every band
constexpr float kBoostCentreDb = 2.0f;  // boost at the middle of the knob's travel: the Cut knob's taper over half the range

constexpr float kHarmMax = 200.0f, kOutputRange = 12.0f;

/** Number of positions of each band's frequency selector. */
constexpr int kNumFreqs[kNumBands] = { 3, 3, 2 };
constexpr double kFreqHz[kNumBands][3] = { { 60.0, 250.0, 400.0 }, { 500.0, 700.0, 1200.0 }, { 5000.0, 10000.0, 0.0 } };
constexpr int kDefaultFreq[kNumBands] = { 0, 0, 1 };

inline const juce::String& freqId (int band) { return band == Low ? pid::lowFreq : band == Mid ? pid::midFreq : pid::highFreq; }
inline const juce::String& cutId (int band)  { return band == Low ? pid::lowCut : band == Mid ? pid::midCut : pid::highCut; }
inline const juce::String& boostId (int band) { return band == Low ? pid::lowBoost : band == Mid ? pid::midBoost : pid::highBoost; }

/** True when that selector position is a shelf (LOW 60 Hz, both HIGH positions). */
constexpr bool isShelf (int band, int freqIndex) noexcept
{
    return band == High || (band == Low && freqIndex == 0 && kLow60IsShelf);
}

/** Knob position (0..1) of a cut in dB: the taper of the Cut parameters. */
float cutToProportion (float cutDb) noexcept;
/** Knob position (0..1) of a boost in dB: the taper of the Boost parameters. */
float boostToProportion (float boostDb) noexcept;

/** The first number in typed text. Full-width digits and signs count as the plain ones, the minus sign and the dashes
    as '-'. A comma is a decimal comma ("3,5", "0,125") or stands between thousands: always in "1,200.5", and where the
    control's values go that far (thousands) in "1,200" and "1 200" too. False if the text has no digit. */
bool parseNumber (const juce::String& text, float& value, bool thousands = false);

/** The plain value (position index for a frequency selector) that typed text stands for, within the parameter's range,
    or nothing when the text has no number in it (then nothing is to change). */
std::optional<float> plainValueForText (const juce::String& paramID, const juce::String& text);

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

} // namespace kanna
