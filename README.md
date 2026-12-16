# VERBATIM

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="VERBATIM boot screen: two big quotation marks cut into thin green bars, between them the word VERBATIM as the chip says it, a bar for each frame; WORD FOR WORD, UNTIL IT ISN'T">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: the 27 words on the keys in three columns of nine, MY ANCIENT FATHER CRIES THEIR CLEVER CROW TOO IF, the word being said lit amber on green">
</p>
<p align="center">
  <img src="docs/screenshots/throat.png" width="320" alt="EDIT THROAT page: the word RED, BUZZ, 8.0 KHZ, the chip's ten coefficients K1 to K10 as bars; THROAT, MOUTH, VOICING, BITS">
  <img src="docs/screenshots/bend.png" width="320" alt="EDIT BEND page: the word HATES as its 15 frames, a bar each, green buzz and blue hiss; GLITCH, STUTTER, BACKWARDS, BUZZ">
</p>

> [!WARNING]
> Tested on a real FM-1, but use at your own risk.

VERBATIM is a **talking chip with a word on every key**, on the **M‑VAVE FM‑1**. Inside is a **TMS5100**, the speech
chip of the 1978 Speak & Spell, rebuilt from MAME's emulation: a buzz or a hiss goes through a 10‑stage lattice filter,
the throat, and every 25 ms a frame of about 50 bits tells it how to shape the next sound. VERBATIM knows **593 words**
coded that way, and the 27 keys say 27 of them. **Hold HOME** and 27 new ones are drawn at random. Play them in any
order, record them into the SEQ as sentences, then bend the chip until the words turn into gibberish. Or **make the
sentences sing**: set the ARP to NOTES and every word is sung on its notes, in the key and scale you choose.

- **593 words in memory**: nouns, verbs, colours, creatures, the sea and the sky, food, robot talk, numbers, the
  alphabet. Each is TMS5100 data, about 1,700 bits a second, the way the Speak & Spell kept its words.
- **Hold HOME: new words.** The **DECK** (ALGORITHM) says where they come from. **SENTENCE**: each column of nine keys
  is a sentence in waiting (*THE / GREEN / PARROT / EATS / A / TINY / MOON / SLOWLY / BECAUSE*), so a random draw still
  reads left to right. **SPELL**: A to Z and SPELL. **NUMBERS**, **ROBOT**, **CREATURES**, **SEA AND SKY**, **KITCHEN**,
  **ALL**. **SELECT** changes the last key's word by hand.
- **SEL: SAY IT AGAIN**, as the Speak & Spell's REPEAT key: the words you just played, again. **Hold SEL**: the same
  words the other way round.
- **The voice**: PITCH, SPEED (the pitch stays), MELODY (the word's own tune: flat, as spoken, sing‑song), OCT− / OCT+
  (a giant, a chipmunk).
- **The throat**: THROAT (the chip's clock: the formants move), MOUTH (the vowels shift), VOICING (whisper .. all buzz),
  BITS (49 bits a frame down to 13).
- **The bends**, circuit bending without a soldering iron: GLITCH (bits flip as the chip reads a frame), STUTTER,
  BACKWARDS, BUZZ (the TMS5100's chirp, the TMS5220's, a pulse, a saw).
- **ENV**: ATTACK, RELEASE, MODE (ONE SHOT, GATE, **FREEZE**: hold the key and the vowel holds, LOOP), SING.
- **It sings**: ARP again goes OFF, WORDS, **NOTES**. In NOTES the keys of the ARP page are notes, snapped to the KEY
  and SCALE of GLO (BUOY's and ORRERY's scales), and every word is sung on the ARP's note, the word's own tune flat.
  **SING** holds the vowel to fill the note, **GLIDE** slides between notes, **VIBRATO** comes in on long notes. The
  pitch moves and the mouth does not, so a word sung high keeps its vowels. The SINGER voice has it all set.
- **Random sentences**: the SEQ (32 steps) and the ARP say the words the keys have *now*, so HOLD HOME turns the same
  SEQ into a new sentence. Their RATE goes from 1 BAR to 1/32, dotted and triplets too.
- **Granular effects**: a GRAIN DELAY (its repeats re-pitched an octave down to an octave up, backwards or at
  random, climbing with FEEDBACK) and a GRAIN CLOUD (a reverb of scattered grains, with SHIMMER).
- An LFO (PITCH, SPEED, THROAT, GLITCH), the ARP (LATCH: hold ARP), 4 lanes of recorded knob
  moves, 9 voices and 8 USER slots. Every button does what it says; one page each.
- **Dinghy inside**: MIDI clock sync, MIDI in and out, USB audio, FM‑1 Mirror, the backup page.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.1** builds as `verbatim_0.0.1.fwsc` (on the `build` branch; a tagged release: `verbatim-0.0.1.fwsc`).
The host tests and the sound check pass.

## Build

VERBATIM builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow,
the JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS:
through Docker). `sh tests/run_host.sh` runs VERBATIM on your computer: the screens as PNG, the sound as WAV;
`python3 tests/sound_check.py` checks every word, the keys, the new words, SAY IT AGAIN, the modes, the speed, the
pitch, every voice and the worst case. Every push to `main` builds the package on GitHub and leaves it on the `build`
branch. A release is a pull request that raises the version and adds to the changelog: merging it tags it and
publishes the release.

**The words.** `tools/words.py` is the word bank. The *words* workflow (Actions > words > Run workflow) has a speech
program say them all on GitHub and leaves the recordings on the branch `speech`; `python3 tools/encode_words.py` codes
them as TMS5100 frames into `firmware/gen/verbatim_words.h`. Add a word, run both, and the FM‑1 knows it.

## Credits

VERBATIM is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI clock sync, MIDI,
mirror and backup kit), which carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work. The chip's tables and the way it works come from
[MAME](https://github.com/mamedev/mame)'s TMS5100 emulation (BSD-3-Clause; Frank Palazzolo, Couriersud, Jonathan
Gevaryahu). The words were said by SVOX Pico and coded by VERBATIM's own encoder: none comes from Texas Instruments'
ROMs. Its pages, the ARP, the SEQ and the motion lanes come from [ORRERY](https://github.com/jaak-stjaaques/Orrery), and
through it from [ROSIN](https://github.com/jaak-stjaaques/Rosin), [SKIRL](https://github.com/jaak-stjaaques/Skirl),
[LARSEN](https://github.com/jaak-stjaaques/Larsen), [SINEFX](https://github.com/jaak-stjaaques/SineFx),
[SWELL](https://github.com/jaak-stjaaques/Swell), [LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and
[BUOY](https://github.com/jaak-stjaaques/BUOY). The screen font is [IBM Plex Mono](https://github.com/IBM/plex).

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed parts. "Speak & Spell" and "TMS5100" are Texas Instruments'; VERBATIM is not made or
endorsed by them.
