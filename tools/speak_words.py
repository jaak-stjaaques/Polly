#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Say every word of the bank (tools/words.py) with a speech program, into build/speech/<engine>/NNN.wav.

   python3 tools/speak_words.py pico      SVOX Pico (pico2wave, Apache-2.0), US English
   python3 tools/speak_words.py espeak    eSpeak NG (espeak-ng, GPL-3.0), US English

The words workflow (.github/workflows/words.yml) runs this on GitHub; tools/encode_words.py codes the WAV files as
TMS5100 frames. The recordings are only a step on the way: VERBATIM keeps the frames, not the sound.
"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from words import words  # noqa: E402

root = Path(__file__).resolve().parent.parent
engine = sys.argv[1] if len(sys.argv) > 1 else "pico"
out = root / "build/speech" / engine
out.mkdir(parents=True, exist_ok=True)
for i, (shown, spoken, kind) in enumerate(words()):
    wav = out / f"{i:03d}.wav"
    if engine == "pico":
        subprocess.run(["pico2wave", "-l", "en-US", "-w", str(wav), spoken], check=True)
    else:
        subprocess.run(["espeak-ng", "-v", "en-us", "-s", "150", "-w", str(wav), spoken], check=True)
(out / "words.txt").write_text("".join(f"{i:03d} {s} | {p}\n" for i, (s, p, k) in enumerate(words())))
print(len(words()), "words ->", out)
