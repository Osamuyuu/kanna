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

    /** Typed text in plain characters: full-width digits, letters and signs (from an input method), the minus sign, the
        dashes and the spaces that are not ASCII. */
    juce::String plainText (const juce::String& text)
    {
        juce::String t;
        for (auto p = text.getCharPointer(); ! p.isEmpty();)
        {
            auto c = p.getAndAdvance();
            if (c >= 0xFF01 && c <= 0xFF5E)
                c = (juce::juce_wchar) (c - 0xFEE0);
            else if (c == 0x2212 || c == 0x2013 || c == 0x2014)                     // minus sign, en dash, em dash
                c = '-';
            else if (c == 0x3000 || c == 0x00A0 || c == 0x2009 || c == 0x202F)      // wide, no-break and thin spaces
                c = ' ';
            t += c;
        }
        return t;
    }

    /** A parameter as the host's own text field sees it: typed text goes through plainValueForText(), and text without a
        number stands for the value the parameter has (JUCE's wrappers take any answer for a value: this one changes
        nothing). */
    template <typename Base>
    struct Typed : Base
    {
        using Base::Base;
        float getValueForText (const juce::String& text) const override
        {
            const auto v = plainValueForText (this->paramID, text);
            return v.has_value() ? this->convertTo0to1 (*v) : static_cast<const juce::AudioProcessorParameter&> (*this).getValue();
        }
    };

    // (no withLabel() on any of these: the texts end in their unit, a host that adds the label would show "-3.5 dB dB")

    // a cut is shown as a negative level ("-3.5 dB")
    FloatAttr cutAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : "-" + t) + " dB";
            });
    }

    // a boost is shown with its sign ("+3.5 dB")
    FloatAttr boostAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : "+" + t) + " dB";
            });
    }

    FloatAttr harmAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const float r = std::round (v);
                return (std::abs (v - r) < 0.05f ? juce::String (juce::roundToInt (r)) : juce::String (v, 1)) + " %";
            });
    }

    FloatAttr outputAttr()
    {
        return FloatAttr()
            .withStringFromValueFunction ([] (float v, int)
            {
                const auto t = juce::String (std::abs (v), 1);
                return (t == "0.0" ? t : (v > 0.0f ? "+" : "-") + t) + " dB";
            });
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

bool parseNumber (const juce::String& text, float& value, bool thousands)
{
    const auto t = plainText (text);
    const int length = t.length();
    auto at = [&] (int k) { return k >= 0 && k < length ? t[k] : (juce::juce_wchar) 0; };
    auto isDigit = [&] (int k) { return at (k) >= '0' && at (k) <= '9'; };

    int i = 0;
    while (i < length && ! isDigit (i))
        ++i;
    if (i == length)
        return false;

    // in front of it: the point of ".5", the sign (also of "- 3")
    const int first = i;
    const bool pointFirst = at (i - 1) == '.' || at (i - 1) == ',';
    int before = pointFirst ? i - 2 : i - 1;
    while (at (before) == ' ' || at (before) == '+')
        --before;
    juce::String number (at (before) == '-' ? "-" : "");
    if (pointFirst)
        number += '.';
    while (isDigit (i))
        number += at (i++);

    if (! pointFirst)
    {
        // groups of three digits, after one to three digits that are not a lone 0
        int end = i;
        if (i - first <= 3 && ! (i - first == 1 && at (first) == '0'))
            while ((at (end) == ',' || at (end) == ' ') && isDigit (end + 1) && isDigit (end + 2) && isDigit (end + 3) && ! isDigit (end + 4))
                end += 4;
        if (thousands || (at (end) == '.' && isDigit (end + 1)))
            for (; i < end; ++i)
                if (isDigit (i))
                    number += at (i);
        if ((at (i) == '.' || at (i) == ',') && isDigit (i + 1))
        {
            number += '.';
            for (++i; isDigit (i); ++i)
                number += at (i);
        }
    }
    value = number.getFloatValue();
    return true;
}

std::optional<float> plainValueForText (const juce::String& paramID, const juce::String& text)
{
    float v = 0.0f;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (paramID == freqId (b))
        {
            // "1200", "1,200 Hz", "1.2 kHz", "1.2k"; none of them is below 20 Hz: "10" is 10 kHz. The nearest position
            const bool kilo = plainText (text).containsAnyOf ("kK");
            if (! parseNumber (text, v, ! kilo))
                return std::nullopt;
            double hz = std::abs ((double) v);
            if (kilo || hz < 20.0)
                hz *= 1000.0;
            int best = 0;
            for (int i = 1; i < kNumFreqs[b]; ++i)
                if (std::abs (std::log (juce::jmax (1.0, hz) / kFreqHz[b][i])) < std::abs (std::log (juce::jmax (1.0, hz) / kFreqHz[b][best])))
                    best = i;
            return (float) best;
        }
        // a cut and a boost are typed as the amount, with or without the sign
        if (paramID == cutId (b) || paramID == boostId (b))
        {
            if (! parseNumber (text, v))
                return std::nullopt;
            return juce::jmin (std::abs (v), paramID == cutId (b) ? kCutMaxDb : kBoostMaxDb);
        }
    }
    if (! (paramID == pid::harm || paramID == pid::output) || ! parseNumber (text, v))
        return std::nullopt;
    return paramID == pid::harm ? juce::jlimit (0.0f, kHarmMax, v) : juce::jlimit (-kOutputRange, kOutputRange, v);
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    using Choice = Typed<juce::AudioParameterChoice>;
    using Float = Typed<juce::AudioParameterFloat>;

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
