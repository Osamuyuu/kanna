#pragma once

#include <juce_dsp/juce_dsp.h>

#include "Params.h"

namespace kanna
{

constexpr int kMaxChannels = 2;

/** The settings the audio engine works from (one snapshot per block). */
struct EngineParams
{
    int freq[kNumBands] { kDefaultFreq[Low], kDefaultFreq[Mid], kDefaultFreq[High] };
    double cutDb[kNumBands] { 0.0, 0.0, 0.0 };
    double boostDb[kNumBands] { 0.0, 0.0, 0.0 };
    double harm = 1.0;          // 1 = 100 %
    double outputDb = 0.0;
    bool bypass = false;
};

/** Harmonic amounts: 2nd and 3rd harmonic of a steady sine, relative to the part of it the band cut away. */
constexpr double kC2[kNumBands] = { 0.06, 0.06, 0.04 };
constexpr double kC3[kNumBands] = { 0.02, 0.015, 0.0 };

/** Three band EQ that cuts (and boosts a little). Every band takes what its cut removed (input minus output of
    the cut), tidies it into the "material" for its harmonics, and a waveshaper turns that into 2nd (+ 3rd)
    harmonics that are added after the EQ. No cut: nothing removed, no material, no harmonics.
    After its cut every band has a boost of the same frequency and shape: the exact inverse of a cut of the same
    amount, so a boost and a cut of the same amount together leave the curve flat. A boost makes no harmonics.

    The EQ runs at the host rate in double precision and is minimum phase (no latency). The harmonics are
    made at twice the rate (below 88.2 kHz) and are not latency compensated. */
class Engine
{
public:
    void prepare (double sampleRate, int numChannels, int maxBlockSize);
    void reset (const EngineParams&);          // empties every filter, snaps the smoothers to these settings

    void setParams (const EngineParams&);      // once per block, before isTransparent() / process()

    /** True when the output of the next block is the input, bit for bit, whatever its length:
        no cut and no boost anywhere (and long enough for every tail to be gone), Output at exactly 0 dB, no bypass fade. */
    bool isTransparent() const noexcept;
    /** True when the output is the bypassed input in full: Bypass is on and its fade is over. */
    bool isFullyBypassed() const noexcept    { return ! sBypass.isSmoothing() && sBypass.getCurrentValue() >= 1.0; }
    /** Keeps the meters going for a block that was passed through untouched. */
    void passedThrough (double sumOfSquares, int numSamples) noexcept;

    void process (double* const* io, int numSamples) noexcept;   // numSamples <= maxBlockSize

    float getHarmDb (int band) const noexcept   { return toDb (msHarm[band]); }
    float getHarmTotalDb() const noexcept       { return toDb (msHarmTotal); }
    float getOutDb() const noexcept             { return toDb (msOut); }

private:
    struct Biquad { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    struct BiquadState
    {
        double z1 = 0.0, z2 = 0.0;
        double tick (const Biquad& c, double x) noexcept
        {
            const double y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            return y;
        }
    };

    /** One frequency position of a band: its cut and boost filters, the filters that tidy the removed part, and
        the high-pass after the waveshaper. A band has two, so a switch of frequency is a cross-fade. */
    struct Slot
    {
        int freqIndex = 0;
        bool shelf = false, lowShelf = false;
        double fc = 1000.0, g = 0.0;
        double a1 = 0.0, a2 = 0.0, a3 = 0.0, m = 0.0;     // cut: bell (state variable filter)
        double b0 = 1.0, b1 = 0.0, sa1 = 0.0;             // cut: shelf (first order)
        double ic1[kMaxChannels] {}, ic2[kMaxChannels] {};
        double ba1 = 0.0, ba2 = 0.0, ba3 = 0.0, bm = 0.0; // boost: bell
        double bb0 = 1.0, bb1 = 0.0, bsa1 = 0.0;          // boost: shelf
        double bic1[kMaxChannels] {}, bic2[kMaxChannels] {};
        Biquad matA, matB;                                // LOW / MID: high-pass, low-pass. HIGH: band-pass, low-pass (each twice)
        BiquadState matState[kMaxChannels][4];
        Biquad postHp;
        BiquadState postState[kMaxChannels][2];
    };

    /** A cut or a boost amount: a change is a 30 ms ramp in dB; at 0 dB for 50 ms its filter is taken out of the path. */
    struct Amount
    {
        double cur = 0.0, target = 0.0, step = 0.0;
        int rampLeft = 0, zeroRun = 0;
        bool skipped = true;
        bool idle() const noexcept { return skipped && rampLeft == 0; }      // out of the path, and staying out
    };

    struct Band
    {
        Slot slot[2];
        int active = 0, wanted = 0, fadePos = 0;
        bool fading = false;
        Amount cut, boost;
        double env = 0.0, sq[kMaxChannels] {};            // waveshaper
        double envC = 0.0, envD = 0.0, gate = 0.0;        // HIGH: carrier and removed-part followers, their ratio (capped)
        double shaperC2 = 0.0, shaperC3 = 0.0;
    };

    static float toDb (double meanSquare) noexcept
    {
        return meanSquare > 1.0e-12 ? (float) (10.0 * std::log10 (meanSquare)) : -120.0f;
    }

    void configureSlot (int band, Slot&, int freqIndex) noexcept;
    void shelfCut (const Slot&, double cutDb, double& b0, double& b1, double& a1) const noexcept;
    void setSlotCut (Slot&, double cutDb) noexcept;
    void setSlotBoost (Slot&, double boostDb) noexcept;
    void clearSlotEq (Slot&) noexcept;
    void clearSlotBoost (Slot&) noexcept;
    void setAmount (Amount&, double target, double maxDb) noexcept;
    int stepAmount (Amount&, double maxDb) noexcept;
    void startFade (Band&, int band, int freqIndex) noexcept;
    void processSegment (double* const* io, int n) noexcept;
    void processBand (int band, double* const* io, int n) noexcept;
    void shapeBand (int band, float* const* s, int n) noexcept;
    void resetBranch() noexcept;
    void meter (double& slot, double sum, int n) noexcept;

    double fs = 44100.0, fsShaper = 88200.0;
    int nCh = 2, maxBlock = 512, osFactor = 2;
    int rampLen = 1, fadeLen = 1, skipLen = 1, idleLen = 1;
    double relShaper = 0.0, aSq = 0.0, relHigh = 0.0, aGate = 0.0;

    Band bands[kNumBands];
    bool branchIdle = true;
    int idleRun = 0;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::AudioBuffer<float> material;      // channel = band * nCh + ch
    juce::AudioBuffer<double> dry;

    juce::SmoothedValue<double> sHarm, sOut, sBypass;
    double msHarm[kNumBands] {}, msHarmTotal = 0.0, msOut = 0.0;
};

} // namespace kanna
