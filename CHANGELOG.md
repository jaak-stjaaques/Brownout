# Changelog

## 0.0.3

- **FEEDBACK** no longer stops with the chords: when they have gone, the howl goes on by itself and fades away evenly,
  for about 2 seconds with a little FEEDBACK and about 5 with a lot. (0.0.2 on a real FM-1: LOAD 53 % at 4X.)
- **FEEDBACK** at the top no longer swamps the sound: at 100 its harmonic is about half of the sound (it was two thirds),
  at 50 a third (as before), the bottom unchanged.
- **WAVE** is now a row of shapes that turn smoothly into one another: **SINE**, **TRIANGLE**, **SAW**, **SQUARE** and
  **PULSE** (from 50 % down to 10 % wide), then **STRING** one click past the end, as before. Turning it, the knob stops
  on each shape; in between it reads, for instance, SAW>SQR 48%. Every shape is drawn without harmonics the FM-1 can't
  play, so turning it makes no false notes. At a low BIAS each shape breaks in its own way.
- **WAVE** is also an LFO target: the LFO sweeps the wave back and forth around the knob. The wave is redrawn between
  the audio blocks, so LOAD stays the same (a fast LFO moves it in small steps, every 6 ms).
- The starting sound's WAVE is moved to the place on the new knob that sounds most like the old one, and so is a
  sound you saved with 0.0.2.

## 0.0.2

After playing 0.0.1 on a real FM-1 (LOAD 44 %, FUZZ RATE 4X, no crackles).

- **HALL**: SWELL's hall reverb replaces the small room. More HALL is louder and longer.
- **FEEDBACK**, on the PRESETS encoder: the fuzz fed back into itself through a narrow band on a harmonic of the chord,
  blooming over a second or two into a howl. It fades with the chords. Also an LFO target, and MIDI CC 24.
- **No presets**: **SAVE** keeps your sound (with the SEQ and the GLO settings), and BROWNOUT starts with it; **SAVE held**
  brings back the starting sound.
- **BRIGHT** goes darker at the bottom (10 % below 0.0.1's) and stops where 0.0.1's 80 % was.
- **SUB** is now a clean note an octave under each chord's root, with a little of its own octave so small speakers show
  it: far more obvious.
- **ARP**: SWELL's finger picking (TRAVIS, ROLLS, P-I-M-A, PINCH, CASCADE, WANDER; RATE, RING, FEEL). The thumb picks the
  notes in the fuzz, the fingers the octave's.
- **SEQ**: up to 16 steps, recorded with REC; each a **chord**, a single **note** (RECORD on the SEQ page) or a rest. LENGTH,
  STEPS, GATE. PLAY runs it at the **TEMPO** (GLO, page 2) or a MIDI clock.
- The README says it has been tested on a real FM-1.

## 0.0.1

The first BROWNOUT, on Dinghy (taken from ALEA 0.0.2's platform): a drone instrument built round one starved fuzz. See
[the operator manual](docs/OPERATOR-MANUAL.md).

- **BIAS**: the voltage the fuzz runs on, 0.80 to 8.00 V, on a live voltmeter. Around 1 V it breaks: only the peaks get
  through. **FUZZ**, **SAG** and a small drift of the supply move it further.
- **One-finger chords**: ten kinds, each built from the scale; up to three chords at once. Two detuned oscillators a note:
  **WAVE** from sine to saw, then **STRING**, whose harmonics slowly drift.
- **The octave**: a richer layer an octave up. **AROUND** sets how much of it goes round the fuzz: thick and growling, or
  clear chords.
- **SEL**: tap for **HOLD**, hold for **BROWNOUT** (the voltage collapses, and surges back when you let go). SELECT sets how
  long the fall takes (**FALL**, half a second to five minutes), ALGORITHM how deep it goes (**FLOOR**).
- **GRIND** (a second distortion), **SUB** (the clean low end), **ROOM** (a small dark reverb), **BRIGHT**.
- The clipping runs at four times the sample rate. GLO's second page shows how busy the chip is; if it runs short of time
  the fuzz drops to twice by itself, and then to two chords.
- An ADSR, an LFO (BIAS, AROUND, BRIGHT, PITCH), 55 scales, PURE, CONCERT, 8 factory sounds and 8 USER slots, MIDI.
- ARP, SEQ, PLAY and REC do nothing yet.
