#include "KannaTheme.h"

#include <atomic>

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
        p.onBg = c (0xffb8406a);
        p.onText = juce::Colours::white;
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
        p.onBg = c (0xfff2a93b);
        p.onText = c (0xff1b1408);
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

void ThemeManager::setSettingsFileForTesting (const juce::File& f)
{
    settingsFileOverride() = f;
}

ThemeId ThemeManager::loadSaved()
{
    const auto file = getSettingsFile();
    if (! file.existsAsFile())
        return ThemeId::Sakura;
    juce::PropertiesFile props (file, settingsOptions());
    return props.getValue ("theme") == themeName (ThemeId::Dark) ? ThemeId::Dark : ThemeId::Sakura;
}

ThemeManager::ThemeManager()
{
    gTheme = (int) loadSaved();
    const auto file = getSettingsFile();
    if (file.existsAsFile())
    {
        juce::PropertiesFile props (file, settingsOptions());
        const double saved = props.getDoubleValue ("scale", 1.0);
        if (saved >= 0.75 && saved <= 2.0)              // anything else (a word, "nan") = 100 %
            scale = (float) saved;
        view = props.getValue ("view") == viewName (ViewId::Full) ? ViewId::Full : ViewId::Simple;
    }
}

void ThemeManager::save (const juce::String& key, const juce::var& value)
{
    const auto file = getSettingsFile();
   #if JUCE_WINDOWS
    if (file.existsAsFile() && ! file.hasWriteAccess())
        return;             // read-only: JUCE would keep trying to replace it for a second, the window frozen (on a Mac it is replaced at once)
   #endif
    juce::PropertiesFile props (file, settingsOptions());
    props.setValue (key, value);
    props.saveIfNeeded();
}

void ThemeManager::setScale (float s)
{
    scale = juce::jlimit (0.75f, 2.0f, s);
    save ("scale", (double) scale);
    sendSynchronousChangeMessage();
}

void ThemeManager::setView (ViewId id)
{
    view = id;
    save ("view", viewName (id));
    sendSynchronousChangeMessage();
}

void ThemeManager::setTheme (ThemeId id)
{
    gTheme = (int) id;
    save ("theme", themeName (id));
    sendSynchronousChangeMessage();
}

} // namespace kanna
