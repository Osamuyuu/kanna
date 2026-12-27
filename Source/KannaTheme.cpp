#include "KannaTheme.h"

#include <atomic>
#include <optional>

namespace kanna
{

namespace
{
    std::atomic<int> gTheme { (int) ThemeId::Sakura };

    juce::File& settingsFileOverride()
    {
        static juce::File f;
        return f;
    }

    juce::PropertiesFile::Options settingsOptions()
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Kanna";
        o.filenameSuffix = ".settings";
        o.folderName = "Kanna";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        o.millisecondsBeforeSaving = -1;   // saved explicitly
        return o;
    }

    juce::Colour c (juce::uint32 argb) { return juce::Colour (argb); }

    // Cherry-blossom enamel panel with dark cherry knobs (the default).
    Palette makeSakura()
    {
        Palette p;
        p.light = true;
        p.plateTop = c (0xfff3dde2);
        p.plateBottom = c (0xffebcdd5);
        p.ear = c (0xffe6c4cd);
        p.ink = c (0xff4f2435);
        p.inkDim = c (0xff6b3d4f);
        p.engraveHi = juce::Colours::white.withAlpha (0.55f);
        p.engraveDy = 0.8f;
        p.knobBody = c (0xff4a2530);
        p.knobEdge = c (0xff2e141c);
        p.knobRidge = c (0xff7a4656);
        p.knobLine = c (0xfffff4ec);
        p.skirt = c (0xff3a1c26);
        p.lampOff = c (0xff5c303e);
        p.lampOn = c (0xffff6f9c);
        p.lampRim = c (0xff43202c);
        p.meterFace = c (0xfffff8ec);
        p.meterInk = c (0xff3b2a2a);
        p.needle = c (0xffc0304e);
        p.wellBg = c (0xfffffdfb);
        p.wellText = c (0xff4f2435);
        p.wellLine = c (0xffc88fa0);
        p.offText = c (0xff9c7683);
        p.onBg = c (0xfff5adc4);
        p.onText = c (0xff531d35);
        p.onLine = c (0xffb23a60);
        p.screwHi = c (0xfff2eeea);
        p.screwLo = c (0xffa9a39c);
        p.screwSlot = c (0xff5e5650);
        p.leverHi = c (0xfff8f5f2);
        p.leverLo = c (0xffb4aea7);
        p.leverLine = c (0xff5a3444);
        p.bar = c (0xfffbe4ec);
        p.barText = c (0xff5a3947);
        p.popupBg = c (0xfffff7fa);
        p.popupText = c (0xff5a3947);
        p.popupHeader = c (0xff7f5767);
        p.popupHighlight = c (0xfff9d6e2);
        p.popupHighlightText = c (0xff4a2633);
        p.editorBg = c (0xffffffff);
        p.accent = c (0xffec85a6);
        p.blossom = c (0xffe889a8);
        p.blossomEye = c (0xffc54a78);
        p.crinkle = false;
        return p;
    }

    // Black wrinkle paint with ivory knobs and amber lamps.
    Palette makeDark()
    {
        Palette p;
        p.light = false;
        p.plateTop = c (0xff1b1d22);
        p.plateBottom = c (0xff131519);
        p.ear = c (0xff101216);
        p.ink = c (0xffe8dfc8);
        p.inkDim = c (0xffbdb5a0);
        p.engraveHi = juce::Colours::black.withAlpha (0.6f);
        p.engraveDy = -0.8f;
        p.knobBody = c (0xffe9dfc6);
        p.knobEdge = c (0xffb5aa8c);
        p.knobRidge = c (0xfffff8e4);
        p.knobLine = c (0xff2a241c);
        p.skirt = c (0xffcfc4a6);
        p.lampOff = c (0xff4a3a22);
        p.lampOn = c (0xfff2a93b);
        p.lampRim = c (0xff08090b);
        p.meterFace = c (0xfff1e3b8);
        p.meterInk = c (0xff2a241c);
        p.needle = c (0xffb3261e);
        p.wellBg = c (0xff0e1014);
        p.wellText = c (0xfff5b04a);
        p.wellLine = c (0xff3d4454);
        p.offText = c (0xff9a7440);
        p.onBg = c (0xff2f6f4a);
        p.onText = juce::Colours::white;
        p.onLine = c (0xff63b488);
        p.screwHi = c (0xff9a9da4);
        p.screwLo = c (0xff4a4d54);
        p.screwSlot = c (0xff15171b);
        p.leverHi = c (0xffe4e6ea);
        p.leverLo = c (0xff8f939b);
        p.leverLine = c (0xff0a0b0e);
        p.bar = c (0xff10131b);
        p.barText = c (0xffc9ced8);
        p.popupBg = c (0xff151924);
        p.popupText = c (0xffc9ced8);
        p.popupHeader = c (0xff8b93a3);
        p.popupHighlight = c (0xff2a3040);
        p.popupHighlightText = juce::Colours::white;
        p.editorBg = c (0xff151924);
        p.accent = c (0xfff2a93b);
        p.blossom = juce::Colours::transparentBlack;
        p.blossomEye = juce::Colours::transparentBlack;
        p.crinkle = true;
        return p;
    }
}

const Palette& paletteFor (ThemeId id) noexcept
{
    static const Palette sakura = makeSakura();
    static const Palette dark = makeDark();
    return id == ThemeId::Dark ? dark : sakura;
}

const char* themeName (ThemeId id) noexcept
{
    return id == ThemeId::Dark ? "Dark" : "Sakura";
}

const char* viewName (ViewId id) noexcept
{
    return id == ViewId::Full ? "Full" : "Simple";
}

ThemeId currentTheme() noexcept
{
    return gTheme.load() == (int) ThemeId::Dark ? ThemeId::Dark : ThemeId::Sakura;
}

const Palette& pal() noexcept
{
    return paletteFor (currentTheme());
}

//==============================================================================
juce::File ThemeManager::getSettingsFile()
{
    if (settingsFileOverride() != juce::File())
        return settingsFileOverride();
    return settingsOptions().getDefaultFile();
}

namespace
{
    struct Settings
    {
        ThemeId theme = ThemeId::Sakura;
        float scale = 1.0f;
        ViewId view = ViewId::Simple;
    };
    std::optional<Settings> lastKnown;      // what the windows of this process had last

    bool canBeRead (const juce::File& file) { return juce::FileInputStream (file).openedOk(); }

    /** What the settings file says, from one read of it; whatever it does not say (or says wrongly) is the default.
        Nothing at all: another program holds it for the moment. */
    std::optional<Settings> readSettings()
    {
        const auto file = ThemeManager::getSettingsFile();
        Settings s;
        if (! file.existsAsFile())
            return s;
        if (! canBeRead (file))
            return std::nullopt;
        juce::PropertiesFile props (file, settingsOptions());
        if (props.getValue ("theme") == themeName (ThemeId::Dark))
            s.theme = ThemeId::Dark;
        const double saved = props.getDoubleValue ("scale", 1.0);
        if (saved >= 0.75 && saved <= 2.0)                  // anything else (a word, "nan") = 100 %
            s.scale = (float) saved;
        if (props.getValue ("view") == viewName (ViewId::Full))
            s.view = ViewId::Full;
        return s;
    }
}

void ThemeManager::setSettingsFileForTesting (const juce::File& f)
{
    settingsFileOverride() = f;
    lastKnown.reset();
}

ThemeId ThemeManager::loadSaved() { return readSettings().value_or (lastKnown.value_or (Settings())).theme; }

ThemeManager::ThemeManager()
{
    const auto saved = readSettings();
    const auto s = saved.value_or (lastKnown.value_or (Settings()));
    lastKnown = s;
    gTheme = (int) s.theme;
    scale = s.scale;
    view = s.view;
    if (! saved)
        startTimer (1000);
}

void ThemeManager::readAgain()
{
    const auto saved = isTimerRunning() ? readSettings() : std::nullopt;
    if (! saved)
        return;
    stopTimer();
    lastKnown = saved;
    gTheme = (int) saved->theme;
    scale = saved->scale;
    view = saved->view;
    sendSynchronousChangeMessage();
}

void ThemeManager::save (const juce::String& key)
{
    lastKnown = Settings { currentTheme(), scale, view };
    const auto file = getSettingsFile();
   #if JUCE_WINDOWS
    if (file.existsAsFile() && ! file.hasWriteAccess())
        return;             // read-only: JUCE would keep trying to replace it for a second, the window frozen (on a Mac it is replaced at once)
   #endif
    if (isTimerRunning() && ! canBeRead (file))
    {
        stopTimer();        // nobody knows yet what it holds: it stays as it is, and the windows of this host keep the choice
        return;
    }
    juce::PropertiesFile props (file, settingsOptions());
    // the one that was chosen (another host may have chosen the others since); all three where the file has none or is damaged
    const bool all = ! file.existsAsFile() || ! props.isValidFile();
    auto write = [&] (const char* name, const juce::var& value)
    {
        if (all || key == name)
            props.setValue (name, value);
    };
    write ("theme", themeName (currentTheme()));
    write ("scale", (double) scale);
    write ("view", viewName (view));
    props.saveIfNeeded();
}

void ThemeManager::setScale (float s)
{
    scale = juce::jlimit (0.75f, 2.0f, s);
    save ("scale");
    sendSynchronousChangeMessage();
}

void ThemeManager::setView (ViewId id)
{
    view = id;
    save ("view");
    sendSynchronousChangeMessage();
}

void ThemeManager::setTheme (ThemeId id)
{
    gTheme = (int) id;
    save ("theme");
    sendSynchronousChangeMessage();
}

} // namespace kanna
