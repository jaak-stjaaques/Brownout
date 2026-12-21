# Changelog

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
