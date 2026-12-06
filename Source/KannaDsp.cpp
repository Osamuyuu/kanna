#include "KannaDsp.h"

namespace kanna
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kBellQ = 0.7;
    constexpr double kButterQ = 0.70710678118654752;

    constexpr double kCutRampS = 0.030;       // a change of cut is a 30 ms ramp in dB
    constexpr double kFadeS = 0.030;          // a change of frequency is a 30 ms cross-fade
    constexpr double kSkipS = 0.050;          // a band at 0 dB for this long is taken out of the path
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

    for (int b = 0; b < kNumBands; ++b)
    {
        bands[b].shaperC2 = kC2[b] / kPostHp2nd;
        bands[b].shaperC3 = kC3[b] / kPostHp3rd;
    }
    reset (EngineParams());
}

void Engine::reset (const EngineParams& p)
{
    for (int b = 0; b < kNumBands; ++b)
    {
        auto& bd = bands[b];
        bd.cutCur = bd.cutTarget = juce::jlimit (0.0, (double) kCutMaxDb, p.cutDb[b]);
        bd.cutStep = 0.0;
        bd.rampLeft = 0;
        bd.zeroRun = 0;
        bd.skipped = bd.cutCur == 0.0;      // no cut: out of the path from the first sample
        bd.active = 0;
        bd.fading = false;
        bd.fadePos = 0;
        bd.wanted = juce::jlimit (0, kNumFreqs[b] - 1, p.freq[b]);
        configureSlot (b, bd.slot[0], bd.wanted);
        configureSlot (b, bd.slot[1], bd.wanted);
    }
    resetBranch();
    branchIdle = bands[Low].skipped && bands[Mid].skipped && bands[High].skipped;
    idleRun = 0;

    sHarm.setCurrentAndTargetValue (p.harm);
    sOut.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p.outputDb));
    sBypass.setCurrentAndTargetValue (p.bypass ? 1.0 : 0.0);
    for (auto& v : msHarm)
        v = 0.0;
    msHarmTotal = msOut = 0.0;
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
    for (int c = 0; c < kMaxChannels; ++c)
        for (auto& st : s.postState[c])
            st = BiquadState();
    setSlotCut (s, bands[band].cutCur);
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

void Engine::setSlotCut (Slot& s, double cutDb) noexcept
{
    if (! s.shelf)
    {
        // bell: state variable filter (trapezoidal integrators), Q 0.7, gain -cutDb at the centre
        const double a = std::pow (10.0, -cutDb / 40.0);
        const double k = 1.0 / (kBellQ * a);
        s.a1 = 1.0 / (1.0 + s.g * (s.g + k));
        s.a2 = s.g * s.a1;
        s.a3 = s.g * s.a2;
        s.m = k * (a * a - 1.0);
        return;
    }
    // first-order shelf whose gain at the Nyquist frequency is the analogue filter's: half the cut (in dB)
    // at the named frequency, the full cut far beyond it
    const double G = std::pow (10.0, -cutDb / 20.0);
    const double gs = s.lowShelf ? 1.0 / G : G;      // a low shelf is G times the high shelf of 1/G
    const double xN = fs / (2.0 * s.fc), x2 = xN * xN;
    const double t = s.g * std::sqrt (gs * (x2 - 1.0) / (x2 + gs));
    const double gN = std::sqrt ((gs * gs * x2 + gs) / (x2 + gs));
    const double scale = s.lowShelf ? G : 1.0;
    s.b0 = scale * (t + gN) / (t + 1.0);
    s.b1 = scale * (t - gN) / (t + 1.0);
    s.sa1 = (t - 1.0) / (t + 1.0);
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
        const double cut = juce::jlimit (0.0, (double) kCutMaxDb, p.cutDb[b]);
        if (cut != bd.cutTarget)
        {
            bd.cutTarget = cut;
            bd.cutStep = (cut - bd.cutCur) / rampLen;
            bd.rampLeft = rampLen;
        }

        bd.wanted = juce::jlimit (0, kNumFreqs[b] - 1, p.freq[b]);
        if (! bd.fading && bd.wanted != bd.slot[bd.active].freqIndex)
        {
            if (bd.skipped && bd.rampLeft == 0)
                configureSlot (b, bd.slot[bd.active], bd.wanted);     // nothing to cross-fade: the band is not in the path
            else
                startFade (bd, b, bd.wanted);
        }
    }
    sHarm.setTargetValue (juce::jlimit (0.0, (double) kHarmMax / 100.0, p.harm));
    sOut.setTargetValue (juce::Decibels::decibelsToGain (juce::jlimit (-(double) kOutputRange, (double) kOutputRange, p.outputDb)));
    sBypass.setTargetValue (p.bypass ? 1.0 : 0.0);
}

bool Engine::isTransparent() const noexcept
{
    for (const auto& bd : bands)
        if (! bd.skipped || bd.rampLeft > 0 || bd.fading)
            return false;
    return branchIdle && ! sOut.isSmoothing() && sOut.getTargetValue() == 1.0 && ! sBypass.isSmoothing();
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

void Engine::processSegment (double* const* io, int n) noexcept
{
    bool running = false;
    for (const auto& bd : bands)
        running = running || ! bd.skipped || bd.rampLeft > 0;
    if (running)
    {
        branchIdle = false;
        idleRun = 0;
    }

    for (int b = 0; b < kNumBands; ++b)
        processBand (b, io, n);

    if (branchIdle)
    {
        sHarm.skip (n);
        for (auto& v : msHarm)
            meter (v, 0.0, n);
        meter (msHarmTotal, 0.0, n);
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
            accTotal += total * total;
            io[c][i] += total;
        }
    }
    const double og = sOut.getTargetValue(), og2 = og * og;
    for (int b = 0; b < kNumBands; ++b)
        meter (msHarm[b], accBand[b] * og2, n);
    meter (msHarmTotal, accTotal * og2, n);

    if (bands[Low].skipped && bands[Mid].skipped && bands[High].skipped)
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
/*  One band at the host rate: the EQ in place on io, and the band's material (what goes to the waveshaper)
    into the material buffer. */
void Engine::processBand (int band, double* const* io, int n) noexcept
{
    auto& bd = bands[band];
    float* mat[kMaxChannels];
    for (int c = 0; c < nCh; ++c)
        mat[c] = material.getWritePointer (band * nCh + c);

    if (bd.skipped && bd.rampLeft == 0)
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

    for (int i = 0; i < n; ++i)
    {
        if (bd.rampLeft > 0)
        {
            bd.cutCur += bd.cutStep;
            if (--bd.rampLeft == 0)
                bd.cutCur = bd.cutTarget;
            bd.cutCur = juce::jlimit (0.0, (double) kCutMaxDb, bd.cutCur);
            setSlotCut (sa, bd.cutCur);
            if (bd.fading)
                setSlotCut (sb, bd.cutCur);
            bd.skipped = false;
            bd.zeroRun = 0;
        }
        else if (bd.cutCur == 0.0 && ! bd.skipped && ++bd.zeroRun >= skipLen)
        {
            // at 0 dB for a while: out of the path (output = input exactly), filters emptied
            bd.skipped = true;
            bd.zeroRun = 0;
            clearSlotEq (sa);
            clearSlotEq (sb);
            bd.envC = bd.envD = bd.gate = 0.0;
        }
        if (bd.skipped)
        {
            for (int c = 0; c < nCh; ++c)
                mat[c][i] = 0.0f;
            continue;
        }

        double xf = 0.0;
        if (bd.fading)
            xf = 0.5 - 0.5 * std::cos (kPi * (double) (bd.fadePos + i + 1) / (double) fadeLen);

        double pre[kMaxChannels], removed[kMaxChannels];
        for (int c = 0; c < nCh; ++c)
        {
            const double in = io[c][i];
            double out, d, p;
            tick (sa, c, in, out, d, p);
            if (bd.fading)
            {
                double outB, dB, pB;
                tick (sb, c, in, outB, dB, pB);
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
    that the cube makes back out; the two high-passes remove DC, the envelope and difference tones. */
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
