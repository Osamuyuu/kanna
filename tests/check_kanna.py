"""Measurements of the built Kanna plug-in, hosted by KannaHost (synthetic signals only).

usage: python tests/check_kanna.py <KannaHost executable> <Kanna.vst3 | Kanna.component> <work dir>
exit code 0 = every check passes

Every signal is rendered through the real plug-in in one KannaHost batch, then the results are compared with
the analogue curves, with the harmonic amounts the design calls for, and with a model of the signal path
written here in Python (the same filters and waveshaper, made independently of the C++).
The BOOST checks (M28-M31) compare each boost with the cut of the same amount (the boost is that cut turned upside
down) and with the cut alone, and check that a boost makes no harmonics.
"""
import math
import os
import subprocess
import sys

import numpy as np
import soundfile as sf
from scipy.signal import butter, lfilter, resample_poly, sosfilt

HOST, PLUGIN, WORK = (os.path.abspath(a) for a in sys.argv[1:4])
os.makedirs(WORK, exist_ok=True)

# An Audio Unit differs from the VST3 in two ways that are the format's, not the plug-in's:
# - JUCE's Audio Unit hosting (which KannaHost uses) has no 64-bit processing, so the renders that ask for it
#   are left out (the VST3 run covers them);
# - an Audio Unit lists its parameters by their IDs' hash, not in the order they were declared.
IS_AU = PLUGIN.rstrip("/\\").lower().endswith(".component")
PRECISIONS = (False,) if IS_AU else (False, True)
RATES = (44100, 48000, 96000)
LOW, MID, HIGH = 0, 1, 2
FREQS = ((60.0, 250.0, 400.0), (500.0, 700.0, 1200.0), (5000.0, 10000.0))
POSITIONS = [(b, i) for b in range(3) for i in range(len(FREQS[b]))]
BELLS = [(LOW, 1), (LOW, 2), (MID, 0), (MID, 1), (MID, 2)]
C2 = (0.06, 0.06, 0.04)
C3 = (0.02, 0.015, 0.0)
HIGH_MAX_GAIN = 3.0         # HIGH brings its carrier up to the level of what was removed, at most this many times
CUT_MAX = 12.0
CUT_SKEW = math.log(0.5) / math.log(4.0 / 12.0)      # the Cut knob's taper: 4 dB at the middle
BOOST_MAX = 6.0
BOOST_SKEW = math.log(0.5) / math.log(2.0 / 6.0)    # the Boost knob's taper: 2 dB at the middle
FIXTURE_100 = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "state_1.0.0_vst3.bin")
BAND_NAME = ("LOW", "MID", "HIGH")
fails = 0


def check(what, ok, detail=""):
    global fails
    fails += 0 if ok else 1
    print(f"[{'OK  ' if ok else 'FAIL'}] {what}" + (f"  ({detail})" if detail else ""), flush=True)


def db(v):
    return 20.0 * math.log10(max(float(v), 1e-15))


def pos_name(b, i):
    f = FREQS[b][i]
    return f"{BAND_NAME[b]} {f / 1000:g}k" if f >= 1000 else f"{BAND_NAME[b]} {f:g}"


# ------------------------------------------------------------------ parameters as normalised values
def params(low=None, mid=None, high=None, harm=100.0, output=0.0, bypass=False):
    """low / mid / high = (frequency index, cut in dB[, boost in dB]) or None for the default position at 0 dB
    (a boost not given is left at its default, 0 dB)."""
    out = []
    for name, band, n in (("Low", low, 3), ("Mid", mid, 3), ("High", high, 2)):
        if band is not None:
            out.append(f"{name} Freq=@{band[0] / (n - 1):.8f}")
            out.append(f"{name} Cut Amount={cut_norm(band[1])}")
    out.append(f"Harmonics=@{harm / 200.0:.8f}")
    out.append(f"Output=@{(output + 12.0) / 24.0:.8f}")
    out.append(f"Bypass=@{1 if bypass else 0}")
    for name, band in (("Low", low), ("Mid", mid), ("High", high)):
        if band is not None and len(band) > 2:
            out.append(f"{name} Boost Amount={boost_norm(band[2])}")
    return out


def cut_norm(cut_db):
    return f"@{(cut_db / CUT_MAX) ** CUT_SKEW:.8f}"


def boost_norm(boost_db):
    return f"@{(boost_db / BOOST_MAX) ** BOOST_SKEW:.8f}"


def band_params(b, i, cut, boost=None, **kw):
    return params(**{("low", "mid", "high")[b]: (i, cut) if boost is None else (i, cut, boost)}, **kw)


# ------------------------------------------------------------------ the batch
jobs = []          # (tag, args)
analyses = []      # functions run after the batch


def render(tag, x, fs, par, extra=()):
    """Queues one render; returns its index (see out() / result())."""
    tag = f"{len(jobs):04d}_{tag}"
    x = np.asarray(x, dtype=np.float32)
    sf.write(os.path.join(WORK, tag + "_in.wav"), x, fs, subtype="FLOAT")
    jobs.append((tag, [os.path.join(WORK, tag + "_in.wav"), os.path.join(WORK, tag + "_out.wav"), *par, *map(str, extra)]))
    return len(jobs) - 1


results = {}


def out(k):
    y, _ = sf.read(os.path.join(WORK, jobs[k][0] + "_out.wav"), dtype="float32", always_2d=True)
    return y


def inp(k):
    x, _ = sf.read(os.path.join(WORK, jobs[k][0] + "_in.wav"), dtype="float32", always_2d=True)
    return x


def result(k):
    return results.get(k, {})


def run_batch():
    path = os.path.join(WORK, "jobs.txt")
    with open(path, "w", encoding="utf-8") as f:
        for _, args in jobs:
            f.write("\t".join(args) + "\n")
    r = subprocess.run([HOST, PLUGIN, "--batch", path], capture_output=True, text=True, timeout=3600,
                       encoding="utf-8", errors="replace")
    k = -1
    for line in r.stdout.splitlines():
        if line.startswith("format:"):
            print(line, flush=True)
        if line.startswith("JOB "):
            k = int(line.split(":")[0][4:])
        elif line.startswith("RESULT ") and k >= 0:
            results[k] = dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)
        elif "NO SUCH PARAMETER" in line or "FAILED" in line:
            print("host:", line, flush=True)
    done = sum(1 for k in range(len(jobs)) if "latency" in results.get(k, {}))
    check(f"host rendered all {len(jobs)} jobs", r.returncode == 0 and done == len(jobs),
          f"{done} done, exit code {r.returncode}" + ("" if r.returncode == 0 else " | " + r.stdout[-400:] + r.stderr[-400:]))
    return done == len(jobs)


def run_single(args):
    r = subprocess.run([HOST, PLUGIN, *args], capture_output=True, text=True, timeout=600, encoding="utf-8", errors="replace")
    for line in r.stdout.splitlines():
        if line.startswith("RESULT "):
            return dict(kv.split("=", 1) for kv in line.split()[1:] if "=" in kv)
    return {}


# ------------------------------------------------------------------ signals and analysis
def sine(fs, f, seconds, amp):
    t = np.arange(int(round(fs * seconds))) / fs
    return amp * np.sin(2 * np.pi * f * t)


def noise(fs, seconds, rms, seed=1):
    return np.random.default_rng(seed).standard_normal(int(fs * seconds)) * rms


def amp_at(x, fs, f):
    """Amplitude of the component at f (whole Hz) over the last second."""
    seg = np.asarray(x[-fs:], dtype=np.float64)
    t = np.arange(fs) / fs
    return 2.0 * abs(np.mean(seg * np.exp(-2j * np.pi * f * t)))


def spectrum(x, fs):
    """Amplitude per 1 Hz bin over the last second."""
    return np.abs(np.fft.rfft(np.asarray(x[-fs:], dtype=np.float64))) / (fs / 2.0)


def rms(x):
    return float(np.sqrt(np.mean(np.asarray(x, dtype=np.float64) ** 2)))


def above(x, fs, f):
    """What is left of x above f (8th order high-pass)."""
    return sosfilt(butter(8, f, "highpass", fs=fs, output="sos"), np.asarray(x, dtype=np.float64))


# ------------------------------------------------------------------ the analogue curves (design section "EQ")
def analog_gain(b, i, cut, f):
    """Complex gain of the analogue prototype of position (b, i) at f (a boost of B dB: 1 / analog_gain(b, i, B, f))."""
    x = np.asarray(f, dtype=np.float64) / FREQS[b][i]
    if b == HIGH:
        G = 10.0 ** (-cut / 20.0)
        return (G * 1j * x + math.sqrt(G)) / (1j * x + math.sqrt(G))
    if b == LOW and i == 0:
        G = 10.0 ** (-cut / 20.0)
        return (1j * x + math.sqrt(G)) / (1j * x + 1.0 / math.sqrt(G))
    A, Q = 10.0 ** (-cut / 40.0), 0.7
    return (1 - x * x + 1j * x * A / Q) / (1 - x * x + 1j * x / (A * Q))


# ------------------------------------------------------------------ model of the signal path
def rbj(kind, f, fs, Q=0.70710678):
    w = 2 * np.pi * f / fs
    al, c = np.sin(w) / (2 * Q), np.cos(w)
    if kind == "hp":
        b = [(1 + c) / 2, -(1 + c), (1 + c) / 2]
    elif kind == "lp":
        b = [(1 - c) / 2, 1 - c, (1 - c) / 2]
    else:
        b = [al, 0.0, -al]
    a = [1 + al, -2 * c, 1 - al]
    return np.array(b) / a[0], np.array(a) / a[0]


def filt(kind, f, fs, x, Q=0.70710678):
    b, a = rbj(kind, f, fs, Q)
    return lfilter(b, a, x)


def boost_ba(b, i, boost, fs):
    """The boost: the cut of the same amount upside down (numerator and denominator swapped)."""
    num, den = eq_ba(b, i, boost, fs)
    return np.asarray(den) / num[0], np.asarray(num) / num[0]


def eq_ba(b, i, cut, fs):
    fc = FREQS[b][i]
    if b == HIGH or (b == LOW and i == 0):
        G = 10.0 ** (-cut / 20.0)
        low = b == LOW
        gs = 1.0 / G if low else G
        xn2 = (fs / (2 * fc)) ** 2
        t = math.tan(math.pi * fc / fs) * math.sqrt(gs * (xn2 - 1) / (xn2 + gs))
        gn = math.sqrt((gs * gs * xn2 + gs) / (xn2 + gs))
        k = G if low else 1.0
        return [k * (t + gn) / (t + 1), k * (t - gn) / (t + 1)], [1.0, (t - 1) / (t + 1)]
    A, Q = 10.0 ** (-cut / 40.0), 0.7
    w = 2 * np.pi * fc / fs
    al, c = np.sin(w) / (2 * Q), np.cos(w)
    a0 = 1 + al / A
    return [(1 + al * A) / a0, -2 * c / a0, (1 - al * A) / a0], [1.0, -2 * c / a0, (1 - al / A) / a0]


def follower(x, release, fs):
    g = math.exp(-1.0 / (release * fs))
    y = np.empty(len(x))
    e = 0.0
    for k, v in enumerate(np.abs(x)):
        e *= g
        if v > e:
            e = v
        y[k] = e
    return y


def onepole(x, tau, fs):
    a = 1 - math.exp(-1.0 / (tau * fs))
    return lfilter([a], [1, -(1 - a)], x)


def shaper(s, b, fsrc, fs):
    os_ = 2 if fs < 88200 else 1
    if os_ == 2:
        s = resample_poly(s, 2, 1)
    fs2 = fs * os_
    env = np.maximum(follower(s, 0.3, fs2), 1e-4)
    h = (C2[b] / 0.7597) * 2 * s * s / env
    if C3[b] != 0:
        h = h + (C3[b] / 0.9412) * (4 * s ** 3 - 3 * s * onepole(2 * s * s, 0.03, fs2)) / (env * env)
    h = filt("hp", 1.5 * fsrc, fs2, filt("hp", 1.5 * fsrc, fs2, h))
    return resample_poly(h, 1, 2) if os_ == 2 else h


def model(x, fs, low=None, mid=None, high=None, harm=1.0):
    """EQ + harmonics of a mono signal; returns (output, harmonics alone). A band: (position, cut[, boost])."""
    y = np.asarray(x, dtype=np.float64)
    hsum = np.zeros(len(y))
    for b, band in ((LOW, low), (MID, mid), (HIGH, high)):
        if band is None:
            continue
        i, cut = band[0], band[1]
        if len(band) > 2 and band[2] != 0 and cut == 0:
            y = lfilter(*boost_ba(b, i, band[2], fs), y)      # the boost alone: no harmonics
            continue
        if cut == 0:
            continue
        fc = FREQS[b][i]
        num, den = eq_ba(b, i, cut, fs)
        o = lfilter(num, den, y)
        d = y - o
        if b == HIGH:
            car = y
            for _ in range(2):
                car = filt("bp", fc / 2, fs, car, 1.0)
            for _ in range(2):
                car = filt("lp", 0.75 * fc, fs, car)
            env_c, env_d = follower(car, 0.05, fs), follower(d, 0.05, fs)
            s = onepole(np.minimum(HIGH_MAX_GAIN, env_d / np.maximum(env_c, 1e-6)), 0.03, fs) * car
            fsrc = fc / 2
        else:
            s = 1.25 * filt("lp", fc * math.sqrt(2), fs, filt("hp", fc / math.sqrt(2), fs, d))
            fsrc = fc
        hsum += shaper(s, b, fsrc, fs)
        y = o
        if len(band) > 2 and band[2] != 0:
            y = lfilter(*boost_ba(b, i, band[2], fs), y)      # after the cut; the harmonics come from the cut only
    return y + harm * hsum, hsum


# ====================================================================================================
print(f"Kanna measurements: {os.path.basename(PLUGIN)} in {os.path.basename(HOST)}", flush=True)

# ---------------------------------------------------------------- M1 no cut = the input, bit for bit
def m1():
    runs = []
    for fs in (44100, 48000, 96000, 192000):
        for name, x in (("noise", noise(fs, 0.5, 0.2)), ("sine", sine(fs, 997, 0.5, 0.5))):
            for dbl in PRECISIONS:
                runs.append((fs, name, dbl, render(f"m1_{fs}_{name}_{'d' if dbl else 'f'}", x, fs,
                                                   params(harm=200.0), ("--double",) if dbl else ())))
    def go():
        bad = [f"{fs} {name} {'double' if dbl else 'float'}" for fs, name, dbl, k in runs
               if not np.array_equal(inp(k), out(k)) or (dbl and result(k).get("double") != "1")]
        check("M1 no cut (Harmonics 200 %): output = input bit for bit from the first sample, "
              + ("float" if IS_AU else "float and double") + ", 44.1-192 kHz",
              not bad, ", ".join(bad) if bad else f"{len(runs)} renders")
        if IS_AU:
            print("       (64-bit processing is not offered through the Audio Unit host interface: those renders are skipped)", flush=True)
    analyses.append(go)


# ---------------------------------------------------------------- M2-M5 latency, curves
def m2_to_m5():
    N = 65536
    runs = []
    for fs in RATES:
        x = np.zeros(N)
        x[100] = 0.5
        for b, i in POSITIONS:
            for cut in (3.0, 6.0, 12.0):
                runs.append((fs, b, i, cut, render(f"m3_{fs}_{b}{i}_{int(cut)}", x, fs, band_params(b, i, cut, harm=0.0))))
    lat = [render(f"m2_{fs}", np.concatenate([np.zeros(1000), [0.5], np.zeros(3000)]), fs,
                  params(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0))) for fs in RATES]

    def go():
        ok = all(result(k).get("latency") == "0" and int(np.argmax(np.abs(out(k)[:, 0]))) == 1000
                 and float(np.max(np.abs(out(k)[:1000, 0]))) == 0.0 for k in lat)
        check("M2 latency: reported 0 samples, an impulse comes out at the sample it went in", ok,
              "reported " + "/".join(result(k).get("latency", "?") for k in lat))
        worst = {"bell": 0.0, "shelf": 0.0}
        worst_at = {"bell": "", "shelf": ""}
        ref_err = 0.0
        over = -200.0
        for fs, b, i, cut, k in runs:
            y = out(k)[:, 0].astype(np.float64)
            H = np.fft.rfft(y) / (0.5 * np.exp(-2j * np.pi * np.arange(N // 2 + 1) * 100 / N))
            f = np.arange(N // 2 + 1) * fs / N
            sel = (f >= 20) & (f <= 20000)
            got = 20 * np.log10(np.abs(H[sel]))
            want = 20 * np.log10(np.abs(analog_gain(b, i, cut, f[sel])))
            kind = "shelf" if (b == HIGH or (b == LOW and i == 0)) else "bell"
            e = float(np.max(np.abs(got - want)))
            if e > worst[kind]:
                worst[kind], worst_at[kind] = e, f"{pos_name(b, i)} -{cut:g} dB at {fs} Hz"
            over = max(over, float(np.max(20 * np.log10(np.abs(H[1:]) + 1e-30))))
            fc = FREQS[b][i]
            n = np.arange(N)
            at_fc = abs(np.sum(y * np.exp(-2j * np.pi * fc * (n - 100) / fs))) / 0.5
            ref_err = max(ref_err, abs(db(at_fc) - (-cut / 2 if kind == "shelf" else -cut)))
        check("M3 bells follow the analogue curve within 0.2 dB (20 Hz - 20 kHz, 3 / 6 / 12 dB, 3 rates)", worst["bell"] <= 0.2,
              f"worst {worst['bell']:.3f} dB: {worst_at['bell']}")
        check("M3 shelves follow the analogue curve within 0.5 dB", worst["shelf"] <= 0.5,
              f"worst {worst['shelf']:.3f} dB: {worst_at['shelf']}")
        check("M4 at the named frequency: bell = -cut, shelf = -cut / 2, within 0.1 dB", ref_err <= 0.1, f"worst {ref_err:.4f} dB")
        check("M5 cut only: no frequency is raised by more than 0.01 dB", over <= 0.01, f"highest gain {over:+.4f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M6 harmonics of the bells = the table
def tone_levels(k, fs, f, a, orders=(2, 3)):
    y = out(k)[:, 0]
    return [db(amp_at(y, fs, f * n) / a) for n in orders]


def m6_m10():
    a = 10 ** (-12 / 20)
    runs = []
    for fs in RATES:
        for b, i in BELLS:
            for cut in (1.0, 3.0, 6.0, 9.0, 12.0):
                fc = int(FREQS[b][i])
                runs.append((fs, b, i, cut, fc, render(f"m6_{fs}_{b}{i}_{int(cut)}", sine(fs, fc, 2.5, a), fs, band_params(b, i, cut))))
    low60 = [(fs, f, render(f"m10_{fs}_low60_{f}", sine(fs, f, 3.0, a), fs, band_params(LOW, 0, 12.0)))
             for fs in RATES for f in (30, 60)]

    def go():
        worst, worst_at, high_order = 0.0, "", -300.0
        print("   bells, tone at the centre, relative to the input tone (48 kHz):  cut | LOW 250 H2 H3 | MID 700 H2 H3 | expected LOW / MID")
        for cut in (1.0, 3.0, 6.0, 9.0, 12.0):
            row = []
            for b, i in ((LOW, 1), (MID, 1)):
                k = next(k for fs, bb, ii, c, fc, k in runs if fs == 48000 and (bb, ii, c) == (b, i, cut))
                row += tone_levels(k, 48000, int(FREQS[b][i]), a)
            r = 1 - 10 ** (-cut / 20)
            print(f"     -{cut:4.1f} dB | {row[0]:6.1f} {row[1]:6.1f} | {row[2]:6.1f} {row[3]:6.1f} | "
                  f"{db(C2[LOW] * r):6.1f} {db(C3[LOW] * r):6.1f} / {db(C2[MID] * r):6.1f} {db(C3[MID] * r):6.1f}")
        for fs, b, i, cut, fc, k in runs:
            r = 1 - 10 ** (-cut / 20)
            h2, h3 = tone_levels(k, fs, fc, a)
            for got, want, n in ((h2, db(C2[b] * r), 2), (h3, db(C3[b] * r), 3)):
                if abs(got - want) > worst:
                    worst, worst_at = abs(got - want), f"{pos_name(b, i)} -{cut:g} dB H{n} at {fs} Hz: {got:.2f}, expected {want:.2f}"
            sp = spectrum(out(k)[:, 0], fs)
            sp[[0, fc, 2 * fc, 3 * fc]] = 0.0
            high_order = max(high_order, db(np.max(sp) / a))
        check("M6 bells: 2nd and 3rd harmonic = c2, c3 x the removed part, within 1 dB of the table (1 / 3 / 6 / 9 / 12 dB)",
              worst <= 1.0, f"worst {worst:.2f} dB: {worst_at}")
        check("M10 bells: everything else (4th and higher, anything not harmonic) at least 60 dB under the tone",
              high_order <= -60.0, f"strongest {high_order:.1f} dB")
        w60 = -300.0
        for fs, f, k in low60:
            sp = spectrum(out(k)[:, 0], fs)
            sp[[0, f, 2 * f, 3 * f]] = 0.0
            w60 = max(w60, db(np.max(sp) / a))
        check("M10 LOW 60 (30 and 60 Hz tones, 12 dB): everything else at least 55 dB under the tone", w60 <= -55.0, f"strongest {w60:.1f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M6b / M7 / M13b against the model
def m_model():
    a = 10 ** (-12 / 20)
    off = []       # bells, off centre
    for fs in RATES:
        for b, i in BELLS:
            for ratio in (0.75, 1.3):
                f = int(round(FREQS[b][i] * ratio))
                x = sine(fs, f, 2.5, a)
                off.append((fs, b, i, f, x, render(f"m6b_{fs}_{b}{i}_{f}", x, fs, band_params(b, i, 6.0))))
    low60 = []
    for fs in RATES:
        for f in (30, 45, 60, 90):
            for cut in (3.0, 6.0, 12.0):
                x = sine(fs, f, 3.0, a)
                low60.append((fs, f, cut, x, render(f"m7_{fs}_low60_{f}_{int(cut)}", x, fs, band_params(LOW, 0, cut))))
    high = []
    for fs in RATES:
        for i in (0, 1):
            fc = int(FREQS[HIGH][i])
            for cut in (3.0, 6.0, 12.0):
                x = sine(fs, fc // 2, 2.5, a) + sine(fs, int(1.2 * fc), 2.5, a)
                high.append((fs, i, cut, fc, x, render(f"m7_{fs}_high{i}_{int(cut)}", x, fs, band_params(HIGH, i, cut))))
    chord = []
    a18 = 10 ** (-18 / 20)
    for fs in RATES:
        for f1, f2 in ((400, 1300), (500, 1300)):
            x = sine(fs, f1, 2.5, a18) + sine(fs, f2, 2.5, a18)
            chord.append((fs, f1, f2, x, render(f"m13b_{fs}_{f1}_{f2}", x, fs, band_params(MID, 1, 6.0))))

    def go():
        worst, worst_at, order_ok = 0.0, "", True
        for fs, b, i, f, x, k in off:
            y = out(k)[:, 0]
            ref, _ = model(x, fs, **{("low", "mid", "high")[b]: (i, 6.0)})
            lv = [db(amp_at(y, fs, f * n) / a) for n in (2, 3)]
            for n in (2, 3):
                e = abs(lv[n - 2] - db(amp_at(ref, fs, f * n) / a))
                if e > worst:
                    worst, worst_at = e, f"{pos_name(b, i)} tone {f} Hz H{n} at {fs} Hz"
            order_ok = order_ok and lv[0] >= lv[1]
        check("M6b bells, tone at 0.75x and 1.3x the centre (6 dB): 2nd and 3rd within 1.5 dB of the model", worst <= 1.5,
              f"worst {worst:.2f} dB: {worst_at}")
        check("M6b ... and the 2nd harmonic is the stronger one", order_ok)

        worst, worst_at, order_ok = 0.0, "", True
        print("   LOW 60 (shelf), relative to the input tone (48 kHz):  tone, cut | H2 H3 | model H2 H3")
        for fs, f, cut, x, k in low60:
            y = out(k)[:, 0]
            ref, _ = model(x, fs, low=(0, cut))
            lv = [db(amp_at(y, fs, f * n) / a) for n in (2, 3)]
            mv = [db(amp_at(ref, fs, f * n) / a) for n in (2, 3)]
            if fs == 48000:
                print(f"     {f:3d} Hz -{cut:4.1f} dB | {lv[0]:6.1f} {lv[1]:6.1f} | {mv[0]:6.1f} {mv[1]:6.1f}")
            for n in (0, 1):
                if abs(lv[n] - mv[n]) > worst:
                    worst, worst_at = abs(lv[n] - mv[n]), f"{f} Hz -{cut:g} dB H{n + 2} at {fs} Hz"
            order_ok = order_ok and lv[0] >= lv[1]
        check("M7 LOW 60, tones at 30 / 45 / 60 / 90 Hz, 3 / 6 / 12 dB: 2nd and 3rd within 1.5 dB of the model", worst <= 1.5,
              f"worst {worst:.2f} dB: {worst_at}")
        check("M7 ... and the 2nd harmonic is the stronger one at all four", order_ok)

        worst, worst_at, third = 0.0, "", -300.0
        print("   HIGH (carrier at half the corner + a tone at 1.2x the corner), relative to one input tone (48 kHz):  position, cut | H2 of the carrier | model")
        for fs, i, cut, fc, x, k in high:
            y = out(k)[:, 0]
            ref, _ = model(x, fs, high=(i, cut))
            # the 2nd harmonic of the carrier lands on the corner frequency, where the input has nothing
            got, want = db(amp_at(y, fs, fc) / a), db(amp_at(ref, fs, fc) / a)
            if fs == 48000:
                print(f"     {pos_name(HIGH, i):9s} -{cut:4.1f} dB | {got:6.1f} | {want:6.1f}")
            if abs(got - want) > worst:
                worst, worst_at = abs(got - want), f"{pos_name(HIGH, i)} -{cut:g} dB at {fs} Hz: {got:.2f}, model {want:.2f}"
            third = max(third, db(amp_at(y, fs, 3 * fc // 2) / a))
        check("M7 HIGH 5k / 10k, 3 / 6 / 12 dB: 2nd harmonic of the carrier within 1.5 dB of the model", worst <= 1.5,
              f"worst {worst:.2f} dB: {worst_at}")
        check("M7 HIGH makes no 3rd harmonic (1.5x the corner at least 70 dB under the tone)", third <= -70.0, f"strongest {third:.1f} dB")

        worst, worst_at, diff_ok = 0.0, "", True
        for fs, f1, f2, x, k in chord:
            y = out(k)[:, 0]
            ref, _ = model(x, fs, mid=(1, 6.0))
            lv = {}
            for name, f in (("difference", f2 - f1), ("sum", f1 + f2)):
                got, want = db(amp_at(y, fs, f) / a18), db(amp_at(ref, fs, f) / a18)
                lv[name] = got
                if abs(got - want) > worst:
                    worst, worst_at = abs(got - want), f"{f1}+{f2} Hz {name} tone at {fs} Hz: {got:.2f}, model {want:.2f}"
            diff_ok = diff_ok and lv["difference"] <= lv["sum"]
            if fs == 48000:
                print(f"   MID 700 -6 dB, {f1} + {f2} Hz: difference tone ({f2 - f1} Hz) {lv['difference']:.1f} dB, "
                      f"sum tone {lv['sum']:.1f} dB relative to each tone (a difference tone above the high-pass is not removed)")
        check("M13b two tones far apart (400 + 1300, 500 + 1300 Hz, MID 700): sum and difference tone within 1.5 dB of the model",
              worst <= 1.5, f"worst {worst:.2f} dB: {worst_at}")
        check("M13b ... and the difference tone is not stronger than the sum tone", diff_ok)
    analyses.append(go)


# ---------------------------------------------------------------- M8 more cut = more harmonics
def m8():
    a = 10 ** (-12 / 20)
    runs = []
    for fs in RATES:
        for b, i in POSITIONS:
            fc = int(FREQS[b][i])
            x = sine(fs, fc // 2, 2.5, a) + sine(fs, int(1.2 * fc), 2.5, a) if b == HIGH else sine(fs, fc, 2.5, a)
            f0 = fc // 2 if b == HIGH else fc
            for cut in range(0, 13):
                runs.append((fs, b, i, cut, f0, render(f"m8_{fs}_{b}{i}_{cut}", x, fs, band_params(b, i, float(cut)))))

    def go():
        bad, zero_bad = [], []
        table = {}
        smallest = 300.0
        for fs in RATES:
            for b, i in POSITIONS:
                rows = sorted((cut, k, f0) for f, bb, ii, cut, f0, k in runs if (f, bb, ii) == (fs, b, i))
                orders = (2,) if b == HIGH else (2, 3)
                lv = np.array([[amp_at(out(k)[:, 0], fs, f0 * n) / a for n in orders] for cut, k, f0 in rows])
                k0 = rows[0][1]
                if np.array_equal(inp(k0), out(k0)):
                    lv[0] = 0.0          # the output is the input: no harmonics at all
                else:
                    zero_bad.append(f"{pos_name(b, i)} at {fs} Hz")
                if fs == 48000:
                    table[(b, i)] = lv
                # "grow" = by more than 0.1 dB a step (the smallest step a bell should make is 11 -> 12 dB:
                # 1 - 10^(-cut/20) goes 0.718 -> 0.749, +0.37 dB)
                with np.errstate(divide="ignore", invalid="ignore"):
                    steps = 20.0 * np.log10(lv[2:] / lv[1:-1])
                if np.any(lv[1:] <= 0.0) or not np.all(steps > 0.1):
                    bad.append(f"{pos_name(b, i)} at {fs} Hz")
                else:
                    smallest = min(smallest, float(np.min(steps)))
        print("   harmonics against the cut, relative to the input tone, dB (48 kHz; '-' = exactly none)")
        print("     cut  | " + " | ".join(f"{pos_name(b, i):>13s}" for b, i in POSITIONS))
        print("          | " + " | ".join("    H2     H3" if b != HIGH else "    H2       " for b, i in POSITIONS))
        for cut in range(0, 13):
            cells = []
            for b, i in POSITIONS:
                v = table[(b, i)][cut]
                txt = [f"{db(x):6.1f}" if x > 0 else "     -" for x in v]
                cells.append(" ".join(txt) + ("       " if b == HIGH else ""))
            print(f"     {-cut:3d}  | " + " | ".join(cells))
        check("M8 every position: the harmonics grow with every 1 dB step of the cut from 1 to 12 dB (by more than 0.1 dB)", not bad,
              ", ".join(bad) if bad else f"smallest step {smallest:+.2f} dB")
        check("M8 ... and at 0 dB there are exactly none (output = input)", not zero_bad, ", ".join(zero_bad))
    analyses.append(go)


# ---------------------------------------------------------------- M8b HIGH with broadband material and with a tone below the corner
# HIGH brings the octave below the corner up to the level of what the shelf removed (at most HIGH_MAX_GAIN times
# that octave's own level). These are the numbers the README quotes: on pink noise the harmonics grow with every
# step of the cut as much as what the shelf removed grows; white noise, which has more top than that, reaches the
# limit at 5k; and a tone below the corner, which the first-order shelf also takes a little off, gets a 2nd harmonic.
def m8b():
    fs = 48000
    n = 4 * fs
    sp = np.fft.rfft(np.random.default_rng(41).standard_normal(n))
    sp[1:] /= np.sqrt(np.fft.rfftfreq(n, 1.0 / fs)[1:])
    sp[0] = 0.0
    pink = np.fft.irfft(sp, n)
    pink *= 0.1 / rms(pink)                     # -20 dBFS RMS
    white = noise(fs, 4.0, 1.0, seed=41)
    white *= 0.1 / rms(white)
    cuts = (1.0, 3.0, 6.0, 9.0, 12.0)
    runs = [(name, i, cut, render(f"m8b_{name}_{i}_{int(cut)}_0", x, fs, band_params(HIGH, i, cut, harm=0.0)),
             render(f"m8b_{name}_{i}_{int(cut)}_200", x, fs, band_params(HIGH, i, cut, harm=200.0)))
            for name, x in (("pink", pink), ("white", white)) for i in (0, 1) for cut in cuts]
    tone_cuts = (1.0, 3.0, 6.0, 12.0)
    tone = [(cut, render(f"m8b_tone_{int(cut)}", sine(fs, 5000, 2.0, 0.25), fs, band_params(HIGH, 1, cut))) for cut in tone_cuts]

    def levels(name, i):
        """The harmonics alone at 100 % = (render at 200 % - render at 0 %) / 2, and what the shelf removed = input -
        render at 0 %, relative to the input (0.1 RMS) over the last two seconds, dB, at each cut. Printed as two rows."""
        sel = [(k0, k2) for nm, ii, cut, k0, k2 in runs if (nm, ii) == (name, i)]
        lv = [db(rms((out(k2)[2 * fs:, 0].astype(np.float64) - out(k0)[2 * fs:, 0]) / 2.0) / 0.1) for k0, k2 in sel]
        rm = [db(rms(inp(k0)[2 * fs:, 0].astype(np.float64) - out(k0)[2 * fs:, 0]) / 0.1) for k0, k2 in sel]
        print(f"     {pos_name(HIGH, i):9s} harmonics " + " ".join(f"{v:6.1f}" for v in lv) + f" | {lv[-1] - lv[2]:+5.2f}")
        print(f"     {'':9s} removed   " + " ".join(f"{v:6.1f}" for v in rm) + f" | {rm[-1] - rm[2]:+5.2f}")
        return lv, rm

    def go():
        print("   HIGH with pink noise (-20 dBFS RMS, 48 kHz), relative to the input, dB: the added harmonics and what the shelf removed")
        print("     cut                 " + " ".join(f"{c:6.0f}" for c in cuts) + " | 6 -> 12 dB")
        bad, short = [], []
        for i in (0, 1):
            lv, rm = levels("pink", i)
            off = [(b - a) - (d - c) for a, b, c, d in zip(lv, lv[1:], rm, rm[1:])]
            if any(b <= a for a, b in zip(lv, lv[1:])) or any(abs(x) > 0.5 for x in off):
                bad.append(f"{pos_name(HIGH, i)}: steps " + " / ".join(f"{b - a:+.2f}" for a, b in zip(lv, lv[1:]))
                           + " dB, against what was removed " + " / ".join(f"{x:+.2f}" for x in off) + " dB")
            if lv[-1] - lv[2] < 3.0:
                short.append(f"{pos_name(HIGH, i)} {lv[-1] - lv[2]:+.2f} dB")
        check("M8b HIGH 5k / 10k, pink noise, 1 -> 3 -> 6 -> 9 -> 12 dB: the harmonics grow at every step, as much as what the shelf "
              "removed grows (within 0.5 dB)", not bad, "; ".join(bad))
        r6, r12 = 1 - 10 ** (-6 / 20), 1 - 10 ** (-12 / 20)
        check(f"M8b ... and from 6 to 12 dB by at least 3 dB (1 - 10^(-cut/20) goes {r6:.3f} -> {r12:.3f}: {db(r12 / r6):+.1f} dB)",
              not short, ", ".join(short))
        print(f"   the same with white noise (more top than pink noise; not checked): where what the shelf removed outgrows "
              f"{HIGH_MAX_GAIN:g} times the octave below the corner, the harmonics grow less than it")
        for i in (0, 1):
            levels("white", i)
        print("   a 5 kHz tone alone (-12 dBFS) through HIGH 10k, relative to the tone going in:  cut | 5 kHz | 10 kHz")
        h = []
        for cut, k in tone:
            y = out(k)[:, 0]
            h.append(amp_at(y, fs, 10000))
            print(f"     -{cut:4.1f} dB | {db(amp_at(y, fs, 5000) / 0.25):6.2f} | {db(h[-1] / 0.25):6.1f}")
        check("M8b ... the tone's 2nd harmonic grows with the cut (the shelf takes more of the tone)",
              all(b > a for a, b in zip(h, h[1:])))
    analyses.append(go)


# ---------------------------------------------------------------- M9 level independent, M15 Harmonics knob
def m9_m15():
    fs = 48000
    lv = [(L, render(f"m9_{-L}", sine(fs, 700, 2.5, 10 ** (L / 20)), fs, band_params(MID, 1, 6.0))) for L in (-6, -24, -48)]
    hm = [(h, render(f"m15_{int(h)}", sine(fs, 700, 2.5, 0.25), fs, band_params(MID, 1, 6.0, harm=h))) for h in (50.0, 100.0, 200.0, 0.0)]

    def go():
        v = np.array([tone_levels(k, fs, 700, 10 ** (L / 20)) for L, k in lv])
        spread = float(np.max(np.max(v, axis=0) - np.min(v, axis=0)))
        check("M9 the same harmonic ratios at -6, -24 and -48 dBFS (MID 700, 6 dB): within 0.5 dB", spread <= 0.5,
              "H2 " + " / ".join(f"{x:.2f}" for x in v[:, 0]) + " dB, H3 " + " / ".join(f"{x:.2f}" for x in v[:, 1]) + " dB")
        h2 = {h: db(amp_at(out(k)[:, 0], fs, 1400) / 0.25) for h, k in hm}
        check("M15 Harmonics 50 % = -6 dB, 200 % = +6 dB against 100 %, within 0.3 dB",
              abs(h2[50.0] - h2[100.0] + 6.02) <= 0.3 and abs(h2[200.0] - h2[100.0] - 6.02) <= 0.3,
              f"{h2[50.0] - h2[100.0]:+.2f} / {h2[200.0] - h2[100.0]:+.2f} dB")
        check("M15 Harmonics 0 % = the cut alone (2nd harmonic at least 120 dB under the tone)", h2[0.0] <= -120.0, f"{h2[0.0]:.1f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M11 the harmonics do not change the curve
def m11():
    tones = (60, 125, 250, 350, 500, 700, 1000, 1400, 2500, 5000, 10000)
    runs = []
    for fs in RATES:
        x = np.concatenate([sine(fs, f, 1.0, 10 ** (-12 / 20)) for f in tones])
        par = dict(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0))
        runs.append((fs, render(f"m11_{fs}_0", x, fs, params(harm=0.0, **par)), render(f"m11_{fs}_100", x, fs, params(harm=100.0, **par))))

    def go():
        worst = 0.0
        for fs, k0, k1 in runs:
            for n, f in enumerate(tones):
                seg0, seg1 = out(k0)[n * fs:(n + 1) * fs, 0], out(k1)[n * fs:(n + 1) * fs, 0]
                half = fs // 2          # whole cycles of every tone
                t = np.arange(half) / fs
                a0 = abs(np.mean(seg0[half:] * np.exp(-2j * np.pi * f * t)))
                a1 = abs(np.mean(seg1[half:] * np.exp(-2j * np.pi * f * t)))
                worst = max(worst, abs(db(a1 / a0)))
        check("M11 response to the tone itself is the same with Harmonics at 0 % and 100 % (11 tones, all bands at 6 dB): within 0.1 dB",
              worst <= 0.1, f"worst {worst:.4f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M12 aliasing
def m12():
    fs = 44100
    a = 10 ** (-12 / 20)
    runs = [(f1, f2, render(f"m12_{f1}_{f2}", sine(fs, f1, 2.5, a) + sine(fs, f2, 2.5, a), fs, band_params(HIGH, 1, 12.0)))
            for f1, f2 in ((5000, 12000), (11500, 12000))]

    def go():
        low, top = -300.0, -300.0
        for f1, f2, k in runs:
            sp = spectrum(out(k)[:, 0], fs)
            legit = {abs(m * f1 + n * f2) for m in range(-3, 4) for n in range(-3, 4) if abs(m) + abs(n) <= 3}
            for f in legit:
                if f <= fs // 2:
                    sp[max(0, f - 1):f + 2] = 0.0
            low = max(low, db(np.max(sp[:19000])))
            top = max(top, db(np.max(sp[19000:])))
        check("M12 aliasing at 44.1 kHz (HIGH 10k, 12 dB; 5 k + 12 k and 11.5 k + 12 k): nothing folded back below 19 kHz above -90 dBFS",
              low <= -90.0, f"strongest {low:.1f} dBFS")
        check("M12 ... and between 19 and 22.05 kHz nothing above -70 dBFS", top <= -70.0, f"strongest {top:.1f} dBFS")
    analyses.append(go)


# ---------------------------------------------------------------- M13 difference tone, M14 hiss
def m13_m14():
    a = 10 ** (-18 / 20)
    d = [(fs, render(f"m13_{fs}", sine(fs, 220, 2.5, a) + sine(fs, 277, 2.5, a), fs, band_params(LOW, 1, 6.0))) for fs in RATES]
    hiss = []
    for fs in RATES:
        x = sosfilt(butter(16, 10500, "highpass", fs=fs, output="sos"), noise(fs, 3.0, 0.3, seed=5))
        x *= 0.1 / rms(x)
        hiss.append((fs, render(f"m14_{fs}_0", x, fs, band_params(HIGH, 1, 12.0, harm=0.0)),
                     render(f"m14_{fs}_100", x, fs, band_params(HIGH, 1, 12.0, harm=100.0))))

    def go():
        w = max(db(amp_at(out(k)[:, 0], fs, 57)) for fs, k in d)
        check("M13 220 + 277 Hz (-18 dBFS each, LOW 250 at 6 dB): the 57 Hz difference tone stays under -90 dBFS", w <= -90.0, f"{w:.1f} dBFS")
        w = -300.0
        for fs, k0, k1 in hiss:
            x = inp(k0)[fs:, 0]
            w = max(w, db(rms(out(k1)[fs:, 0].astype(np.float64) - out(k0)[fs:, 0]) / rms(x)))
        check("M14 hiss alone (noise above 10 kHz, HIGH 10k at 12 dB): what the harmonics add is at least 60 dB under the input", w <= -60.0,
              f"{w:.1f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M17 frequency switch, M18 zipper, M20 / M20b bypass, M21 back to no cut
def m17_m18_m20_m21():
    sw = []
    for fs in RATES:
        for f in (100, 300):
            x = sine(fs, f, 3.0, 0.25)
            k = render(f"m17_{fs}_{f}", x, fs, band_params(LOW, 0, 12.0, harm=0.0),
                       ("--change", 1.0, "Low Freq=@0.5", "--change", 1.5, "Low Freq=@1", "--change", 2.0, "Low Freq=@0"))
            sw.append((fs, f, k))
    zip_ = [(fs, render(f"m18_{fs}", sine(fs, 1000, 2.0, 0.25), fs, band_params(MID, 2, 0.0, harm=0.0),
                        ("--block", 64, "--ramp", "Mid Cut Amount", 0, 1, 1.0, 1.05))) for fs in RATES]
    byp = [(fs, render(f"m20_{fs}", sine(fs, 300, 2.0, 0.25), fs, params(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0)),
                       ("--change", 1.0, "Bypass=@1"))) for fs in RATES]
    # the same switch made by the host's own bypass (processBlockBypassed): JUCE's VST3 hosting sets the bypass
    # parameter, its Audio Unit hosting the Audio Unit's bypass property, on which JUCE's wrapper also calls reset()
    host_byp = [(fs, render(f"m20b_{fs}", sine(fs, 300, 2.0, 0.25), fs, params(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0)),
                            ("--host-bypass", 1.0))) for fs in RATES]
    back = []
    for fs in RATES:
        x = noise(fs, 2.0, 0.1, seed=3)
        back.append((fs, render(f"m21_{fs}", x, fs, params(low=(0, 6.0), mid=(1, 6.0), high=(1, 6.0), harm=200.0),
                                ("--change", 1.0, "Low Cut Amount=@0", "--change", 1.0, "Mid Cut Amount=@0", "--change", 1.0, "High Cut Amount=@0"))))

    def go():
        w, moved = -300.0, True
        for fs, f, k in sw:
            y = out(k)[:, 0]
            w = max(w, db(rms(above(y, fs, 3000)[int(0.5 * fs):]) / rms(y)))
            lv = [db(rms(y[int(t * fs):int((t + 0.4) * fs)]) / (0.25 / math.sqrt(2))) for t in (0.5, 1.1, 1.6, 2.1)]
            want = [db(abs(analog_gain(LOW, i, 12.0, f))) for i in (0, 1, 2, 0)]
            moved = moved and all(abs(g - x) < 0.5 for g, x in zip(lv, want))
        check("M17 switching LOW 60 -> 250 -> 400 -> 60 under a 100 / 300 Hz tone (12 dB): energy above 3 kHz under -90 dB", w <= -90.0, f"{w:.1f} dB")
        check("M17 ... and each position's cut is in effect after the switch", moved)
        w = -300.0
        for fs, k in zip_:
            y = out(k)[int(0.9 * fs):int(1.3 * fs), 0].astype(np.float64)
            sp = np.abs(np.fft.rfft(y * np.hanning(len(y))))
            f = np.arange(len(sp)) * fs / len(y)
            w = max(w, db(np.max(sp[np.abs(f - 1000) > 2000]) / np.max(sp)))
            tail = out(k)[-fs // 2:, 0].astype(np.float64)
            end = db(2 * abs(np.mean(tail * np.exp(-2j * np.pi * 1000 * np.arange(len(tail)) / fs))) / 0.25)
            w = max(w, -300.0 if abs(end - db(abs(analog_gain(MID, 2, 12.0, 1000.0)))) < 0.3 else 0.0)
        check("M18 MID 1.2k cut automated 0 -> 12 dB in 50 ms under a 1 kHz tone: no zipper sidebands (beyond 2 kHz from the tone) above -80 dB",
              w <= -80.0, f"{w:.1f} dB")
        same, click = True, -300.0
        for fs, k in byp:
            x, y = inp(k)[:, 0], out(k)[:, 0]
            same = same and np.array_equal(x[int(1.05 * fs):], y[int(1.05 * fs):]) and not np.array_equal(x[:fs], y[:fs])
            click = max(click, db(rms(above(y, fs, 3000)[int(0.5 * fs):]) / rms(y)))
        check("M20 Bypass: 50 ms after switching it on the output is the input bit for bit", same)
        check("M20 ... and the switch makes no click (energy above 3 kHz under -80 dB, 300 Hz tone)", click <= -80.0, f"{click:.1f} dB")
        same, click = True, -300.0
        for fs, k in host_byp:
            x, y = inp(k)[:, 0], out(k)[:, 0]
            same = same and np.array_equal(x[int(1.05 * fs):], y[int(1.05 * fs):]) and not np.array_equal(x[:fs], y[:fs])
            click = max(click, db(rms(above(y, fs, 3000)[int(0.5 * fs):]) / rms(y)))
        check("M20b the host's own bypass (processBlockBypassed): 50 ms after switching it on the output is the input bit for bit", same)
        check("M20b ... and no click (energy above 3 kHz under -80 dB, 300 Hz tone)", click <= -80.0, f"{click:.1f} dB")
        same = all(np.array_equal(inp(k)[int(1.3 * fs):], out(k)[int(1.3 * fs):]) and not np.array_equal(inp(k)[:fs], out(k)[:fs]) for fs, k in back)
        check("M21 all cuts back to 0 (Harmonics 200 %): 300 ms later the output is the input bit for bit", same)
    analyses.append(go)


# ---------------------------------------------------------------- M19 Output, M22 float / double, M23 block sizes, M26 state, M27 stereo
def m19_to_m27():
    fs = 48000
    outp = [(g, render(f"m19_{int(g)}", sine(fs, 1000, 1.0, 0.1), fs, params(output=g))) for g in (-12.0, 0.0, 12.0)]
    cut_all = dict(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0))
    prec = []
    for r in RATES:
        x = noise(r, 2.0, 0.1, seed=11)
        if not IS_AU:
            prec.append((r, render(f"m22_{r}_f", x, r, params(**cut_all)), render(f"m22_{r}_d", x, r, params(**cut_all), ("--double",))))
    x = noise(fs, 2.0, 0.1, seed=12)
    blocks = [(n, render(f"m23_{n}", x, fs, params(**cut_all), ("--block", n))) for n in (512, 1, 17, 4096)]
    blocks.append(("random 1-512", render("m23_random", x, fs, params(**cut_all), ("--block", 512, "--random"))))
    state = render("m26", noise(fs, 0.2, 0.1), fs,
                   ["Low Freq=@1", "Low Cut Amount=@0.3", "Mid Freq=@0.5", "Mid Cut Amount=@0.71", "High Freq=@0", "High Cut Amount=@0.44",
                    "Harmonics=@0.37", "Output=@0.61", "Bypass=@1", "Low Boost Amount=@0.8", "Mid Boost Amount=@0.35",
                    "High Boost Amount=@0.62"], ("--state",))
    # a session saved with Kanna 1.0.0 (its VST3, through this host: tests/data, LOW 400 -3.3, MID 700 -7.7, HIGH 5k -11,
    # Harmonics 137 %, Output -4.5 dB), loaded into an instance whose boosts are up; and the same nine set by hand
    if not IS_AU:
        x26 = noise(fs, 1.0, 0.1, seed=26)
        old_load = render("m26b_load", x26, fs, ["Low Boost Amount=@1", "Mid Boost Amount=@0.5", "High Boost Amount=@0.25"],
                          ("--load-state", FIXTURE_100))
        old_set = render("m26b_set", x26, fs, ["Low Freq=@1", "Low Cut Amount=3.3", "Mid Freq=@0.5", "Mid Cut Amount=7.7", "High Freq=@0",
                                               "High Cut Amount=11", "Harmonics=137", "Output=-4.5", "Bypass=@0"])
    lr = np.stack([sine(fs, 700, 2.0, 0.25), np.zeros(2 * fs)], axis=1)
    k_lr = render("m27_lr", lr, fs, band_params(MID, 1, 6.0))
    two = np.stack([sine(fs, 700, 2.0, 0.25), sine(fs, 250, 2.0, 0.2)], axis=1)
    par0 = params(harm=0.0, **cut_all)
    k_two = render("m27_two", two, fs, par0)
    k_l = render("m27_l", two[:, 0], fs, par0)
    k_r = render("m27_r", two[:, 1], fs, par0)
    same = np.stack([x, x], axis=1)
    k_st = render("m27_same", same, fs, params(**cut_all))
    k_mono = render("m27_mono", x, fs, params(**cut_all))

    def go():
        e = max(abs(db(amp_at(out(k)[:, 0], fs, 1000) / 0.1) - g) for g, k in outp)
        check("M19 Output -12 / 0 / +12 dB within 0.05 dB", e <= 0.05, f"worst {e:.4f} dB")
        if IS_AU:
            print("[skip] M22 32-bit against 64-bit processing (not offered through the Audio Unit host interface)", flush=True)
        else:
            w = max(db(np.max(np.abs(out(a).astype(np.float64) - out(b)))) for r, a, b in prec)
            ok = all(result(b).get("double") == "1" for r, a, b in prec)
            check("M22 32-bit and 64-bit processing give the same output (difference under -120 dBFS)", w <= -120.0 and ok, f"{w:.1f} dBFS")
        ref = out(blocks[0][1]).astype(np.float64)
        w = max(db(np.max(np.abs(out(k) - ref))) for n, k in blocks[1:])
        check("M23 host block sizes 1 / 17 / 4096 / random against 512: difference under -120 dBFS", w <= -120.0, f"{w:.1f} dBFS")
        r = result(state)
        check("M26 state: saved and loaded into a new instance, all parameters come back (boosts included)",
              r.get("statemism") == "0" and r.get("nparams") == "12", f"{r.get('nparams')} parameters, {r.get('statemism')} mismatches")
        old = "Low_Freq|Low_Cut_Amount|Mid_Freq|Mid_Cut_Amount|High_Freq|High_Cut_Amount|Harmonics|Output|Bypass".split("|")
        new = "Low_Boost_Amount|Mid_Boost_Amount|High_Boost_Amount".split("|")
        got = r.get("names", "").rstrip("|").split("|")
        if IS_AU:       # an Audio Unit lists its parameters by version hint (1.0's first), each group in an order of its own
            check("M26 parameter names as the host sees them: the nine of 1.0 first, the three boosts last (Audio Unit: any order within each)",
                  sorted(got[:9]) == sorted(old) and sorted(got[9:]) == sorted(new), "|".join(got))
        else:
            check("M26 parameter names as the host sees them, in the order they were declared: the nine of 1.0, then the three boosts",
                  got == old + new, "|".join(got))
        if IS_AU:
            print("[skip] M26b a session saved by Kanna 1.0.0 (the saved state in tests/data is the VST3's)", flush=True)
        else:
            v = result(old_load).get("values", "").rstrip("|").split("|")
            want_v = "400_Hz|-3.3_dB|700_Hz|-7.7_dB|5_kHz|-11.0_dB|137_%|-4.5_dB|Off|0.0_dB|0.0_dB|0.0_dB".split("|")
            check("M26b a session saved by Kanna 1.0.0, loaded into an instance whose boosts were up: the nine as saved, every boost 0 dB",
                  v == want_v, "|".join(v))
            check("M26b ... and it renders bit for bit as the same nine set by hand", np.array_equal(out(old_load), out(old_set)))
        # no presets: the one program a host can list (an Audio Unit as a factory preset; JUCE's Audio Unit wrapper
        # would name an empty one "Untitled") is called None
        check("M26 presets the plug-in reports to the host: one, named None" + (" (Audio Unit factory presets)" if IS_AU else " (VST3 program list)"),
              r.get("programs") == "1:None", r.get("programs", "?"))
        check("M2 tail length reported to the host: 0.05 s", r.get("tail") == "0.05" or r.get("tail") == "0.050", r.get("tail", "?"))
        silent = db(np.max(np.abs(out(k_lr)[:, 1])))
        check("M27 a tone on the left only: the right output stays silent", silent <= -140.0, f"{silent:.1f} dBFS")
        w = max(db(np.max(np.abs(out(k_two)[:, 0] - out(k_l)[:, 0]))), db(np.max(np.abs(out(k_two)[:, 1] - out(k_r)[:, 0]))))
        check("M27 different signals left and right = each processed alone (no crosstalk in the EQ)", w <= -120.0, f"{w:.1f} dBFS")
        w = max(db(np.max(np.abs(out(k_st)[:, c] - out(k_mono)[:, 0]))) for c in (0, 1))
        check("M27 mono bus = one channel of the same signal in stereo", w <= -120.0, f"{w:.1f} dBFS")
    analyses.append(go)


# ---------------------------------------------------------------- M24 / M25 silence, extremes, DC
def m24_m25():
    deep = params(low=(0, 12.0), mid=(2, 12.0), high=(0, 12.0), harm=200.0)
    runs = {}
    for fs in RATES:
        rng = np.random.default_rng(21)
        full = rng.uniform(-1.0, 1.0, fs)
        bad = noise(fs, 2.0, 0.1, seed=22).astype(np.float32)
        bad[fs // 2] = np.nan
        bad[fs // 2 + 7] = np.inf
        bad[fs // 2 + 9] = -np.inf
        bad[fs // 2 + 30] = 1.0e30
        runs[fs] = dict(
            silence=render(f"m24_{fs}_silence", np.zeros(fs), fs, deep),
            loud=render(f"m24_{fs}_loud", np.concatenate([full, np.zeros(fs)]), fs, deep),
            dc=render(f"m24_{fs}_dc", np.full(2 * fs, 0.5), fs, deep),
            bad=render(f"m24_{fs}_nan", bad, fs, deep),
            burst=render(f"m25_{fs}", np.concatenate([sine(fs, 60, 1.0, 0.5), np.zeros(fs)]), fs, band_params(LOW, 0, 12.0)),
            burst0=render(f"m25_{fs}_0", np.concatenate([sine(fs, 60, 1.0, 0.5), np.zeros(fs)]), fs, band_params(LOW, 0, 12.0, harm=0.0)))

    def go():
        finite = all(result(k).get("nonfinite") == "0" for r in runs.values() for k in r.values())
        check("M24 silence, full-scale noise, DC, and input with NaN / infinity / 1e30 in it: every output sample is finite", finite)
        w = max(db(np.max(np.abs(out(r["silence"])))) for r in runs.values())
        check("M24 silence in = silence out", w <= -300.0, f"{w:.1f} dBFS")
        w = max(db(np.max(np.abs(out(r["loud"])[int(1.3 * fs):]))) for fs, r in runs.items())
        check("M24 after full-scale noise (all bands at 12 dB, Harmonics 200 %): 300 ms into silence the output is under -140 dBFS", w <= -140.0, f"{w:.1f} dBFS")
        w = max(db(np.max(np.abs(out(r["bad"])[int(1.5 * fs):]))) for fs, r in runs.items())
        check("M24 after the NaN / infinity samples the plug-in carries on (output back at signal level)", -30.0 < w < 0.0, f"peak {w:.1f} dBFS")
        # the harmonics alone = the render minus the same render with Harmonics at 0 % (the shelf's own decay after
        # the burst is a transient of the EQ, not DC)
        w = -300.0
        for fs, r in runs.items():
            h = out(r["burst"])[:, 0].astype(np.float64) - out(r["burst0"])[:, 0]
            w = max(w, db(abs(np.mean(h))), db(abs(np.mean(h[:fs]))), db(abs(np.mean(h[fs:]))), db(abs(np.mean(out(r["burst"])[:, 0]))))
        check("M25 no DC from the harmonics (60 Hz burst, LOW 60 at 12 dB): their mean during and after the burst, and the mean of the whole output, under -90 dBFS",
              w <= -90.0, f"{w:.1f} dBFS")
    analyses.append(go)


# ---------------------------------------------------------------- M28 BOOST curves: the cut of the same amount mirrored
def m28():
    N = 65536
    runs = []
    for fs in RATES:
        x = np.zeros(N)
        x[100] = 0.5
        for b, i in POSITIONS:
            for amt in (1.0, 3.0, 6.0):
                runs.append((fs, b, i, amt,
                             render(f"m28_{fs}_{b}{i}_b{int(amt)}", x, fs, band_params(b, i, 0.0, amt, harm=0.0)),
                             render(f"m28_{fs}_{b}{i}_c{int(amt)}", x, fs, band_params(b, i, amt, harm=0.0)),
                             render(f"m28_{fs}_{b}{i}_bc{int(amt)}", x, fs, band_params(b, i, amt, amt, harm=0.0))))

    def go():
        shift = 0.5 * np.exp(-2j * np.pi * np.arange(N // 2 + 1) * 100 / N)
        mirror = flat = 0.0
        mirror_at = flat_at = ""
        worst = {"bell": 0.0, "shelf": 0.0}
        worst_at = {"bell": "", "shelf": ""}
        ref_err, lowest, early, time_flat = 0.0, 200.0, 0.0, 0.0
        for fs, b, i, amt, kb, kc, kbc in runs:
            yb, yc, ybc = (out(k)[:, 0].astype(np.float64) for k in (kb, kc, kbc))
            f = np.arange(N // 2 + 1) * fs / N
            sel = (f >= 20) & (f <= 20000)
            gb, gc, gbc = (20 * np.log10(np.abs(np.fft.rfft(y) / shift)) for y in (yb, yc, ybc))
            e = float(np.max(np.abs(gb[sel] + gc[sel])))
            if e > mirror:
                mirror, mirror_at = e, f"{pos_name(b, i)} {amt:g} dB at {fs} Hz"
            e = float(np.max(np.abs(gbc[sel])))
            if e > flat:
                flat, flat_at = e, f"{pos_name(b, i)} {amt:g} dB at {fs} Hz"
            kind = "shelf" if (b == HIGH or (b == LOW and i == 0)) else "bell"
            e = float(np.max(np.abs(gb[sel] + 20 * np.log10(np.abs(analog_gain(b, i, amt, f[sel]))))))
            if e > worst[kind]:
                worst[kind], worst_at[kind] = e, f"{pos_name(b, i)} +{amt:g} dB at {fs} Hz"
            lowest = min(lowest, float(np.min(gb[1:])))
            fc = FREQS[b][i]
            n = np.arange(N)
            at_fc = abs(np.sum(yb * np.exp(-2j * np.pi * fc * (n - 100) / fs))) / 0.5
            ref_err = max(ref_err, abs(db(at_fc) - (amt / 2 if kind == "shelf" else amt)))
            early = max(early, float(np.max(np.abs(yb[:100]))), float(np.max(np.abs(ybc[:100]))))
            time_flat = max(time_flat, float(np.max(np.abs(ybc - np.where(n == 100, 0.5, 0.0)))))
        check("M28 BOOST = the CUT of the same amount mirrored in dB (8 positions, 1 / 3 / 6 dB, 20 Hz - 20 kHz, 3 rates): within 0.001 dB",
              mirror <= 0.001, f"worst {mirror:.2e} dB: {mirror_at}")
        check("M28 BOOST + CUT of the same amount is flat: within 0.001 dB", flat <= 0.001, f"worst {flat:.2e} dB: {flat_at}")
        print(f"       (the impulse through BOOST + CUT of the same amount: largest difference from the impulse {db(time_flat):.1f} dBFS, "
              f"the impulse 0.5 = {db(0.5):.1f} dBFS)", flush=True)
        check("M28 BOOST bells follow the analogue curve (the cut's upside down) within 0.2 dB", worst["bell"] <= 0.2,
              f"worst {worst['bell']:.3f} dB: {worst_at['bell']}")
        check("M28 BOOST shelves follow the analogue curve within 0.5 dB", worst["shelf"] <= 0.5,
              f"worst {worst['shelf']:.3f} dB: {worst_at['shelf']}")
        check("M28 BOOST at the named frequency: bell = +boost, shelf = +boost / 2, within 0.1 dB", ref_err <= 0.1, f"worst {ref_err:.4f} dB")
        check("M28 BOOST only raises: no frequency is lowered by more than 0.01 dB", lowest >= -0.01, f"lowest gain {lowest:+.4f} dB")
        check("M28 BOOST adds no latency: nothing comes out before the impulse (BOOST alone and with CUT)", early == 0.0, f"{early:.3g}")
    analyses.append(go)


# ---------------------------------------------------------------- M29 BOOST makes no harmonics; with a CUT, the CUT's harmonics
def m29():
    a = 10 ** (-12 / 20)
    runs = []
    for fs in RATES:
        for b, i in POSITIONS:
            fc = int(FREQS[b][i])
            x = sine(fs, fc // 2, 2.5, a) + sine(fs, int(1.2 * fc), 2.5, a) if b == HIGH else sine(fs, fc, 2.5, a)
            f0 = fc // 2 if b == HIGH else fc
            for amt in (3.0, 6.0):
                tag = f"m29_{fs}_{b}{i}_{int(amt)}"
                ks = {name: render(f"{tag}_{name}", x, fs, band_params(b, i, cut, boost, harm=h))
                      for name, cut, boost, h in (("b0", 0.0, amt, 0.0), ("b200", 0.0, amt, 200.0), ("c0", amt, None, 0.0),
                                                  ("c100", amt, None, 100.0), ("bc0", amt, amt, 0.0), ("bc100", amt, amt, 100.0))}
                runs.append((fs, b, i, amt, f0, x, ks))

    def go():
        same, lin, harm_only, diff, lvl, eq_flat = [], -300.0, -300.0, -300.0, 0.0, -300.0
        print("   BOOST + CUT of the same amount: harmonics against those of the CUT alone, relative to the input tone (48 kHz):"
              "  position, amount | H2 H3 (CUT) | H2 H3 (BOOST + CUT)")
        for fs, b, i, amt, f0, x, ks in runs:
            if not np.array_equal(out(ks["b0"]), out(ks["b200"])):
                same.append(f"{pos_name(b, i)} +{amt:g} dB at {fs} Hz")
            yb = out(ks["b0"])[:, 0].astype(np.float64)
            ref = lfilter(*boost_ba(b, i, amt, fs), np.asarray(inp(ks["b0"])[:, 0], dtype=np.float64))
            lin = max(lin, db(np.max(np.abs(yb - ref)) / a))
            orders = (2,) if b == HIGH else (2, 3)
            harm_only = max(harm_only, max(db(amp_at(out(ks["b200"])[:, 0], fs, f0 * n) / a) for n in orders))
            hc = out(ks["c100"])[:, 0].astype(np.float64) - out(ks["c0"])[:, 0]
            hbc = out(ks["bc100"])[:, 0].astype(np.float64) - out(ks["bc0"])[:, 0]
            diff = max(diff, db(np.max(np.abs(hbc - hc)) / a))
            lc = [db(amp_at(hc, fs, f0 * n) / a) for n in orders]
            lbc = [db(amp_at(hbc, fs, f0 * n) / a) for n in orders]
            lvl = max(lvl, max(abs(p - q) for p, q in zip(lc, lbc)))
            eq_flat = max(eq_flat, db(np.max(np.abs(out(ks["bc0"])[:, 0].astype(np.float64) - inp(ks["bc0"])[:, 0]))))
            if fs == 48000 and amt == 6.0:
                print(f"     {pos_name(b, i):9s} {amt:g} dB | " + " ".join(f"{v:6.1f}" for v in lc).ljust(13)
                      + " | " + " ".join(f"{v:6.1f}" for v in lbc))
        check("M29 BOOST alone (every position, 3 / 6 dB, 3 rates): Harmonics 200 % renders bit for bit as Harmonics 0 % (no harmonics at all)",
              not same, ", ".join(same) if same else f"{len(runs)} pairs")
        check("M29 ... and its output is the linear boost filter (the Python model): difference at least 120 dB under the tone",
              lin <= -120.0, f"largest {lin:.1f} dB")
        check("M29 ... no 2nd or 3rd harmonic of the tone (Harmonics 200 %): at least 120 dB under it", harm_only <= -120.0, f"strongest {harm_only:.1f} dB")
        check("M29 BOOST + CUT of the same amount: the harmonics are the CUT's alone (difference at least 120 dB under the tone)",
              diff <= -120.0, f"largest {diff:.1f} dB")
        check("M29 ... their 2nd and 3rd harmonic within 0.01 dB of the CUT's alone", lvl <= 0.01, f"worst {lvl:.4f} dB")
        check("M29 BOOST + CUT of the same amount with Harmonics 0 %: the output is the input (difference under -120 dBFS)",
              eq_flat <= -120.0, f"largest {eq_flat:.1f} dBFS")
    analyses.append(go)


# ---------------------------------------------------------------- M30 BOOST automation, frequency switch, back to 0, bypass
def m30():
    zip_ = [(fs, render(f"m30z_{fs}", sine(fs, 1000, 2.0, 0.25), fs, band_params(MID, 2, 0.0, 0.0, harm=0.0),
                        ("--block", 64, "--ramp", "Mid Boost Amount", 0, 1, 1.0, 1.05))) for fs in RATES]
    sw = []
    for fs in RATES:
        for f in (100, 300):
            sw.append((fs, f, render(f"m30s_{fs}_{f}", sine(fs, f, 3.0, 0.25), fs, band_params(LOW, 0, 0.0, 6.0, harm=0.0),
                                     ("--change", 1.0, "Low Freq=@0.5", "--change", 1.5, "Low Freq=@1", "--change", 2.0, "Low Freq=@0"))))
    back = [(fs, render(f"m30r_{fs}", noise(fs, 2.0, 0.1, seed=3), fs,
                        params(low=(0, 0.0, 6.0), mid=(1, 6.0, 6.0), high=(1, 0.0, 6.0), harm=200.0),
                        ("--change", 1.0, "Low Boost Amount=@0", "--change", 1.0, "Mid Boost Amount=@0", "--change", 1.0, "High Boost Amount=@0",
                         "--change", 1.0, "Mid Cut Amount=@0"))) for fs in RATES]
    byp = [(fs, render(f"m30b_{fs}", sine(fs, 300, 2.0, 0.25), fs, params(low=(1, 0.0, 6.0), mid=(1, 3.0, 6.0), high=(1, 0.0, 6.0)),
                       ("--change", 1.0, "Bypass=@1"))) for fs in RATES]

    def go():
        w = -300.0
        for fs, k in zip_:
            y = out(k)[int(0.9 * fs):int(1.3 * fs), 0].astype(np.float64)
            sp = np.abs(np.fft.rfft(y * np.hanning(len(y))))
            f = np.arange(len(sp)) * fs / len(y)
            w = max(w, db(np.max(sp[np.abs(f - 1000) > 2000]) / np.max(sp)))
            tail = out(k)[-fs // 2:, 0].astype(np.float64)
            end = db(2 * abs(np.mean(tail * np.exp(-2j * np.pi * 1000 * np.arange(len(tail)) / fs))) / 0.25)
            w = max(w, -300.0 if abs(end + db(abs(analog_gain(MID, 2, 6.0, 1000.0)))) < 0.3 else 0.0)
        check("M30 MID 1.2k BOOST automated 0 -> 6 dB in 50 ms under a 1 kHz tone: no zipper sidebands (beyond 2 kHz from the tone) above -80 dB,"
              " and the boost in effect at the end", w <= -80.0, f"{w:.1f} dB")
        w, moved = -300.0, True
        for fs, f, k in sw:
            y = out(k)[:, 0]
            w = max(w, db(rms(above(y, fs, 3000)[int(0.5 * fs):]) / rms(y)))
            lv = [db(rms(y[int(t * fs):int((t + 0.4) * fs)]) / (0.25 / math.sqrt(2))) for t in (0.5, 1.1, 1.6, 2.1)]
            want = [-db(abs(analog_gain(LOW, i, 6.0, f))) for i in (0, 1, 2, 0)]
            moved = moved and all(abs(g - x) < 0.5 for g, x in zip(lv, want))
        check("M30 switching LOW 60 -> 250 -> 400 -> 60 with BOOST 6 dB under a 100 / 300 Hz tone: energy above 3 kHz under -90 dB", w <= -90.0, f"{w:.1f} dB")
        check("M30 ... and each position's boost is in effect after the switch", moved)
        same = all(np.array_equal(inp(k)[int(1.3 * fs):], out(k)[int(1.3 * fs):]) and not np.array_equal(inp(k)[:fs], out(k)[:fs]) for fs, k in back)
        check("M30 every boost (and the one cut) back to 0 (Harmonics 200 %): 300 ms later the output is the input bit for bit", same)
        same, click = True, -300.0
        for fs, k in byp:
            x, y = inp(k)[:, 0], out(k)[:, 0]
            same = same and np.array_equal(x[int(1.05 * fs):], y[int(1.05 * fs):]) and not np.array_equal(x[:fs], y[:fs])
            click = max(click, db(rms(above(y, fs, 3000)[int(0.5 * fs):]) / rms(y)))
        check("M30 Bypass with every band boosted 6 dB: 50 ms after switching it on the output is the input bit for bit", same)
        check("M30 ... and the switch makes no click (energy above 3 kHz under -80 dB, 300 Hz tone)", click <= -80.0, f"{click:.1f} dB")
    analyses.append(go)


# ---------------------------------------------------------------- M31 BOOST: float / double, block sizes, stereo
def m31():
    fs = 48000
    cb = dict(low=(1, 6.0, 3.0), mid=(1, 6.0, 3.0), high=(1, 6.0, 3.0))
    prec = []
    for r in RATES:
        x = noise(r, 2.0, 0.1, seed=11)
        if not IS_AU:
            prec.append((r, render(f"m31p_{r}_f", x, r, params(**cb)), render(f"m31p_{r}_d", x, r, params(**cb), ("--double",))))
    x = noise(fs, 2.0, 0.1, seed=12)
    blocks = [(n, render(f"m31b_{n}", x, fs, params(**cb), ("--block", n))) for n in (512, 1, 17, 4096)]
    blocks.append(("random 1-512", render("m31b_random", x, fs, params(**cb), ("--block", 512, "--random"))))
    two = np.stack([sine(fs, 700, 2.0, 0.25), sine(fs, 250, 2.0, 0.2)], axis=1)
    par0 = params(harm=0.0, **cb)
    k_two, k_l, k_r = render("m31s_two", two, fs, par0), render("m31s_l", two[:, 0], fs, par0), render("m31s_r", two[:, 1], fs, par0)
    k_st, k_mono = render("m31s_same", np.stack([x, x], axis=1), fs, params(**cb)), render("m31s_mono", x, fs, params(**cb))

    def go():
        if IS_AU:
            print("[skip] M31 32-bit against 64-bit processing with BOOST (not offered through the Audio Unit host interface)", flush=True)
        else:
            w = max(db(np.max(np.abs(out(a).astype(np.float64) - out(b)))) for r, a, b in prec)
            ok = all(result(b).get("double") == "1" for r, a, b in prec)
            check("M31 with BOOST (three bands cut 6 dB, boost 3 dB): 32-bit and 64-bit processing give the same output (under -120 dBFS)",
                  w <= -120.0 and ok, f"{w:.1f} dBFS")
        ref = out(blocks[0][1]).astype(np.float64)
        w = max(db(np.max(np.abs(out(k) - ref))) for n, k in blocks[1:])
        check("M31 with BOOST: host block sizes 1 / 17 / 4096 / random against 512, difference under -120 dBFS", w <= -120.0, f"{w:.1f} dBFS")
        w = max(db(np.max(np.abs(out(k_two)[:, 0] - out(k_l)[:, 0]))), db(np.max(np.abs(out(k_two)[:, 1] - out(k_r)[:, 0]))))
        check("M31 with BOOST: different signals left and right = each processed alone", w <= -120.0, f"{w:.1f} dBFS")
        w = max(db(np.max(np.abs(out(k_st)[:, c] - out(k_mono)[:, 0]))) for c in (0, 1))
        check("M31 with BOOST: mono bus = one channel of the same signal in stereo", w <= -120.0, f"{w:.1f} dBFS")
    analyses.append(go)


for t in (m1, m2_to_m5, m6_m10, m_model, m8, m8b, m9_m15, m11, m12, m13_m14, m17_m18_m20_m21, m19_to_m27, m24_m25, m28, m29, m30, m31):
    t()
print(f"rendering {len(jobs)} signals ...", flush=True)
if run_batch():
    for go in analyses:
        go()

    # ---------------------------------------------------------------- M16 speed (on its own: nothing else running in the host)
    fs = 48000
    x = np.stack([noise(fs, 20.0, 0.1, seed=31), noise(fs, 20.0, 0.1, seed=32)], axis=1).astype(np.float32)
    sf.write(os.path.join(WORK, "m16_in.wav"), x, fs, subtype="FLOAT")
    best = 0.0
    for attempt in range(3):          # a busy machine: take the best of three
        r = run_single([os.path.join(WORK, "m16_in.wav"), os.path.join(WORK, "m16_out.wav"),
                        *params(low=(1, 6.0), mid=(1, 6.0), high=(1, 6.0)), "--block", "512"])
        best = max(best, float(r.get("xrt", 0.0)))
        if best >= 50.0:
            break
    check("M16 speed: stereo 48 kHz, three bands at 6 dB, block 512: at least 50x real time", best >= 50.0, f"{best:.0f}x")
    best = 0.0
    for attempt in range(3):
        r = run_single([os.path.join(WORK, "m16_in.wav"), os.path.join(WORK, "m16b_out.wav"),
                        *params(low=(1, 6.0, 3.0), mid=(1, 6.0, 3.0), high=(1, 6.0, 3.0)), "--block", "512"])
        best = max(best, float(r.get("xrt", 0.0)))
        if best >= 50.0:
            break
    check("M16 speed with BOOST: the same, every band also boosted 3 dB: at least 50x real time", best >= 50.0, f"{best:.0f}x")

    r = run_single([os.path.join(WORK, "m16_in.wav"), os.path.join(WORK, "m16_out.wav"), "--editor"])
    check("the plug-in's own editor opens in a host window, runs with audio and closes", "latency" in r)

print("ALL CHECKS PASS" if fails == 0 else f"{fails} CHECK(S) FAILED", flush=True)
sys.exit(0 if fails == 0 else 1)
