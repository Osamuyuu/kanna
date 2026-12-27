# Kanna — a cut EQ that gives back harmonics for what it cuts (VST3 / AU)

저음·중음·고음을 깎고, 깎은 만큼 배음을 살짝 더해 소리가 덜 얇아지게 하는 EQ입니다.

![Kanna, Simple 화면](docs/screenshot_simple.png)
![Kanna, Simple 화면 (Dark 테마)](docs/screenshot_simple_dark.png)

## 한눈에 보기

| 컨트롤 | 하는 일 | 언제 돌리나 |
|---|---|---|
| **LOW** | 저음을 깎습니다 (0 ~ 12 dB) | 웅웅거리거나 소리가 뭉칠 때 |
| **MID** | 중음을 깎습니다 (0 ~ 12 dB) | 통 안에서 나는 소리나 콧소리처럼 들릴 때 |
| **HIGH** | 고음을 깎습니다 (0 ~ 12 dB) | 날카롭거나 쉿 소리가 거슬릴 때 |
| **주파수 버튼** | 노브 바로 아래. 그 노브가 깎을 자리(Hz)를 고릅니다 | 노브를 돌려도 거슬리는 소리가 남아 있을 때 |
| **HARMONICS 바늘** | 더해진 배음의 양을 보여 줍니다 | 돌리는 것이 아니라 보는 것. 빨간 구간은 5 %가 넘는 많은 양 |
| **OUTPUT** | 나가는 크기를 맞춥니다 (-12 ~ +12 dB) | 깎고 나서 소리가 작아졌을 때 |
| **IN** | 레버를 내리면 원음이 그대로 나갑니다 | 걸기 전과 후를 비교할 때 |

## 이렇게 쓰세요

1. 소리를 틀어 놓고 LOW·MID·HIGH 가운데 거슬리는 쪽의 노브를 위로 끌어 올립니다. 3 dB쯤에서 시작하면 됩니다.
2. 노브 아래 주파수 버튼을 하나씩 눌러 보고, 거슬리던 소리가 가장 많이 줄어드는 자리에 둡니다. 배음은 깎은 만큼
   저절로 붙습니다.
3. IN 레버를 내렸다 올리면서 원음과 비교하고, 작아진 만큼 OUTPUT을 올립니다.

노브를 더블클릭하면 처음 값으로 돌아가고, 숫자 칸을 더블클릭하면 값을 직접 칠 수 있습니다.

처음에는 위 그림의 **Simple** 화면으로 열립니다. 오른쪽 위 `Simple | Full`에서 **Full**을 누르면 밴드별 BOOST, 배음의
양(HARMONICS 노브), TUBE까지 모든 컨트롤이 나옵니다. 화면만 바뀌고 소리는 그대로입니다. Simple 화면의 버튼에
`Full (2)`처럼 숫자가 붙어 있으면 Full에서만 보이는 설정 2개가 바뀌어 있다는 뜻이고, 마우스를 올리면 맨 아래 줄에
무엇인지 나옵니다.

## 다운로드 / Download

**macOS** — 터미널(Terminal)에 아래 한 줄을 붙여 넣고 Enter → DAW 재시작. 관리자 암호 필요 없음.

```
curl -fsSL https://raw.githubusercontent.com/Osamuyuu/kanna/main/install-mac.sh | bash
```

The one-liner (`install-mac.sh`) downloads `Kanna-mac.zip` from the latest release with `curl`, copies both
plug-ins into `~/Library/Audio/Plug-Ins` (replacing an earlier copy) and removes macOS's quarantine flag from
them; `install.command` in the zip copies and removes the flag the same way. The build is not notarized: if
macOS refuses to open a copy put in place some other way, allow it in System Settings → Privacy & Security →
*Open Anyway*.

The macOS build is made and tested on GitHub's Mac runners only (see the end of *How it works*): the
workflow publishes a release, with `Kanna-mac.zip` and `Kanna-windows.zip` together, only after the build,
`auval`, the measurements and the UI test have passed there and the Windows build has passed its tests, and
then runs the one-liner above on a clean Mac and checks what it installed.

**Windows** — [Releases](../../releases)에서 `Kanna-windows.zip` → 압축 해제 → `설치.bat` 더블클릭 → 관리자 승인 → DAW 재시작
(`C:\Program Files\Common Files\VST3`).

`설치.bat` asks for administrator rights once, copies the plug-in and then compares the installed file with the
new one byte for byte: while a DAW has Kanna loaded the old file cannot be replaced, and the script says so
(close the DAW and run it again) instead of reporting success. `제거.bat` likewise says when it could not
remove the folder. `tests/check_install_bat.py` runs both on copies that install into a temporary folder.

## Full view

![Kanna, Full view](docs/screenshot.png)
![Kanna, Full view, Dark theme](docs/screenshot_dark.png)

**Kanna** (鉋, a Japanese hand plane: it takes off a thin shaving and leaves the surface smooth) is a
three-band EQ built around cutting. Each band takes what it removed and turns it into a little 2nd and 3rd
harmonic that is added back after the EQ, so a cut thins the sound less than the same curve alone.
No cut, no harmonics; the deeper the cut, the more of them (HIGH within a limit set by the octave below
its corner, see *Things to know*). Since 1.1 every band also has a BOOST of up to 6 dB at the same
frequency: the exact mirror of a cut of the same amount, and it makes no harmonics. Since 1.2 a TUBE lever adds
what the tube make-up amplifier and the output transformer of such an equalizer add whatever the EQ does: a
little 2nd harmonic that grows with the level, and a 3rd that grows towards the lowest notes. The harmonics and
the panel take after vintage passive tube program equalizers; Kanna is not a copy of any of them.

- Windows: VST3 · macOS: VST3 + AU (Apple Silicon / Intel universal, macOS 10.15+)
- Built with [JUCE](https://juce.com) 9 · no latency · mono and stereo · 32- and 64-bit processing

The window opens with the *Simple* view: the three cuts with their frequencies, the meter, OUTPUT and IN, large and each
with a few words on what it does. *Full*, next to it, shows every control. The switch changes what the window shows and
nothing else: no parameter, no undo step, nothing in the session.

## 기능 / Features

| | |
|---|---|
| LOW | 60 Hz (shelf) / 250 Hz / 400 Hz (bell), cut 0–12 dB, boost 0–6 dB |
| MID | 500 Hz / 700 Hz / 1.2 kHz (bell), cut 0–12 dB, boost 0–6 dB |
| HIGH | 5 kHz / 10 kHz (shelf), cut 0–12 dB, boost 0–6 dB |
| CUT knobs | 0 dB at 7 o'clock, 4 dB at 12 o'clock, 12 dB fully clockwise; the scale is engraved in dB |
| BOOST knobs | 0 dB at 7 o'clock, 2 dB at 12 o'clock, 6 dB fully clockwise (the CUT knob's taper over half the range: each boost sits where twice that cut does); the band's own frequency selector and curve; no harmonics |
| HARMONICS | amount of the harmonics made from the cuts, 0–200 % (100 % = as designed, 0 % = none); it does not change TUBE's |
| OUTPUT | −12 … +12 dB (there is no automatic make-up gain) |
| TUBE | lever up = the tube stage's own harmonics, made from the EQ's output whatever is cut (see *How it works*); on in a new instance, off in a session saved with 1.0 or 1.1; its lamp is lit while it adds them (not while bypassed) |
| IN | lever down = bypass (the host's bypass) |
| Meter, lamps | needle: added harmonics, TUBE's included, relative to the output (−60 … −20 dB, 0.1 … 10 %); a lamp per band glows with the harmonics that band's cut adds |
| Undo / Redo | every click, typed value and run of wheel steps (a rest of 0.7 s ends it) is one step, undoable the moment it ends; what the host changes (automation, its bypass button) is not in it |
| Presets | none; the one program the plug-in reports to the host is named None |
| Simple, Full | the switch left of the gear, one click, at the same window size. What only Full shows, is not at its default and has an effect now (a BOOST, HARMONICS while something is cut, TUBE off) is counted on it while Simple is shown, `Full (3)`, and listed in its hint; remembered per computer and followed by every open window |
| Hint bar | a line of help (Korean) for whatever the mouse is over: a control, its name, its scale |
| Themes, size | Sakura (the default) or Dark, UI scale 75 / 100 / 125 / 150 / 200 %, from the gear button; remembered per computer. A window that would not fit the screen opens in the largest size that does; the choice stays |

Knobs: drag, mouse wheel, double-click = default; with Ctrl (Cmd on a Mac) or Shift, drag and wheel go a tenth of the way.
The number under a knob: double-click to type (`3.5` or `3,5`, the first number counts; Enter = apply, Esc = cancel; text
without a number changes nothing). In the host's own text field the frequency selectors take a number too: `250`, `1200` or
`1.2k` goes to the nearest position. The right and the middle mouse button change nothing.
Frequency selectors: click a number, click the knob for the next position (Shift = previous; every click
counts, however quick), drag, or wheel (one position per notch, or per swipe on a trackpad). In the Simple view they are
a row of buttons: click one, drag along the row, or wheel.

## How it works

1. **EQ.** LOW → MID → HIGH in series at the host's sample rate, in double precision, minimum phase;
   in each band the cut, then the boost. Bells: Q 0.7, the dial reads the cut at the centre. Shelves: first
   order, the dial reads the cut far from the corner; at the named frequency half of it (in dB) is in effect.
   The shelves are matched to the analogue curve at the Nyquist frequency, so 10 kHz at 44.1 kHz is not
   squashed. The boost is the cut of the same amount turned upside down (its transfer function with
   numerator and denominator swapped). The cut is minimum phase, so the boost is stable and its curve is the
   cut's mirrored in dB, and a boost and a cut of the same amount together are flat: measured on Windows
   through the host, the mirror holds within 1e-6 dB and the pair is flat within 1e-12 dB at every position,
   amount and rate (M28 in `tests/check_kanna.py`).
2. **What was removed.** For each band, input minus output of its cut: exactly the part the cut took away.
   At 0 dB this is nothing, so there is nothing to make harmonics from. The boost plays no part in it: a
   boost alone adds no harmonics (the output is the boost filter alone), and a boost on top of a cut leaves
   that cut's harmonics as they are (M29).
3. **LOW and MID** take one octave of the removed part around the band's frequency and make its 2nd and
   3rd harmonic. **HIGH** is different: the harmonics of what a 5 k / 10 k shelf removes are above
   hearing, so it takes the octave just below the corner instead, brings it up to the level of what was
   removed (to at most three times, +9.5 dB, its own level) and makes its 2nd harmonic, which lands where
   the shelf cut.
4. **Waveshaper.** The material is divided by its own envelope, so the ratio does not depend on the level:
   a steady tone gets a 2nd harmonic of 6 % (LOW, MID) or 4 % (HIGH) and a 3rd of 2 % (LOW) or 1.5 % (MID)
   of the removed part. Two high-passes after the shaper remove DC and difference tones. It runs at
   twice the sample rate below 88.2 kHz. On a stereo track the two channels share one envelope, that of the louder
   one (see *Things to know*).
5. The harmonics are added after the EQ (they are not cut or boosted again), times HARMONICS, then OUTPUT.
6. **TUBE** (on in a new instance): the make-up amplifier and the output transformer that follow the passive
   network in an equalizer of that kind, as harmonics of the EQ's output added next to those of the cuts (before
   OUTPUT; HARMONICS does not change them). Levels as in Kohaku: a sine whose peak reaches full scale is +22 dBu,
   so −18 dBFS = +4 dBu = 0 VU.
   - **Amplifier: 2nd harmonic = the sine's peak level in dBFS − 62.7 dB**, 1 dB more for every dB of level,
     the same at every frequency (the DC blocks take 0.35 dB off it at 20 Hz). This is a straight line through a
     published Audio Precision measurement of a current-production unit of that kind (Sound On Sound, February
     2019: the 2nd harmonic against generator level, −10 to +20 dBu; no frequency is given with it). Read off the
     plot: 0.006 % at +4 dBu, 0.0175 % at +10 dBu, 0.054 % at +19 dBu; from +8 dBu up it rises 1 dB per dB, and the
     line is fitted there (at +4 dBu it gives 0.009 %, the plot 0.006 %). The same review found the other harmonics
     not changing with level. The original's operating instructions give an average input level of −15 to +8 dBm
     and a maximum peak output of +21 dBm, which is −1 dBFS on this scale.
   - **Output transformer: 3rd harmonic from the flux — an estimate**, no measurement of that unit's transformer
     was found. A transformer's distortion goes with the flux, that is with level ÷ frequency, is mostly 3rd
     harmonic and grows at low frequencies (described for example at sound-au.com/articles/audio-xfmrs.htm).
     Kanna takes the flux as the signal integrated above 10 Hz, cubes it with its fundamental taken out and turns
     it back into a signal: 2 dB more per dB of level and about 12 dB more per octave down. How much is a choice:
     1 % at 20 Hz at −1 dBFS (+21 dBu, the maximum peak output above). At 1 kHz it then stays more than 100 dB
     under a 0 dBFS tone, which agrees with the review's other harmonics not changing with level.
   - Nothing linear is added (the tone itself changes by at most 0.0013 dB, measured): the 2nd-order term has no
     linear part, the 3rd-order term's fundamental is taken out as in the waveshaper of the cuts, and there is a
     DC block before (2 Hz) and after (10 Hz) the stage. The 2nd harmonic is made at twice the sample rate below
     88.2 kHz, through half-band filters of the design JUCE's oversampling uses (55 dB of stopband: it is at least
     62.7 dB under the signal); the flux is low-passed, so its 3rd harmonic is made at the host rate. Each channel
     has its own stage. Switching TUBE fades it in or out over 20 ms; switched off, it stops running and from then
     on the output is bit for bit that of TUBE off.

TUBE alone (nothing cut), relative to the tone going in, measured at 48 kHz (M32):

| tone | −30 dBFS: 2nd, 3rd | −18 dBFS (0 VU) | −6 dBFS | 0 dBFS |
|---|---|---|---|---|
| 20 Hz | −93.1, −98.0 dB | −81.1, −74.0 dB | −69.1, −50.0 dB | −63.1, −38.0 dB |
| 50 Hz | −92.8, −111.4 dB | −80.8, −87.4 dB | −68.8, −63.4 dB | −62.8, −51.4 dB |
| 100 Hz | −92.7, −123.0 dB | −80.7, −99.1 dB | −68.7, −75.1 dB | −62.7, −63.1 dB |
| 1 kHz | −92.7, −152.9 dB | −80.7, −138.8 dB | −68.7, −114.9 dB | −62.7, −103.0 dB |

At 0 VU the 2nd harmonic is 0.009 % (the fitted line); TUBE adds the most on loud, low notes. The needle's scale
starts at −60 dB, so TUBE alone moves it only with loud, low notes; the hint over the meter gives the reading.

Harmonics of a tone at the band's centre, relative to the tone going in (HARMONICS at 100 %, TUBE off):

| cut | LOW 250 / 400: 2nd, 3rd | MID: 2nd, 3rd |
|---|---|---|
| 0 dB | none | none |
| 1 dB | −43.7 dB, −53.3 dB | −43.7 dB, −55.7 dB |
| 3 dB | −35.1 dB, −44.7 dB | −35.1 dB, −47.2 dB |
| 6 dB | −30.5 dB, −40.0 dB | −30.5 dB, −42.5 dB |
| 12 dB | −26.9 dB, −36.5 dB | −26.9 dB, −39.0 dB |

With nothing cut or boosted, TUBE off, Output at 0 dB and the lever up, the output is the input bit for bit.

Sessions saved with Kanna 1.0 or 1.1 have no TUBE in them: they open with TUBE off and sound as they did. With
TUBE off, every render of the 1.1.0 measurement suite (1236, and the two speed renders) comes out bit for bit as
from the public 1.1.0 Windows build (compared on Windows), and a session saved by the 1.0.0 and one saved by the
1.1.0 VST3 (`tests/data`) load with TUBE off and render bit for bit as the same settings made by hand (M26b,
M26c). TUBE is off from the first sample also when a host loads the session after preparing the plug-in, before
any audio (`KannaUiShot`). A new instance starts with TUBE on. Since 1.1, sessions saved with 1.0 open with
every BOOST at 0 dB. The nine parameters of 1.0, then the three boosts of 1.1, then TUBE keep their IDs, ranges
and order, also in an Audio Unit's list, so automation recorded with 1.0 or 1.1 stays where it was. The window
is 1176 × 544 at 100 % in both views, as in 1.1 (1080 × 500 in 1.0); the UI scale setting is kept. Where the chosen scale is
larger than the screen's work area (less 80 pixels for the host's title bar) the window is as large as fits, in steps of
12.5 %, at least 50 %; on a larger screen the choice counts again.

Things to know: the ratio is the same at any level (down to −80 dBFS of removed signal), unlike hardware
whose distortion grows with level. On a stereo track the louder channel sets it for both: with the same signal on
both sides each gets what the table says, and a channel that is quieter gets less, 1 dB less of the 2nd harmonic
and 2 dB less of the 3rd for every dB it is under the other (M27b: 12 dB lower = 12.0 and 24.0 dB less). A mono
track gets what the table says, and TUBE treats each channel by itself. Two notes also make a sum tone, and two notes far outside the band's
octave leave a difference tone (measured: 400 + 1300 Hz through MID 700 at 6 dB gives a sum tone 34 dB and a
difference tone 42 dB under each note). HIGH lifts the octave below its corner by at most three times
(+9.5 dB), so that an octave holding next to nothing, only noise or what leaks into it from above the corner,
is not blown up (with nothing but hiss above 10 kHz, what HIGH 10 k adds at 12 dB stays at least 62 dB under
the input). Up to that limit its harmonics grow with the cut as much as the removed part does, and pink noise
stays within it all the way to 12 dB (harmonics relative to the input at 1 / 3 / 6 / 9 / 12 dB of cut: 5 k
−59.5 / −50.7 / −45.6 / −43.0 / −41.4 dB, 10 k −63.3 / −54.3 / −49.1 / −46.3 / −44.5 dB). From 6 to 12 dB
that is 4.2 and 4.6 dB more, a little more than the 3.5 dB by which the part removed far above the corner
grows (1 − 10^(−cut/20) goes from 0.50 to 0.75), because a first-order shelf reaches further below its corner
the deeper it cuts. Material with more top can reach the limit: through HIGH 5 k, the harmonics of white
noise grow 2.2 dB from 6 to 12 dB while what the shelf removes grows 3.8 dB. And because a first-order shelf
already takes a little off well below its corner, a tone in that octave gets a 2nd harmonic even with
nothing above it (5 kHz alone through HIGH 10 k at 12 dB: the tone drops 2.6 dB and 10 kHz appears 34 dB
under it). These are measured by M8b (at 48 kHz) and M14 (hiss, at 44.1, 48 and 96 kHz) in
`tests/check_kanna.py`. The harmonics pass through the oversampling filters and are not delay compensated;
the EQ itself has no delay. TUBE's harmonics do not depend on the level the way the cuts' do: they follow the
level, as a tube stage's would. TUBE costs some processing: on the Windows machine these numbers come from, with three
bands at 6 dB the best of three measurements was 159 to 161 times real time with TUBE on and 173 to 176 times with
it off, in four runs of the suite (M16; single measurements went down to 112 times on the busy machine).

`tests/check_kanna.py` measures the built plug-in in a host (`KannaHost`): no cut = bit-exact, latency,
every curve against its analogue prototype, harmonic amounts against the cut (and against a Python model
of the signal path), level independence, aliasing, difference tones, hiss, switching frequency and bypass
(the parameter and the host's own bypass) without clicks, automation without zipper noise, 32 / 64 bit, block
sizes, silence / DC / NaN input, state, the program (preset) name it reports, stereo; for BOOST, each boost
against the cut of the same amount (mirrored, flat together) and its analogue curve, no harmonics from a boost
and none changed by one, automation, frequency switching and bypass, 32 / 64 bit, block sizes and stereo with
boosts, and a session saved by the 1.0.0 VST3 (`tests/data`) loaded into this build. M1–M31 run with TUBE off.
For TUBE (M32–M36): its 2nd and 3rd harmonic against level and frequency, against the design and against a Python
model of the stage, the tone's own level, DC (also with DC in), aliasing, latency, switching it on and off,
Bypass, HARMONICS, the cuts' harmonics with it on, 32 / 64 bit, block sizes, stereo, silence and NaN input; the
sessions saved by 1.0.0 and 1.1.0 open with TUBE off (M26b, M26c); the speed (M16) with TUBE on and off, each
measured three times and judged by the best. M37 types 50 values into the host's own text fields. CI runs it on macOS (VST3 and AU) and on Windows (VST3), plus
`auval` and the UI test (`KannaUiShot`, which also checks, in both views and at every UI scale, that nothing on the
panel is clipped or lies on top of something else, measures the size and the contrast of every text in both themes,
and tests the switch between the views, the TUBE lever, its lamp, its Undo and the state rules).
Through the Audio Unit the 64-bit renders and the saved 1.0.0 and 1.1.0 sessions (VST3 states) are left out
(JUCE's Audio Unit hosting, which `KannaHost` uses, has no 64-bit processing), and the parameter names are
compared as three groups: the nine of 1.0 first, then the three boosts, TUBE last, each group in any order (an
Audio Unit lists its parameters by version hint, each group in an order of its own).

Bypass and `reset()`: when a host switches Bypass on through an Audio Unit's bypass property, JUCE's Audio
Unit wrapper sets the Bypass parameter and then calls the plug-in's `reset()`, whether or not audio is
running (read in the JUCE 9.0.6 sources). Emptying the filters there would replace the 20 ms bypass fade with
a jump. Kanna carries out a `reset()` at the start of the next block and notes, when `reset()` is called,
whether Bypass is on. A `reset()` called while Bypass is off is always carried out (JUCE's VST3 wrapper calls
it from `setProcessing (false)`, and Bypass may be switched on before processing starts again). One called with
Bypass already on leaves everything as it is when, at that block, Bypass is still on, its fade is not over,
audio has been processed since the filters were last emptied, and the block comes less than half a second plus
one block (of the size the host announced) after the previous one: the audio ran on, and the fade goes on as it
does for the parameter. After a longer pause the audio had stopped and everything is emptied as usual. A host
that pauses for less than that, switches Bypass on and only then calls `reset()` gets nothing emptied: the fade
at the start of the new render begins from the earlier audio.
`KannaUiShot` makes the wrapper's two calls on the processor, and a `reset()` made before Bypass goes on (M20b);
M20b in `check_kanna.py` switches the host's own bypass through `KannaHost`, which in the macOS Audio Unit run
goes through JUCE's wrapper. Not tried in a DAW.

## Changes in 1.2.0

- **TUBE lever** (under HARMONICS; IN moved under OUTPUT): the tube stage's own harmonics, made from the EQ's
  output whatever is cut: the 2nd harmonic of the make-up amplifier (−80.7 dB at 0 VU, 1 dB more per dB of level)
  and the 3rd of the output transformer (growing towards low frequencies). On in a new instance.
- Sessions saved with 1.0 or 1.1 open with TUBE off and sound as before (bit for bit in every comparison made, on
  Windows); automation stays where it was (TUBE is the last parameter).
- HARMONICS sets the harmonics of the cuts only; the needle shows all added harmonics, TUBE's included; the band
  lamps show their cuts' harmonics only.
- Tests: M32–M36 for TUBE, M26c (a session saved by 1.1.0), M16 measured three times with TUBE on and off.

## Changes in 1.2.1

Fixed:

- Undo recorded what the host changed as well: it lit up on an instance nobody had touched, one Undo took back
  automation and the host's bypass together with the edit, Redo was lost while automation kept running, and the
  history grew without limit while two or more parameters were automated. A step is now what was done in the window.
- Ctrl-drag (Cmd on a Mac) hardly moved a knob; it is now a tenth of a plain drag, without a jump when the key is
  pressed or let go on the way.
- `3,5` typed into a value box was read as 35 and gave the largest value; a comma is now a decimal point.
- Enter pressed the last-clicked button (Undo, Redo, the gear) again. Nothing in the window keeps the keyboard focus
  after a click any more.
- A value being typed was thrown away when automation moved the parameter.
- The settings menu was drawn in JUCE's own colours instead of the theme's.
- A window opened after loud audio showed lamps and needle for what had been heard before.
- The knobs' parameters handed hosts their unit twice, in the value text and as the parameter's label.
- NaN in a saved state, or set by a host, made the output NaN for good: the default is taken instead.
- `설치.bat` / `제거.bat`: while the plug-in is in use nothing is changed; a `Kanna.vst3` that is a single file is
  replaced and removed as well.

Changed: the version in the gear button's menu. The manuals say what stereo does to the harmonics of the cuts. The
sound is that of 1.2.0: all 1431 renders of 1.2.0's test suite are identical byte for byte (compared on Windows).

## Changes in 1.3.0

New:

- **Simple view**: the controls one needs, large, each with a few words on what it does. `Simple | Full`, left of the
  gear, switches; a computer that has not chosen yet starts with Simple, also after an update from 1.2.1. Full has every
  control where it was (only the meter's name moved, from its face to the line under it). In Simple, `Full (3)` counts what
  is set there and cannot be seen.
- Larger letters. At 100 %, as em size with the font Windows has: names in Simple 18 px, values and frequencies 20, what a
  control does and the hint bar 15; nothing anywhere under 12.8 (11.3 before). Every text at 4.5 : 1 or more against its
  background in both themes (measured: at least 5.6 : 1 in Sakura and 6.0 : 1 in Dark, 4.4 and 6.7 before), greyed-out
  buttons at 3 : 1 or more (3.4 and 4.3, before 2.4 and 2.8); lamps, levers, the chosen button and the frame around a value
  being typed stand out more.
- Names, captions and the numbers of the scales have a line in the hint bar too.
- No window is larger than the screen: a UI scale that does not fit opens as large as fits, and counts again on a larger
  screen.
- Shift is fine movement as well as Ctrl (Cmd on a Mac), and the wheel has it too: a tenth of the way.

Fixed:

- One Undo took back every run of wheel steps on a knob since the last click, however long the pause between them. A rest of
  0.7 s ends a run now.
- A touchpad or a fine wheel turned the knobs too far, near 0 dB many times too far. The small steps of such a wheel add up
  to what a notch does.
- The right and the middle mouse button turned knobs, moved levers and pressed buttons like the left one; the wheel, turned
  while a frequency was being dragged, moved it on.
- A frequency typed into the host's own text field (`250`, `1.2k`, `10k`) was always the first position; it goes to the
  nearest one.
- `1/3` typed for a value was read as 13: the first number counts now. Digits in full width are read. Text without a number in
  the host's field set 0, or the first position; the value stays as it is.
- With blocks of audio more than a quarter of a second apart (16384 samples at 48 kHz) the needle and the lamps kept falling and
  rising.
- A window opened while another program held the settings file came up in Sakura at 100 % and stayed so; the file is read
  again a second later. A choice made over a damaged settings file lost the other settings.
- A settings file whose UI scale is not a number opened the window at 75 %, or not at all (0 × 0 pixels for `nan`); it opens
  at 100 % now. On Windows a read-only settings file froze the window for a second at every choice of a theme or a scale.
- `설치.bat` / `제거.bat`: an apostrophe in the folder's path no longer ends in "permission was not granted" without a prompt.
  From folders in which Windows cannot start a batch file as administrator (`&` or `^` in the path, `( , ; =` in a path without
  a blank, `@` in one with a blank) the scripts say so before the prompt, and what to do, instead of "in use". A path that is
  too long to copy from is refused before the installed version is touched.

The sound is that of 1.2.1: nothing in the signal path, the parameters or the saved state was changed, and all 1445
renders of the test suite are identical byte for byte (compared on Windows).

## Build

Requirements: CMake ≥ 3.22, a C++17 compiler (Visual Studio 2019+ / Xcode 12.4+). JUCE 9.0.6 is fetched
automatically (or put a JUCE checkout in `./JUCE`, or pass `-DKANNA_JUCE_DIR=/path/to/JUCE`).

```
cmake -S . -B build                    # macOS: add -G Xcode
cmake --build build --config Release
```

Artefacts: `build/Kanna_artefacts/Release/VST3/Kanna.vst3` (and `AU/Kanna.component` on macOS).

## License

AGPL-3.0 (see [LICENSE](LICENSE)). Kanna uses the JUCE framework under its AGPLv3 option; if you
distribute a closed-source build you need a commercial JUCE licence instead.
VST is a registered trademark of Steinberg Media Technologies GmbH.
