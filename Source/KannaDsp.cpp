#include "KannaDsp.h"

namespace kanna
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kBellQ = 0.7;
    constexpr double kButterQ = 0.70710678118654752;

    constexpr double kCutRampS = 0.030;       // a change of cut or boost is a 30 ms ramp in dB
    constexpr double kFadeS = 0.030;          // a change of frequency is a 30 ms cross-fade
    constexpr double kSkipS = 0.050;          // a cut or boost at 0 dB for this long is taken out of the path
    constexpr double kIdleS = 0.100;          // all bands out for this long: the harmonics branch stops
    constexpr double kSmoothS = 0.020;        // Harmonics, Output, Bypass
    constexpr double kMeterS = 0.100;

    constexpr double kEnvFloor = 1.0e-4;      // -80 dBFS: below it the harmonics fade out instead of following the level
    constexpr double kShaperReleaseS = 0.300, kSqS = 0.030;
    constexpr double kHighReleaseS = 0.050, kGateS = 0.030;
    // HIGH brings its carrier up to the level of what was removed, to at most 3 times (+9.5 dB) the carrier's own
    // level. On pink noise that leaves the harmonics growing with the cut as much as the removed part, all the way
    // to 12 dB (M8b in tests/check_kanna.py); with nothing but hiss above the corner the carrier is only what leaks
    // through its filters, and the limit keeps what that adds at least 62 dB under the input (M14)
    constexpr double kHighMaxGain = 3.0;

    // the two high-passes after the waveshaper (at 1.5x the source frequency) take this much off the harmonics
    constexpr double kPostHp2nd = 0.7597, kPostHp3rd = 0.9412;
    // the material's high-pass and low-pass each take 0.8 off the power at the band's centre
    constexpr double kMaterialGain = 1.25;

    // TUBE (the levels are in KannaDsp.h)
    constexpr double kTubeInHpHz = 2.0;       // DC block before the stage (a coupling capacitor): no DC times signal
    constexpr double kTubeOutHpHz = 10.0;     // DC block after it: the 2nd-order term's DC and what lies below hearing
                                              // (both first order)
    constexpr double kTubeMsS = 0.100;        // the flux's mean square, which takes the cube's fundamental back out
    constexpr double kTubeOsWidth = 0.06, kTubeOsStopDb = -55.0;      // the tube's oversampling filters (below)
    constexpr double kTubeInLimit = 4.0;      // the stage's input is held within +12 dBFS, and
    constexpr double kTubeFluxLimit = 1.0;    // the flux within 5 times that of a 0 dBFS sine at 20 Hz: both only
                                              // bound what an absurd input (+12 dBFS and more) can make

    double clampFreq (double f, double rate) noexcept { return juce::jlimit (1.0, 0.45 * rate, f); }
}

//==============================================================================
void Engine::prepare (double sampleRate, int numChannels, int maxBlockSize)
{
    fs = sampleRate;
    nCh = juce::jlimit (1, kMaxChannels, numChannels);
    maxBlock = juce::jmax (1, maxBlockSize);
    osFactor = fs < 88200.0 ? 2 : 1;        // at 88.2 kHz and above there is room for the harmonics as it is
    fsShaper = fs * osFactor;

    rampLen = juce::jmax (1, juce::roundToInt (kCutRampS * fs));
    fadeLen = juce::jmax (1, juce::roundToInt (kFadeS * fs));
    skipLen = juce::jmax (1, juce::roundToInt (kSkipS * fs));
    idleLen = juce::jmax (1, juce::roundToInt (kIdleS * fs));
    relShaper = std::exp (-1.0 / (kShaperReleaseS * fsShaper));
    aSq = 1.0 - std::exp (-1.0 / (kSqS * fsShaper));
    relHigh = std::exp (-1.0 / (kHighReleaseS * fs));
    aGate = 1.0 - std::exp (-1.0 / (kGateS * fs));

    oversampling.reset();
    if (osFactor == 2)
    {
        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) (nCh * kNumBands), (size_t) 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        oversampling->initProcessing ((size_t) maxBlock);
    }
    material.setSize (nCh * kNumBands, maxBlock);
    dry.setSize (nCh, maxBlock);

    sHarm.reset (fs, kSmoothS);
    sOut.reset (fs, kSmoothS);
    sBypass.reset (fs, kSmoothS);

    // TUBE: the amplifier's 2nd harmonic at twice the rate below 88.2 kHz, with half-band filters of the kind the
    // harmonics of the cuts use (JUCE's polyphase IIR design), specified for what they carry: that 2nd harmonic is at
    // least 62.7 dB under the signal, and what folds back from it is the stopband's 55 dB further down
    tubeOversample = osFactor == 2;
    {
        const auto hb = juce::dsp::FilterDesign<double>::designIIRLowpassHalfBandPolyphaseAllpassMethod (kTubeOsWidth, kTubeOsStopDb);
        jassert (hb.alpha.size() == kTubeHalfBand);
        for (int k = 0; k < kTubeHalfBand; ++k)       // direct path: alpha 0, 2; delayed path: alpha 1, 3
            tubeUp[k] = tubeDown[k] = hb.alpha[k < kTubeHalfBand / 2 ? 2 * k : 2 * (k - kTubeHalfBand / 2) + 1];
    }
    tubeOut.setSize (nCh, maxBlock);
    tubeInR = std::exp (-2.0 * kPi * kTubeInHpHz / fs);           // y = x - x[-1] + R y[-1]
    tubeOutA = 1.0 - std::exp (-2.0 * kPi * kTubeOutHpHz / fs);   // y = x - mean, mean += A (x - mean)
    tubeK2 = 2.0 * std::pow (10.0, kTubeH2At0dBFS / 20.0);      // k u^2 gives a sine of peak A a 2nd harmonic of k A / 2
    tubeFluxA = std::exp (-2.0 * kPi * kTubeFluxHz / fs);
    tubeH3Gain = -kTubeC3 / (1.0 - tubeFluxA);
    tubeMsA = 1.0 - std::exp (-1.0 / (kTubeMsS * fs));
    sTube.reset (fs, kSmoothS);

    for (int b = 0; b < kNumBands; ++b)
    {
        bands[b].shaperC2 = kC2[b] / kPostHp2nd;
        bands[b].shaperC3 = kC3[b] / kPostHp3rd;
    }
    reset (EngineParams());
}

void Engine::reset (const EngineParams& p)
{
    // at 0 dB a cut or boost is out of the path from the first sample
    auto start = [] (Amount& a, double value, double maxDb)
    {
        a.cur = a.target = juce::jlimit (0.0, maxDb, value);
        a.step = 0.0;
        a.rampLeft = 0;
        a.zeroRun = 0;
        a.skipped = a.cur == 0.0;
    };
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& bd = bands[b];
        start (bd.cut, p.cutDb[b], kCutMaxDb);
        start (bd.boost, p.boostDb[b], kBoostMaxDb);
        bd.active = 0;
        bd.fading = false;
        bd.fadePos = 0;
        bd.wanted = juce::jlimit (0, kNumFreqs[b] - 1, p.freq[b]);
        configureSlot (b, bd.slot[0], bd.wanted);
        configureSlot (b, bd.slot[1], bd.wanted);
    }
    resetBranch();
    branchIdle = bands[Low].cut.skipped && bands[Mid].cut.skipped && bands[High].cut.skipped;
    idleRun = 0;

    sHarm.setCurrentAndTargetValue (p.harm);
    sOut.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p.outputDb));
    sBypass.setCurrentAndTargetValue (p.bypass ? 1.0 : 0.0);
    for (auto& v : msHarm)
        v = 0.0;
    msHarmTotal = msOut = 0.0;

    sTube.setCurrentAndTargetValue (p.tube ? 1.0 : 0.0);
    tubeIdle = ! p.tube;
    resetTube();
}

void Engine::resetTube() noexcept
{
    for (auto& t : tubeState)
        t = TubeState();
}

void Engine::resetBranch() noexcept
{
    for (auto& bd : bands)
    {
        bd.env = bd.envC = bd.envD = bd.gate = 0.0;
        for (int c = 0; c < kMaxChannels; ++c)
        {
            bd.sq[c] = 0.0;
            for (auto& s : bd.slot)
                for (auto& st : s.postState[c])
                    st = BiquadState();
        }
    }
    if (oversampling != nullptr)
        oversampling->reset();
}

//==============================================================================
void Engine::configureSlot (int band, Slot& s, int freqIndex) noexcept
{
    s.freqIndex = freqIndex;
    s.shelf = isShelf (band, freqIndex);
    s.lowShelf = s.shelf && band == Low;
    s.fc = clampFreq (kFreqHz[band][freqIndex], fs);
    s.g = std::tan (kPi * s.fc / fs);

    auto rbj = [] (double f, double rate, double q, int type)      // 0 high-pass, 1 low-pass, 2 band-pass (peak gain 1)
    {
        const double w = 2.0 * kPi * clampFreq (f, rate) / rate, alpha = std::sin (w) / (2.0 * q), cw = std::cos (w);
        const double a0 = 1.0 + alpha;
        Biquad c;
        if (type == 0)      { c.b0 = (1.0 + cw) * 0.5 / a0; c.b1 = -(1.0 + cw) / a0; c.b2 = c.b0; }
        else if (type == 1) { c.b0 = (1.0 - cw) * 0.5 / a0; c.b1 = (1.0 - cw) / a0;  c.b2 = c.b0; }
        else                { c.b0 = alpha / a0;            c.b1 = 0.0;              c.b2 = -alpha / a0; }
        c.a1 = -2.0 * cw / a0;
        c.a2 = (1.0 - alpha) / a0;
        return c;
    };

    double fSrc = s.fc;
    if (band == High)
    {
        // the harmonics of what a 5 k / 10 k shelf removes are above hearing, so the source is the octave
        // below the corner; the low-pass keeps what is above the corner out of it
        fSrc = 0.5 * s.fc;
        s.matA = rbj (fSrc, fs, 1.0, 2);
        s.matB = rbj (0.75 * s.fc, fs, kButterQ, 1);
    }
    else
    {
        // one octave around the band's frequency
        s.matA = rbj (s.fc / std::sqrt (2.0), fs, kButterQ, 0);
        s.matB = rbj (s.fc * std::sqrt (2.0), fs, kButterQ, 1);
    }
    s.postHp = rbj (1.5 * fSrc, fsShaper, kButterQ, 0);

    clearSlotEq (s);
    clearSlotBoost (s);
    for (int c = 0; c < kMaxChannels; ++c)
        for (auto& st : s.postState[c])
            st = BiquadState();
    setSlotCut (s, bands[band].cut.cur);
    setSlotBoost (s, bands[band].boost.cur);
}

void Engine::clearSlotEq (Slot& s) noexcept
{
    for (int c = 0; c < kMaxChannels; ++c)
    {
        s.ic1[c] = s.ic2[c] = 0.0;
        for (auto& st : s.matState[c])
            st = BiquadState();
    }
}

void Engine::clearSlotBoost (Slot& s) noexcept
{
    for (int c = 0; c < kMaxChannels; ++c)
        s.bic1[c] = s.bic2[c] = 0.0;
}

// First-order shelf whose gain at the Nyquist frequency is the analogue filter's: half the cut (in dB) at the named
// frequency, the full cut far beyond it. (b0 + b1 z^-1) / (1 + a1 z^-1)
void Engine::shelfCut (const Slot& s, double cutDb, double& b0, double& b1, double& a1) const noexcept
{
    const double G = std::pow (10.0, -cutDb / 20.0);
    const double gs = s.lowShelf ? 1.0 / G : G;      // a low shelf is G times the high shelf of 1/G
    const double xN = fs / (2.0 * s.fc), x2 = xN * xN;
    const double t = s.g * std::sqrt (gs * (x2 - 1.0) / (x2 + gs));
    const double gN = std::sqrt ((gs * gs * x2 + gs) / (x2 + gs));
    const double scale = s.lowShelf ? G : 1.0;
    b0 = scale * (t + gN) / (t + 1.0);
    b1 = scale * (t - gN) / (t + 1.0);
    a1 = (t - 1.0) / (t + 1.0);
}

void Engine::setSlotCut (Slot& s, double cutDb) noexcept
{
    if (! s.shelf)
    {
        // bell: state variable filter (trapezoidal integrators), Q 0.7, gain -cutDb at the centre.
        // out = in + m v1 (v1 = the band-pass): (s^2 + (k + m) s + 1) / (s^2 + k s + 1)
        const double a = std::pow (10.0, -cutDb / 40.0);
        const double k = 1.0 / (kBellQ * a);
        s.a1 = 1.0 / (1.0 + s.g * (s.g + k));
        s.a2 = s.g * s.a1;
        s.a3 = s.g * s.a2;
        s.m = k * (a * a - 1.0);
        return;
    }
    shelfCut (s, cutDb, s.b0, s.b1, s.sa1);
}

// The boost is the cut of the same amount turned upside down: its transfer function with numerator and denominator
// swapped. The cut is minimum phase (its zeros are inside the unit circle), so the boost is stable, its curve in dB
// is the cut's mirrored, and a boost and a cut of the same amount give back the input.
void Engine::setSlotBoost (Slot& s, double boostDb) noexcept
{
    if (! s.shelf)
    {
        // the cut (s^2 + (k + m) s + 1) / (s^2 + k s + 1) upside down: the same filter with damping k + m and mix -m
        const double a = std::pow (10.0, -boostDb / 40.0);
        const double k = 1.0 / (kBellQ * a);
        const double m = k * (a * a - 1.0);
        const double kb = k + m;
        s.ba1 = 1.0 / (1.0 + s.g * (s.g + kb));
        s.ba2 = s.g * s.ba1;
        s.ba3 = s.g * s.ba2;
        s.bm = -m;
        return;
    }
    // the cut (b0 + b1 z^-1) / (1 + a1 z^-1) upside down: (1 + a1 z^-1) / (b0 + b1 z^-1), divided through by b0
    double b0, b1, a1;
    shelfCut (s, boostDb, b0, b1, a1);
    s.bb0 = 1.0 / b0;
    s.bb1 = a1 / b0;
    s.bsa1 = b1 / b0;
}

void Engine::startFade (Band& bd, int band, int freqIndex) noexcept
{
    configureSlot (band, bd.slot[1 - bd.active], freqIndex);
    bd.fading = true;
    bd.fadePos = 0;
}

//==============================================================================
void Engine::setParams (const EngineParams& p)
{
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& bd = bands[b];
        setAmount (bd.cut, p.cutDb[b], kCutMaxDb);
        setAmount (bd.boost, p.boostDb[b], kBoostMaxDb);

        bd.wanted = juce::jlimit (0, kNumFreqs[b] - 1, p.freq[b]);
        if (! bd.fading && bd.wanted != bd.slot[bd.active].freqIndex)
        {
            if (bd.cut.idle() && bd.boost.idle())
                configureSlot (b, bd.slot[bd.active], bd.wanted);     // nothing to cross-fade: the band is not in the path
            else
                startFade (bd, b, bd.wanted);
        }
    }
    sHarm.setTargetValue (juce::jlimit (0.0, (double) kHarmMax / 100.0, p.harm));
    sOut.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-(double) kOutputRange, (double) kOutputRange, p.outputDb)));
    sBypass.setTargetValue (p.bypass ? 1.0 : 0.0);
    // TUBE fades in and out like Bypass; switched on while idle it starts from empty filters (resetTube() at idle)
    sTube.setTargetValue (p.tube ? 1.0 : 0.0);
    if (p.tube)
        tubeIdle = false;
}

void Engine::snapTube (bool on) noexcept
{
    const double v = on ? 1.0 : 0.0;
    if (! sTube.isSmoothing() && sTube.getTargetValue() == v)
        return;
    sTube.setCurrentAndTargetValue (v);
    tubeIdle = ! on;
    resetTube();
}

void Engine::setAmount (Amount& a, double target, double maxDb) noexcept
{
    const double v = juce::jlimit (0.0, maxDb, target);
    if (v != a.target)
    {
        a.target = v;
        a.step = (v - a.cur) / rampLen;
        a.rampLeft = rampLen;
    }
}

// One sample of a cut or boost amount. 1: it moved (its filters need new coefficients); 2: it has been at 0 dB for
// long enough and is now out of the path (its filters are to be emptied); 0: nothing changed.
int Engine::stepAmount (Amount& a, double maxDb) noexcept
{
    if (a.rampLeft > 0)
    {
        a.cur += a.step;
        if (--a.rampLeft == 0)
            a.cur = a.target;
        a.cur = juce::jlimit (0.0, maxDb, a.cur);
        a.skipped = false;
        a.zeroRun = 0;
        return 1;
    }
    if (a.cur == 0.0 && ! a.skipped && ++a.zeroRun >= skipLen)
    {
        a.skipped = true;
        a.zeroRun = 0;
        return 2;
    }
    return 0;
}

bool Engine::isTransparent() const noexcept
{
    for (const auto& bd : bands)
        if (! bd.cut.idle() || ! bd.boost.idle() || bd.fading)
            return false;
    return branchIdle && tubeIdle && ! sOut.isSmoothing() && sOut.getTargetValue() == 1.0 && ! sBypass.isSmoothing();
}

void Engine::meter (double& slot, double sum, int n) noexcept
{
    const double a = 1.0 - std::exp (-(double) n / (kMeterS * fs));
    slot += a * (sum / (double) (n * nCh) - slot);
}

void Engine::passedThrough (double sumOfSquares, int numSamples) noexcept
{
    if (numSamples <= 0)
        return;
    sHarm.skip (numSamples);
    for (auto& v : msHarm)
        meter (v, 0.0, numSamples);
    meter (msHarmTotal, 0.0, numSamples);
    meter (msOut, std::isfinite (sumOfSquares) ? sumOfSquares : 0.0, numSamples);
}

//==============================================================================
void Engine::process (double* const* io, int numSamples) noexcept
{
    jassert (numSamples <= maxBlock);
    const bool needDry = sBypass.isSmoothing() || sBypass.getTargetValue() > 0.0;
    if (needDry)
        for (int c = 0; c < nCh; ++c)
            std::copy (io[c], io[c] + numSamples, dry.getWritePointer (c));

    // a cross-fade between two frequency positions begins and ends on a segment boundary
    for (int pos = 0; pos < numSamples;)
    {
        int n = numSamples - pos;
        for (const auto& bd : bands)
            if (bd.fading)
                n = juce::jmin (n, fadeLen - bd.fadePos);

        double* seg[kMaxChannels];
        for (int c = 0; c < nCh; ++c)
            seg[c] = io[c] + pos;
        processSegment (seg, n);

        for (int b = 0; b < kNumBands; ++b)
        {
            auto& bd = bands[b];
            if (! bd.fading)
                continue;
            bd.fadePos += n;
            if (bd.fadePos >= fadeLen)
            {
                bd.fading = false;
                bd.active = 1 - bd.active;
                if (bd.wanted != bd.slot[bd.active].freqIndex)      // changed again meanwhile: go on to the latest choice
                    startFade (bd, b, bd.wanted);
            }
        }
        pos += n;
    }

    // output level, bypass, meter
    double sum = 0.0;
    const bool gainOne = ! sOut.isSmoothing() && sOut.getTargetValue() == 1.0;
    for (int i = 0; i < numSamples; ++i)
    {
        const double og = gainOne ? 1.0 : sOut.getNextValue();
        const double byp = needDry ? sBypass.getNextValue() : 0.0;
        for (int c = 0; c < nCh; ++c)
        {
            double o = gainOne ? io[c][i] : io[c][i] * og;
            if (needDry)
            {
                const double d = dry.getReadPointer (c)[i];
                o = byp >= 1.0 ? d : o + (d - o) * byp;
            }
            io[c][i] = o;
            sum += o * o;
        }
    }
    meter (msOut, sum, numSamples);
}

// The harmonics of the cuts (times HARMONICS) added to io, and with the tube stage's (TUBE on) also those. The meters
// see what is added. Without the tube this is the loop of Kanna 1.1 as it was.
template <bool withTube>
void Engine::addHarmonics (double* const* io, float* const* mat, int n) noexcept
{
    double accBand[kNumBands] {}, accTotal = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double hg = sHarm.getNextValue();
        for (int c = 0; c < nCh; ++c)
        {
            double total = 0.0;
            for (int b = 0; b < kNumBands; ++b)
            {
                const double h = hg * (double) mat[b * nCh + c][i];
                accBand[b] += h * h;
                total += h;
            }
            if constexpr (withTube)
                total += tubeOut.getReadPointer (c)[i];
            accTotal += total * total;
            io[c][i] += total;
        }
    }
    const double og = sOut.getTargetValue(), og2 = og * og;
    for (int b = 0; b < kNumBands; ++b)
        meter (msHarm[b], accBand[b] * og2, n);
    meter (msHarmTotal, accTotal * og2, n);
}

void Engine::processSegment (double* const* io, int n) noexcept
{
    // the harmonics come from the cuts only
    bool running = false;
    for (const auto& bd : bands)
        running = running || ! bd.cut.idle();
    if (running)
    {
        branchIdle = false;
        idleRun = 0;
    }

    for (int b = 0; b < kNumBands; ++b)
        processBand (b, io, n);

    // TUBE: made from the EQ's output, before the harmonics of the cuts are added to it
    const bool tube = ! tubeIdle;
    if (tube)
        makeTube (io, n);

    if (branchIdle)
    {
        sHarm.skip (n);
        for (auto& v : msHarm)
            meter (v, 0.0, n);
        if (! tube)
        {
            meter (msHarmTotal, 0.0, n);
            return;
        }
        // the tube stage's harmonics alone (no cut): they are added harmonics too, so the meter shows them
        double acc = 0.0;
        for (int c = 0; c < nCh; ++c)
        {
            const double* t = tubeOut.getReadPointer (c);
            for (int i = 0; i < n; ++i)
            {
                io[c][i] += t[i];
                acc += t[i] * t[i];
            }
        }
        const double og = sOut.getTargetValue();
        meter (msHarmTotal, acc * og * og, n);
        tubeFadeDone();
        return;
    }

    // the three bands' material -> harmonics (at twice the rate when the host rate is below 88.2 kHz)
    float* mat[kNumBands * kMaxChannels];
    for (int k = 0; k < kNumBands * nCh; ++k)
        mat[k] = material.getWritePointer (k);

    if (oversampling != nullptr)
    {
        juce::dsp::AudioBlock<float> block (mat, (size_t) (kNumBands * nCh), (size_t) n);
        auto up = oversampling->processSamplesUp (juce::dsp::AudioBlock<const float> (block));
        float* chans[kMaxChannels];
        for (int b = 0; b < kNumBands; ++b)
        {
            for (int c = 0; c < nCh; ++c)
                chans[c] = up.getChannelPointer ((size_t) (b * nCh + c));
            shapeBand (b, chans, n * 2);
        }
        oversampling->processSamplesDown (block);
    }
    else
    {
        for (int b = 0; b < kNumBands; ++b)
            shapeBand (b, mat + b * nCh, n);
    }

    if (tube)
    {
        addHarmonics<true> (io, mat, n);
        tubeFadeDone();
    }
    else
    {
        addHarmonics<false> (io, mat, n);
    }

    if (bands[Low].cut.skipped && bands[Mid].cut.skipped && bands[High].cut.skipped)
    {
        idleRun += n;
        if (idleRun >= idleLen)
        {
            branchIdle = true;
            resetBranch();
        }
    }
    else
    {
        idleRun = 0;
    }
}

//==============================================================================
/*  TUBE: what the make-up amplifier and the output transformer add to 'in' (the EQ's output), into tubeOut, times
    the switch's fade. Each channel on its own.
    - The stage's input: 'in' with its DC blocked (no DC times signal, which would be a change of level) and held
      within +-kTubeInLimit.
    - Transformer, at the host rate: the flux is that input low-passed at kTubeFluxHz (an integrator above it);
      phi (phi^2 - 1.5 <phi^2>) is the cube of the flux with its fundamental taken out (for a steady sine, a pure
      3rd harmonic of the flux), and the inverse of the low-pass turns it back into a signal: a 3rd harmonic that
      goes as (level / frequency)^2 above the corner. Negative: the flux is flattened at its peaks.
    - Amplifier, at twice the rate below 88.2 kHz: k u^2, a 2nd harmonic of k A / 2 (A = the sine's peak), no
      fundamental.
    - Both through a second DC block (the u^2 term's DC and what lies below hearing). */
void Engine::makeTube (const double* const* in, int n) noexcept
{
    if (nCh == 2)
        runTube<2> (in, n);
    else
        runTube<1> (in, n);

    // the switch's fade (20 ms); at 1 nothing to multiply
    if (sTube.isSmoothing() || sTube.getTargetValue() != 1.0)
    {
        for (int i = 0; i < n; ++i)
        {
            const double g = sTube.getNextValue();
            for (int c = 0; c < nCh; ++c)
                tubeOut.getWritePointer (c)[i] *= g;
        }
    }
}

// The tube stage for a fixed number of channels: sample by sample, the channels side by side (their recursions then
// run alongside each other), the state in locals for the block.
template <int numChannels>
void Engine::runTube (const double* const* in, int n) noexcept
{
    const double fa = tubeFluxA, fb = 1.0 - tubeFluxA, msA = tubeMsA, h3Gain = tubeH3Gain, inR = tubeInR;
    const double k2 = tubeK2, outA = tubeOutA;
    constexpr int D = kTubeHalfBand / 2;             // allpass sections per path
    double cu[kTubeHalfBand], cd[kTubeHalfBand];
    for (int k = 0; k < kTubeHalfBand; ++k)
    {
        cu[k] = tubeUp[k];
        cd[k] = tubeDown[k];
    }
    // one first-order allpass section of a polyphase path, in place on x (as in JUCE's Oversampling)
    auto allpass = [] (double a, double& state, double& x) noexcept
    {
        const double y = a * x + state;
        state = x - a * y;
        x = y;
    };

    double* out[numChannels];
    TubeState st[numChannels];
    for (int c = 0; c < numChannels; ++c)
    {
        out[c] = tubeOut.getWritePointer (c);
        st[c] = tubeState[c];
    }
    const bool twice = tubeOversample;
    for (int i = 0; i < n; ++i)
    {
        for (int c = 0; c < numChannels; ++c)
        {
            auto& t = st[c];
            // the stage's input
            const double x = in[c][i];
            const double y = x - t.inX + inR * t.inY;
            t.inX = x;
            t.inY = y;
            const double u = juce::jlimit (-kTubeInLimit, kTubeInLimit, y);

            // transformer: the flux, its cube without the fundamental, back to a signal
            const double phi = juce::jlimit (-kTubeFluxLimit, kTubeFluxLimit, fa * t.flux + fb * u);
            const double p2 = phi * phi;
            t.ms += msA * (p2 - t.ms);
            const double d = phi * (p2 - 1.5 * t.ms);
            double h = h3Gain * (d - fa * t.lastD);
            t.flux = phi;
            t.lastD = d;

            // amplifier: k u^2 at twice the rate (up: the two paths give the even and the odd sample; down: the
            // direct path takes the even, the delayed path the odd, averaged with the last one), or at this rate
            if (twice)
            {
                double ev = u, od = u;
                for (int k = 0; k < D; ++k)
                    allpass (cu[k], t.up[k], ev);
                for (int k = D; k < kTubeHalfBand; ++k)
                    allpass (cu[k], t.up[k], od);
                ev = k2 * ev * ev;
                od = k2 * od * od;
                for (int k = 0; k < D; ++k)
                    allpass (cd[k], t.down[k], ev);
                for (int k = D; k < kTubeHalfBand; ++k)
                    allpass (cd[k], t.down[k], od);
                h += (t.downDelay + ev) * 0.5;
                t.downDelay = od;
            }
            else
            {
                h += k2 * u * u;
            }

            // the DC block after the stage
            t.outMean += outA * (h - t.outMean);
            out[c][i] = h - t.outMean;
        }
    }
    for (int c = 0; c < numChannels; ++c)
        tubeState[c] = st[c];
}

// TUBE switched off and its fade over: from the next segment on nothing runs or is added, and the filters start
// empty when it is switched on again
void Engine::tubeFadeDone() noexcept
{
    if (! sTube.isSmoothing() && sTube.getTargetValue() == 0.0)
    {
        tubeIdle = true;
        resetTube();
    }
}

//==============================================================================
/*  One band at the host rate: the EQ (cut, then boost) in place on io, and the band's material (what goes to the
    waveshaper, made from what the cut removed) into the material buffer. */
void Engine::processBand (int band, double* const* io, int n) noexcept
{
    auto& bd = bands[band];
    float* mat[kMaxChannels];
    for (int c = 0; c < nCh; ++c)
        mat[c] = material.getWritePointer (band * nCh + c);

    if (bd.cut.idle() && bd.boost.idle())
    {
        for (int c = 0; c < nCh; ++c)
            std::fill (mat[c], mat[c] + n, 0.0f);
        return;
    }

    auto& sa = bd.slot[bd.active];
    auto& sb = bd.slot[1 - bd.active];
    const bool high = band == High;

    // one slot, one channel, one sample: EQ output, and the material before any cross-fade
    auto tick = [high] (Slot& s, int c, double in, double& out, double& removed, double& pre) noexcept
    {
        if (s.shelf)
        {
            out = s.b0 * in + s.ic1[c];
            s.ic1[c] = s.b1 * in - s.sa1 * out;
            removed = in - out;
        }
        else
        {
            const double v3 = in - s.ic2[c];
            const double v1 = s.a1 * s.ic1[c] + s.a2 * v3;
            const double v2 = s.ic2[c] + s.a2 * s.ic1[c] + s.a3 * v3;
            s.ic1[c] = 2.0 * v1 - s.ic1[c];
            s.ic2[c] = 2.0 * v2 - s.ic2[c];
            removed = -s.m * v1;
            out = in - removed;
        }
        auto& st = s.matState[c];
        if (high)       // the carrier: the octave below the corner, taken from the band's input
            pre = st[3].tick (s.matB, st[2].tick (s.matB, st[1].tick (s.matA, st[0].tick (s.matA, in))));
        else            // the removed part, one octave wide
            pre = kMaterialGain * st[1].tick (s.matB, st[0].tick (s.matA, removed));
    };

    // one slot, one channel, one sample of the boost, which comes after the cut
    auto boost = [] (Slot& s, int c, double in) noexcept
    {
        if (s.shelf)
        {
            const double out = s.bb0 * in + s.bic1[c];
            s.bic1[c] = s.bb1 * in - s.bsa1 * out;
            return out;
        }
        const double v3 = in - s.bic2[c];
        const double v1 = s.ba1 * s.bic1[c] + s.ba2 * v3;
        const double v2 = s.bic2[c] + s.ba2 * s.bic1[c] + s.ba3 * v3;
        s.bic1[c] = 2.0 * v1 - s.bic1[c];
        s.bic2[c] = 2.0 * v2 - s.bic2[c];
        return in + s.bm * v1;
    };

    for (int i = 0; i < n; ++i)
    {
        const int cutMoved = stepAmount (bd.cut, kCutMaxDb);
        if (cutMoved == 1)
        {
            setSlotCut (sa, bd.cut.cur);
            if (bd.fading)
                setSlotCut (sb, bd.cut.cur);
        }
        else if (cutMoved == 2)
        {
            // the cut at 0 dB for a while: out of the path (its output = its input exactly), filters emptied
            clearSlotEq (sa);
            clearSlotEq (sb);
            bd.envC = bd.envD = bd.gate = 0.0;
        }
        const int boostMoved = stepAmount (bd.boost, kBoostMaxDb);
        if (boostMoved == 1)
        {
            setSlotBoost (sa, bd.boost.cur);
            if (bd.fading)
                setSlotBoost (sb, bd.boost.cur);
        }
        else if (boostMoved == 2)
        {
            clearSlotBoost (sa);
            clearSlotBoost (sb);
        }
        const bool boosting = ! bd.boost.skipped;

        if (bd.cut.skipped && ! boosting)
        {
            for (int c = 0; c < nCh; ++c)
                mat[c][i] = 0.0f;
            continue;
        }

        double xf = 0.0;
        if (bd.fading)
            xf = 0.5 - 0.5 * std::cos (kPi * (double) (bd.fadePos + i + 1) / (double) fadeLen);

        if (bd.cut.skipped)
        {
            // nothing cut, so nothing removed and no material: the boost alone
            for (int c = 0; c < nCh; ++c)
            {
                const double in = io[c][i];
                double out = boost (sa, c, in);
                if (bd.fading)
                {
                    const double outB = boost (sb, c, in);
                    out += (outB - out) * xf;
                }
                io[c][i] = out;
                mat[c][i] = 0.0f;
            }
            continue;
        }

        double pre[kMaxChannels], removed[kMaxChannels];
        for (int c = 0; c < nCh; ++c)
        {
            const double in = io[c][i];
            double out, d, p;
            tick (sa, c, in, out, d, p);
            if (boosting)
                out = boost (sa, c, out);
            if (bd.fading)
            {
                double outB, dB, pB;
                tick (sb, c, in, outB, dB, pB);
                if (boosting)
                    outB = boost (sb, c, outB);
                out += (outB - out) * xf;
                d += (dB - d) * xf;
                p += (pB - p) * xf;
            }
            io[c][i] = out;
            removed[c] = d;
            pre[c] = p;
        }

        if (high)
        {
            // the carrier at the level of what was removed: removed level / carrier level, at most kHighMaxGain
            // (one gain for all channels, from the louder one)
            double pc = 0.0, pd = 0.0;
            for (int c = 0; c < nCh; ++c)
            {
                pc = juce::jmax (pc, std::abs (pre[c]));
                pd = juce::jmax (pd, std::abs (removed[c]));
            }
            bd.envC = juce::jmax (bd.envC * relHigh, pc);
            bd.envD = juce::jmax (bd.envD * relHigh, pd);
            const double ratio = juce::jmin (kHighMaxGain, bd.envD / juce::jmax (bd.envC, 1.0e-6));
            bd.gate += aGate * (ratio - bd.gate);
            for (int c = 0; c < nCh; ++c)
                mat[c][i] = (float) (bd.gate * pre[c]);
        }
        else
        {
            for (int c = 0; c < nCh; ++c)
                mat[c][i] = (float) pre[c];
        }
    }
}

/*  Material -> harmonics, in place. Divided by the material's own envelope, so a steady sine of any level
    gets a 2nd harmonic of c2 and a 3rd of c3 times its amplitude; the 3 s sq term takes the fundamental
    that the cube makes back out; the two high-passes remove DC, the envelope and difference tones.
    The envelope is one per band, taken from the louder channel: the quieter one gets less (README, "Things to know"). */
void Engine::shapeBand (int band, float* const* s, int n) noexcept
{
    auto& bd = bands[band];
    auto& sa = bd.slot[bd.active];
    auto& sb = bd.slot[1 - bd.active];
    const double c2 = bd.shaperC2, c3 = bd.shaperC3;

    for (int j = 0; j < n; ++j)
    {
        double peak = 0.0;
        for (int c = 0; c < nCh; ++c)
            peak = juce::jmax (peak, (double) std::abs (s[c][j]));
        bd.env = juce::jmax (bd.env * relShaper, peak);
        const double e = juce::jmax (bd.env, kEnvFloor);

        double xf = 0.0;
        if (bd.fading)
            xf = 0.5 - 0.5 * std::cos (kPi * (double) (bd.fadePos + j / osFactor + 1) / (double) fadeLen);

        for (int c = 0; c < nCh; ++c)
        {
            const double x = s[c][j];
            const double x2 = 2.0 * x * x;
            double h = c2 * x2 / e;
            if (c3 != 0.0)
            {
                bd.sq[c] += aSq * (x2 - bd.sq[c]);
                h += c3 * (4.0 * x * x * x - 3.0 * x * bd.sq[c]) / (e * e);
            }
            double y = sa.postState[c][1].tick (sa.postHp, sa.postState[c][0].tick (sa.postHp, h));
            if (bd.fading)
            {
                const double yB = sb.postState[c][1].tick (sb.postHp, sb.postState[c][0].tick (sb.postHp, h));
                y += (yB - y) * xf;
            }
            s[c][j] = (float) y;
        }
    }
}

} // namespace kanna
