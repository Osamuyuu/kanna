#include "KannaLookAndFeel.h"

#include "Faceplate.h"

namespace kanna
{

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
    setColour (juce::TextButton::buttonOnColourId, p.wellBg);
    setColour (juce::TextButton::textColourOffId, p.wellText);
    setColour (juce::TextButton::textColourOnId, p.wellText);
    setColour (juce::PopupMenu::backgroundColourId, p.popupBg);
    setColour (juce::PopupMenu::textColourId, p.popupText);
    setColour (juce::PopupMenu::headerTextColourId, p.popupHeader);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, p.popupHighlight);
    setColour (juce::PopupMenu::highlightedTextColourId, p.popupHighlightText);
    setColour (juce::TextEditor::backgroundColourId, p.editorBg);
    setColour (juce::TextEditor::textColourId, p.popupText);
    setColour (juce::TextEditor::outlineColourId, p.wellLine);
    setColour (juce::TextEditor::focusedOutlineColourId, p.accent);
    setColour (juce::TextEditor::highlightColourId, p.accent.withAlpha (0.3f));
    setColour (juce::TextEditor::highlightedTextColourId, p.popupText);
    setColour (juce::CaretComponent::caretColourId, p.popupText);
    setColour (juce::Label::textWhenEditingColourId, p.popupText);
    setColour (juce::Label::backgroundWhenEditingColourId, p.editorBg);
    setColour (juce::Label::outlineWhenEditingColourId, p.accent);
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
    g.setColour (b.findColour (juce::TextButton::textColourOffId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred, false);
}

juce::Font KannaLookAndFeel::getTextButtonFont (juce::TextButton&, int) { return uiFont (16.0f, true); }
juce::Font KannaLookAndFeel::getLabelFont (juce::Label& l) { return uiFont (l.getFont().getHeight(), l.getFont().isBold()); }
juce::Font KannaLookAndFeel::getPopupMenuFont() { return uiFont (16.0f); }

} // namespace kanna
