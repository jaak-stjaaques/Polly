#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""VERBATIM's sound check: the firmware on the computer (the host build), driven through the FM-1's panel, and the
chip on its own (tests/say_words.c).

  python3 tests/sound_check.py

  WORDS     every word of the bank, said by the chip: none silent, none too short, none over the ceiling
  BOOT      power-on: it says its name once, then silence
  KEYS      every one of the 27 keys says a word (and the first column's words are not all the same)
  NEW WORDS hold HOME: the first key says another word than before
  AGAIN     three words, then SEL: the same three again, as long as the first time; hold SEL: the other way round
  MODES     a short tap: ONE SHOT says the whole word, GATE stops it; held 2 s: FREEZE and LOOP keep going, then stop
  RATE      the ARP at 1 BAR (100 BPM): a word every 2.4 s; the SEQ at 1 BAR: a step every 2.4 s
  SWING     GLO SWING full, the ARP at 1/4 (60 BPM): its words 1.33 s and 0.67 s apart, in turn
  SENTENCES a SEQ of three keys, then hold HOME: the same SEQ says other words (the keys' new ones)
  GRAINS    GRAIN DELAY at 1/4 (100 BPM), an octave up: a repeat 0.6 s after the word, its buzz an octave higher;
            GRAIN CLOUD full: a tail after the word, that dies away (no running away)
  SING      ARP NOTES latched on C3 (KEY C, MAJOR): a word is sung on C3 (period 7.64 ms), the word's tune flat;
            the latched note E3 instead: 6.07 ms. SING 100 %: a SEQ word fills its step (1/4: 0.6 s) instead of 0.3 s
  SPEED     SPEED 25 %: a word takes about four times as long as at 100 %
  PITCH     OCT+ : the buzz an octave up (the voiced part's period halved)
  SOUNDS    every factory voice, a phrase: LEVEL (RMS while it speaks), PEAK, DC
  WORST     everything bent at once: GLITCH, STUTTER, BITS 0, THROAT and VOICING full, the LFO on GLITCH, the space,
            the echo, the ARP latched
A scenario FAILS when PEAK > 17500 (the soft ceiling sits at 16000), the DC > 300, a sound is silent, or something
above does not happen. The WAVs: build/host/check/."""
import array
import math
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
BIN = OUT / "dinghy"
SAY = OUT / "say"
FS = 44100

OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC = range(14)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
FACTORY = ["VERBATIM", "ROBOT", "WHISPER", "GIANT", "CHIPMUNK", "BROKEN TOY", "CATHEDRAL", "MIRROR", "SINGER"]
fails = []


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    flags = ["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"', "-Ifirmware/hal",
             "-Ifirmware/src", "-Ifirmware/gen"]
    subprocess.run(flags + ["-o", str(BIN), "firmware/src/dinghy.c"], cwd=ROOT, check=True)
    subprocess.run(flags + ["-o", str(SAY), "tests/say_words.c"], cwd=ROOT, check=True)


def run(name, lines, end):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join(lines + [f"{end} end"]) + "\n")
    subprocess.run([str(BIN), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True, text=True)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        a = array.array("h", w.readframes(w.getnframes()))
    return a[0::2]


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if len(x) else 0.0


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)]


def peak(x):
    return max((abs(v) for v in x), default=0)


def sounding(a, t0, t1, floor=250):
    """how long something sounds between t0 and t1 (10 ms windows over the floor), in seconds"""
    w = int(FS * 0.01)
    return sum(1 for i in range(int(t0 * FS), int(t1 * FS) - w, w) if rms(a[i:i + w]) > floor) * 0.01


def last_sound(a, t0, t1, floor=250):
    w = int(FS * 0.01)
    last = t0
    for i in range(int(t0 * FS), int(t1 * FS) - w, w):
        if rms(a[i:i + w]) > floor:
            last = i / FS
    return last


def period(x):
    """the period of the buzz: the strongest autocorrelation peak between 2 and 12 ms"""
    n = len(x)
    best, bl = 0, 0
    m = sum(x) / n
    y = [v - m for v in x]
    for lag in range(int(FS * 0.002), int(FS * 0.012)):
        c = sum(y[i] * y[i + lag] for i in range(0, n - lag, 2))
        if c > best:
            best, bl = c, lag
    return bl / FS


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


DRY = ["100 btn 2", f"120 enc {K4} -50", "140 btn 2", f"160 enc {K4} -50", "200 btn 8"]   # FX: both MIXes 0


def words():
    print("WORDS")
    r = subprocess.run([str(SAY), str(OUT / "words.wav"), "report"], cwd=ROOT, check=True, capture_output=True, text=True)
    rows = [line.split("\t") for line in r.stdout.splitlines() if line.count("\t") == 3]
    short = [x[1] for x in rows if float(x[2]) < 0.08]
    loud = max(int(x[3]) for x in rows)
    check(len(rows) > 500 and not short and loud <= 17500,
          f"{len(rows)} words said; too short or silent: {short[:8] or 'none'}; the loudest peak {loud}")


def boot():
    print("BOOT")
    a = run("boot", [], 3500)
    s = sounding(a, 0, 2.0)
    check(0.25 < s < 1.5 and sounding(a, 2.2, 3.5) == 0, f"power-on: its name for {s:.2f} s, then silence")


def keys():
    print("KEYS")
    lines, t = DRY[:], 400
    for k in range(27):
        lines += [f"{t} keys {1 << k:#x}", f"{t + 100} keys 0"]
        t += 1500
    a = run("keys", lines, t + 500)
    silent = [k + 1 for k in range(27) if sounding(a, 0.4 + k * 1.5, 0.4 + k * 1.5 + 1.4) < 0.1]
    lens = {round(sounding(a, 0.4 + k * 1.5, 0.4 + k * 1.5 + 1.4), 2) for k in range(9)}
    check(not silent and len(lens) > 2, f"27 keys, each a word: silent {silent or 'none'}; {len(lens)} different lengths in the first column")


def new_words():
    print("NEW WORDS")
    a = run("new", DRY + ["400 keys 0x1", "500 keys 0", "2000 btndown 8", "2900 btnup 8", "3200 keys 0x1", "3300 keys 0"], 5000)
    x, y = seg(a, 0.4, 1.9), seg(a, 3.2, 4.7)
    n = min(len(x), len(y))
    dot = sum(x[i] * y[i] for i in range(0, n, 3))
    nx, ny = math.sqrt(sum(v * v for v in x[:n:3])), math.sqrt(sum(v * v for v in y[:n:3]))
    corr = dot / (nx * ny) if nx and ny else 1
    lx, ly = sounding(a, 0.4, 1.9), sounding(a, 3.2, 4.7)
    check(ly > 0.1 and (abs(lx - ly) > 0.04 or corr < 0.6), f"hold HOME: key 1 says {lx:.2f} s, then {ly:.2f} s (alike {corr:.2f})")


def again():
    print("AGAIN")
    a = run("again", DRY + ["400 keys 0x1", "500 keys 0", "1400 keys 0x2", "1500 keys 0", "2400 keys 0x4", "2500 keys 0",
                            "4000 btn 3", "9000 btndown 3", "9900 btnup 3"], 15000)
    first, second = sounding(a, 0.4, 3.9), sounding(a, 4.0, 8.9)
    back = sounding(a, 9.6, 14.9)
    check(first > 0.3 and abs(first - second) < 0.15 * first + 0.05 and abs(back - first) < 0.15 * first + 0.05,
          f"three words {first:.2f} s; SEL: again {second:.2f} s; hold SEL: the other way round {back:.2f} s")


def modes():
    print("MODES")
    # ONE SHOT, a tap: the whole word
    a = run("oneshot", DRY + ["400 keys 0x1", "430 keys 0"], 2500)
    whole = sounding(a, 0.4, 2.4)
    b = run("gate", DRY + ["300 btn 4", f"320 enc {K3} 1", "400 keys 0x1", "450 keys 0"], 2500)
    cut = sounding(b, 0.4, 2.4)
    check(cut < whole * 0.6 and whole > 0.2, f"a tap: ONE SHOT {whole:.2f} s, GATE {cut:.2f} s")
    for name, steps in (("FREEZE", 2), ("LOOP", 3)):
        c = run(name.lower(), DRY + ["300 btn 4", f"320 enc {K3} {steps}", "400 keys 0x1", "2400 keys 0"], 4500)
        end = last_sound(c, 0.4, 4.4)
        check(2.1 < end < 3.4 and sounding(c, 0.6, 2.3) > 1.2, f"{name}: held 2 s, it speaks till {end:.2f} s")


def onsets(a, t0, t1, floor=250):
    """where a word starts: 10 ms windows going over the floor after 150 ms of quiet"""
    w = int(FS * 0.01)
    out, quiet = [], 15
    for i in range(int(t0 * FS), int(t1 * FS) - w, w):
        if rms(a[i:i + w]) > floor:
            if quiet >= 15:
                out.append(i / FS)
            quiet = 0
        else:
            quiet += 1
    return out


def rate():
    print("RATE")
    a = run("arp_bar", DRY + ["300 btn 10", "320 btn 10", f"340 enc {K2} -20", "400 keys 0x1", "8000 keys 0"], 8000)
    on = onsets(a, 0.3, 7.9)
    gaps = [round(y - x, 2) for x, y in zip(on, on[1:])]
    check(len(gaps) >= 2 and all(abs(g - 2.4) < 0.05 for g in gaps), f"ARP 1 BAR: words {gaps} s apart (want 2.4)")
    b = run("seq_bar", DRY + ["300 btn 11", f"320 enc {K1} -20", "400 btn 13", "500 keys 0x1", "600 keys 0", "700 keys 0x1",
                              "800 keys 0", "900 btn 13", "1000 btn 12", "9000 btn 12"], 9000)
    on = onsets(b, 1.0, 8.9)
    gaps = [round(y - x, 2) for x, y in zip(on, on[1:])]
    check(len(gaps) >= 2 and all(abs(g - 2.4) < 0.08 for g in gaps), f"SEQ 1 BAR: steps {gaps} s apart (want 2.4)")


def swing():
    print("SWING")
    a = run("swing", DRY + ["250 btn 7", f"255 enc {K3} -40", f"260 enc {K4} 20", "300 btn 10", "320 btn 10", f"340 enc {K2} -3", "400 keys 0x1",
                            "8000 keys 0"], 8000)
    on = onsets(a, 0.3, 7.9)
    gaps = [round(y - x, 2) for x, y in zip(on, on[1:])]
    want = [1.33 if k % 2 == 0 else 0.67 for k in range(len(gaps))]
    check(len(gaps) >= 4 and all(abs(g - w) < 0.06 for g, w in zip(gaps, want)), f"SWING full, ARP 1/4: words {gaps} s apart")


def sentences():
    print("SENTENCES")
    rec = ["300 btn 11", f"320 enc {K1} -2", "400 btn 13", "500 keys 0x1", "600 keys 0", "700 keys 0x2", "800 keys 0",
           "900 keys 0x4", "1000 keys 0", "1100 btn 13"]
    a = run("sent_a", DRY + rec + ["1500 btn 12", "4500 btn 12"], 5000)
    b = run("sent_b", DRY + rec + ["1200 btndown 8", "2000 btnup 8", "2100 btn 11", "2500 btn 12", "5500 btn 12"], 6000)
    x, y = seg(a, 1.5, 4.5), seg(b, 2.5, 5.5)
    pa, pb = [round(sounding(a, 1.5 + k, 2.5 + k), 2) for k in range(3)], [round(sounding(b, 2.5 + k, 3.5 + k), 2) for k in range(3)]
    n = min(len(x), len(y))
    dot = sum(x[i] * y[i] for i in range(0, n, 3))
    nx, ny = math.sqrt(sum(v * v for v in x[:n:3])), math.sqrt(sum(v * v for v in y[:n:3]))
    corr = dot / (nx * ny) if nx and ny else 1
    check(rms(y) > 300 and corr < 0.5, f"the same SEQ after HOLD HOME: other words (alike {corr:.2f}; lengths {pa} -> {pb})")


def grains():
    print("GRAINS")
    # the voice flat and all buzz (a clear period); GRAIN DELAY: MIX full, FEEDBACK 0, TIME 1/4, OCT UP
    base = [f"220 enc {K3} -25", "240 btn 6", f"260 enc {K3} 25", "280 btn 2", f"290 enc {K3} -50", f"295 enc {K4} 50",
            f"300 enc {K1} 1", f"305 enc {K2} 2", "310 btn 2", f"315 enc {K4} -50", "320 btn 8"]
    a = run("gdelay", base + ["400 keys 0x1", "500 keys 0"], 3000)
    on = onsets(a, 0.3, 2.9, 150)
    p0 = period(seg(a, on[0] + 0.1, on[0] + 0.25)) if on else 0
    p1 = period(seg(a, on[1] + 0.1, on[1] + 0.25)) if len(on) > 1 else 0
    gap = on[1] - on[0] if len(on) > 1 else 0
    check(0.5 < gap < 0.7 and p1 and 1.7 < p0 / p1 < 2.3,
          f"GRAIN DELAY 1/4, OCT UP: a repeat {gap:.2f} s later, its buzz {p0 * 1000:.2f} -> {p1 * 1000:.2f} ms")
    b = run("gcloud", ["100 btn 2", f"110 enc {K4} -50", "120 btn 2", f"130 enc {K1} 50", f"140 enc {K2} 50", f"150 enc {K4} 50",
                       "200 btn 8", "400 keys 0x1", "500 keys 0"], 12000)
    word_end = last_sound(run("gdry", DRY + ["400 keys 0x1", "500 keys 0"], 3000), 0.4, 2.9)
    t1, t2 = rms(seg(b, word_end + 0.1, word_end + 0.6)), rms(seg(b, 9.0, 11.9))
    check(t1 > 300 and t2 < t1 * 0.1 and peak(b) <= 17500,
          f"GRAIN CLOUD full: the tail {t1:.0f} after the word, {t2:.0f} 9 s on; PEAK {peak(b)}")


SING_BASE = DRY + ["210 btn 6", f"220 enc {K3} 25", "230 btn 8"]   # (all buzz: a clear period)


def notes_latched(bit, t=300):
    return [f"{t} btn 10", f"{t + 20} btn 10", f"{t + 40} btn 10", f"{t + 100} btndown 10", f"{t + 900} btnup 10",
            f"{t + 1000} keys {bit:#x}", f"{t + 1100} keys 0", f"{t + 1200} btn 8"]


def sing():
    print("SING")
    for name, bit, want in (("C3", 1 << 7, 1 / 130.81), ("E3", 1 << 11, 1 / 164.81)):
        a = run(f"sing_{name}", SING_BASE + notes_latched(bit) + ["2000 keys 0x1", "2100 keys 0"], 3500)
        on = onsets(a, 1.9, 3.4, 150)
        p = period(seg(a, on[0] + 0.08, on[0] + 0.22)) if on else 0
        check(abs(p - want) < want * 0.03, f"ARP NOTES on {name}: a word sung at {p * 1000:.2f} ms (want {want * 1000:.2f})")
    seqrec = ["2000 btn 11", f"2010 enc {K1} -4", "2020 btn 13", "2100 keys 0x1", "2200 keys 0", "2300 keys 0x1", "2400 keys 0",
              "2500 btn 13", "2600 btn 12", "6000 btn 12"]
    lens = []
    for amt in (0, 100):
        lines = SING_BASE + notes_latched(1 << 7) + ["1600 btn 4", f"1610 enc {K4} {amt // 2}", "1620 btn 8"] + seqrec
        a = run(f"sing_fill{amt}", lines, 6500)
        lens.append(sounding(a, 2.6 + 0.6, 2.6 + 1.2))
    check(lens[0] < 0.45 and lens[1] > 0.48, f"SING 100 %: a SEQ word lasts {lens[1]:.2f} s of its 0.6 s step (SING OFF: {lens[0]:.2f} s)")


def speed():
    print("SPEED")
    a = run("normal", DRY + ["400 keys 0x1", "500 keys 0"], 3000)
    b = run("slow", DRY + [f"300 enc {K2} -25", "400 keys 0x1", "500 keys 0"], 6000)
    n, s = last_sound(a, 0.4, 2.9) - 0.4, last_sound(b, 0.4, 5.9) - 0.4
    check(3.0 < s / max(n, 0.01) < 5.0, f"SPEED 25 %: {s:.2f} s against {n:.2f} s ({s / max(n, 0.01):.1f} x)")


def pitch():
    print("PITCH")
    # the voice flat (MELODY 0), all buzz (VOICING full), a long word: the period of the buzz, then OCT+
    base = DRY + [f"220 enc {K3} -25", "240 btn 6", f"260 enc {K3} 25", "280 btn 8"]
    a = run("pitch0", base + ["400 keys 0x1", "500 keys 0"], 2500)
    b = run("pitch1", base + ["300 btn 1", "400 keys 0x1", "500 keys 0"], 2500)
    pa, pb = period(seg(a, 0.5, 0.7)), period(seg(b, 0.5, 0.7))
    ratio = pa / pb if pb else 0
    check(1.8 < ratio < 2.2, f"OCT+: the buzz's period {pa * 1000:.2f} ms -> {pb * 1000:.2f} ms ({ratio:.2f} x, want 2)")


PHRASE = ["400 keys 0x1", "600 keys 0", "1200 keys 0x2", "1400 keys 0", "2000 keys 0x4", "2200 keys 0",
          "2800 keys 0x8", "3000 keys 0", "3600 keys 0x10", "3800 keys 0"]


def sounds():
    print("SOUNDS")
    for i, name in enumerate(FACTORY):
        a = run(f"sound{i}", [f"100 enc {E_PRE} {i}"] + PHRASE, 6000)
        x = seg(a, 0.4, 5.9)
        pk, lv, dc = peak(x), rms([v for v in x if abs(v) > 30]), sum(x) / len(x)
        check(pk <= 17500 and lv > 400 and abs(dc) < 300, f"{name:12s} LEVEL {lv:6.0f}  PEAK {pk:6d}  DC {dc:5.0f}")


def worst():
    print("WORST")
    lines = ["100 btn 6", f"120 enc {K1} 50", f"130 enc {K3} 50", f"140 enc {K4} -50",            # THROAT up, all buzz, BITS 0
             "200 btn 6", f"220 enc {K1} 50", f"230 enc {K2} 50", f"240 enc {K3} 50",          # BEND: all of it
             "300 btn 2", f"310 enc {K1} 50", f"315 enc {K2} -2", f"320 enc {K3} 50", f"330 enc {K4} 50",   # GRAIN DELAY full, octave up
             "340 btn 2", f"345 enc {K1} 50", f"350 enc {K2} 50", f"355 enc {K3} 50", f"360 enc {K4} 50",   # GRAIN CLOUD full
             "400 btn 5", "420 btn 5", f"440 enc {K1} 3", f"460 enc {K3} 50",                   # LFO on GLITCH
             "500 btn 8", f"520 enc {K1} 24", f"530 enc {K4} 10",                               # PITCH up, LEVEL full
             "600 btndown 10", "1400 btnup 10", "1500 keys 0x155", "2500 keys 0"]               # the ARP latched
    a = run("worst", lines, 9000)
    x = seg(a, 1.5, 9.0)
    pk, dc = peak(x), sum(x) / len(x)
    check(pk <= 17500 and abs(dc) < 300 and rms(x) > 300, f"everything bent at once: PEAK {pk}  DC {dc:.0f}  RMS {rms(x):.0f}")


if __name__ == "__main__":
    build()
    for f in (words, boot, keys, new_words, again, modes, rate, swing, sentences, grains, sing, speed, pitch, sounds, worst):
        f()
    print("SOUND CHECK PASSED" if not fails else f"SOUND CHECK: {len(fails)} FAILED")
    sys.exit(1 if fails else 0)
