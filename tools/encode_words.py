#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Code every word of the bank as TMS5100 frames: firmware/gen/verbatim_words.h.

   python3 tools/encode_words.py [build/speech/pico]

The recordings come from tools/speak_words.py (the words workflow leaves them on the branch `speech`). Each word is cut
into frames of 25 ms (40 a second, as on the chip) and each frame is coded the way the Speak & Spell's words were:

  ENERGY   4 bits   how loud (0: a silent frame, 15: the end of the word)
  REPEAT   1 bit    the same mouth as the frame before (no K bits follow)
  PITCH    5 bits   the period of the buzz (0: no buzz, a whisper: unvoiced)
  K1..K4   5 5 4 4  the shape of the mouth and throat: the first four reflection coefficients of a 10-stage lattice
  K5..K10  4 4 4 3 3 3  the other six (voiced frames only)

  a voiced frame 49 bits, an unvoiced one 28, a repeat 10, silence 4: about 1,700 bits a second.

How: the recording at 8 kHz; linear prediction (autocorrelation, Levinson-Durbin) on a pre-emphasised 30 ms Hamming
window gives the ten reflection coefficients, each one set to the nearest value the chip has (tools/tms5100.py, MAME's
tables); YIN finds the pitch and says voiced or not; each word's tune is moved so that its middle sits at 110 Hz (the
chip's pitches go from 52 to 195 Hz); the energy is chosen so that the chip's output has the recording's loudness.
"""
import math
import sys
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tms5100 as T  # noqa: E402
from words import words, DECKS, SENTENCE, NOUNS, KINDS  # noqa: E402

root = Path(__file__).resolve().parent.parent
FS = 8000
HOP = 200                                       # 25 ms
WIN = 240                                       # 30 ms
PRE = 0.9375


def load(path):
    with wave.open(str(path)) as w:
        sr, n = w.getframerate(), w.getnframes()
        x = np.frombuffer(w.readframes(n), dtype=np.int16).astype(np.float64) / 32768.0
    return x, sr


def resample(x, sr, to):
    from scipy.signal import resample_poly
    g = math.gcd(sr, to)
    return resample_poly(x, to // g, sr // g)


def levinson(r, order=10):
    a = np.zeros(order + 1)
    a[0] = 1.0
    err = r[0]
    k = np.zeros(order)
    for i in range(1, order + 1):
        acc = r[i] + np.dot(a[1:i], r[i - 1:0:-1])
        ki = -acc / err if err > 0 else 0.0
        ki = max(-0.999, min(0.999, ki))
        k[i - 1] = ki
        a_new = a.copy()
        for j in range(1, i):
            a_new[j] = a[j] + ki * a[i - j]
        a_new[i] = ki
        a = a_new
        err *= 1 - ki * ki
    return k, err


def yin(frame, sr, fmin=60, fmax=420):
    """(f0, aperiodicity) of a frame"""
    tmin, tmax = int(sr / fmax), int(sr / fmin)
    n = len(frame) - tmax
    if n < tmax:
        return 0.0, 1.0
    d = np.array([np.sum((frame[:n] - frame[t:t + n]) ** 2) for t in range(tmax + 1)])
    cm = np.ones_like(d)
    cs = np.cumsum(d[1:])
    cm[1:] = d[1:] * np.arange(1, tmax + 1) / np.maximum(cs, 1e-12)
    t = tmin
    while t < tmax:
        if cm[t] < 0.15:
            while t + 1 < tmax and cm[t + 1] < cm[t]:
                t += 1
            break
        t += 1
    else:
        t = tmin + int(np.argmin(cm[tmin:tmax]))
    if 0 < t < tmax:                            # parabolic
        a, b, c = cm[t - 1], cm[t], cm[t + 1]
        den = a - 2 * b + c
        tt = t + (0.5 * (a - c) / den if den else 0)
    else:
        tt = t
    return sr / tt, float(cm[t])


def nearest(table, v):
    return int(np.argmin([abs(t - v) for t in table]))


CH = np.array(T.CHIRP_5100, dtype=np.float64)
CH_E = float(np.sum(CH[:51] ** 2))


def analyse(path):
    x, sr = load(path)
    x16 = resample(x, sr, 16000)
    x8 = resample(x, sr, FS)
    pre = np.append(x8[0], x8[1:] - PRE * x8[:-1])
    nf = len(x8) // HOP
    win = np.hamming(WIN)
    frames = []
    for i in range(nf):
        c = i * HOP + HOP // 2
        a = c - WIN // 2
        seg = np.zeros(WIN)
        lo, hi = max(a, 0), min(a + WIN, len(pre))
        seg[lo - a:hi - a] = pre[lo:hi]
        rms = math.sqrt(np.mean(pre[max(c - HOP // 2, 0):c + HOP // 2] ** 2) + 1e-20)
        s = seg * win
        r = np.array([np.dot(s[:WIN - j], s[j:]) for j in range(11)])
        r[0] *= 1.0001                          # (a little white noise: no infinite peaks)
        lagw = np.exp(-0.5 * (2 * np.pi * 50 * np.arange(11) / FS) ** 2)
        r *= lagw                               # (and the formants a little wider)
        k, err = levinson(r) if r[0] > 1e-12 else (np.zeros(10), 1.0)
        c16 = c * 2
        f16 = x16[max(c16 - 448, 0):c16 + 448]
        f0, ap = yin(f16, 16000) if len(f16) > 600 else (0.0, 1.0)
        frames.append({"k": k, "rms": rms, "f0": f0, "ap": ap, "raw": math.sqrt(np.mean(x8[max(c - 100, 0):c + 100] ** 2) + 1e-20)})
    return frames


def code_word(frames, gain):
    """the frames -> [(e, p, kidx[10])] (e 15: stop)"""
    peak = max(f["raw"] for f in frames)
    # voiced: periodic and not too quiet; then smooth single-frame flips
    v = [f["ap"] < 0.25 and f["raw"] > peak * 0.04 and 60 < f["f0"] < 420 for f in frames]
    for i in range(1, len(v) - 1):
        if v[i - 1] == v[i + 1] != v[i]:
            v[i] = v[i - 1]
    f0s = [f["f0"] for f, vv in zip(frames, v) if vv]
    shift = 110.0 / float(np.median(f0s)) if f0s else 1.0
    out = []
    prev_k = None
    for f, vv in zip(frames, v):
        loud = f["raw"] > peak * 0.012
        if not loud:
            out.append((0, 0, None))
            prev_k = None
            continue
        if vv:
            period = FS / (f["f0"] * shift)
            p = 1 + nearest(T.PITCH[1:], period)
        else:
            p = 0
        n_k = 10 if p else 4
        kidx = [nearest(T.K[i], f["k"][i] * 512) for i in range(n_k)] + [None] * (10 - n_k)
        kq = [T.K[i][kidx[i]] / 512 for i in range(n_k)]
        g = 1.0 / math.sqrt(max(np.prod([1 - kk * kk for kk in kq]), 1e-6))
        if p:
            exc = math.sqrt(CH_E / T.PITCH[p])
        else:
            exc = 64.0
        want = f["rms"] * gain
        e_val = want / (exc / 8.0 * g)
        e = 1 + int(np.argmin([abs(math.log((t + 0.5) / (e_val + 0.5))) for t in T.ENERGY[1:15]]))
        if T.ENERGY[e] == 0:
            e = 0
        if e == 0:
            out.append((0, 0, None))
            prev_k = None
            continue
        out.append((e, p, kidx))
    # trim silence at both ends, then a stop frame
    while out and out[0][0] == 0:
        out.pop(0)
    while out and out[-1][0] == 0:
        out.pop()
    return out


class Bits:
    def __init__(self):
        self.b = []

    def put(self, v, n):
        for i in range(n - 1, -1, -1):
            self.b.append((v >> i) & 1)

    def bytes(self):
        b = self.b + [0] * (-len(self.b) % 8)
        return [int("".join(map(str, b[i:i + 8])), 2) for i in range(0, len(b), 8)]


def pack(coded):
    """TMS5100 frames -> bytes (MSB first). A frame that keeps the last frame's mouth closely is a REPEAT."""
    bits = Bits()
    last = None                                 # (voiced, kidx) of the last frame that sent its K
    nbits = 0
    for e, p, kidx in coded:
        if e == 0:
            bits.put(0, 4)
            last = None
            continue
        bits.put(e, 4)
        voiced = p != 0
        rep = False
        if last and last[0] == voiced:
            n = 10 if voiced else 4
            dist = sum(abs(kidx[i] - last[1][i]) for i in range(n))
            rep = dist <= 1 and abs(kidx[0] - last[1][0]) == 0
        bits.put(1 if rep else 0, 1)
        bits.put(p, 5)
        if rep:
            continue
        n = 10 if voiced else 4
        for i in range(n):
            bits.put(kidx[i], T.KBITS[i])
        last = (voiced, kidx)
    bits.put(15, 4)
    return bits.bytes(), len(bits.b)


def main():
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "build/speech/pico"
    bank = words()
    analysed = [analyse(src / f"{i:03d}.wav") for i in range(len(bank))]
    # one gain for the whole bank: the loud frames (99th percentile) at an output of about 420 (of +-2047)
    loud = np.percentile([f["rms"] for fr in analysed for f in fr], 99)
    gain = 420.0 / loud
    data, offs, total_bits, nframes = [], [], 0, []
    for fr in analysed:
        coded = code_word(fr, gain)
        b, n = pack(coded)
        offs.append(len(data))
        data += b
        total_bits += n
        nframes.append(len(coded))
    offs.append(len(data))
    secs = sum(nframes) * 0.025
    print(f"{len(bank)} words, {len(data)} bytes, {secs:.1f} s of speech, {total_bits / secs:.0f} bits a second, "
          f"longest {max(nframes)} frames")
    write_header(bank, data, offs, nframes)


def c_array(ctype, name, vals, per=20):
    rows = [", ".join(str(v) for v in vals[i:i + per]) for i in range(0, len(vals), per)]
    return f"static const {ctype} {name}[{len(vals)}] = {{\n    " + ",\n    ".join(rows) + "\n};\n"


def write_header(bank, data, offs, nframes):
    kinds = list(KINDS)
    names, noff = bytearray(), []
    for shown, _, _ in bank:
        noff.append(len(names))
        names += shown.encode() + b"\0"
    kind_ix = {k: i for i, k in enumerate(kinds)}
    h = ["/* Generated by tools/encode_words.py: do not edit. VERBATIM's words, as TMS5100 frames (see that file). */",
         "#pragma once", "", f"#define NWORDS {len(bank)}u", f"#define NKINDS {len(kinds)}u", f"#define WORD_FRAMES_MAX {max(nframes) + 1}u", ""]
    h += [f"enum {{ {', '.join('K_' + k for k in kinds)} }};", ""]
    h.append(c_array("uint8_t", "word_bits", data, 24))
    h.append(c_array("uint32_t", "word_off", offs, 10))
    h.append(c_array("uint16_t", "word_name_off", noff, 12))
    h.append("static const char word_names[] =")
    s = names.decode()
    parts = s.split("\0")[:-1]
    for i in range(0, len(parts), 10):
        h.append("    \"" + "".join(p + "\\0" for p in parts[i:i + 10]) + "\"")
    h[-1] += ";"
    h.append("")
    h.append(c_array("uint8_t", "word_kind", [kind_ix[k] for _, _, k in bank], 30))
    # the decks
    h.append(f"#define NDECKS {len(DECKS)}u")
    h.append("static const char *const deck_names[NDECKS] = {" + ", ".join(f'"{n}"' for n, _ in DECKS) + "};")
    masks = []
    for n, ks in DECKS:
        m = 0
        for k in (ks or []):
            m |= 1 << kind_ix[k]
        masks.append(m)
    h.append(c_array("uint32_t", "deck_kinds", masks))
    sent = []
    for k in SENTENCE:
        m = 0
        for kk in (NOUNS if k == "NOUN" else [k]):
            m |= 1 << kind_ix[kk]
        sent.append(m)
    h.append(c_array("uint32_t", "sentence_kinds", sent))
    (root / "firmware/gen/verbatim_words.h").write_text("\n".join(h) + "\n")
    print("firmware/gen/verbatim_words.h")


if __name__ == "__main__":
    main()
