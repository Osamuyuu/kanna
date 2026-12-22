#include "Params.h"

namespace kanna
{

namespace
{
    using Range = juce::NormalisableRange<float>;
    using FloatAttr = juce::AudioParameterFloatAttributes;

    Range cutRange()
    {
        Range r (0.0f, kCutMaxDb, 0.01f);
        r.setSkewForCentre (kCutCentreDb);
        return r;
    }

    // the Boost knob has the Cut knob's taper over half the range: 2 dB of boost sits where 4 dB of cut does, and
    // every boost sits where twice that cut does (x = 6 n^1.585 against 12 n^1.585)
    Range boostRange()
    {
        Range r (0.0f, kBoostMaxDb, 0.01f);
        r.setSkewForCentre (kBoostCentreDb);
        return r;
    }

    // a comma is a decimal point ("3,5"): no value here reaches a thousand. U+2212 is the minus sign of a text editor
    float numberIn (const juce::String& s)
    {
        return s.replaceCharacter (',', '.').replaceCharacter ((juce::juce_wchar) 0x2212, '-').retainCharacters ("-0123456789.").getFloatValue();
    }

    // (no withLabel() on any of these: the texts end in their unit, a host that adds the label would show "-3.5 dB dB")

    // a cut is shown as a negative level ("-3.5 dB"); typed values are taken as the amount, with or without the sign
    FloatAttr cutAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : "-" + t) + " dB";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return std::abs (numberIn (s)); });
    }

    // a boost is shown with its sign ("+3.5 dB"); typed values are taken as the amount too, with or without a sign
    FloatAttr boostAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : "+" + t) + " dB";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return std::abs (numberIn (s)); });
    }

    FloatAttr harmAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const float r = std::round (v);
                return (std::abs (v - r) < 0.05f ? juce::String (juce::roundToInt (r)) : juce::String (v, 1)) + " %";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return numberIn (s); });
    }

    FloatAttr outputAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : (v > 0.0f ? "+" : "-") + t) + " dB";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return numberIn (s); });
    }

    // version hint 1 = the parameters of Kanna 1.0, 2 = those added in 1.1, 3 = the one added in 1.2: an Audio Unit
    // lists its parameters by version hint, so the earlier ones keep their places
    juce::ParameterID id (const juce::String& s, int versionHint = 1) { return { s, versionHint }; }
}

float cutToProportion (float cutDb) noexcept
{
    static const Range r = cutRange();
    return r.convertTo0to1 (juce::jlimit (0.0f, kCutMaxDb, cutDb));
}

float boostToProportion (float boostDb) noexcept
{
    static const Range r = boostRange();
    return r.convertTo0to1 (juce::jlimit (0.0f, kBoostMaxDb, boostDb));
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    using Choice = juce::AudioParameterChoice;
    using Float = juce::AudioParameterFloat;

    l.add (std::make_unique<Choice> (id (pid::lowFreq), "Low Freq", juce::StringArray { "60 Hz", "250 Hz", "400 Hz" }, kDefaultFreq[Low]));
    l.add (std::make_unique<Float> (id (pid::lowCut), "Low Cut Amount", cutRange(), 0.0f, cutAttr()));
    l.add (std::make_unique<Choice> (id (pid::midFreq), "Mid Freq", juce::StringArray { "500 Hz", "700 Hz", "1.2 kHz" }, kDefaultFreq[Mid]));
    l.add (std::make_unique<Float> (id (pid::midCut), "Mid Cut Amount", cutRange(), 0.0f, cutAttr()));
    l.add (std::make_unique<Choice> (id (pid::highFreq), "High Freq", juce::StringArray { "5 kHz", "10 kHz" }, kDefaultFreq[High]));
    l.add (std::make_unique<Float> (id (pid::highCut), "High Cut Amount", cutRange(), 0.0f, cutAttr()));
    l.add (std::make_unique<Float> (id (pid::harm), "Harmonics", Range (0.0f, kHarmMax, 0.1f), 100.0f, harmAttr()));
    l.add (std::make_unique<Float> (id (pid::output), "Output", Range (-kOutputRange, kOutputRange, 0.01f), 0.0f, outputAttr()));
    l.add (std::make_unique<juce::AudioParameterBool> (id (pid::bypass), "Bypass", false));
    // Kanna 1.1: after everything of 1.0, whose order, IDs and ranges stay as they were
    l.add (std::make_unique<Float> (id (pid::lowBoost, 2), "Low Boost Amount", boostRange(), 0.0f, boostAttr()));
    l.add (std::make_unique<Float> (id (pid::midBoost, 2), "Mid Boost Amount", boostRange(), 0.0f, boostAttr()));
    l.add (std::make_unique<Float> (id (pid::highBoost, 2), "High Boost Amount", boostRange(), 0.0f, boostAttr()));
    // Kanna 1.2: after everything of 1.1. On in a new instance; a session saved before 1.2 has no value for it and
    // opens with it off (KannaAudioProcessor::setStateInformation), so it sounds as it did
    l.add (std::make_unique<juce::AudioParameterBool> (id (pid::tube, 3), "Tube", true));
    return l;
}

} // namespace kanna
