#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace kanna
{

enum class ThemeId { Sakura = 0, Dark = 1 };

/** What the window shows: the controls one needs, large, each with a few words, or all of them. */
enum class ViewId { Simple = 0, Full = 1 };

/** Every colour the editor draws with; one instance per theme. */
struct Palette
{
    bool light = true;

    juce::Colour plateTop, plateBottom, ear;                 // the front panel and its rack ears
    juce::Colour ink, inkDim;                                // engraved lettering
    juce::Colour engraveHi;                                  // the lettering's second edge (drawn engraveDy below / above)
    float engraveDy = 0.8f;
    juce::Colour knobBody, knobEdge, knobRidge, knobLine, skirt;
    juce::Colour lampOff, lampOn, lampRim;
    juce::Colour meterFace, meterInk, needle;
    juce::Colour wellBg, wellText, wellLine;                 // value boxes, buttons
    juce::Colour offText;                                    // a button that is greyed out
    juce::Colour onBg, onText, onLine;                       // the chosen button of a row, its outline
    juce::Colour screwHi, screwLo, screwSlot;
    juce::Colour leverHi, leverLo, leverLine;                // the IN and TUBE levers: metal and outline
    juce::Colour bar, barText;                               // hint bar
    juce::Colour popupBg, popupText, popupHeader, popupHighlight, popupHighlightText, editorBg, accent;
    juce::Colour blossom, blossomEye;                        // the flower by the name (transparent = none)
    bool crinkle = false;                                    // wrinkle-paint texture on the panel
};

const Palette& paletteFor (ThemeId) noexcept;
const char* themeName (ThemeId) noexcept;
const char* viewName (ViewId) noexcept;

/** The theme in effect for every Kanna editor in this process (message thread). */
ThemeId currentTheme() noexcept;
const Palette& pal() noexcept;

/** The UI scales offered in the settings menu. */
constexpr float kScales[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };

/** The saved theme, UI scale and view, shared by all open editors through juce::SharedResourcePointer.
    Sakura, 100 %, Simple unless something else was picked. Saved in %APPDATA%\Kanna\Kanna.settings
    (macOS: ~/Library/Application Support/Kanna/Kanna.settings). */
class ThemeManager : public juce::ChangeBroadcaster,
                     private juce::Timer
{
public:
    ThemeManager();

    void setTheme (ThemeId);
    void setScale (float);                 // 0.75 .. 2
    float getScale() const noexcept { return scale; }
    void setView (ViewId);
    ViewId getView() const noexcept { return view; }

    /** Called once a second after another program held the settings file when a window opened, until it can be read. */
    void readAgain();

    static ThemeId loadSaved();
    static juce::File getSettingsFile();
    static void setSettingsFileForTesting (const juce::File&);   // keeps the user's real settings untouched

private:
    void timerCallback() override { readAgain(); }
    void save (const juce::String& key);

    float scale = 1.0f;
    ViewId view = ViewId::Simple;
    JUCE_DECLARE_NON_COPYABLE (ThemeManager)
};

} // namespace kanna
