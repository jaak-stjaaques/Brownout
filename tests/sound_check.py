#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""BROWNOUT's sound check: the firmware on the computer (the host build), driven through the FM-1's panel. Needs numpy.

  python3 tests/sound_check.py

  PITCH     one plain note: every key F1 .. G3, in cents
  SILENCE   nothing played: silent; and silent again after the last chord
  BIAS      a held chord at 4.50 V never chokes; at 1.10 V the fuzz keeps choking and coming back; at 0.80 V more
  FUZZ      at 1.10 V: it breaks at every setting of FUZZ, and is never just silent
  CHORDS    at 1.10 V: every chord does
  DYING     1.10 V, HOLD off, a long decay: the fuzz goes before the note does
  HOLD      the chord goes on after the key; SEL again: it ends. A fourth chord takes the oldest one's place
  BROWNOUT  SEL held: the fuzz gives way over FALL; let go: it is back in half a second
  FOLDING   a high note through the fuzz: the false notes (aliasing) far under the real ones, at 4X and at 2X
  AROUND    more of the octave round the fuzz: the notes of the chord stand out more
  HALL      it goes on after the sound, longer when turned up
  STRING    its harmonics move by themselves; SAW's do not
  WAVE      SINE, TRIANGLE, SAW, SQUARE, PULSE each sound, and each is what it says (the even harmonics, the width)
  WAVE LFO  the LFO on WAVE moves the sound's harmonics; the knob alone does not
  SUB       an octave under the chord, much louder at 100 than at 0
  BRIGHT    darker at 0, brighter at 100
  FEEDBACK  it howls on one harmonic, more with more FEEDBACK
  ARP       it picks on the beat
  SEQ       it plays its steps in turn: a chord, a single note, a rest
  SAVE      held: the starting sound
  WORST     three chords, everything up
The WAVs: build/host/check/."""
import math
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
FS = 44100
OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE = range(10)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
ARP_B, SEQ_B, PLAY, REC = 10, 11, 12, 13
A1 = 1 << 4
fails = []


def build(name, *defs):
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"', *defs, "-Ifirmware/hal",
                    "-Ifirmware/src", "-Ifirmware/gen", "-o", str(OUT / name), "firmware/src/dinghy.c"], cwd=ROOT, check=True)


def run(name, lines, end, exe="dinghy"):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join([*lines, f"{end} end"]) + "\n")
    subprocess.run([str(OUT / exe), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        return np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2).astype(float)


def volt(v):                                    # clicks of BIAS from the 2.50 V it starts at
    cv = round(v * 100)
    return ((cv - 80) // 5 if cv <= 200 else 24 + (cv - 200) // 10) - 29


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)].mean(1)


def rms(x):
    return float(np.sqrt(np.mean(x * x))) if len(x) else 0.0


def spec(x):
    return np.abs(np.fft.rfft(x * np.blackman(len(x)))) ** 2, np.fft.rfftfreq(len(x), 1 / FS)


def grit(x):
    """The level of what the fuzz makes (over 700 Hz), every 10 ms."""
    f = np.fft.rfftfreq(len(x), 1 / FS)
    h = np.fft.irfft(np.fft.rfft(x) * (f > 700), len(x))
    h = h[:len(h) // 441 * 441].reshape(-1, 441)
    return np.sqrt((h * h).mean(1))


def breaks(x):
    q = grit(x)
    db = 20 * np.log10(q / np.percentile(q, 90) + 1e-9)
    return int((np.diff((db < -15).astype(int)) > 0).sum()), float((db < -12).mean() * 100)


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


KEY_A = [f"100 btn {GLO}", f"200 keys {A1}", "260 keys 0", f"300 btn {HOME}"]
LOW = [*KEY_A, f"400 enc {K1} {volt(1.10)}"]
HOLD10 = [f"1000 keys {A1}", "11000 keys 0"]


def pitch():
    print("PITCH")
    base = [f"100 btn {GLO}", f"120 enc {K2} -2", f"140 btn {EDIT}", f"150 enc {K1} -40", f"160 enc {K2} -50", f"170 enc {K3} -9",
            f"180 enc {K4} -50", f"200 btn {HOME}", f"210 enc {K1} {volt(4.5)}", f"220 enc {K2} -50"]
    lines, t = list(base), 1000
    for k in range(27):
        lines += [f"{t} keys {1 << k}", f"{t + 1400} keys 0"]
        t += 2000
    a, worst = run("pitch", lines, t), 0.0
    for k in range(27):
        x = seg(a, 1.3 + 2 * k, 2.3 + 2 * k)
        f0 = 440 * 2 ** ((29 + k - 69) / 12)
        n = 1 << 18
        s = np.abs(np.fft.rfft(x * np.hanning(len(x)), n))
        lo, hi = int(f0 * 0.9 * n / FS), int(f0 * 1.1 * n / FS)
        f = (lo + int(np.argmax(s[lo:hi]))) * FS / n
        worst = max(worst, abs(1200 * math.log2(f / f0)))
    check(worst < 8, f"27 keys F1 .. G3 in tune: the worst {worst:.1f} cents off (one step of the measurement at F1: 6.7)")


def silence():
    print("SILENCE")
    a = run("silence", [*LOW, "2000 keys 16", "4000 keys 0"], 14000)
    q0, q1 = rms(seg(a, 0.5, 1.9)), rms(seg(a, 11, 13.5))
    check(q0 < 3 and q1 < 3, f"nothing played: RMS {q0:.1f}; ten seconds after the last chord: {q1:.1f}")


def bias():
    print("BIAS")
    r = {}
    for v in (4.5, 1.1, 0.8):
        a = run(f"bias{v}", [*KEY_A, f"400 enc {K1} {volt(v)}", *HOLD10], 13000)
        r[v] = breaks(seg(a, 2, 9))
    check(r[4.5][0] == 0 and r[1.1][0] > 20 and r[0.8][1] > 1.5 * r[1.1][1],
          "in 7 s it breaks " + ", ".join(f"{r[v][0]} times at {v:.2f} V (choked {r[v][1]:.0f} % of the time)" for v in r))


def fuzz_and_chords():
    print("FUZZ, CHORDS")
    for f in (0, 20, 50, 80, 100):
        a = run(f"fuzz{f}", [*LOW, f"420 enc {K2} {(f - 50) // 2}", *HOLD10], 13000)
        n, _ = breaks(seg(a, 2, 9))
        q = rms(seg(a, 2, 9))
        check(n >= 3 and q > 900, f"1.10 V, FUZZ {f:3d}: breaks {n} times, RMS {q:.0f}")
    names = ["ONE NOTE", "OCTAVES", "FIFTH", "WIDE FIFTH", "SUS 2", "SUS 4", "TRIAD", "SEVENTH", "NINTH", "CLUSTER"]
    for c, name in enumerate(names):
        a = run(f"chord{c}", [*LOW, f"420 btn {EDIT}", f"440 enc {K3} {c - 6}", *HOLD10], 13000)
        n, _ = breaks(seg(a, 2, 9))
        check(n >= 10 and rms(seg(a, 2, 9)) > 900, f"1.10 V, {name:10s}: breaks {n} times")


def dying():
    print("DYING")
    a = run("dying", [*KEY_A, f"400 enc {K1} {volt(1.3)}", f"410 enc {K2} 20", f"420 btn {ENV}", f"430 enc {K2} 25", f"440 enc {K3} -50",
                      f"450 btn {FX}", f"460 enc {K2} 5", f"1000 keys {A1}", "19000 keys 0"], 20000)
    q = grit(seg(a, 1, 19))
    top = np.percentile(q[:100], 90)
    last = np.nonzero(q > top / 10)[0][-1] / 100
    low = rms(seg(a, 1 + last + 0.3, 1 + last + 1.3))
    check(3 < last < 15 and low > 10, f"the last spark of the fuzz after {last:.1f} s; the clean low end still there (RMS {low:.0f})")


def hold():
    print("HOLD")
    a = run("hold", [*KEY_A, f"500 btn {SEL}", f"1000 keys {A1}", "2000 keys 0", f"6000 btn {SEL}"], 12000)
    check(rms(seg(a, 4, 5.9)) > 0.7 * rms(seg(a, 1.3, 2)) and rms(seg(a, 10, 12)) < 10,
          f"the chord goes on (RMS {rms(seg(a, 4, 5.9)):.0f}), and ends with SEL ({rms(seg(a, 10, 12)):.0f})")
    # ONE NOTE, four of them a semitone scale apart: the first is gone, the other three are there
    pre = [f"100 btn {GLO}", f"120 enc {K2} -2", f"140 btn {EDIT}", f"150 enc {K1} -40", f"160 enc {K2} -50", f"170 enc {K3} -9",
           f"180 enc {K4} -50", f"200 btn {HOME}", f"210 enc {K1} {volt(4.5)}", f"220 enc {K2} -50", f"300 btn {SEL}"]
    ks = (7, 9, 13, 18)
    a = run("four", [*pre, *(f"{1000 + 400 * i} keys {1 << k}\n{1200 + 400 * i} keys 0" for i, k in enumerate(ks))], 8000)
    s, f = spec(seg(a, 4, 8))
    e = [s[np.abs(f - 440 * 2 ** ((29 + k - 69) / 12)) < 1].max() for k in ks]
    check(min(e[1:]) > 30 * e[0], "a fourth chord: the oldest gives way, the other two stay")


def brownout():
    print("BROWNOUT")
    a = run("brownout", [*KEY_A, f"1000 keys {A1}", f"4000 btndown {SEL}", f"12000 btnup {SEL}", "16000 keys 0"], 17000)
    g = [float(np.mean(grit(seg(a, t, t + 1)))) for t in (2.5, 10.5, 13)]
    check(g[1] < 0.45 * g[0] and g[2] > 0.8 * g[0], f"SEL held: the fuzz {g[0]:.0f} -> {g[1]:.0f}, let go -> {g[2]:.0f}")


def folding():
    print("FOLDING")
    lines = [f"100 btn {GLO}", f"120 enc {K2} -2", f"140 btn {EDIT}", f"150 enc {K1} 20", f"160 enc {K2} -50", f"170 enc {K3} -9",
             f"180 enc {K4} -50", f"200 btn {HOME}", f"210 enc {K1} {volt(4.5)}", f"220 enc {K2} 25", f"230 btn {FX}", f"240 enc {K4} -50", f"250 enc {K3} -25",
             "300 btn 1", "340 btn 1", f"1000 keys {1 << 22}", "7000 keys 0"]
    f0 = 440 * 2 ** ((29 + 24 + 22 - 69) / 12)
    r = {}
    for exe in ("dinghy", "dinghy2x"):
        s, f = spec(seg(run("folding_" + exe, lines, 7500, exe), 2, 6.5))
        near = np.abs((f + f0 / 2) % f0 - f0 / 2) < 45   # (45 Hz either side: the drift of the supply is not folding)
        r[exe] = 10 * math.log10(s[(f > 60) & ~near].sum() / s[(f > 60) & near].sum())
    check(r["dinghy"] < -40 and r["dinghy2x"] < -30,
          f"{f0:.0f} Hz, FUZZ 100: what does not belong is {-r['dinghy']:.0f} dB down at 4X, {-r['dinghy2x']:.0f} dB at 2X")


def around():
    print("AROUND")
    share = []
    for d in (-50, 50):
        s, f = spec(seg(run(f"around{d}", [*KEY_A, f"400 enc {K3} {d}", *HOLD10], 12000), 2, 9))
        q = (f > 150) & (f < 2500)
        pc = np.round(12 * np.log2(f[q] / 55)).astype(int) % 12
        c = np.bincount(pc, s[q], 12)
        share.append(float(c[[0, 3, 7]].sum() / c.sum()))
    check(share[1] > share[0] + 0.04, f"the chord's own notes: {share[0] * 100:.0f} % of the sound at AROUND 0, {share[1] * 100:.0f} % at 100")


def hall():
    print("HALL")
    t = []
    for d in (-15, 0, 35):
        a = run(f"hall{d}", [*KEY_A, f"400 btn {ENV}", f"410 enc {K4} -50", f"430 btn {FX}", f"440 enc {K4} {d}", f"1000 keys {A1}", "2000 keys 0"], 4000)
        t.append(rms(seg(a, 2.5, 3.0)))
    check(t[0] < 2 and t[2] > 4 * t[1] > 4, f"half a second after the sound: {t[0]:.0f} (HALL off), {t[1]:.0f} (30), {t[2]:.0f} (100)")


def string():
    print("STRING")
    mv = []
    for w in (15, 40):
        a = run(f"wave{w}", [*KEY_A, f"400 btn {EDIT}", f"410 enc {K1} 2", *([f"412 enc {K1} 9", f"414 enc {K1} 9", f"420 enc {K1} 1"] if w == 40 else []), f"430 enc {K2} -50",
                             f"440 enc {K3} -9", f"460 btn {HOME}", f"470 enc {K1} {volt(4.5)}", f"480 enc {K2} -50", f"1000 keys {A1}", "21000 keys 0"], 21000)
        h = []
        for t in np.arange(2, 20, 1.0):
            s, f = spec(seg(a, t, t + 0.5))
            h.append([10 * math.log10(s[np.abs(f - 55 * k) < 6].max()) for k in range(2, 9)])
        mv.append(float(np.mean(np.std(np.array(h), 0))))
    check(mv[1] > 3 * mv[0], f"harmonics 2 to 8 wander by {mv[0]:.1f} dB on SAW, {mv[1]:.1f} dB on STRING")


WAVE_AT = {0: ["410 enc 2 -15", "412 enc 2 -15"], 25: ["410 enc 2 -15"], 50: ["410 enc 2 2"], 75: ["410 enc 2 2", "412 enc 2 9"],
           100: ["410 enc 2 2", "412 enc 2 9", "414 enc 2 9"]}   # (from 44: each shape stops the knob on the way)
CLEAN = [*KEY_A, f"400 btn {EDIT}", f"430 enc {K2} -50", f"440 enc {K3} -6", f"460 btn {HOME}", f"470 enc {K1} {volt(4.5)}",
         f"480 enc {K2} -25", f"490 btn {FX}", f"492 enc {K1} -50", f"493 enc {K2} -50", f"494 enc {K3} -50", f"496 btn {EDIT}"]
# (one note, no DETUNE, little fuzz, no GRIND, SAG or SUB)


def harmonics(a, t0, t1, f0=55.0, n=6):
    s, f = spec(seg(a, t0, t1))
    return np.array([s[np.abs(f - f0 * k) < 5].max() for k in range(1, n + 1)])


def wave_shapes():
    print("WAVE")
    names = {0: "SINE", 25: "TRIANGLE", 50: "SAW", 75: "SQUARE", 100: "PULSE"}
    r = {}
    for p, turn in WAVE_AT.items():
        a = run(f"shape{p}", [*LOW, *[t.replace("400 ", "410 ").replace("enc 2", f"enc {K1}") for t in [f"405 btn {EDIT}", f"406 enc {K3} -6", *turn]], *HOLD10], 13000)
        h = harmonics(a, 3, 9, n=8)
        r[p] = 10 * np.log10(h[1:] / h[0])
        measure(f"1.10 V, {names[p]:8s}", a, 1.5, 9)
        print(f"        breaks {breaks(seg(a, 2, 9))[0]} times, choked {breaks(seg(a, 2, 9))[1]:.0f} % of the time")
    # (the shapes, each against the one before: how far apart their harmonics are, one note through the fuzz at 1.10 V)
    far = [float(np.sqrt(np.mean((r[p] - r[p - 25]) ** 2))) for p in (25, 50, 75, 100)]
    check(min(far) > 1.5, "each shape sounds unlike the one before, through the fuzz: harmonics 2 .. 8 apart by " +
          ", ".join(f"{f:.1f}" for f in far) + " dB")


def wave_lfo():
    print("WAVE LFO")
    mv = []
    for on in (0, 1):
        lfo = [f"500 btn {LFO}", f"510 btn {LFO}", f"520 enc {K1} 5", f"530 enc {K2} 10", f"540 enc {K3} 35", f"550 enc {K4} -4"] if on else []
        a = run(f"wavelfo{on}", [*CLEAN, f"410 enc {K1} 2", *lfo, "1000 keys 16", "21000 keys 0"], 21000)
        h = np.array([10 * np.log10(harmonics(a, t, t + 0.5)) for t in np.arange(2, 20, 0.5)])
        mv.append(float(np.mean(np.std(h[:, 1:] - h[:, :1], 0))))
    check(mv[1] > 3 * mv[0] and mv[1] > 3, f"harmonics 2 to 6 against the 1st move by {mv[0]:.1f} dB with WAVE alone, {mv[1]:.1f} dB with the LFO on it")


def measure(name, a, t0, t1):
    x = a[int(t0 * FS):int(t1 * FS)]
    m = x.mean(1)
    n = FS // 2
    ld = max(rms(m[i:i + n]) for i in range(0, len(m) - n, FS // 10))
    peak, dc = float(np.abs(a).max()), float(np.abs(x.mean(0)).max())
    check(peak <= 16000 and dc < 150 and ld > 900, f"{name:14s} LOUD {ld:5.0f}  PEAK {peak:6.0f}  DC {dc:4.0f}")
    return ld


def band(a, f0, f1, t0=3, t1=9):
    s, f = spec(seg(a, t0, t1))
    return 10 * math.log10(s[(f >= f0) & (f < f1)].sum() / s.sum())


def sub_bright():
    print("SUB, BRIGHT")
    lo = [band(run(f"sub{v}", [*KEY_A, f"400 btn {FX}", f"410 enc {K3} {v}", f"420 btn {OCT_UP}", *HOLD10], 12000), 20, 100) for v in (-25, 25)]
    check(lo[1] > lo[0] + 5, f"under 100 Hz: {lo[0]:.1f} dB of the sound at SUB 0, {lo[1]:.1f} dB at 100")
    hi = [band(run(f"bright{v}", [*KEY_A, f"400 enc {K4} {v}", *HOLD10], 12000), 2000, 22050) for v in (-39, 11)]
    check(hi[1] > hi[0] + 5, f"over 2 kHz: {hi[0]:.1f} dB at BRIGHT 0, {hi[1]:.1f} dB at 100")


def feedback():
    print("FEEDBACK")
    r = []
    for v in (0, 25, 50):
        a = run(f"feedback{v}", [*KEY_A, f"400 enc {E_PRE} {v}", *HOLD10], 12000)
        s, f = spec(seg(a, 4, 9))
        q = (f > 150) & (f < 3000)
        i = int(np.argmax(s * q))
        r.append((float(s[max(0, i - 20):i + 20].sum() / s.sum()), f[i]))
        measure(f"FEEDBACK {v * 2:3d}", a, 1, 10)
    # the tail: after the keys, the howl fades, longer with more FEEDBACK
    tl = []
    for v in (0, 50):
        a = run(f"tail{v}", [*KEY_A, f"400 enc {E_PRE} {v}", f"420 btn {ENV}", f"430 enc {K4} -25", f"440 btn {FX}", f"450 enc {K4} -50",
                             f"1000 keys {A1}", "9000 keys 0"], 16000)
        ref = rms(seg(a, 7, 8))
        tl.append(next((t for t in np.arange(0, 7, 0.1) if rms(seg(a, 9 + t, 9.1 + t)) < ref / 100), 7.0))
    check(tl[0] < 0.6 and 3.0 < tl[1] < 6.5, f"40 dB down after the keys: {tl[0]:.1f} s at FEEDBACK 0, {tl[1]:.1f} s at 100")
    check(r[0][0] < 0.15 and r[2][0] > 0.4 and r[1][0] < r[2][0],
          "one harmonic's share of the sound: " + ", ".join(f"{x * 100:.0f} % ({h:.0f} Hz)" for x, h in r) + " at FEEDBACK 0, 50, 100")


def arp():
    print("ARP")
    a = run("arp", [*KEY_A, f"400 btn {ARP_B}", f"450 btn {ARP_B}", f"1000 keys {A1}", "9000 keys 0"], 10000)
    x = seg(a, 0, 10)
    f = np.fft.rfftfreq(len(x), 1 / FS)
    h = np.fft.irfft(np.fft.rfft(x) * (f > 300), len(x))
    e = np.sqrt((h[:len(h) // 441 * 441].reshape(-1, 441) ** 2).mean(1))[300:800]
    F = np.abs(np.fft.rfft(e - e.mean()))
    fr = np.fft.rfftfreq(len(e), 0.01)
    peaks = [round(float(fr[k]), 2) for k in np.argsort(F[1:])[::-1][:3] + 1]
    check(2.4 in peaks, f"1/8 at 72 BPM picks 2.40 times a second: the strongest rhythms {peaks} Hz")
    measure("ARP", a, 1, 9)


def seq_check():
    print("SEQ")
    s = [*KEY_A, f"300 btn {REC}", f"400 keys {A1}", "500 keys 0", f"600 btn {SEQ_B}", f"610 enc {K3} 1", f"700 keys {1 << 7}", "800 keys 0",
         f"900 btn {SEL}", f"1000 enc {K3} -1", f"1100 keys {1 << 11}", "1200 keys 0", f"1300 btn {REC}", f"1400 btn {SEQ_B}", f"1410 enc {K1} -2",
         f"2000 btn {PLAY}", f"12000 btn {PLAY}"]
    a = run("seq", s, 13000)
    beat = 60 / 72
    lv, sub = [], []
    for i in range(4):
        x = seg(a, 2.2 + i * beat, 2.2 + i * beat + 0.5)
        lv.append(rms(x))
        S = np.abs(np.fft.rfft(x * np.hanning(len(x)), 1 << 17))
        f = np.fft.rfftfreq(1 << 17, 1 / FS)
        q = (f > 30) & (f < 50)
        sub.append(float(f[q][np.argmax(S[q])]))
    check(lv[2] < 0.1 * min(lv[0], lv[1], lv[3]) and abs(sub[1] - 32.7) < 2 and abs(sub[3] - 41.2) < 2,
          f"steps' levels {[round(v) for v in lv]} (the third a rest); SUB under step 2 {sub[1]:.1f} Hz (C1), step 4 {sub[3]:.1f} Hz (E1)")
    # a chord step has more notes than a single-note step
    s0, f = spec(seg(a, 2.2, 2.7))
    s1, _ = spec(seg(a, 2.2 + beat, 2.7 + beat))
    def peaks(s):
        q = (f > 100) & (f < 1000)
        return int((s[q] > s[q].max() / 30).sum())
    check(peaks(s0) > peaks(s1), f"strong partials 100 Hz .. 1 kHz: {peaks(s0)} in the chord step, {peaks(s1)} in the note")


def save():
    print("SAVE")
    a = run("save", [*KEY_A, f"400 enc {K1} {volt(1.1)}", f"500 btndown {SAVE}", "1500 btnup 9", f"2000 keys {A1}", "9000 keys 0"], 10000)
    n, _ = breaks(seg(a, 3, 9))
    check(n == 0, f"SAVE held: back to the starting sound at 2.50 V (breaks {n} times)")


def worst():
    print("WORST")
    a = run("worst", [f"100 enc {K1} 80", f"110 enc {K2} 50", f"120 enc {K3} 50", f"130 enc {K4} 50", f"200 btn {EDIT}", f"210 enc {K4} 50",
                      f"220 enc {K1} 60", f"300 btn {FX}", f"310 enc {K1} 50", f"320 enc {K2} -50", f"330 enc {K3} 50", f"340 enc {K4} 50", f"350 enc {E_PRE} 50",
                      f"400 btn {LFO}", f"410 btn {LFO}", f"420 enc {K3} 50", f"430 enc {K2} 40", "500 btn 8", f"510 btn {ARP_B}", f"520 btn {ARP_B}", "1000 keys 0x111",
                      f"5000 btndown {SEL}", f"8000 btnup {SEL}", "9000 keys 0"], 12000)
    measure("EVERYTHING", a, 1.5, 9.0)


build("dinghy")
build("dinghy2x", "-DOS_START=2")
for t in (pitch, silence, bias, fuzz_and_chords, dying, hold, brownout, folding, around, hall, string, wave_shapes, wave_lfo, sub_bright, feedback, arp, seq_check,
          save, worst):
    if len(sys.argv) < 2 or t.__name__ in sys.argv[1:]:   # (tests/sound_check.py feedback: only that one)
        t()
print("\n" + ("ALL PASSED" if not fails else f"{len(fails)} FAILED"))
sys.exit(1 if fails else 0)
