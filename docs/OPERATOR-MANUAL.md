# VERBATIM operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: two big quotation marks cut into thin green bars, between them the word VERBATIM as the chip says it, a bar for each frame; VERBATIM, WORD FOR WORD, UNTIL IT ISN'T"></p>

In 1978 Texas Instruments put a talking chip in a toy, the Speak & Spell. The chip, the **TMS5100**, does not play
recordings. It holds a little model of a **throat**: a buzz (the vocal cords) or a hiss (breath) goes through a filter
of 10 stages (the shape of the mouth). Every 25 ms a **frame** of about 50 bits tells it how loud, at what pitch,
buzz or hiss, and the ten numbers of the mouth's shape. A word is 10 to 35 frames.

VERBATIM is that chip in the FM-1, with **a word on every key**.

- **593 words** are in memory, coded as TMS5100 frames. The 27 keys say 27 of them; the HOME page shows which.
- **Hold HOME**: 27 new words, drawn at random from the **DECK** you choose with **ALGORITHM**.
- **SEL** says the words you just played **again**. Hold SEL: the other way round.
- Then **bend the chip**: move its throat, take bits away, flip them as it reads, make it stutter or read backwards.
  The words turn into gibberish, and that is allowed.
- The **SEQ** records words, so you can program sentences; the **ARP** says the words you hold, one after another.

```
 a key ─► its WORD (593 in memory, 27 on the keys: HOLD HOME, DECK)
            │  frame by frame, 40 a second (SPEED, DRAWL, STUTTER, BACKWARDS, GLITCH)
            ▼
   ENERGY, PITCH (+ PITCH, MELODY, OCT), BUZZ or HISS (VOICING, BUZZ), K1..K10 (MOUTH, BITS)
            │
   buzz / hiss ─► the 10-stage lattice (THROAT: the chip's clock) ─► ENV ─┬─────────────────┬─► LIMITER ─► out
                                                                          ├─► GRAIN DELAY ──┤
                                                                          └─► GRAIN CLOUD ──┘
```

At power-on VERBATIM says its name once, then waits for you.

## How the chip talks

A frame holds:

| | bits | |
| --- | --- | --- |
| ENERGY | 4 | how loud (0: a pause; 15: the end of the word) |
| REPEAT | 1 | the same mouth as the frame before (then no K bits follow) |
| PITCH | 5 | the period of the buzz; 0: no buzz, a hiss (an *s*, an *f*, a whisper) |
| K1 .. K4 | 5 5 4 4 | the mouth's shape, roughly: the first two vowels' resonances |
| K5 .. K10 | 4 4 4 3 3 3 | the finer shape (only when it buzzes) |

That is **49 bits** for a buzzing frame. Between two frames the chip slides from one shape to the next, which is why
it sounds like speech and not like a list of noises. The ten **K** numbers are *reflection coefficients*: each stage of
the filter is a joint in a tube, and K says how much of the sound bounces back there.

VERBATIM's words were said by a speech program, cut into 25 ms frames and coded into exactly these bits by
`tools/encode_words.py`. Their tune is moved so that the middle of each word sits at 110 Hz, as the chip's own voice.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | The words on the keys. **Hold HOME: 27 new words.** |
| **FX** | GRAIN DELAY. FX again: GRAIN CLOUD. |
| **EDIT** | THROAT: the chip's throat. EDIT again: BEND. |
| **ENV** | How a key says its word: ATTACK, RELEASE, MODE, DRAWL. |
| **LFO** | The LFO. LFO again: on / off. |
| **ARP** | The arpeggiator. ARP again: on / off. **Hold ARP: LATCH** (the words keep coming when you let go). |
| **SEQ** | The sequencer and the motion lanes. Hold SEQ: clear the words. |
| **GLO** | Tempo, MIDI; here the keys transpose the SEQ and the ARP. |
| **SEL** | **SAY IT AGAIN**: the last words you played (a pause of 3 seconds starts a new sentence). **Hold SEL**: the same words, the last one first. While recording words with the transport stopped: a rest. |
| **OCT− / OCT+** | The voice an octave down or up (−2 .. +2): a giant, a chipmunk. |
| **PLAY** | Starts and stops the SEQ and the motion lanes (a MIDI clock's transport follows). |
| **REC** | Records words into the SEQ, and with PLAY running, knob moves into the motion lanes. Hold REC: clear the motion. |
| **SAVE** | The voice into a USER slot. Also saves the words on the keys, the deck and the settings. |

| Encoder | |
| --- | --- |
| **SELECT** | Changes the word on the last key you played, through the whole bank, one word a click (it says each one). |
| **ALGORITHM** | The **DECK**: where the words come from. Turning it deals 27 words from the new deck. |
| **PRESETS** | The voices: 8 factory, 8 USER |
| **Knobs 1–4** | The four rows of the page (on HOME: PITCH, SPEED, MELODY, LEVEL) |

## HOME: the words

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: the 27 words in three columns of nine, the word being said lit amber on green"> <img src="screenshots/new-words.png" width="320" alt="HOME after HOLD HOME: 27 new words, THEIR RED MUSEUM HATES SOME SAD TAIL YESTERDAY OR"></p>

The 27 words, as they sit on the keys: the **first column is keys 1 to 9** (from the lowest key, F), the second keys 10
to 18, the third keys 19 to 27. A word on a **black key** is blue, with a blue mark. The word being said is lit
**amber on green**; the keys you hold are green.

**Hold HOME** (anywhere): the words spin, and 27 new ones land. **SELECT** changes the last key's word by hand.

| Knob | |
| --- | --- |
| 1 **PITCH** | The voice up or down, in semitones (AS SPOKEN in the middle). |
| 2 **SPEED** | 25 % to 400 %: the frames go slower or faster. The pitch does not change (the chip can do that: the speed is how fast it reads frames, the pitch is the buzz inside them). |
| 3 **MELODY** | The word's own tune. **FLAT**: a robot on one note. **AS SPOKEN** (the middle). **SING-SONG**: the ups and downs twice as wide. |
| 4 **LEVEL** | How loud. |

HOME shows the words, so a knob's value shows on the hint line at the bottom as you turn it.

### The decks (ALGORITHM)

| | |
| --- | --- |
| **ALL** | Any of the 593 words. |
| **SENTENCE** | Each column of nine keys is a sentence: **THE** / **GREEN** / **PARROT** / **EATS** / **A** / **TINY** / **MOON** / **SLOWLY** / **BECAUSE**. Each key is drawn from the kind of word its place asks for, so play a column top to bottom and it reads; the last word (AND, BUT, BECAUSE...) leads into the next column. |
| **SPELL** | The alphabet, A to Z, and SPELL. HOLD HOME mixes the letters up. |
| **NUMBERS** | 27 of the 40 numbers (ZERO to BILLION, PLUS, MINUS, TIMES, EQUALS...), counting up across the keys. |
| **ROBOT** | Robot talk and exclamations: BEEP, ERROR, WARNING, GAME OVER, HELLO, OOPS, HOORAY... |
| **CREATURES** | People and animals. |
| **SEA AND SKY** | The sea, the weather, the sky and space. |
| **KITCHEN** | Food and things. |

## EDIT: the throat

<p align="center"><img src="screenshots/throat.png" width="320" alt="EDIT THROAT: the word RED, BUZZ, 8.0 KHZ, the ten coefficients K1 to K10 as bars; THROAT, MOUTH, VOICING, BITS"></p>

The word being said (or the last one), **BUZZ** or **HISS**, the chip's clock, and the **ten K coefficients** as they
move: up is plus, down is minus. Watch them dance as a word goes by.

| Knob | |
| --- | --- |
| 1 **THROAT** | The chip's clock, 4 to 16 kHz (8 kHz as it was). A slower clock makes every resonance lower: a big throat; a faster one, a small throat. The pitch and the speed stay where they are. |
| 2 **MOUTH** | Moves K1 and K2 (and K3, K4 half as much) up or down their tables: the vowels shift, an *ee* drifts toward an *ah*. |
| 3 **VOICING** | **WHISPER** (0): every frame a hiss. **AS SPOKEN** (the middle). **ALL BUZZ** (100): the hissed frames buzz too, a robot that cannot whisper. In between, a mix. |
| 4 **BITS** | How many bits a frame keeps: 49 (all) down to 13. The low bits of every number go, so everything moves in steps: the pitch, the loudness, the mouth. |

## EDIT again: the bends

<p align="center"><img src="screenshots/bend.png" width="320" alt="EDIT BEND: the word HATES as its 15 frames, a bar each, green buzz, blue hiss; GLITCH, STUTTER, BACKWARDS, BUZZ"></p>

The word as its frames: a bar each, as tall as it is loud, **green** when it buzzes, **blue** when it hisses, **amber**
where the chip is now. People open up Speak & Spells and solder wires onto them to make them do this; here it is four
knobs.

| Knob | |
| --- | --- |
| 1 **GLITCH** | How often a bit flips as the chip reads a frame: a loudness jumps, the pitch leaps, the mouth twists. A little: a stammering toy; a lot: an alien. |
| 2 **STUTTER** | How often the chip reads a frame again, or one or two back: "S-S-S-SPELL". |
| 3 **BACKWARDS** | How many words are read from their end (NEVER to ALWAYS). |
| 4 **BUZZ** | What the chip buzzes with: **TMS5100** (its own chirp, as in the 1978 Speak & Spell), **TMS5220** (the later chips' chirp, as in arcade games), **PULSE**, **SAW**. |

## ENV: how a key says its word

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV: AS LONG AS YOU HOLD, how loud over two seconds; ATTACK, RELEASE, MODE, DRAWL"></p>

| Knob | |
| --- | --- |
| 1 **ATTACK** | AT ONCE, or a fade in up to a few seconds. |
| 2 **RELEASE** | How long it takes to fade at the end. The chip keeps the last sound of the word while it fades, so a long RELEASE lets every word ring out on its last vowel. |
| 3 **MODE** | **ONE SHOT**: a tap says the whole word. **GATE**: it speaks as long as you hold the key. **FREEZE**: hold the key and the word stops on its loudest vowel and holds it there, as long as you hold; let go and it says the rest. **LOOP**: hold the key and the word comes round again and again. |
| 4 **DRAWL** | The loud vowels last longer (up to 3 times), the consonants stay short: a slow, lazy voice. |

SAY IT AGAIN, SELECT and the name at power-on always say a word whole, whatever the MODE.

## FX: GRAIN DELAY

<p align="center"><img src="screenshots/grain-delay.png" width="320" alt="GRAIN DELAY: the word, then its repeats as little grains climbing higher and fading; TIME 1/8 D, PITCH OCT UP, FEEDBACK 60%, MIX 30%"></p>

Both effects are **granular**: they keep what was said in a memory and play it back as **grains**, short slices with
a soft fade in and out, many at a time. A grain can be read faster (higher), slower (lower) or backwards without
changing how long the sound lasts.

The **GRAIN DELAY** repeats the words a TIME later, re-pitched. Its repeats go back into its memory (FEEDBACK), so with
OCT UP each repeat climbs another octave, a staircase of chipmunks; with OCT DOWN they sink into giants. The picture
shows the word and its repeats: as high as PITCH takes them, as loud as FEEDBACK leaves them.

| Knob | |
| --- | --- |
| 1 **TIME** | 1/16, 1/8, 1/8 D, 1/4, 1/4 D, 1/2, at the tempo (D: dotted) |
| 2 **PITCH** | **OCT DOWN**, **5TH DOWN**, **UNISON**, **5TH UP**, **OCT UP**, **BACKWARDS** (each grain read from its end), **RANDOM** (each grain one of those, by chance) |
| 3 **FEEDBACK** | How much of each repeat comes round again: OFF is one repeat; high, a long trail. Each time round a little darker. |
| 4 **MIX** | How loud the repeats are. |

## FX again: GRAIN CLOUD

<p align="center"><img src="screenshots/grain-cloud.png" width="320" alt="GRAIN CLOUD: the last 0.7 seconds, the grains sounding now as dots, the ones an octave up in amber; SIZE 60%, DENSITY 50%, SHIMMER 40%, MIX 50%"></p>

A reverb made of grains: up to eight at a time, each from a different moment of the last 0.7 s, scattered across left
and right, fed back so the cloud hangs on after the word. The picture is that memory: now on the right, 0.7 s ago on
the left. The dots are the grains sounding now, where in the memory they read and as big as their window is open
(amber: an octave up); the shapes under them show how the cloud is set.

| Knob | |
| --- | --- |
| 1 **SIZE** | Small: short grains from just now, a small room. Big: long grains from up to 0.7 s back and a longer tail, a cathedral of words. |
| 2 **DENSITY** | How many grains at once (1 to 6): a few clear ones, or a thick fog. |
| 3 **SHIMMER** | How many grains go an octave up; they go round again, so the shimmer rises into the tail. |
| 4 **MIX** | How loud the cloud is. |

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO ON: a sine wave and a dot where the LFO is; TARGET PITCH, RATE 0.44 HZ, DEPTH 40%, SHAPE SINE"></p>

| Knob | |
| --- | --- |
| 1 **TARGET** | **PITCH** (up to an octave either way), **SPEED** (the words faster and slower), **THROAT** (the throat grows and shrinks), **GLITCH** (the glitches come in waves) |
| 2 **RATE** | 0.02 .. 10 Hz |
| 3 **DEPTH** | Turning it up switches the LFO on |
| 4 **SHAPE** | SINE, TRIANGLE, SQUARE, RANDOM |

LFO again: on / off.

## ARP

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP ON: the held words THEIR MUSEUM SOME, the one being said in amber; PATTERN, RATE, RANGE, GATE"></p>

Hold some keys: the ARP says their words one after another, at the tempo. The page shows them in the order it says
them, the one being said in amber. **PATTERN** (UP, DOWN, UP DOWN, RANDOM, AS PLAYED: up and down are along the
keyboard), **RATE** (1 BAR, 1/2 D, 1/2, 1/4 D, 1/4, 1/8 D, 1/4 T, 1/8, 1/8 T, 1/16, 1/16 T, 1/32), **RANGE** (1 to 3: the same words again an octave higher, in blue),
**GATE** (how much of each step the word may speak, in GATE mode). The ARP says the words the keys have **now**: hold
HOME while it plays (LATCH) and it goes on with the new words.

ARP again: on / off. **Hold ARP: LATCH**: the words keep coming when you let go, both hands free for the knobs. Play
new keys (after letting go of all of them) and they replace the old ones.

## SEQ: sentences, and MOTION

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ playing: THEIR RED MUSEUM _ HATES MY, the word playing in amber; RATE, GATE, LENGTH, MOTION"></p>

**Words.** Press **REC** with the transport stopped and play keys one by one (**SEL**: a rest, shown as _). Press REC
again to finish. **PLAY** says them, one word a step. The SEQ keeps the **keys**, not the words: **hold HOME** and the
same SEQ says the keys' new words, a new random sentence on the same rhythm. With the SENTENCE deck, a SEQ that goes
down a column stays a sentence however many times you draw (THE / GREEN / PARROT / EATS... becomes MY / RUSTY / WHALE /
COUNTS...). With the transport running, REC records over the step that is playing.

**Motion.** With **PLAY running**, press **REC**, then turn knobs on any page: every knob you turn is recorded into a
**motion lane** and played back on every pass. Up to **4 lanes**, drawn under the sentence. Turn a recorded knob
without REC: you play it by hand until the loop comes round. **Hold REC: clear the motion.** Hold SEQ: clear the words.

| Knob | |
| --- | --- |
| 1 **RATE** | A word a step: 1 BAR, 1/2 D, 1/2, 1/4 D, 1/4, 1/8 D, 1/4 T, 1/8, 1/8 T, 1/16, 1/16 T, 1/32 (D: dotted, one and a half; T: a triplet) |
| 2 **GATE** | How long each step may speak (in GATE mode) |
| 3 **LENGTH** | Steps (1 .. 32) |
| 4 **MOTION** | OFF, HALF, AS RECORDED, DOUBLE, BACKWARDS |

The SEQ and the motion are not saved.

## GLO

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO: the keyboard, C in green, the key 2 semitones up in amber: SEQ ARP +2 SEMI; TEMPO, TRANSPOSE, MIDI CH, SYNC"></p>

There is no scale in VERBATIM: the words are not notes. On the GLO page (and only there) **the keys transpose the SEQ
and the ARP**: the C in the middle of the keyboard (the 8th key) is no transposition, every key above or below moves
their voice that many semitones. Their words stay the same.

| Knob | |
| --- | --- |
| 1 **TEMPO** | 40 .. 240 BPM (a MIDI clock leads when there is one) |
| 2 **TRANSPOSE** | The same transposition by hand (−12 .. +19) |
| 3 **MIDI CH** | OMNI or 1–16 |
| 4 **SYNC** | AUTO (a MIDI clock leads when there is one), INTERNAL |

## The voices

| | |
| --- | --- |
| **VERBATIM** | The chip as it is: 8 kHz, its own chirp, the words as spoken. |
| **ROBOT** | All buzz, flat, a saw for a buzz, a short grain delay. |
| **WHISPER** | All hiss, slower, in a thick cloud. |
| **GIANT** | A slow clock (a big throat), low and slow, its repeats an octave down. |
| **CHIPMUNK** | A fast clock, high and quick. |
| **BROKEN TOY** | Glitches, stutters, fewer bits, a pulse for a buzz. |
| **CATHEDRAL** | Sing-song, drawled, FREEZE, a slow attack, a full cloud with shimmer, a slow vibrato. |
| **MIRROR** | Every word backwards, the later chirp, backwards grains in the delay. |

## MIDI

Notes in (on MIDI CH) say the word of the key they fall on: F3 is the first key, and every 27 notes the keys come round
again. The keys go out as notes (F3 upward). **CC 20** PITCH, **21** SPEED, **22** MELODY, **23** THROAT, **24** MOUTH,
**25** VOICING, **26** BITS, **27** GLITCH, **28** STUTTER, **CC 80** (127): new words. CC 1: the LFO's depth. CC 7: the
volume. Program change: the voice. Clock in: the tempo and the transport (SYNC AUTO).

## Safe for your ears

The chip's output is clipped to its 10 bits, as on the real one, then goes through a DC blocker, a peak limiter and a
soft ceiling at about −6 dB. The sound check (`tests/sound_check.py`) says every word, every voice, and everything bent
at once (GLITCH, STUTTER, no BITS, the throat and the buzz full, both grain effects full, the delay an octave up): the peak stays under the
ceiling.
