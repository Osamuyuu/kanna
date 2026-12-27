#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "Widgets.h"

namespace kanna
{

/** Everything inside the plug-in window, at its design size of 1176 x 544 (the editor scales this as a whole
    for the UI scale setting). The fixed parts of the panel are drawn once into an image; only what moves
    (knobs, lamps, needle, value boxes, levers, curve glyphs, buttons) is a component.
    Two views: Full has every control, Simple the ones one needs, larger (the same components at other places). */
class MainView : public juce::Component,
                 private juce::Timer,
                 private juce::ChangeListener
{
public:
    explicit MainView (KannaAudioProcessor&);
    ~MainView() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent& e) override { pointer = e.getEventRelativeTo (this).position; }
    void mouseMove (const juce::MouseEvent& e) override { pointer = e.getEventRelativeTo (this).position; }
    void mouseDrag (const juce::MouseEvent& e) override { pointer = e.getEventRelativeTo (this).position; }

    std::array<ValueBox*, 8> valueBoxes() noexcept
    {
        return { &low.value, &mid.value, &high.value, &low.boostValue, &mid.boostValue, &high.boostValue, &harmValue, &outputValue };
    }

    // settings menu: public so the UI test can build and answer it without opening a window
    juce::PopupMenu createSettingsMenu();
    void settingsMenuChosen (int);
    juce::String hintFor (juce::Component*) const;
    /** The control whose scale, name or caption is engraved at this place of the panel, or nothing. */
    juce::Component* controlAt (juce::Point<float>) const;
    static juce::String defaultHint (ViewId);
    ViewId getShownView() const noexcept { return shownView; }
    /** What only the Full view shows, is not at its default and changes the sound now: "LOW BOOST +2.0 dB", ... */
    juce::StringArray hiddenSettings() const;
    void runTimerNow() { timerCallback(); }
    void tick (double nowMs);       // what the timer does, at that time of a clock in milliseconds
    void refreshUndoButtons();

    struct Module
    {
        Module (KannaAudioProcessor&, int band, EditHooks&);
        PointerKnob cut;
        ValueBox value;
        StepSelector selector;
        CurveGlyph glyph;
        JewelLamp lamp;
        PointerKnob boost;
        ValueBox boostValue;
    };

    Module low, mid, high;
    Module& module (int band) noexcept { return band == Low ? low : band == Mid ? mid : high; }
    NeedleMeter meter;
    PointerKnob harmKnob, outputKnob;
    ValueBox harmValue, outputValue;
    LeverSwitch lever;          // IN
    LeverSwitch tubeLever;      // TUBE
    LeftClicked<juce::TextButton> undoButton { "Undo" }, redoButton { "Redo" };
    LeftClicked<juce::TextButton> simpleButton { "Simple" }, fullButton { "Full" };     // the two halves of the view switch
    GearButton gearButton;
    juce::Label hintLabel, versionLabel;
    std::function<void (float)> onScaleChanged;
    /** The scale the window has, where the one chosen does not fit the screen (the settings menu says so). */
    void setShownScale (float s) { shownScale = s; }

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void applyTheme();
    void applyView();
    void layoutFull();
    void layoutSimple();
    void refreshHiddenCount();

    KannaAudioProcessor& proc;
    juce::SharedResourcePointer<ThemeManager> theme;
    EditHooks hooks;
    std::vector<std::pair<juce::Rectangle<float>, juce::Component*>> zones;     // see controlAt; the layout fills them in
    juce::Point<float> pointer;                  // where the mouse was last seen

    juce::Image plate;                           // the fixed parts of the panel, at the resolution it is shown in
    float plateScale = 0.0f;
    ThemeId plateTheme = ThemeId::Sakura;
    ViewId plateView = ViewId::Full, shownView = ViewId::Full;

    juce::uint32 lastBlocks = 0;
    double lastFreshMs = 0.0, lastTickMs = 0.0;
    double holdMs = kHoldMs;                     // how long the displays keep what they show without new audio
    static constexpr double kHoldMs = 250.0, kLongestHoldMs = 2000.0;
    float lastScale = 0.0f, shownScale = 1.0f;
};

} // namespace kanna

class KannaAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit KannaAudioProcessorEditor (KannaAudioProcessor&);
    ~KannaAudioProcessorEditor() override;

    void resized() override;
    void paint (juce::Graphics&) override;
    kanna::MainView& getView() { return view; }
    void applyScale (float scale);
    /** The scale of a window that is to fit into a screen's work area (an empty one: not known): the chosen one, or the
        largest in steps of 1/8 (whole pixels both ways), down to a half. */
    static float scaleThatFits (float chosen, juce::Rectangle<int> workArea) noexcept;
    /** Tests only: the work area to go by instead of the screen's. */
    static void setScreenAreaForTesting (juce::Rectangle<int>);

private:
    juce::SharedResourcePointer<kanna::ThemeManager> theme;   // before lnf: loads the saved theme first
    kanna::KannaLookAndFeel lnf;
    kanna::MainView view;
    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KannaAudioProcessorEditor)
};
