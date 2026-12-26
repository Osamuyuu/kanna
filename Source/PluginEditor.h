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

    std::array<ValueBox*, 8> valueBoxes() noexcept
    {
        return { &low.value, &mid.value, &high.value, &low.boostValue, &mid.boostValue, &high.boostValue, &harmValue, &outputValue };
    }

    // settings menu: public so the UI test can build and answer it without opening a window
    juce::PopupMenu createSettingsMenu();
    void settingsMenuChosen (int);
    juce::String hintFor (juce::Component*) const;
    static juce::String defaultHint (ViewId);
    ViewId getShownView() const noexcept { return shownView; }
    /** What only the Full view shows, is not at its default and changes the sound now: "LOW BOOST +2.0 dB", ... */
    juce::StringArray hiddenSettings() const;
    void runTimerNow() { timerCallback(); }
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
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::TextButton simpleButton { "Simple" }, fullButton { "Full" };      // the two halves of the view switch
    GearButton gearButton;
    juce::Label hintLabel, versionLabel;
    std::function<void (float)> onScaleChanged;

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
    juce::Component* wheelTarget = nullptr;      // a run of wheel steps on one control is one undo step
    int wheelAction = -1;

    juce::Image plate;                           // the fixed parts of the panel, at the resolution it is shown in
    float plateScale = 0.0f;
    ThemeId plateTheme = ThemeId::Sakura;
    ViewId plateView = ViewId::Full, shownView = ViewId::Full;

    juce::uint32 lastBlocks = 0;
    double lastFreshMs = 0.0, lastTickMs = 0.0;
    float lastScale = 0.0f;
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

private:
    juce::SharedResourcePointer<kanna::ThemeManager> theme;   // before lnf: loads the saved theme first
    kanna::KannaLookAndFeel lnf;
    kanna::MainView view;
    float scale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KannaAudioProcessorEditor)
};
