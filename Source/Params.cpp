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

    float numberIn (const juce::String& s) { return s.retainCharacters ("-0123456789.").getFloatValue(); }

    // a cut is shown as a negative level ("-3.5 dB"); typed values are taken as the amount, with or without the sign
    FloatAttr cutAttr()
    {
        return FloatAttr()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : "-" + t) + " dB";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return std::abs (numberIn (s)); });
    }

    FloatAttr harmAttr()
    {
        return FloatAttr()
            .withLabel ("%")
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
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : (v > 0.0f ? "+" : "-") + t) + " dB";
            })
            .withValueFromStringFunction ([] (const juce::String& s) { return numberIn (s); });
    }

    // version hint 1 = the parameters of Kanna 1.0 (later additions get 2, 3 ...: keeps the Audio Unit parameter order)
    juce::ParameterID id (const juce::String& s) { return { s, 1 }; }
}

float cutToProportion (float cutDb) noexcept
{
    static const Range r = cutRange();
    return r.convertTo0to1 (juce::jlimit (0.0f, kCutMaxDb, cutDb));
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
    return l;
}

} // namespace kanna
