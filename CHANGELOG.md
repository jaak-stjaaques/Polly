# Changelog

## 0.0.1

The first VERBATIM, on Dinghy (taken from ORRERY 0.0.2's platform and pages): a TMS5100 speech chip with a word on
every key. See [the operator manual](docs/OPERATOR-MANUAL.md).

- **The chip**: the TMS5100 as MAME emulates it, with its own tables: a chirp or a hiss through a 10-stage lattice
  filter, a frame every 25 ms, the 14-bit arithmetic and the clipped output.
- **593 words** coded as TMS5100 frames (about 1,700 bits a second), said by SVOX Pico and coded by
  `tools/encode_words.py`.
- **Hold HOME: 27 new words** from the DECK (ALGORITHM): ALL, SENTENCE (each column of keys a sentence), SPELL,
  NUMBERS, ROBOT, CREATURES, SEA AND SKY, KITCHEN. HOME shows the words as they sit on the keys. **SELECT** changes
  the last key's word.
- **SEL: SAY IT AGAIN**; hold SEL: the other way round.
- HOME: PITCH, SPEED, MELODY, LEVEL. EDIT: THROAT, MOUTH, VOICING, BITS; EDIT again: GLITCH, STUTTER, BACKWARDS,
  BUZZ. ENV: ATTACK, RELEASE, MODE (ONE SHOT, GATE, FREEZE, LOOP), DRAWL. OCT− / OCT+: the voice by octaves.
- The FX, LFO (PITCH, SPEED, THROAT, GLITCH), ARP and SEQ (words, and 4 motion lanes) of ORRERY; GLO: the keys
  transpose the SEQ and the ARP. 8 voices: VERBATIM, ROBOT, WHISPER, GIANT, CHIPMUNK, BROKEN TOY, CATHEDRAL, MIRROR.
- At power-on it says its name, once.
