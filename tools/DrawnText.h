// Every piece of text that gets drawn, as the drawing context is handed it: what, how large, in which colour, where, and
// how well it stands out against the picture behind it. Nothing in the editor has to report its texts for this: a text
// drawn in any way, by any component, is seen.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

struct DrawnText
{
    juce::String text;
    float em = 0.0f;                        // the letters' size, in the coordinates of the design (100 %): what a text program
                                            // calls "15 px". JUCE's font height is more (1.33 times that with Malgun Gothic)
    bool bold = false;
    bool squeezed = false;                  // drawn narrower than the font is
    bool cutOff = false;                    // part of it lies outside what may be painted
    juce::Colour colour;
    juce::Rectangle<float> box;             // around the ink, in the coordinates of the design
    float contrast = 0.0f;                  // against what is behind it (see contrastBehind)
    std::vector<uint16_t> glyphs;
};

/** Contrast of two colours as the WCAG defines it: 1 (none) to 21. */
inline double luminanceOf (juce::Colour c)
{
    auto lin = [] (double v) { return v <= 0.04045 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin (c.getFloatRed()) + 0.7152 * lin (c.getFloatGreen()) + 0.0722 * lin (c.getFloatBlue());
}

inline float contrastOf (juce::Colour a, juce::Colour b)
{
    const double la = luminanceOf (a), lb = luminanceOf (b);
    return (float) ((juce::jmax (la, lb) + 0.05) / (juce::jmin (la, lb) + 0.05));
}

/** Draws into an image and writes down each text. With showText = false the texts are only written down: the image is
    then the background they stand on. */
class TextSpy : public juce::LowLevelGraphicsSoftwareRenderer
{
public:
    using Base = juce::LowLevelGraphicsSoftwareRenderer;

    /** fullWidth: the horizontal scale of a font nobody has squeezed (more than 1 where a test makes all letters wider). */
    TextSpy (const juce::Image& image, float scaleIn, bool showTextIn, float fullWidthIn = 1.0f)
        : Base (image), scale (scaleIn), fullWidth (fullWidthIn), showText (showTextIn) {}

    void setOrigin (juce::Point<int> o) override
    {
        now.t = juce::AffineTransform::translation (o.toFloat()).followedBy (now.t);
        Base::setOrigin (o);
    }
    void addTransform (const juce::AffineTransform& a) override
    {
        now.t = a.followedBy (now.t);
        Base::addTransform (a);
    }
    void saveState() override
    {
        saved.push_back (now);
        Base::saveState();
    }
    void restoreState() override
    {
        if (! saved.empty())
        {
            now = saved.back();
            saved.pop_back();
        }
        Base::restoreState();
    }
    void setFill (const juce::FillType& f) override
    {
        now.colour = f.isColour() ? f.colour : juce::Colours::black;
        Base::setFill (f);
    }
    void setOpacity (float o) override
    {
        now.colour = now.colour.withAlpha (o);
        Base::setOpacity (o);
    }
    void drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t) override
    {
        const auto& font = getFont();
        const auto face = font.getTypefacePtr();
        DrawnText d;
        juce::Rectangle<float> ink;
        for (size_t i = 0; i < glyphs.size(); ++i)
        {
            d.glyphs.push_back (glyphs[i]);
            d.text << characterOf (face, glyphs[i]);
            juce::Path outline;
            face->getOutlineForGlyph (glyphs[i], outline);
            if (outline.isEmpty())
                continue;
            const float h = font.getHeightInPoints();
            const auto r = outline.getBoundsTransformed (juce::AffineTransform::scale (h * font.getHorizontalScale(), h)
                                                             .translated (positions[i]).followedBy (t).followedBy (now.t));
            ink = ink.isEmpty() ? r : ink.getUnion (r);
        }
        if (! ink.isEmpty())
        {
            d.em = font.getHeightInPoints() * t.followedBy (now.t).getScaleFactor() / scale;
            d.bold = font.isBold();
            d.squeezed = font.getHorizontalScale() < fullWidth - 0.001f;
            d.colour = now.colour;
            d.box = ink / scale;
            const auto clip = getClipBounds().toFloat().transformedBy (now.t);
            d.cutOff = ! clip.expanded (1.0f).contains (ink);
            texts.push_back (d);
        }
        if (showText)
            Base::drawGlyphs (glyphs, positions, t);
    }

    std::vector<DrawnText> texts;

private:
    /** The character a glyph stands for (a glyph is all the context is given). */
    static juce::String characterOf (const juce::Typeface::Ptr& face, uint16_t glyph)
    {
        static std::map<juce::String, std::map<uint32_t, juce::juce_wchar>> tables;
        auto& table = tables[face->getName() + "/" + face->getStyle()];
        if (table.empty())
        {
            auto add = [&] (juce::juce_wchar from, juce::juce_wchar to)
            {
                for (auto ch = from; ch <= to; ++ch)
                    if (const auto g = face->getNominalGlyphForCodepoint (ch))
                        table.emplace (*g, ch);
            };
            add (0x20, 0x7e);
            add (0xa0, 0xff);
            add (0x2010, 0x2026);
            add (0x2212, 0x2212);
            add (0xac00, 0xd7a3);       // Hangul
        }
        const auto it = table.find (glyph);
        return it != table.end() ? juce::String::charToString (it->second) : juce::String ("?");
    }

    struct State { juce::AffineTransform t; juce::Colour colour = juce::Colours::black; };
    State now;
    std::vector<State> saved;
    float scale = 1.0f, fullWidth = 1.0f;
    bool showText = true;
};

/** The lettering of a front panel is drawn twice, a fraction of a pixel apart (its lit or shaded edge first): the edge is
    not a text of its own. */
inline void dropEdges (std::vector<DrawnText>& texts)
{
    std::vector<DrawnText> kept;
    for (size_t i = 0; i < texts.size(); ++i)
    {
        bool edge = false;
        for (size_t j = i + 1; j < texts.size() && ! edge; ++j)
            edge = texts[j].glyphs == texts[i].glyphs && texts[j].em == texts[i].em
                       && texts[j].box.getCentre().getDistanceFrom (texts[i].box.getCentre()) < 1.5f;
        if (! edge)
            kept.push_back (texts[i]);
    }
    texts.swap (kept);
}

/** Contrast of a text against the picture without any text in it: the text's colour laid over each pixel in its box against
    that pixel; the value that nine pixels in ten reach (a needle or an edge that crosses the box counts, a speck does not). */
inline float contrastBehind (const juce::Image& background, juce::Rectangle<float> pixels, juce::Colour text)
{
    const auto area = pixels.getSmallestIntegerContainer().getIntersection (background.getBounds());
    std::vector<float> all;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto b = background.getPixelAt (x, y).withAlpha (1.0f);
            all.push_back (contrastOf (b.overlaidWith (text), b));
        }
    if (all.empty())
        return 0.0f;
    const auto tenth = all.begin() + (std::ptrdiff_t) (all.size() / 10);
    std::nth_element (all.begin(), tenth, all.end());
    return *tenth;
}
