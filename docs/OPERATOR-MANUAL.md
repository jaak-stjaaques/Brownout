# BROWNOUT operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a thick wave, amber and whole on the left, turning red, then torn into strips and sparks on the right; BROWNOUT"></p>

BROWNOUT is a **drone instrument** for the **M‑VAVE FM‑1**. A brownout is what happens when the voltage in the mains drops
too low: the lights dim, and things start to fail. Here it happens to a fuzz.

**One key is a chord, and every chord goes through the same fuzz.** The fuzz has two transistors, and **BIAS** is the
voltage they run on:

- **6 V and up**: always open. Fat, thick, endless.
- **4.5 V**: even, the classic place.
- **2.5 V**: raspier, a little unsteady.
- **around 1 V**: it breaks. Only the peaks get through, so it spits, chokes and comes back.

Two things keep it alive. Playing pulls the voltage down, so a loud moment chokes the next one. And each note is two
oscillators slightly out of tune, so the sound swells and sinks by itself, and at a low voltage the fuzz opens and shuts
with it.

An **octave** layer above the chord can go into the fuzz, or **around** it: that is how you choose between a wall and a
chord you can recognise.

**SEL** is yours to perform with. **Tap it: HOLD**, the chords go on after you let go. **Hold it: BROWNOUT**, the voltage
collapses while you hold, and surges back when you let go.

```
 a key ─► SCALE ─► CHORD ─┬─ root, fifth, octave ────────► FUZZ (BIAS, FUZZ, SAG) ─► GRIND ─┐
                          │                                 ▲                                │
                          ├─ the whole chord, an octave up ─┴─ AROUND ───────────────────────┼─► BRIGHT ─┬─► ROOM ─► out
                          └─ the low end, clean ─────────────────────────────────── SUB ─────────────────┘
```

Use headphones or real speakers: the low notes are far below what the FM‑1's own speaker can play.

## The first minute

1. Press and hold the fifth key from the left (**A1**). That is a chord.
2. **Tap SEL** (HOLD) and let go of the key. The chord goes on.
3. Turn knob 1 (**BIAS**) slowly down. Around 1.50 V it starts to rasp; at 1.10 V it breaks; at 0.80 V only scraps are left.
4. Turn it back up to about 2.50 V. Turn knob 3 (**AROUND**) from one end to the other: a wall, then a clear chord.
5. Now **hold SEL** for five seconds, and let go.
6. Turn the **SELECT** encoder up to about **2 MIN**, hold SEL again, and wait.
7. Tap SEL to let the chord end.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | BIAS, FUZZ, AROUND, BRIGHT. The picture: the voltmeter and the sound as it is now. |
| **EDIT** | WAVE, DETUNE, CHORD, OCTAVE. The picture: the wave, and the notes a key plays. |
| **ENV** | ATTACK, DECAY, SUSTAIN, RELEASE. |
| **FX** | GRIND, SAG, SUB, ROOM. |
| **LFO** | TARGET, RATE, DEPTH, SHAPE. LFO again: on / off. |
| **GLO** | KEY, SCALE, PURE, CONCERT. GLO again: MIDI CH, and how busy the chip is. On GLO, the keys choose the KEY. |
| **SEL** | **Tap: HOLD**. The chords go on after you let go of the keys, and new ones add to them. Tap again: they end. **Hold it: BROWNOUT**. |
| **OCT− / OCT+** | The keyboard's octave (−1 .. +2). At 0 the lowest key is F1. |
| **SAVE** | Saves the sound into a USER slot, and the GLO settings. |
| **ARP, SEQ, PLAY, REC** | Nothing yet. |

| Encoder | |
| --- | --- |
| **SELECT** | **FALL**: how long a BROWNOUT takes to reach the bottom, 0.5 seconds to 5 minutes |
| **ALGORITHM** | **FLOOR**: how far down it goes, 0.60 to 2.00 V |
| **PRESETS** | The sounds: 8 factory, 8 USER |

**Three chords** can sound at once. A fourth takes the place of the oldest.

The **sound line** under the title, on every page: the sound's name, **HOLD** or **BROWNOUT** while they are on, a dot for
each chord that sounds, and the output level.

## HOME: the voltage

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME page: a red voltmeter reading about 1 volt, the sound as a line of narrow spikes beside it, A1 TRIAD; BIAS 1.10 V, FUZZ 50%, AROUND 47%, BRIGHT 60%"></p>

The meter shows the voltage **as it is this moment**: a little under BIAS while you play (the SAG), and never quite still.
Beside it, the sound itself. Under it, the newest chord.

| Knob | | |
| --- | --- | --- |
| 1 | **BIAS** | The voltage, 0.80 to 8.00 V. Finer steps under 2 V, where most of it happens. |
| 2 | **FUZZ** | How hard the chords are driven into the fuzz. At a low BIAS, less FUZZ breaks up more, and more FUZZ holds together better. |
| 3 | **AROUND** | Where the octave goes. **0**: all into the fuzz, thick and growling. **100**: around it, clear chords on top. What goes around still opens and shuts with the fuzz. |
| 4 | **BRIGHT** | Dark and heavy to raw and biting. |

<p align="center"><img src="screenshots/brownout.png" width="320" alt="HOME page during a BROWNOUT: the voltmeter reads 0.86 volts and the sound is almost a flat line"></p>

**A BROWNOUT**: hold SEL. The voltage falls from BIAS to FLOOR, over the time set with FALL, and the sound tears apart on
the way. Let go at any point: it surges back in a third of a second.

## EDIT: the oscillators and the chord

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT page: a wave on the left; INTO THE FUZZ A1 E2 A2; THE OCTAVE A2 E3 A3 E4; WAVE STRING, DETUNE 48%, CHORD WIDE FIFTH, OCTAVE 70%"></p>

The picture shows the wave and what a key plays: in red, the notes that go **into the fuzz**; in amber, the notes of **the
octave**.

| Knob | | |
| --- | --- | --- |
| 1 | **WAVE** | **SINE** to **SAW**. One click past SAW: **STRING**, a sustained tone whose harmonics slowly swell and fade, each by itself. It never repeats. |
| 2 | **DETUNE** | How far apart each note's two oscillators are. Low: slow, heavy swells. High: a restless flutter. At a low BIAS this is how fast the sound breaks. |
| 3 | **CHORD** | What a key plays (below). Turn it while a chord sounds and the chord changes. |
| 4 | **OCTAVE** | How loud the octave layer is. **OFF**: only the fuzz. |

| CHORD | |
| --- | --- |
| **ONE NOTE** | Just the key |
| **OCTAVES** | The key, three octaves deep |
| **FIFTH** | The power chord |
| **WIDE FIFTH** | The same, with one more fifth above |
| **SUS 2**, **SUS 4** | Open and unresolved |
| **TRIAD** | The full chord: minor or major, as the scale says |
| **SEVENTH**, **NINTH** | Darker and denser: more of the notes only in the octave layer |
| **CLUSTER** | Neighbouring notes, all into the fuzz: a roar |

Every note comes from the scale (on GLO), so any key fits with any other.

## ENV

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV page: a slow rise, a long hold, a long fall; ATTACK 2.3 S, DECAY 316 MS, SUSTAIN 100%, RELEASE 5.3 S"></p>

ATTACK, DECAY, SUSTAIN, RELEASE, 5 ms to 20 seconds, for every chord. The envelope comes **before** the fuzz. So at a high
BIAS a long release hardly gets quieter until the very end, and at a low BIAS the fuzz gives up long before the note does:
that is the dying battery.

## FX: GRIND, SAG, SUB, ROOM

<p align="center"><img src="screenshots/fx.png" width="320" alt="FX page: four small pictures: GRIND's bend, the voltage under its dotted line, a slow wave, a row of falling bars; GRIND 38%, SAG 50%, SUB 74%, ROOM 60%"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **GRIND** | A second, softer distortion after the fuzz. It fills the sound in and presses it flat. |
| 2 | **SAG** | How far playing pulls the voltage down. **OFF**: a perfect supply. Up: it chokes on its own loudness. The dotted line in the picture is BIAS, the bar is the voltage now. |
| 3 | **SUB** | The clean low end, past every distortion. It stays when the fuzz falls apart. |
| 4 | **ROOM** | A small dark room, after everything. |

There is no delay.

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO page, ON: random steps with a red dot where it is now; TARGET BIAS, RATE 0.73 HZ, DEPTH 40%, SHAPE RANDOM"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **TARGET** | **BIAS** (the voltage), **AROUND**, **BRIGHT** or **PITCH** (up to two semitones either way) |
| 2 | **RATE** | 0.02 to 10 Hz: up to 50 seconds a cycle |
| 3 | **DEPTH** | How far |
| 4 | **SHAPE** | SINE, TRIANGLE, SQUARE, RANDOM (steps) or WALK (it drifts) |

Press LFO again to switch it on or off.

## GLO: the key and the scale

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO page: A MINOR, a keyboard with the scale's notes lit and the root red; KEY A, SCALE MINOR, PURE OFF, CONCERT A = 440"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **KEY** | The root. Or press a key on the keyboard while GLO is open. |
| 2 | **SCALE** | 55 scales, the same as in ALEA. Dark ones to try: PHRYGIAN, DOUBLE HARMONIC, HUNGARIAN MINOR, LOCRIAN. |
| 3 | **PURE** | Each note as a pure interval against the root. In a fuzz you can hear it well: fifths stop beating against each other and stand like a wall. |
| 4 | **CONCERT** | The whole instrument up or down by up to 50 cents. |

A key that is not in the scale plays the nearest note that is. Chords you hold follow a new KEY or SCALE at once.

<p align="center"><img src="screenshots/glo2.png" width="320" alt="GLO page 2: MIDI CH OMNI, LOAD, FUZZ RATE 4X"></p>

**GLO again**: **MIDI CH** (OMNI or 1 to 16), and two readings. **LOAD** is how much of its time the chip needs for the
sound. **FUZZ RATE** is normally **4X**: the clipping runs at four times the sample rate, which keeps it from sounding
digital. If the chip runs short of time it changes to **2X** by itself, and after that to two chords instead of three. It
goes back to 4X when you switch the FM‑1 off and on.

## The sounds

| | |
| --- | --- |
| **MAINS** | 2.50 V, a triad, half the octave around the fuzz. Where to start. |
| **ONE VOLT** | The same at 1.10 V. Broken. |
| **FULL CURRENT** | 6.50 V and fifths: fat and always open. |
| **DYING BATTERY** | Press a key and hold it: the fuzz runs out in a few seconds, and only the low end is left. |
| **MONOLITH** | Slow, dark and very large. STRING, wide fifths, a lot of SUB. Use HOLD. |
| **LOOSE WIRE** | The LFO throws the voltage about at random. |
| **TRANSFORMER** | STRING around the fuzz, opening and closing very slowly: the clearest one. |
| **BURIED CABLE** | A dark cluster at 1.70 V, and a BROWNOUT that takes most of half a minute. |

## Safe for your ears

The output goes through a DC blocker and a smooth limiter, with a hard stop at about −6 dB behind it. The sound check
(`tests/sound_check.py`) plays three chords with everything turned up: it stays under the ceiling. A chord coming back
from a very low voltage is much louder than the broken one: set your volume at a high BIAS, not a low one.

## MIDI

Notes in (on MIDI CH) play chords, at the pitch they are sent; the keys go out. **CC 1** (mod wheel): LFO depth. **CC 20**:
BIAS. **CC 21**: FUZZ. **CC 22**: AROUND. **CC 23**: BRIGHT. **CC 64** (sustain pedal): HOLD. **CC 80**: BROWNOUT (64 and
up: falling). CC 7: the volume. Program change: the sound.
