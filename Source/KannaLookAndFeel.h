#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "KannaTheme.h"

namespace kanna
{

/** A system font that has Hangul glyphs. */
inline juce::String uiTypefaceName()
{
   #if JUCE_MAC || JUCE_IOS
    return "Apple SD Gothic Neo";
   #else
    return "Malgun Gothic";
   #endif
}

/** Sizes are JUCE's font heights: 1.33 times the em size with Malgun Gothic (18 = 13.5 em px, 20 = 15, 24 = 18, 27 = 20). */
juce::Font uiFont (float height, bool bold = false);

/** The same font at the same size with its capitals and digits as far down in a line as Malgun Gothic's, which the panel is laid
    out with. (The Mac's font has them a twentieth of the line higher: letters above the middle of buttons and value boxes.) */
juce::Font withCapitalsCentred (juce::Font, juce::Rectangle<float> capital);
/** Where a font draws an H, in em: the baseline is 0, above it is negative. */
juce::Rectangle<float> capitalOf (const juce::Font&);

/** Tests only: draws every text this much wider (the UI test's stand-in for a wider system font). 1 = normal. */
void setFontStretchForTesting (float stretch);

inline juce::String ko (const char* utf8) { return juce::String::fromUTF8 (utf8); }

/** The text shown in the hint bar while the mouse is over a component (looked up through its parents). */
inline void setHint (juce::Component& c, const juce::String& text) { c.getProperties().set ("hint", text); }

/** The hint texts name the Windows keys; on a Mac the same modifiers are Cmd and Option. */
inline juce::String keyNames (const juce::String& text, bool mac)
{
    return mac ? text.replace ("Ctrl", "Cmd").replace ("Alt", "Option") : text;
}

class KannaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KannaLookAndFeel();

    /** Re-colours everything drawn through this look-and-feel (call sendLookAndFeelChange() afterwards). */
    void applyPalette (const Palette&);

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isMouseOverButton, bool isButtonDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool isMouseOverButton, bool isButtonDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText, const juce::Drawable* icon,
                            const juce::Colour* textColour) override;
};

} // namespace kanna
