#include "Faceplate.h"

namespace kanna
{

namespace
{
    using Rect = juce::Rectangle<float>;
    using Pt = juce::Point<float>;
    constexpr float kPi = juce::MathConstants<float>::pi;

    /** A point at `radius` from `c`, `angle` radians clockwise from 12 o'clock. */
    Pt polar (Pt c, float radius, float angle) { return { c.x + radius * std::sin (angle), c.y - radius * std::cos (angle) }; }
    float rad (float deg) { return deg * kPi / 180.0f; }

    void record (const juce::String& text, const juce::Font& font, Rect box, juce::Justification just)
    {
        // the text as drawn: its own width, the font's height, centred vertically, placed in the box as justified
        const float w = juce::GlyphArrangement::getStringWidth (font, text), h = font.getHeight();
        const float x = just.testFlags (juce::Justification::left)  ? box.getX()
                      : just.testFlags (juce::Justification::right) ? box.getRight() - w
                                                                    : box.getCentreX() - 0.5f * w;
        engraveLog().push_back ({ text, w, box.getWidth(), h, Rect (x, box.getCentreY() - 0.5f * h, w, h) });
    }

    /** Engraved lettering: the text and, a fraction of a pixel away, its lit (or shaded) edge. Never squeezed. */
    void engrave (juce::Graphics& g, const Palette& p, const juce::String& text, Rect box, const juce::Font& font,
                  juce::Justification just, juce::Colour colour)
    {
        record (text, font, box, just);
        g.setFont (font);
        g.setColour (p.engraveHi);
        g.drawText (text, box.translated (0.0f, p.engraveDy), just, false);
        g.setColour (colour);
        g.drawText (text, box, just, false);
    }

    /** Printed lettering (the meter's face). */
    void print (juce::Graphics& g, const juce::String& text, Rect box, const juce::Font& font, juce::Justification just, juce::Colour colour)
    {
        record (text, font, box, just);
        g.setFont (font);
        g.setColour (colour);
        g.drawText (text, box, just, false);
    }

    void tick (juce::Graphics& g, const Palette& p, Pt c, float r0, float r1, float angle, float thickness, juce::Colour colour)
    {
        const auto a = polar (c, r0, angle), b = polar (c, r1, angle);
        g.setColour (p.engraveHi);
        g.drawLine (a.x, a.y + p.engraveDy, b.x, b.y + p.engraveDy, thickness);
        g.setColour (colour);
        g.drawLine (a.x, a.y, b.x, b.y, thickness);
    }

    juce::Path pointerShape()
    {
        // unit coordinates, 12 o'clock = -y: a narrow tip, widening to a rounded tail
        juce::Path p;
        p.startNewSubPath (-0.11f, -1.00f);
        p.lineTo (0.11f, -1.00f);
        p.lineTo (0.30f, 0.42f);
        p.quadraticTo (0.30f, 0.72f, 0.0f, 0.72f);
        p.quadraticTo (-0.30f, 0.72f, -0.30f, 0.42f);
        p.closeSubPath();
        return p.createPathWithRoundedCorners (0.05f);
    }

    // five notched petals, written for Kanna
    juce::Path blossom (Pt c, float radius, float rotation)
    {
        juce::Path all;
        for (int k = 0; k < 5; ++k)
        {
            juce::Path petal;
            const float w = radius * 0.46f;
            petal.startNewSubPath (0.0f, 0.0f);
            petal.quadraticTo (-w, -radius * 0.45f, -radius * 0.16f, -radius);
            petal.lineTo (0.0f, -radius * 0.84f);
            petal.lineTo (radius * 0.16f, -radius);
            petal.quadraticTo (w, -radius * 0.45f, 0.0f, 0.0f);
            petal.closeSubPath();
            all.addPath (petal, juce::AffineTransform::rotation (rotation + (float) k * 2.0f * kPi / 5.0f).translated (c.x, c.y));
        }
        return all;
    }

    // a curl of wood shaving: logarithmic spiral
    juce::Path shaving (Pt c, float scale)
    {
        juce::Path p;
        const int steps = 96;
        for (int k = 0; k <= steps; ++k)
        {
            const float phi = 3.5f * kPi * (float) k / (float) steps;
            const float r = scale * std::exp (0.22f * phi);
            const Pt pt { c.x + r * std::cos (phi), c.y + r * std::sin (phi) };
            if (k == 0) p.startNewSubPath (pt);
            else        p.lineTo (pt);
        }
        return p;
    }

    juce::String bandName (int band) { return band == Low ? "LOW" : band == Mid ? "MID" : "HIGH"; }
    juce::Font nameFont (ViewId view) { return uiFont (view == ViewId::Simple ? geo::simple::kNameFont : geo::kNameFont, true); }
}

std::vector<EngraveRecord>& engraveLog()
{
    static std::vector<EngraveRecord> log;
    return log;
}

std::vector<MeterNumber>& meterPercentLog()
{
    static std::vector<MeterNumber> log;
    return log;
}

float cutAngle (float cutDb) noexcept
{
    return geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * cutToProportion (cutDb);
}

float boostAngle (float boostDb) noexcept
{
    return geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * boostToProportion (boostDb);
}

juce::String selectorText (int band, int index)
{
    static const char* const text[kNumBands][3] = { { "60", "250", "400" }, { "500", "700", "1.2k" }, { "5k", "10k", "" } };
    return text[band][juce::jlimit (0, kNumFreqs[band] - 1, index)];
}

juce::Rectangle<float> glyphBounds (int band, ViewId view)
{
    // the glyph and the band's name sit together, centred on the module
    const bool simple = view == ViewId::Simple;
    const float s = simple ? geo::simple::kGlyphScale : 1.0f, w = s * geo::kGlyphWidth, h = s * geo::kGlyphHeight;
    const float nameW = juce::GlyphArrangement::getStringWidth (nameFont (view), bandName (band));
    const float centre = simple ? geo::simple::moduleCentre (band) : geo::moduleCentre (band);
    const float top = simple ? geo::simple::kNameTop + 0.5f * (geo::simple::kNameHeight - h) : geo::kNameTop + 0.5f * (geo::kNameHeight - h);
    return { centre - 0.5f * (w + 8.0f + nameW), top, w, h };
}

juce::Path curveGlyph (int kind, juce::Rectangle<float> box)
{
    juce::Path p;
    const int steps = 28;
    const float top = box.getY() + 3.0f, depth = box.getHeight() - 6.0f;
    auto smooth = [] (float a, float b, float x)
    {
        const float t = juce::jlimit (0.0f, 1.0f, (x - a) / (b - a));
        return t * t * (3.0f - 2.0f * t);
    };
    for (int k = 0; k <= steps; ++k)
    {
        const float x = (float) k / (float) steps;
        float cut;
        if (kind == 0)      cut = 1.0f - smooth (0.15f, 0.70f, x);
        else if (kind == 2) cut = smooth (0.30f, 0.85f, x);
        else                cut = std::exp (-((x - 0.5f) / 0.17f) * ((x - 0.5f) / 0.17f));
        const Pt pt { box.getX() + x * box.getWidth(), top + depth * cut };
        if (k == 0) p.startNewSubPath (pt);
        else        p.lineTo (pt);
    }
    return p;
}

void drawScrew (juce::Graphics& g, const Palette& p, juce::Point<float> c, float r, float slotDeg)
{
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillEllipse (c.x - r, c.y - r + 1.0f, r * 2.0f, r * 2.0f);
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x - r * 0.5f, c.y - r * 0.7f, p.screwLo, c.x + r * 0.5f, c.y + r, true));
    g.fillEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f);
    g.setColour (p.screwSlot.withAlpha (0.55f));
    g.drawEllipse (c.x - r, c.y - r, r * 2.0f, r * 2.0f, 0.8f);
    const float a = rad (slotDeg), dx = std::cos (a) * r * 0.82f, dy = std::sin (a) * r * 0.82f;
    g.setColour (p.screwSlot);
    g.drawLine (c.x - dx, c.y - dy, c.x + dx, c.y + dy, r * 0.30f);
}

void drawPointerKnob (juce::Graphics& g, const Palette& p, juce::Point<float> c, float R, float angle)
{
    static const juce::Path shape = pointerShape();
    const float rs = 0.66f * R;

    // the shadow under the skirt (no blur: two soft discs)
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillEllipse (c.x - rs, c.y - rs + 0.07f * R, rs * 2.0f, rs * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.12f));
    g.fillEllipse (c.x - rs - 1.0f, c.y - rs + 0.03f * R, rs * 2.0f + 2.0f, rs * 2.0f + 2.0f);

    // skirt: lit from above, does not turn
    g.setGradientFill (juce::ColourGradient (p.skirt.brighter (0.25f), c.x, c.y - rs, p.skirt.darker (0.25f), c.x, c.y + rs, false));
    g.fillEllipse (c.x - rs, c.y - rs, rs * 2.0f, rs * 2.0f);
    g.setColour (p.knobEdge);
    g.drawEllipse (c.x - rs, c.y - rs, rs * 2.0f, rs * 2.0f, 1.0f);

    const auto turn = juce::AffineTransform::scale (R).rotated (angle).translated (c.x, c.y);
    // the pointer and its shadow on the skirt
    g.setColour (juce::Colours::black.withAlpha (0.20f));
    g.fillPath (shape, turn.translated (0.0f, 0.05f * R));
    g.setColour (p.knobBody);
    g.fillPath (shape, turn);
    g.setColour (p.knobEdge);
    g.strokePath (shape, juce::PathStrokeType (0.04f), turn);
    // ridge along the top of the pointer
    g.setColour (p.knobRidge.withAlpha (0.55f));
    g.fillPath (shape, juce::AffineTransform::scale (0.42f, 0.86f).translated (0.0f, -0.02f).followedBy (turn));
    // indicator line
    juce::Path line;
    line.addRoundedRectangle (-0.035f, -0.94f, 0.07f, 0.54f, 0.03f);
    g.setColour (p.knobLine);
    g.fillPath (line, turn);
    // the screw in the middle
    const float sr = 0.10f * R;
    g.setGradientFill (juce::ColourGradient (p.screwHi, c.x - sr * 0.4f, c.y - sr * 0.6f, p.screwLo, c.x + sr * 0.4f, c.y + sr, true));
    g.fillEllipse (c.x - sr, c.y - sr, sr * 2.0f, sr * 2.0f);
    g.setColour (p.screwSlot);
    g.drawLine (c.x - sr * 0.75f, c.y, c.x + sr * 0.75f, c.y, juce::jmax (1.0f, sr * 0.3f));
}

namespace
{
    using J = juce::Justification;

    /** A band's name, next to the room for its curve (glyphBounds). */
    void bandHeading (juce::Graphics& g, const Palette& p, int band, ViewId view)
    {
        const bool simple = view == ViewId::Simple;
        const auto font = nameFont (view);
        const float nameW = juce::GlyphArrangement::getStringWidth (font, bandName (band));
        engrave (g, p, bandName (band), { glyphBounds (band, view).getRight() + 8.0f, simple ? geo::simple::kNameTop : geo::kNameTop,
                                          nameW + 6.0f, simple ? geo::simple::kNameHeight : geo::kNameHeight }, font, J::centredLeft, p.ink);
    }

    /** The scale around a CUT knob: a line per dB, numbers where the scale is engraved. */
    void cutScale (juce::Graphics& g, const Palette& p, Pt knob, float s, float font)
    {
        for (int db = 0; db <= (int) kCutMaxDb; ++db)
        {
            const bool numbered = std::find (std::begin (kCutNumbers), std::end (kCutNumbers), db) != std::end (kCutNumbers);
            tick (g, p, knob, s * geo::kCutTickIn, s * (numbered ? geo::kCutTickOutNumbered : geo::kCutTickOut), cutAngle ((float) db),
                  s * (numbered ? 2.0f : 1.4f), numbered ? p.ink : p.inkDim);
        }
        for (int db : kCutNumbers)
            engrave (g, p, juce::String (db), Rect (34.0f, 20.0f).withCentre (polar (knob, s * geo::kCutNumberRadius, cutAngle ((float) db))),
                     uiFont (font, true), J::centred, p.ink);
    }

    constexpr const char* kHarmNumbers[] = { "0", "50", "100", "150", "200" };
    constexpr const char* kOutputNumbers[] = { "-12", "-6", "0", "+6", "+12" };

    /** The scale around HARMONICS and OUTPUT: nine lines, five numbers. */
    void smallScale (juce::Graphics& g, const Palette& p, Pt c, float s, float font, const char* const (&numbers)[5])
    {
        for (int i = 0; i <= 8; ++i)
        {
            const float a = geo::kRotaryStart + (geo::kRotaryEnd - geo::kRotaryStart) * (float) i / 8.0f;
            const bool major = i % 2 == 0;
            tick (g, p, c, s * geo::kSmallTickIn, s * (major ? geo::kSmallTickOut : geo::kSmallTickOut - 3.0f), a, s * (major ? 1.8f : 1.2f),
                  major ? p.ink : p.inkDim);
            if (major)
                engrave (g, p, numbers[i / 2], Rect (40.0f, 18.0f).withCentre (polar (c, s * geo::kSmallNumberRadius, a)),
                         uiFont (font, true), J::centred, p.ink);
        }
    }

    /** The meter without its needle: bezel, face, two scales. Every size in it is the Full view's times s. */
    void meterFace (juce::Graphics& g, const Palette& p, Pt corner, float s, bool named)
    {
        const auto shine = juce::Colours::white.withAlpha (p.light ? 0.55f : 0.07f);
        const auto numberFont = uiFont (geo::kMeterFont * s, true), plainFont = uiFont (geo::kMeterFont * s);
        const Rect window (corner.x, corner.y, geo::kMeterW * s, geo::kMeterH * s);
        g.setColour (shine);
        g.fillRoundedRectangle (window.translated (0.0f, 1.0f), 6.0f);
        g.setColour (juce::Colour (p.light ? 0xff3a2a30 : 0xff050608));
        g.fillRoundedRectangle (window, 6.0f);
        const auto face = window.reduced (4.0f);
        g.setGradientFill (juce::ColourGradient (p.meterFace, 0.0f, face.getY(), p.meterFace.darker (0.08f), 0.0f, face.getBottom(), false));
        g.fillRoundedRectangle (face, 3.0f);

        g.saveState();
        g.reduceClipRegion (face.toNearestInt());
        const Pt pivot = corner + Pt (geo::kPivotX - geo::kMeterX, geo::kPivotY - geo::kMeterY) * s;
        const auto numberBox = [s] (float w, Pt centre) { return Rect (w * s, 18.0f * s).withCentre (centre); };
        auto angleForDb = [] (float db)
        {
            const float prop = (db - geo::kMeterMinDb) / (geo::kMeterMaxDb - geo::kMeterMinDb);
            return rad (geo::kNeedleMinDeg + (geo::kNeedleMaxDeg - geo::kNeedleMinDeg) * prop);
        };
        auto arcAt = [&] (float radius, float from, float to)
        {
            juce::Path a;
            a.addCentredArc (pivot.x, pivot.y, radius * s, radius * s, 0.0f, from, to, true);
            return a;
        };
        const float first = rad (geo::kNeedleMinDeg), last = rad (geo::kNeedleMaxDeg);
        g.setColour (p.needle);
        g.strokePath (arcAt (geo::kArcRadius + 3.0f, angleForDb (geo::kMeterHotDb), last), juce::PathStrokeType (5.0f * s));
        g.setColour (p.meterInk);
        g.strokePath (arcAt (geo::kArcRadius, first, last), juce::PathStrokeType (1.6f * s));
        g.strokePath (arcAt (geo::kPctArcRadius, first, last), juce::PathStrokeType (1.1f * s));

        // upper scale: added harmonics relative to the output, dB
        for (int db = (int) geo::kMeterMinDb; db <= (int) geo::kMeterMaxDb; db += 5)
        {
            const bool major = db % 10 == 0;
            const auto a = polar (pivot, s * geo::kArcRadius, angleForDb ((float) db));
            const auto b2 = polar (pivot, s * (geo::kArcRadius + (major ? 9.0f : 5.0f)), angleForDb ((float) db));
            g.setColour (p.meterInk);
            g.drawLine (a.x, a.y, b2.x, b2.y, s * (major ? 1.8f : 1.1f));
            if (major)
                print (g, juce::String (db), numberBox (36.0f, polar (pivot, s * geo::kDbNumberRadius, angleForDb ((float) db))),
                       numberFont, J::centred, p.meterInk);
        }
        // lower scale: the same as a percentage. The needle sweeps across this scale, so each number sits
        // beside its mark (on the left of the line the needle makes there), not on it: the needle at rest
        // or on a mark never lies across the number that belongs to it.
        struct Pct { float value; const char* text; };
        for (const auto& m : { Pct { 0.1f, "0.1" }, Pct { 0.3f, "0.3" }, Pct { 1.0f, "1" }, Pct { 3.0f, "3" }, Pct { 10.0f, "10" } })
        {
            const float ang = angleForDb (20.0f * std::log10 (m.value / 100.0f));
            const auto a = polar (pivot, s * geo::kPctArcRadius, ang), b2 = polar (pivot, s * (geo::kPctArcRadius - 7.0f), ang);
            g.setColour (p.meterInk);
            g.drawLine (a.x, a.y, b2.x, b2.y, 1.3f * s);
            const float textWidth = juce::GlyphArrangement::getStringWidth (plainFont, m.text);
            const float aside = 0.5f * textWidth * std::abs (std::cos (ang)) + s * (6.0f * std::abs (std::sin (ang)) + 5.0f);
            const auto centre = polar (pivot, s * geo::kPctNumberRadius, ang) + Pt (-std::cos (ang), -std::sin (ang)) * aside;
            meterPercentLog().push_back ({ Rect (textWidth, 12.0f * s).withCentre (centre), ang * 180.0f / juce::MathConstants<float>::pi });
            print (g, m.text, numberBox (32.0f, centre), plainFont, J::centred, p.meterInk);
        }
        print (g, "dB", { face.getX() + 6.0f, face.getY() + 3.0f, 28.0f * s, 18.0f * s }, plainFont, J::centredLeft, p.meterInk);
        print (g, "%", numberBox (20.0f, polar (pivot, 104.0f * s, rad (-70.0f))), plainFont, J::centred, p.meterInk);
        // the name sits in the corner the needle never rests in
        if (named)
            print (g, "HARMONICS", { face.getRight() - 6.0f - 105.0f * s, corner.y + 115.0f * s, 105.0f * s, 20.0f * s }, uiFont (geo::kSmallNameFont * s, true),
                   J::centredRight, p.meterInk);
        // cover over the needle's pivot
        const float cover = geo::kPivotCover * s;
        g.setColour (juce::Colour (p.light ? 0xff3a2a30 : 0xff15171b));
        g.fillEllipse (pivot.x - cover, pivot.y - cover, cover * 2.0f, cover * 2.0f);
        g.restoreState();
    }

    /** Text centred on x: a control's name, or what it does. */
    void centredText (juce::Graphics& g, const Palette& p, const juce::String& text, float x, float top, float height, const juce::Font& font, juce::Colour colour)
    {
        engrave (g, p, text, { x - 110.0f, top, 220.0f, height }, font, J::centred, colour);
    }

    //==============================================================================
    void fullPanel (juce::Graphics& g, const Palette& p)
    {
        const auto caption = uiFont (geo::kCaptionFont), name = uiFont (geo::kSmallNameFont, true);

        // ---- the three modules
        for (int b = 0; b < kNumBands; ++b)
        {
            const float cx = geo::moduleCentre (b);
            bandHeading (g, p, b, ViewId::Full);
            cutScale (g, p, { cx, geo::kCutY }, 1.0f, geo::kCutNumberFont);
            engrave (g, p, "CUT dB", { cx - 50.0f, geo::kCutCaptionTop, 100.0f, geo::kCutCaptionHeight }, caption, J::centred, p.inkDim);

            // frequency selector (for the cut and the boost)
            const Pt sel { cx + geo::kSelectorDx, geo::kSelectorY };
            for (int i = 0; i < kNumFreqs[b]; ++i)
                engrave (g, p, selectorText (b, i),
                         Rect (44.0f, 20.0f).withCentre (polar (sel, geo::kSelectorNumberRadius, rad (selectorAngleDeg (kNumFreqs[b], i)))),
                         uiFont (geo::kSelectorFont, true), J::centred, p.ink);
            engrave (g, p, b == High ? "SHELF" : "Hz", { sel.x - 60.0f, geo::kCaptionTop, 120.0f, geo::kCaptionHeight }, caption, J::centred, p.inkDim);

            // BOOST scale: a line every half dB (at the CUT scale's angles), a number every dB
            const Pt boost { cx + geo::kBoostDx, geo::kBoostY };
            for (int half = 0; half <= 2 * (int) kBoostMaxDb; ++half)
            {
                const bool numbered = half % 2 == 0;
                tick (g, p, boost, geo::kSmallTickIn, numbered ? geo::kSmallTickOut : geo::kSmallTickOut - 3.0f, boostAngle (0.5f * (float) half),
                      numbered ? 1.8f : 1.2f, numbered ? p.ink : p.inkDim);
            }
            for (int db : kBoostNumbers)
                engrave (g, p, juce::String (db), Rect (24.0f, 18.0f).withCentre (polar (boost, geo::kSmallNumberRadius, boostAngle ((float) db))),
                         uiFont (geo::kSmallNumberFont, true), J::centred, p.ink);
            engrave (g, p, "BOOST dB", { boost.x - 50.0f, geo::kBoostCaptionTop, 100.0f, geo::kCaptionHeight }, caption, J::centred, p.inkDim);
        }

        // ---- the meter; under it HARMONICS and OUTPUT; the levers, each with its name to the left
        meterFace (g, p, { geo::kMeterX, geo::kMeterY }, 1.0f, true);
        smallScale (g, p, { geo::kHarmX, geo::kSmallKnobY }, 1.0f, geo::kSmallNumberFont, kHarmNumbers);
        smallScale (g, p, { geo::kOutputX, geo::kSmallKnobY }, 1.0f, geo::kSmallNumberFont, kOutputNumbers);
        centredText (g, p, "HARMONICS", geo::kHarmX, geo::kSmallCaptionTop, geo::kSmallCaptionHeight, name, p.ink);
        centredText (g, p, "OUTPUT", geo::kOutputX, geo::kSmallCaptionTop, geo::kSmallCaptionHeight, name, p.ink);
        engrave (g, p, "IN", { geo::kLeverX - geo::kLeverNameRight - 36.0f, geo::kLeverY - 10.0f, 36.0f, 20.0f }, name, J::centredRight, p.ink);
        engrave (g, p, "TUBE", { geo::kTubeLeverX - geo::kLeverNameRight - 50.0f, geo::kLeverY - 10.0f, 50.0f, 20.0f }, name, J::centredRight, p.ink);
    }

    /** The same controls' lettering at the Simple view's places and sizes, and under each name what the control does. */
    void simplePanel (juce::Graphics& g, const Palette& p)
    {
        namespace at = geo::simple;
        const auto caption = uiFont (at::kCaptionFont), name = uiFont (at::kSmallNameFont, true);
        const juce::String does[kNumBands] = { ko (u8"저음 깎기"), ko (u8"중음 깎기"), ko (u8"고음 깎기") };
        for (int b = 0; b < kNumBands; ++b)
        {
            const float cx = at::moduleCentre (b);
            bandHeading (g, p, b, ViewId::Simple);
            centredText (g, p, does[b], cx, at::kNameCaptionTop, at::kCaptionHeight, caption, p.inkDim);
            cutScale (g, p, { cx, at::kCutY }, at::kCutScale, at::kNumberFont);
            centredText (g, p, ko (u8"깎을 주파수 (Hz)"), cx, at::kRowCaptionTop, at::kCaptionHeight, caption, p.inkDim);
        }

        meterFace (g, p, { at::kMeterX, at::kMeterY }, at::kMeterScale, false);
        {
            // the name and the caption side by side on one baseline, centred under the meter as a pair
            const auto shows = ko (u8"깎은 만큼 더해진 배음");
            const float nameW = juce::GlyphArrangement::getStringWidth (name, "HARMONICS"), showsW = juce::GlyphArrangement::getStringWidth (caption, shows);
            const float left = at::kMeterX + 0.5f * (at::kMeterScale * geo::kMeterW - nameW - 10.0f - showsW);
            const auto below = [] (const juce::Font& f) { return f.getAscent() - 0.5f * f.getHeight(); };       // the baseline, under the middle of the line
            engrave (g, p, "HARMONICS", { left, at::kMeterNameTop, nameW + 2.0f, at::kMeterNameHeight }, name, J::centredLeft, p.ink);
            engrave (g, p, shows, { left + nameW + 10.0f, at::kMeterNameTop + below (name) - below (caption), showsW + 2.0f, at::kMeterNameHeight },
                     caption, J::centredLeft, p.inkDim);
        }
        smallScale (g, p, { at::kOutputX, at::kOutputY }, at::kOutputScale, at::kSmallNumberFont, kOutputNumbers);
        const float captionTop = at::kRowCaptionTop;        // on one line with the rows' captions
        centredText (g, p, "OUTPUT", at::kOutputX, at::kSmallNameTop, at::kSmallNameHeight, name, p.ink);
        centredText (g, p, ko (u8"나가는 크기"), at::kOutputX, captionTop, at::kCaptionHeight, caption, p.inkDim);
        centredText (g, p, "IN", at::kLeverPairX, at::kSmallNameTop, at::kSmallNameHeight, name, p.ink);
        centredText (g, p, ko (u8"끄면 원음 그대로"), at::kLeverPairX, captionTop, at::kCaptionHeight, caption, p.inkDim);
    }
}

void drawRowButton (juce::Graphics& g, const Palette& p, juce::Rectangle<float> bounds, bool first, bool last, bool chosen, bool over, bool down)
{
    const float line = chosen ? 2.0f : 1.0f;
    const auto r = bounds.reduced (0.5f * line);
    juce::Path shape;
    shape.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 6.0f, 6.0f, first, last, first, last);
    // under the mouse: the chosen one goes away from its text's colour (the text stays readable), any other towards the chosen one's outline
    g.setColour ((chosen ? p.onBg : p.wellBg).interpolatedWith (chosen ? p.onText.contrasting() : p.onLine, down ? 0.22f : over ? 0.12f : 0.0f));
    g.fillPath (shape);
    g.setColour (chosen ? p.onLine : p.wellLine);
    g.strokePath (shape, juce::PathStrokeType (line));
}

//==============================================================================
void drawFaceplate (juce::Graphics& g, const Palette& p, ViewId view)
{
    using J = juce::Justification;
    engraveLog().clear();
    meterPercentLog().clear();
    const float W = (float) geo::kWidth, H = (float) geo::kBodyHeight;
    const auto shade = juce::Colours::black.withAlpha (p.light ? 0.22f : 0.60f);
    const auto shine = juce::Colours::white.withAlpha (p.light ? 0.55f : 0.07f);

    // ---- plate
    g.setGradientFill (juce::ColourGradient (p.plateTop, 0.0f, 0.0f, p.plateBottom, 0.0f, H, false));
    g.fillRect (0.0f, 0.0f, W, H);
    if (p.crinkle)
    {
        juce::Random rng (0x4b616e);      // the same wrinkles every time
        for (int k = 0; k < 2600; ++k)
        {
            const float x = geo::kEarWidth + rng.nextFloat() * (W - 2.0f * geo::kEarWidth), y = rng.nextFloat() * H;
            const float r = 0.5f + rng.nextFloat() * 0.9f;
            const bool lit = rng.nextFloat() < 0.45f;
            g.setColour (lit ? juce::Colours::white.withAlpha (0.025f + 0.035f * rng.nextFloat())
                             : juce::Colours::black.withAlpha (0.10f + 0.16f * rng.nextFloat()));
            g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
        }
    }
    g.setColour (shine);
    g.fillRect (0.0f, 0.0f, W, 1.0f);
    g.setColour (shade);
    g.fillRect (0.0f, H - 1.0f, W, 1.0f);

    // ---- rack ears with their slots
    for (float x : { 0.0f, W - geo::kEarWidth })
    {
        g.setColour (p.ear);
        g.fillRect (x, 0.0f, geo::kEarWidth, H);
        const float edge = x == 0.0f ? geo::kEarWidth : x;
        g.setColour (shade);
        g.fillRect (edge - 0.5f, 0.0f, 1.0f, H);
        g.setColour (shine);
        g.fillRect (edge + (x == 0.0f ? 0.5f : -1.5f), 0.0f, 1.0f, H);
        for (float cy : { 60.0f, H - 60.0f })
        {
            const Rect hole (x + geo::kEarWidth * 0.5f - 7.0f, cy - 12.0f, 14.0f, 24.0f);
            g.setColour (shine);
            g.fillEllipse (hole.translated (0.0f, 1.0f));
            g.setColour (juce::Colour (p.light ? 0xff3a2a30 : 0xff000000));
            g.fillEllipse (hole);
        }
    }

    // ---- grooves between the modules
    const bool simple = view == ViewId::Simple;
    const float moduleWidth = simple ? geo::simple::kModuleWidth : geo::kModuleWidth;
    for (int b = 1; b <= kNumBands; ++b)
    {
        const float x = geo::kModuleLeft + moduleWidth * (float) b;
        g.setColour (shade);
        g.fillRect (x - 0.5f, geo::kGrooveTop, 1.0f, geo::kGrooveBottom - geo::kGrooveTop);
        g.setColour (shine);
        g.fillRect (x + 0.5f, geo::kGrooveTop, 1.0f, geo::kGrooveBottom - geo::kGrooveTop);
    }

    // ---- screws
    drawScrew (g, p, { 52.0f, 26.0f }, 7.0f, 20.0f);
    drawScrew (g, p, { W - 52.0f, 26.0f }, 7.0f, -35.0f);
    drawScrew (g, p, { 52.0f, H - 26.0f }, 7.0f, 70.0f);
    drawScrew (g, p, { W - 52.0f, H - 26.0f }, 7.0f, 10.0f);

    // ---- name plate: a curl of wood shaving, the name
    {
        const auto curl = shaving ({ 94.0f, 43.0f }, 2.2f);
        const juce::PathStrokeType stroke (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (p.engraveHi);
        g.strokePath (curl, stroke, juce::AffineTransform::translation (0.0f, p.engraveDy));
        g.setColour (p.ink);
        g.strokePath (curl, stroke);
        if (! p.blossom.isTransparent())
        {
            g.setColour (p.blossom);
            g.fillPath (blossom ({ 121.0f, 24.0f }, 8.0f, 0.3f));
            g.setColour (p.blossomEye);
            g.fillEllipse (121.0f - 1.8f, 24.0f - 1.8f, 3.6f, 3.6f);
        }
        const auto title = uiFont (30.0f, true).withExtraKerningFactor (0.12f);
        const float titleW = juce::GlyphArrangement::getStringWidth (title, "KANNA");
        engrave (g, p, "KANNA", { 134.0f, 14.0f, titleW + 8.0f, 56.0f }, title, J::centredLeft, p.ink);
        const auto sub = uiFont (geo::kSubtitleFont).withExtraKerningFactor (0.2f);
        engrave (g, p, "CUT EQUALIZER", { 134.0f + titleW + 20.0f, 20.0f, 220.0f, 50.0f }, sub, J::centredLeft, p.inkDim);
    }

    if (simple)
        simplePanel (g, p);
    else
        fullPanel (g, p);

    // ---- hint bar
    g.setColour (p.bar);
    g.fillRect (0.0f, geo::kHintTop, W, (float) geo::kHeight - geo::kHintTop);
    g.setColour (shade);
    g.fillRect (0.0f, geo::kHintTop, W, 1.0f);
}

} // namespace kanna
