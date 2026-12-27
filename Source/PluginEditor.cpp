#include "PluginEditor.h"

using namespace kanna;

namespace
{
    constexpr int kMenuThemeSakura = 1, kMenuThemeDark = 2, kMenuScaleBase = 10, kMenuVersion = 99;

    juce::Rectangle<int> box (float x, float y, float w, float h)
    {
        return juce::Rectangle<float> (x, y, w, h).toNearestInt();
    }
}

//==============================================================================
MainView::Module::Module (KannaAudioProcessor& p, int band, EditHooks& h)
    : cut (p.apvts, cutId (band), geo::kCutRadius, h),
      value (p.apvts, cutId (band), h),
      selector (p.apvts, band, h),
      glyph (p.apvts, band),
      boost (p.apvts, boostId (band), geo::kBoostRadius, h),
      boostValue (p.apvts, boostId (band), h)
{
}

MainView::MainView (KannaAudioProcessor& p)
    : low (p, Low, hooks), mid (p, Mid, hooks), high (p, High, hooks),
      harmKnob (p.apvts, pid::harm, geo::kSmallKnobRadius, hooks),
      outputKnob (p.apvts, pid::output, geo::kSmallKnobRadius, hooks),
      harmValue (p.apvts, pid::harm, hooks),
      outputValue (p.apvts, pid::output, hooks),
      lever (p.apvts, pid::bypass, false),
      tubeLever (p.apvts, pid::tube, true, pid::bypass),     // its lamp goes out while the plug-in is bypassed
      proc (p)
{
    // an edit without a mouse click around it (typed value, wheel) is framed by these
    hooks.begin = [this] { proc.beginUserAction(); };
    hooks.end = [this] { refreshUndoButtons(); };
    hooks.wheel = [this] (juce::Component* c) { proc.beginWheelAction (c); };

    for (int b = 0; b < kNumBands; ++b)
    {
        auto& m = module (b);
        for (auto* c : std::initializer_list<juce::Component*> { &m.glyph, &m.lamp, &m.cut, &m.value, &m.selector, &m.boost, &m.boostValue })
            addAndMakeVisible (c);
    }
    for (auto* c : std::initializer_list<juce::Component*> { &meter, &harmKnob, &outputKnob, &harmValue, &outputValue, &lever, &tubeLever,
                                                              &undoButton, &redoButton, &simpleButton, &fullButton, &gearButton, &hintLabel, &versionLabel })
        addAndMakeVisible (c);
    meter.setInterceptsMouseClicks (true, false);
    // no button keeps the keyboard after a click: Enter would press it again instead of reaching the host
    for (auto* b : std::initializer_list<juce::Button*> { &undoButton, &redoButton, &simpleButton, &fullButton, &gearButton })
        b->setWantsKeyboardFocus (false);

    undoButton.onClick = [this]
    {
        proc.undo();
        refreshUndoButtons();
    };
    redoButton.onClick = [this]
    {
        proc.redo();
        refreshUndoButtons();
    };
    simpleButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    fullButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    simpleButton.onClick = [this] { theme->setView (ViewId::Simple); };
    fullButton.onClick = [this] { theme->setView (ViewId::Full); };
    gearButton.onClick = [this]
    {
        juce::Component::SafePointer<MainView> safe (this);
        createSettingsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gearButton),
                                            [safe] (int r) { if (safe != nullptr) safe->settingsMenuChosen (r); });
    };

    hintLabel.setFont (uiFont (geo::kBarFont));
    hintLabel.setMinimumHorizontalScale (1.0f);
    hintLabel.setJustificationType (juce::Justification::centredLeft);
    hintLabel.setInterceptsMouseClicks (false, false);
    hintLabel.setBorderSize ({ 0, 0, 0, 0 });
    versionLabel.setFont (uiFont (geo::kVersionFont));
    versionLabel.setMinimumHorizontalScale (1.0f);
    versionLabel.setJustificationType (juce::Justification::centredRight);
    versionLabel.setInterceptsMouseClicks (false, false);
    versionLabel.setBorderSize ({ 0, 0, 0, 0 });
    versionLabel.setText (juce::String (JucePlugin_Name) + " " + JucePlugin_VersionString, juce::dontSendNotification);

    // hint bar texts (the Windows key names; a Mac shows Cmd / Option)
    const auto fine = ko (u8" (더블클릭 = 0, Ctrl+드래그 = 미세 조절)");
    const juce::String cutHint[kNumBands] = {
        ko (u8"LOW CUT — 고른 주파수를 깎는 양. 깎을수록 배음이 더해집니다") + fine,
        ko (u8"MID CUT — 고른 주파수를 깎는 양. 깎을수록 배음이 더해집니다") + fine,
        ko (u8"HIGH CUT — 고른 주파수 위를 깎는 양. 깎은 대역 바로 아래 소리로 배음을 만듭니다") + fine };
    // the number under a knob is not the knob: a double-click on it opens it for typing
    const auto typeHint = ko (u8" — 숫자 칸. 더블클릭하면 값을 직접 입력합니다 (Enter = 적용, Esc = 취소)");
    const juce::String selHint[kNumBands] = {
        ko (u8"LOW 주파수 (CUT·BOOST 공통) — 60 Hz(쉘빙) / 250 / 400 Hz. 숫자를 누르거나 노브를 눌러 넘깁니다"),
        ko (u8"MID 주파수 (CUT·BOOST 공통) — 500 / 700 Hz / 1.2 kHz. 숫자를 누르거나 노브를 눌러 넘깁니다"),
        ko (u8"HIGH 주파수 (CUT·BOOST 공통) — 5 kHz / 10 kHz 쉘빙") };
    const juce::String boostHint[kNumBands] = {
        ko (u8"LOW BOOST — 고른 주파수를 올리는 양 (0 ~ 6 dB). 올리는 쪽은 배음을 만들지 않습니다") + fine,
        ko (u8"MID BOOST — 고른 주파수를 올리는 양 (0 ~ 6 dB). 올리는 쪽은 배음을 만들지 않습니다") + fine,
        ko (u8"HIGH BOOST — 고른 주파수 위를 올리는 양 (0 ~ 6 dB). 올리는 쪽은 배음을 만들지 않습니다") + fine };
    // the same selector as a row of buttons (Simple view)
    const juce::String rowHint[kNumBands] = {
        ko (u8"LOW 주파수 — 깎을 주파수를 고릅니다. 60 Hz는 그 아래를 모두, 250·400 Hz는 그 주변을 깎습니다"),
        ko (u8"MID 주파수 — 깎을 주파수를 고릅니다. 고른 주파수 주변을 깎습니다"),
        ko (u8"HIGH 주파수 — 깎을 주파수를 고릅니다. 고른 주파수 위를 모두 깎습니다") };
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& m = module (b);
        const juce::String name (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH");
        setHint (m.cut, cutHint[b]);
        setHint (m.value, name + " CUT" + typeHint);
        setHint (m.selector, selHint[b]);
        m.selector.getProperties().set ("rowHint", rowHint[b]);
        setHint (m.lamp, ko (u8"이 밴드가 깎아서 만드는 배음의 양. 컷이 0이면 꺼집니다"));
        setHint (m.boost, boostHint[b]);
        setHint (m.boostValue, name + " BOOST" + typeHint);
    }
    const auto harmHint = ko (u8"HARMONICS — 깎은 만큼 더해지는 배음의 양. 100 % = 기본, 0 % = 없음. TUBE 배음은 바꾸지 않음 (더블클릭 = 100 %)");
    const auto outHint = ko (u8"OUTPUT — 출력 레벨 (더블클릭 = 0 dB)");
    setHint (harmKnob, harmHint);
    setHint (harmValue, "HARMONICS" + typeHint);
    setHint (outputKnob, outHint);
    setHint (outputValue, "OUTPUT" + typeHint);
    setHint (lever, ko (u8"IN — 내리면 바이패스 (원음 그대로)"));
    setHint (tubeLever, ko (u8"TUBE — 진공관 기본 배음. 켜면 깎지 않아도 소리가 클수록 배음이 살짝 붙음. 1.1 이하에서 저장한 프로젝트는 꺼진 채 열림"));
    setHint (undoButton, ko (u8"방금 바꾼 것을 되돌립니다"));
    setHint (redoButton, ko (u8"되돌린 것을 다시 적용합니다"));
    setHint (gearButton, ko (u8"설정 — 테마(Sakura / Dark), 화면 배율"));
    setHint (simpleButton, ko (u8"Simple — 자주 쓰는 컨트롤만 크게 봅니다. 소리는 바뀌지 않습니다"));
    setHint (fullButton, ko (u8"Full — 모든 컨트롤을 봅니다 (BOOST, HARMONICS 양, TUBE까지). 소리는 바뀌지 않습니다"));

    setSize (geo::kWidth, geo::kHeight);
    undoButton.setBounds (geo::kUndoX, geo::kButtonTop, 64, geo::kButtonHeight);
    redoButton.setBounds (geo::kRedoX, geo::kButtonTop, 64, geo::kButtonHeight);
    simpleButton.setBounds (geo::kSwitchX, geo::kButtonTop, geo::kSwitchWidth / 2 + 1, geo::kButtonHeight);     // (one line between the two)
    fullButton.setBounds (geo::kSwitchX + geo::kSwitchWidth / 2, geo::kButtonTop, geo::kSwitchWidth / 2, geo::kButtonHeight);
    gearButton.setBounds (geo::kGearX, geo::kButtonTop, 32, geo::kButtonHeight);
    hintLabel.setBounds (box (16.0f, geo::kHintTop, (float) geo::kWidth - 16.0f - geo::kVersionWidth - 12.0f, (float) geo::kHeight - geo::kHintTop));
    versionLabel.setBounds (box ((float) geo::kWidth - geo::kVersionWidth - 12.0f, geo::kHintTop, geo::kVersionWidth, (float) geo::kHeight - geo::kHintTop));

    theme->addChangeListener (this);
    lastScale = theme->getScale();
    addMouseListener (this, true);      // one undo step per click (mouseDown / mouseUp below)
    applyTheme();
    applyView();
    refreshUndoButtons();
    refreshHiddenCount();
    hintLabel.setText (defaultHint (shownView), juce::dontSendNotification);
    lastBlocks = proc.blockCount.load();        // what was heard while no window was open is not shown as heard now
    startTimerHz (30);
}

MainView::~MainView()
{
    juce::PopupMenu::dismissAllActiveMenus();   // (an open settings menu is drawn with this window's look)
    stopTimer();
    theme->removeChangeListener (this);
    removeMouseListener (this);
}

/** The other view: the same controls at other places and sizes, and the ones only the Full view has come or go. */
void MainView::applyView()
{
    // a value being typed is applied, as when one clicks somewhere else
    for (auto* v : valueBoxes())
        v->hideEditor (false);
    shownView = theme->getView();
    const bool full = shownView == ViewId::Full;
    for (int b = 0; b < kNumBands; ++b)
        for (auto* c : std::initializer_list<juce::Component*> { &module (b).boost, &module (b).boostValue })
            c->setVisible (full);
    for (auto* c : std::initializer_list<juce::Component*> { &harmKnob, &harmValue, &tubeLever })
        c->setVisible (full);
    for (int b = 0; b < kNumBands; ++b)
        module (b).selector.setRow (! full);
    if (full)
        layoutFull();
    else
        layoutSimple();
    simpleButton.setToggleState (! full, juce::dontSendNotification);
    fullButton.setToggleState (full, juce::dontSendNotification);
    (full ? fullButton : simpleButton).toFront (false);         // the two share a line: there the chosen one's outline is seen
    refreshHiddenCount();
    plate = {};
    repaint();
}

void MainView::layoutFull()
{
    zones.clear();
    auto zone = [this] (juce::Component& c, float left, float top, float right, float bottom) { zones.push_back ({ { left, top, right - left, bottom - top }, &c }); };
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& m = module (b);
        const float cx = geo::moduleCentre (b);
        m.glyph.setBounds (glyphBounds (b, ViewId::Full).toNearestInt());
        m.lamp.setRadius (geo::kLampRadius);
        m.lamp.setBounds (box (geo::kModuleLeft + geo::kModuleWidth * (float) (b + 1) - geo::kLampInset - 18.0f, geo::kLampY - 18.0f, 36.0f, 36.0f));
        m.cut.setHeadRadius (geo::kCutRadius);
        m.cut.setBounds (box (cx - 58.0f, geo::kCutY - 58.0f, 116.0f, 116.0f));
        m.value.setFont (uiFont (geo::kValueFont, true));
        m.value.setBounds (box (cx - geo::kValueWidth * 0.5f, geo::kValueTop, geo::kValueWidth, geo::kValueHeight));
        m.selector.setBounds (box (cx + geo::kSelectorDx - 64.0f, geo::kSelectorY - 68.0f, 128.0f, 100.0f));
        m.boost.setBounds (box (cx + geo::kBoostDx - 35.0f, geo::kBoostY - 35.0f, 70.0f, 70.0f));
        m.boostValue.setFont (uiFont (geo::kSmallValueFont, true));
        m.boostValue.setBounds (box (cx + geo::kBoostDx - geo::kSmallValueWidth * 0.5f, geo::kBoostValueTop, geo::kSmallValueWidth, geo::kSmallValueHeight));

        const float half = 0.5f * geo::kModuleWidth, rowTop = geo::kSelectorY - 68.0f;
        zone (m.cut, cx - half, geo::kNameTop, cx + half, rowTop);
        zone (m.selector, cx - half, rowTop, cx + 8.0f, geo::kCaptionTop + geo::kCaptionHeight);
        zone (m.boost, cx + 8.0f, rowTop, cx + half, geo::kBoostCaptionTop + geo::kCaptionHeight);
    }
    const auto face = juce::Rectangle<float> (geo::kMeterX, geo::kMeterY, geo::kMeterW, geo::kMeterH).reduced (4.0f);
    meter.setPivot ({ geo::kPivotX, geo::kPivotY }, 1.0f);
    meter.setBounds (face.toNearestInt());
    harmKnob.setBounds (box (geo::kHarmX - 35.0f, geo::kSmallKnobY - 35.0f, 70.0f, 70.0f));
    outputKnob.setHeadRadius (geo::kSmallKnobRadius);
    outputKnob.setBounds (box (geo::kOutputX - 35.0f, geo::kSmallKnobY - 35.0f, 70.0f, 70.0f));
    for (auto* v : { &harmValue, &outputValue })
        v->setFont (uiFont (geo::kSmallValueFont, true));
    harmValue.setBounds (box (geo::kHarmX - geo::kSmallValueWidth * 0.5f, geo::kSmallValueTop, geo::kSmallValueWidth, geo::kSmallValueHeight));
    outputValue.setBounds (box (geo::kOutputX - geo::kSmallValueWidth * 0.5f, geo::kSmallValueTop, geo::kSmallValueWidth, geo::kSmallValueHeight));
    lever.setScale (1.0f);
    lever.setBounds (box (geo::kLeverX - 30.0f, geo::kLeverY - 26.0f, 84.0f, 52.0f));
    tubeLever.setBounds (box (geo::kTubeLeverX - 30.0f, geo::kLeverY - 26.0f, 84.0f, 52.0f));

    const float between = 0.5f * (geo::kHarmX + geo::kOutputX), captionBottom = geo::kSmallCaptionTop + geo::kSmallCaptionHeight;
    const float meterBottom = geo::kMeterNameTop + geo::kMeterNameHeight, leverBottom = geo::kLeverY + 26.0f;
    zone (meter, geo::kMeterLeft, geo::kMeterY, geo::kMeterRight, meterBottom);
    zone (harmKnob, geo::kMeterLeft, meterBottom, between, captionBottom);
    zone (outputKnob, between, meterBottom, geo::kMeterRight, captionBottom);
    zone (tubeLever, geo::kMeterLeft, geo::kLeverY - 26.0f, between, leverBottom);
    zone (lever, between, geo::kLeverY - 26.0f, geo::kMeterRight, leverBottom);
}

void MainView::layoutSimple()
{
    namespace at = geo::simple;
    zones.clear();
    auto zone = [this] (juce::Component& c, float left, float top, float right, float bottom) { zones.push_back ({ { left, top, right - left, bottom - top }, &c }); };
    const float bottom = at::kRowCaptionTop + at::kCaptionHeight;
    auto around = [] (float x, float y, float w, float h) { return box (x - 0.5f * w, y - 0.5f * h, w, h); };
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& m = module (b);
        const float cx = at::moduleCentre (b), knob = 2.0f * 58.0f * at::kCutScale;
        m.glyph.setBounds (glyphBounds (b, ViewId::Simple).toNearestInt());
        m.lamp.setRadius (at::kLampRadius);
        m.lamp.setBounds (around (geo::kModuleLeft + at::kModuleWidth * (float) (b + 1) - geo::kLampInset, at::kLampY, 44.0f, 44.0f));
        m.cut.setHeadRadius (geo::kCutRadius * at::kCutScale);
        m.cut.setBounds (around (cx, at::kCutY, knob, knob));
        m.value.setFont (uiFont (at::kValueFont, true));
        m.value.setBounds (box (cx - 0.5f * at::kValueWidth, at::kValueTop, at::kValueWidth, at::kValueHeight));
        m.selector.setBounds (box (cx - 0.5f * at::kRowWidth, at::kRowTop, at::kRowWidth, at::kRowHeight));

        const float half = 0.5f * at::kModuleWidth, rowTop = at::kRowTop - 8.0f;
        zone (m.cut, cx - half, at::kNameTop, cx + half, rowTop);
        zone (m.selector, cx - half, rowTop, cx + half, bottom);
    }
    const juce::Point<float> corner (at::kMeterX, at::kMeterY);
    meter.setPivot (corner + juce::Point<float> (geo::kPivotX - geo::kMeterX, geo::kPivotY - geo::kMeterY) * at::kMeterScale, at::kMeterScale);
    meter.setBounds (juce::Rectangle<float> (corner.x, corner.y, geo::kMeterW * at::kMeterScale, geo::kMeterH * at::kMeterScale).reduced (4.0f).toNearestInt());
    const float knob = 70.0f * at::kOutputScale;
    outputKnob.setHeadRadius (geo::kSmallKnobRadius * at::kOutputScale);
    outputKnob.setBounds (around (at::kOutputX, at::kOutputY, knob, knob));
    outputValue.setFont (uiFont (at::kValueFont, true));
    outputValue.setBounds (box (at::kOutputX - 0.5f * at::kOutputValueWidth, at::kOutputValueTop, at::kOutputValueWidth, at::kOutputValueHeight));
    // the lever's own centre lies left of the middle of the pair it makes with its lamp
    const float s = at::kLeverScale, leverX = at::kLeverPairX - 0.5f * LeverSwitch::kLampDx * s;
    lever.setScale (s);
    lever.setBounds (box (leverX - 30.0f * s, at::kLeverY - 26.0f * s, 84.0f * s, 52.0f * s));

    const float between = 0.5f * (at::kOutputX + at::kLeverPairX) - 3.0f, meterBottom = at::kMeterNameTop + at::kMeterNameHeight;
    zone (meter, at::kMeterLeft, at::kMeterY, geo::kMeterRight, meterBottom);
    zone (outputKnob, at::kMeterLeft, meterBottom, between, bottom);
    zone (lever, between, meterBottom, geo::kMeterRight, bottom);
}

void MainView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    applyTheme();
    if (theme->getView() != shownView)
        applyView();
    if (onScaleChanged && theme->getScale() != lastScale)
        onScaleChanged (theme->getScale());
    lastScale = theme->getScale();
}

void MainView::applyTheme()
{
    const auto& p = pal();
    if (auto* lf = dynamic_cast<KannaLookAndFeel*> (&getLookAndFeel()))
        lf->applyPalette (p);
    sendLookAndFeelChange();
    for (auto* v : valueBoxes())
        v->applyThemeColours();
    hintLabel.setColour (juce::Label::textColourId, p.barText);
    versionLabel.setColour (juce::Label::textColourId, p.barText.withAlpha (0.85f));
    plate = {};         // drawn again in the new colours
    repaint();
}

// Every click anywhere in the editor is one undo step (JUCE calls these after the control's own handlers).
void MainView::mouseDown (const juce::MouseEvent& e)
{
    if (! isOtherButton (e))
        proc.beginUserAction();
}
void MainView::mouseUp (const juce::MouseEvent&) { refreshUndoButtons(); }
// a double-click (reset to default) arrives after the second mouse-up
void MainView::mouseDoubleClick (const juce::MouseEvent&) { refreshUndoButtons(); }

void MainView::refreshUndoButtons()
{
    undoButton.setEnabled (proc.undoManager.canUndo());
    redoButton.setEnabled (proc.undoManager.canRedo());
}

//==============================================================================
juce::PopupMenu MainView::createSettingsMenu()
{
    const auto cur = currentTheme();
    juce::PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());       // (a menu does not take it over from the button it belongs to)
    m.addSectionHeader ("Theme");
    m.addItem (kMenuThemeSakura, "Sakura", true, cur == ThemeId::Sakura);
    m.addItem (kMenuThemeDark, "Dark", true, cur == ThemeId::Dark);
    m.addSeparator();
    m.addSectionHeader ("UI Scale");
    for (int i = 0; i < (int) std::size (kScales); ++i)
    {
        const bool chosen = std::abs (theme->getScale() - kScales[i]) < 0.01f;
        auto text = juce::String (juce::roundToInt (kScales[i] * 100.0f)) + " %";
        if (chosen && shownScale < kScales[i] - 0.01f)      // larger than the screen
            text << " (here " << juce::String (shownScale * 100.0f, 1).upToFirstOccurrenceOf (".0", false, false) << " %: the screen is too small)";
        m.addItem (kMenuScaleBase + i, text, true, chosen);
    }
    m.addSeparator();
    m.addItem (kMenuVersion, versionLabel.getText(), false);
    return m;
}

void MainView::settingsMenuChosen (int r)
{
    if (r == kMenuThemeSakura)      theme->setTheme (ThemeId::Sakura);
    else if (r == kMenuThemeDark)   theme->setTheme (ThemeId::Dark);
    else if (r >= kMenuScaleBase && r < kMenuScaleBase + (int) std::size (kScales))
    {
        theme->setScale (kScales[r - kMenuScaleBase]);
        if (onScaleChanged)
            onScaleChanged (theme->getScale());         // the same one chosen again, on another screen: fitted to that
    }
}

// Something only the Full view shows must not change the sound unseen: the switch counts it, its hint lists it.
// (Whether IN is up does not matter here: that lever is in both views.)
juce::StringArray MainView::hiddenSettings() const
{
    juce::StringArray list;
    auto text = [this] (const juce::String& id, bool atDefault)
    {
        auto* p = proc.apvts.getParameter (id);
        return p->getText (atDefault ? p->getDefaultValue() : p->getValue(), 0);
    };
    auto changed = [&] (const juce::String& id) { return text (id, false) != text (id, true); };     // as shown: 0.04 dB reads 0.0 dB
    bool cutting = false;
    for (int b = 0; b < kNumBands; ++b)
    {
        if (changed (boostId (b)))
            list.add (juce::String (b == Low ? "LOW" : b == Mid ? "MID" : "HIGH") + " BOOST " + text (boostId (b), false));
        cutting = cutting || proc.apvts.getRawParameterValue (cutId (b))->load() > 0.0f;
    }
    if (cutting && changed (pid::harm))         // (it scales what the cuts add: without a cut it does nothing)
        list.add ("HARMONICS " + text (pid::harm, false));
    if (changed (pid::tube))
        list.add (ko (u8"TUBE 꺼짐"));
    return list;
}

void MainView::refreshHiddenCount()
{
    const int n = shownView == ViewId::Simple ? hiddenSettings().size() : 0;        // (the Full view shows them itself)
    fullButton.setButtonText (n > 0 ? "Full (" + juce::String (n) + ")" : juce::String ("Full"));
}

juce::String MainView::defaultHint (ViewId view)
{
    if (view == ViewId::Simple)
        return ko (u8"저음·중음·고음을 깎고, 깎은 만큼 배음을 살짝 더해 소리가 덜 얇아지게 하는 EQ입니다");
    return ko (u8"컨트롤 위에 마우스를 올리면 설명이 여기에 나옵니다. 깎은 만큼 배음이 살짝 더해집니다 (TUBE를 켜면 진공관 기본 배음도)");
}

juce::String MainView::hintFor (juce::Component* c) const
{
   #if JUCE_MAC
    const bool mac = true;
   #else
    const bool mac = false;
   #endif
    for (auto* x = c; x != nullptr && x != this; x = x->getParentComponent())
    {
        if (x == &meter)
        {
            // the meter's hint carries its reading: the added harmonics (TUBE's included) against the output
            // (NeedleMeter::setLevels)
            auto text = ko (u8"HARMONICS — 출력 대비 더해진 배음 (TUBE 포함): ");
            if (! meter.hasReading())
                return text + ko (u8"없음");
            const float db = meter.getRatioDb();
            const float pct = 100.0f * std::pow (10.0f, db / 20.0f);
            return text + juce::String (db, 1) + " dB (" + juce::String (pct, pct < 10.0f ? 2 : 1) + " %)";
        }
        const auto& props = x->getProperties();
        if (x == &fullButton && shownView == ViewId::Simple)
            if (const auto hidden = hiddenSettings(); ! hidden.isEmpty())
                return ko (u8"Full에서 바꾼 설정 ") + juce::String (hidden.size()) + ko (u8"개: ") + hidden.joinIntoString (", ");
        if (shownView == ViewId::Simple && props.contains ("rowHint"))
            return props["rowHint"].toString();
        if (props.contains ("hint"))
            return keyNames (props["hint"].toString(), mac);
    }
    return defaultHint (shownView);
}

juce::Component* MainView::controlAt (juce::Point<float> p) const
{
    for (const auto& [area, control] : zones)
        if (area.contains (p))
            return control;
    return nullptr;
}

void MainView::timerCallback() { tick (juce::Time::getMillisecondCounterHiRes()); }

void MainView::tick (double now)
{
    // audio arrives in bursts: move the displays only on new blocks, keep them between bursts,
    // let them fall once nothing has arrived for a while
    const auto blocks = proc.blockCount.load();
    const bool fresh = blocks != lastBlocks;
    lastBlocks = blocks;
    if (fresh)
    {
        // longer than the pause between two bursts (blocks of 16384 samples come every 340 ms), as long as they come; a
        // pause of seconds was a stop
        const double gap = now - lastFreshMs;
        holdMs = gap < kLongestHoldMs ? juce::jlimit (kHoldMs, kLongestHoldMs, juce::jmax (1.5 * gap, 0.9 * holdMs)) : kHoldMs;
        lastFreshMs = now;
    }
    const bool stale = now - lastFreshMs >= holdMs;
    const float dt = lastTickMs > 0.0 ? (float) juce::jlimit (0.0, 0.5, (now - lastTickMs) / 1000.0) : 0.0f;
    lastTickMs = now;

    const bool bypassed = ! lever.isIn();
    if (fresh || stale)
    {
        const float none = -120.0f;
        for (int b = 0; b < kNumBands; ++b)
        {
            auto* cutParam = module (b).cut.getParameter();
            module (b).lamp.setState (cutParam->convertFrom0to1 (cutParam->getValue()), stale ? none : proc.harmDb[b].load(), bypassed);
        }
        meter.setLevels (stale ? none : proc.harmTotalDb.load(), stale ? none : proc.outDb.load(), bypassed);
    }
    for (int b = 0; b < kNumBands; ++b)
    {
        module (b).lamp.tick (dt);
        module (b).selector.tick (dt);
    }
    meter.tick (dt);

    for (auto* v : valueBoxes())
        v->refreshIfStale();
    refreshUndoButtons();
    refreshHiddenCount();
    auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
    hintLabel.setText (hintFor (under == this ? controlAt (pointer) : under != nullptr && isParentOf (under) ? under : nullptr), juce::dontSendNotification);
}

void MainView::paint (juce::Graphics& g)
{
    // the panel is drawn once, at the pixel size it is shown in, and again only when the theme, the scale or the view changes
    const float scale = juce::jmax (0.25f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (plate.isNull() || std::abs (scale - plateScale) > 1.0e-4f || plateTheme != currentTheme() || plateView != shownView)
    {
        plateScale = scale;
        plateTheme = currentTheme();
        plateView = shownView;
        plate = juce::Image (juce::Image::RGB, juce::roundToInt ((float) geo::kWidth * scale), juce::roundToInt ((float) geo::kHeight * scale), false);
        juce::Graphics pg (plate);
        pg.addTransform (juce::AffineTransform::scale (scale));
        drawFaceplate (pg, pal(), shownView);
    }
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (plate, getLocalBounds().toFloat());
}

//==============================================================================
namespace
{
    std::optional<juce::Rectangle<int>> testArea;

    /** What the taskbar leaves of the screen: of the one the window is on, or, before it is shown, the one with the mouse. */
    juce::Rectangle<int> workAreaFor (const juce::Component& window)
    {
        if (testArea)
            return *testArea;
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* d = window.getPeer() != nullptr ? displays.getDisplayForRect (window.getScreenBounds())
                                                    : displays.getDisplayForPoint (juce::Desktop::getMousePosition().toFloat());
        return d != nullptr ? d->userBounds.toNearestInt() : juce::Rectangle<int>();
    }

    constexpr int kTitleBar = 80;       // of the host's window around this one: title, buttons
}

KannaAudioProcessorEditor::KannaAudioProcessorEditor (KannaAudioProcessor& p)
    : AudioProcessorEditor (p), view (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (view);
    view.onScaleChanged = [this] (float s) { applyScale (s); };
    setResizable (false, false);        // the size is the UI scale setting (gear button)
    applyScale (theme->getScale());
}

KannaAudioProcessorEditor::~KannaAudioProcessorEditor()
{
    view.onScaleChanged = nullptr;
    setLookAndFeel (nullptr);
}

void KannaAudioProcessorEditor::setScreenAreaForTesting (juce::Rectangle<int> area) { testArea = area; }

float KannaAudioProcessorEditor::scaleThatFits (float chosen, juce::Rectangle<int> area) noexcept
{
    static_assert (geo::kWidth % 8 == 0 && geo::kHeight % 8 == 0, "whole pixels at every step of 1/8");
    const float fits = juce::jmin ((float) area.getWidth() / (float) geo::kWidth, (float) (area.getHeight() - kTitleBar) / (float) geo::kHeight);
    return area.isEmpty() || chosen <= fits ? chosen : juce::jmax (0.5f, std::floor (8.0f * fits) / 8.0f);
}

// (the choice itself stays as it is saved: on a larger screen it counts again)
void KannaAudioProcessorEditor::applyScale (float s)
{
    scale = scaleThatFits (juce::jlimit (0.75f, 2.0f, s), workAreaFor (*this));
    view.setShownScale (scale);
    view.setTransform (juce::AffineTransform::scale (scale));
    setSize (juce::roundToInt ((float) geo::kWidth * scale), juce::roundToInt ((float) geo::kHeight * scale));
    view.setBounds (0, 0, geo::kWidth, geo::kHeight);
}

void KannaAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (pal().plateBottom); }

void KannaAudioProcessorEditor::resized()
{
    view.setBounds (0, 0, geo::kWidth, geo::kHeight);
}
