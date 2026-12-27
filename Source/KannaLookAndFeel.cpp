#include "KannaLookAndFeel.h"

#include "Faceplate.h"

namespace kanna
{

namespace
{
    float fontStretch = 1.0f;
}

void setFontStretchForTesting (float stretch) { fontStretch = stretch; }

juce::Rectangle<float> capitalOf (const juce::Font& f)
{
    const auto face = f.getTypefacePtr();
    juce::Path h;
    if (const auto glyph = face != nullptr ? face->getNominalGlyphForCodepoint ('H') : std::nullopt)
        face->getOutlineForGlyph (*glyph, h);
    return h.getBounds();
}

juce::Font withCapitalsCentred (juce::Font f, juce::Rectangle<float> capital)
{
    constexpr float below = 0.048f;         // where Malgun Gothic has the middle of an H, under the middle of the line, in parts of its height
    if (capital.isEmpty())
        return f;
    // in parts of the em size, as the outline is: the line stays as high as it is, the baseline moves in it. (The middle of the
    // letter where it is drawn, not half its height: the capitals of Apple SD Gothic Neo stand above the baseline.)
    const float line = f.getHeight() / f.getHeightInPoints(), ascent = (0.5f + below) * line - capital.getCentreY();
    f.setAscentOverride (ascent);
    f.setDescentOverride (line - ascent);
    return f;
}

juce::Font uiFont (float height, bool bold)
{
    juce::Font f (juce::FontOptions (uiTypefaceName(), height, bold ? juce::Font::bold : juce::Font::plain));
   #if JUCE_MAC
    f = withCapitalsCentred (f, capitalOf (f));
   #endif
    return fontStretch == 1.0f ? f : f.withHorizontalScale (fontStretch);
}

KannaLookAndFeel::KannaLookAndFeel()
{
    setDefaultSansSerifTypefaceName (uiTypefaceName());
    applyPalette (pal());
}

void KannaLookAndFeel::applyPalette (const Palette& p)
{
    // start from JUCE's matching scheme so anything not themed below fits the background
    setColourScheme (p.light ? getLightColourScheme() : getDarkColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, p.plateBottom);
    setColour (juce::Label::textColourId, p.wellText);
    setColour (juce::TextButton::buttonColourId, p.wellBg);
    setColour (juce::TextButton::buttonOnColourId, p.onBg);
    setColour (juce::TextButton::textColourOffId, p.wellText);
    setColour (juce::TextButton::textColourOnId, p.onText);
    setColour (juce::PopupMenu::backgroundColourId, p.popupBg);
    setColour (juce::PopupMenu::textColourId, p.popupText);
    setColour (juce::PopupMenu::headerTextColourId, p.popupHeader);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, p.popupHighlight);
    setColour (juce::PopupMenu::highlightedTextColourId, p.popupHighlightText);
    setColour (juce::TextEditor::backgroundColourId, p.editorBg);
    setColour (juce::TextEditor::textColourId, p.popupText);
    setColour (juce::TextEditor::outlineColourId, p.wellLine);
    setColour (juce::TextEditor::focusedOutlineColourId, p.onLine);
    setColour (juce::TextEditor::highlightColourId, p.accent.withAlpha (0.3f));
    setColour (juce::TextEditor::highlightedTextColourId, p.popupText);
    setColour (juce::CaretComponent::caretColourId, p.popupText);
    setColour (juce::Label::textWhenEditingColourId, p.popupText);
    setColour (juce::Label::backgroundWhenEditingColourId, p.editorBg);
    setColour (juce::Label::outlineWhenEditingColourId, p.onLine);
}

void KannaLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                         float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const float fallback = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 4.0f;
    const float radius = slider.getProperties().getWithDefault ("headRadius", fallback);
    drawPointerKnob (g, pal(), bounds.getCentre(), radius, startAngle + pos * (endAngle - startAngle));
}

void KannaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bgColour,
                                             bool over, bool down)
{
    const auto& p = pal();
    if (b.isConnectedOnLeft() || b.isConnectedOnRight())        // one half of Simple | Full
    {
        drawRowButton (g, p, b.getLocalBounds().toFloat(), ! b.isConnectedOnLeft(), ! b.isConnectedOnRight(), b.getToggleState(), over, down);
        return;
    }
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = bgColour;
    if (b.isEnabled())
    {
        if (down)       c = c.interpolatedWith (p.accent, 0.30f);
        else if (over)  c = c.interpolatedWith (p.accent, 0.15f);
    }
    const float corner = 5.0f;
    g.setColour (c.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.55f));
    g.fillRoundedRectangle (r, corner);
    g.setColour (p.wellLine);
    g.drawRoundedRectangle (r, corner, 1.0f);
}

// JUCE squeezes button text sideways (down to 70 %) when it thinks it might not fit; draw it at its true width
void KannaLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.isEnabled() ? b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId) : pal().offText);
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
}

juce::Font KannaLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return uiFont (geo::kButtonFont, true); }
juce::Font KannaLookAndFeel::getLabelFont (juce::Label& l) { return uiFont (l.getFont().getHeight(), l.getFont().isBold()); }
juce::Font KannaLookAndFeel::getPopupMenuFont() { return uiFont (20.0f); }

// A line that cannot be chosen (the version) is still there to be read: JUCE fades it to half.
void KannaLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                                          bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                                          const juce::Drawable* icon, const juce::Colour* textColour)
{
    const bool note = ! isActive && ! isSeparator;
    const auto quiet = findColour (juce::PopupMenu::headerTextColourId);
    LookAndFeel_V4::drawPopupMenuItem (g, area, isSeparator, isActive || note, isHighlighted && ! note, isTicked, hasSubMenu, text, shortcutKeyText,
                                       icon, note ? &quiet : textColour);
}

} // namespace kanna
