# Licensing

VERBATIM and its Dinghy foundation are free software under the GNU General Public License, version 3 only (`GPL-3.0-only`, full text in
`LICENSE`). You may use, study, change and share it. If you give someone a firmware built from it, give them its
complete source under the same licence too.

## VERBATIM

- The app (`firmware/src/dinghy.c`): the decks and the words on the keys, SAY IT AGAIN, the voices, the pages and what
  they draw; the sound (`firmware/src/verbatim.h`): the voice that says the words, the bends (MOUTH, VOICING, BITS,
  GLITCH, STUTTER, BACKWARDS, BUZZ), the envelope's modes, singing (SING, GLIDE, VIBRATO, the ARP's NOTES), the GRAIN DELAY and the GRAIN CLOUD; the word bank and its tools (`tools/words.py`,
  `tools/speak_words.py`, `tools/encode_words.py`, `.github/workflows/words.yml`), `tools/gen_tables.py`,
  `tools/gen_boot_logo.py`, `tools/make_card.py`, `tests/sound_check.py`, `tests/say_words.c`, the docs and the screens:
  jaak-stjaaques, written with Claude (Anthropic).
- **The chip**: the lattice filter, the chirp and noise excitation, the interpolation between frames and the 14-bit
  arithmetic in `verbatim.h` follow MAME's TMS5100 / TMS5110 emulation (`src/devices/sound/tms5110.cpp`), and its tables
  (`tools/tms5100.py`, `firmware/gen/verbatim_tables.h`: the TMS5100's energy, pitch, ten reflection-coefficient and
  chirp tables, and the later chips' chirp) are MAME's `tms5110r.hxx`: copyright-holders Frank Palazzolo, Couriersud,
  Jonathan Gevaryahu, under the BSD-3-Clause licence (below). Thanks to the people who decapped and dumped the chips.
- **The words** (`firmware/gen/verbatim_words.h`) are VERBATIM's own: said by SVOX Pico (`pico2wave`, Apache-2.0) on
  GitHub's machines and coded into TMS5100 frames by `tools/encode_words.py`. Only the frames are in the firmware; no
  word comes from Texas Instruments' ROMs.
- From the same author's **ORRERY** (and through it **ROSIN**, **SKIRL**, **LARSEN**, **SINEFX**, **SWELL**,
  **LOOPHEADS**, **BUOY**): the IBM Plex Mono screen font (`ui_font.h`, `tools/gen_ui_font.py`), the text drawing over a
  colour in `gfx.c`, the page layout, the ARP, the SEQ and its motion lanes, the limiter, the scales (`scale.h`, BUOY's), and
  the main loop's way of drawing only what changed.
- The ideas it plays with belong to everyone: linear predictive coding (LPC) and the lattice filter, the talking toys of
  1978, circuit bending.
- The boot screen is [two quotation marks cut into the chip's bars, the word VERBATIM between them as the chip says
  it](assets/verbatim-boot.png) (`assets/logo.png`), drawn by `tools/gen_boot_logo.py`; it replaces Dinghy's logo.

### MAME's TMS5100 tables and emulation: BSD-3-Clause

Copyright (c) Frank Palazzolo, Couriersud, Jonathan Gevaryahu (the MAME team).

Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following
   disclaimer.
2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following
   disclaimer in the documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Who made what (Dinghy)

| | |
| --- | --- |
| The platform: `firmware/hal/`, `firmware/loader/`, `crt0.S`, `app.ld`, `firmware/src/` (`usb.c`, `ota.c`, `recovery.c`, `lcd.c`, `gfx.c`, `libc.c`, `bootguard.h`, `uac_fir.h`), `tools/` | Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments ([Felucca](https://github.com/hugelton/Felucca)), with the changes of [SLOOP](https://github.com/isod89/sloop-fm1) (isod89) |
| The SMK-37 board layer: `firmware/hal/smk_input.h`, `fm1_flash_map.h`, the SMK-37 parts of `fm1_cc.h`, `fm1_flash.h`, `fm1_lcd_hw.h`, `lcd.c`, `ota.c`, `bootguard.h`, `firmware/loader/`, `tools/fm1pkg_make.py`, `tools/fm1_install.py`, `tools/build.py`; `firmware/src/smk_wheel.h`; `tests/ota_test.c`, `ldr_test.c`, `install_test.py`, `smk_wheel_test.c`, `smk_pkg_test.py` | Copyright (C) 2026 M. Geisler (genkigenki/makkuro), from [genkigenki/sloop-fm1](https://github.com/genkigenki/sloop-fm1) branch `smk37` (the reference port of the [fm1-to-smk37](https://github.com/genkigenki/fm1-to-smk37) kit) |
| The TRS MIDI IN `firmware/src/midi_uart.c` | Felucca's, as sloopDX carries it, with the ring read by content from Felucca [Salt] 0.9-salt14 by ChanceTheMaker (found by keremimo) |
| The update loader's screen: `firmware/loader/ldr_screen.c`, `tests/ldr_screen_test.c` | Copyright (C) 2026 zvenson (from OberVave, the Firmware Hub's look); the idea, a loader that draws, its 5 x 7 letters and the order of things from [Skiff](https://github.com/illuminus5/skiff) by illuminus5, GPL-3.0 |
| From OberVave: the storage (blobs, slots), `LCD_IDLE`, the SMK-37 wiring of `platform.c`, `store.h`, the pad event queue in `smk_input.h`, `tests/smk_flash_test.c`, `tests/run_tests.sh`, the CI workflow | Copyright (C) 2026 zvenson |
| From OberVave (0.6): `firmware/src/kit_clock.h` (the MIDI clock lock), `kit_midi.h`, `kit_backup.h`, `kit_link.h`, `kit_mirror.h` and the mirror hooks in `lcd.c`, `MIDI_RT_HOOK` in `usb.c` and `midi_uart.c`; `tests/clock_sync_test.py`, `tests/backup_test.c` | Copyright (C) 2026 zvenson; the backup asked for by dmochen (zvenson/obervave#15) |
| The wiring `platform.c`, the host mode `tests/`, Dinghy's own docs (`docs/API.md`, `RULES.md`, `SMK37.md`, `MAKE-IT-YOURS.md`); Dinghy's sine app, which SWELL's, SINEFX's, LARSEN's, SKIRL's, ROSIN's, ORRERY's and then VERBATIM's `dinghy.c` replaced | zvenson |

## Third-party material

| What | Licence | Where |
| --- | --- | --- |
| The screen mirror: `firmware/src/screen_mirror/` (`screen_mirror.c`, `.h`), Copyright (c) 2026 Patrick F. Kellogg, for his [FM-1 Mirror](https://github.com/pfkellogg/fm1-mirror) app | MIT | `firmware/src/screen_mirror/LICENSE` |
| IBM Plex Mono Medium, rendered into `firmware/gen/ui_font.h` | SIL OFL 1.1 | `assets/fonts/IBMPlexMono-OFL.txt` |
| Terminus font 8x16 (ter-u16n), rendered into `firmware/gen/felucca_font.h` | SIL OFL 1.1 | `assets/fonts/Terminus-LICENSE.txt` |
| SVOX Pico (`pico2wave`): it said the words on GitHub's machines (`.github/workflows/words.yml`); it is not in the firmware or this tree | Apache-2.0 | <https://android.googlesource.com/platform/external/svox> |
| JieLi AC79 SDK: `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` are read from your SDK checkout at build time and placed in the package; no SDK files are in this tree | Apache-2.0 | <https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK> |

## Trademarks

"Felucca" and "Hügelton Instruments" are names of Hügelton Instruments; "M-VAVE", "FM-1", "SMK-37" and "MKE-P37"
belong to their owners. "Texas Instruments", "TMS5100" and "Speak & Spell" are Texas Instruments'. VERBATIM and
Dinghy are not made or endorsed by any of them.
