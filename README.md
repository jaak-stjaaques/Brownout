# BROWNOUT

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="BROWNOUT boot screen: a thick wave, amber and whole on the left, turning red, then torn into strips and sparks on the right">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: a red voltmeter at about 1 volt, the sound as a broken line beside it, A1 TRIAD; BIAS 1.10 V, FUZZ, AROUND, BRIGHT">
</p>
<p align="center">
  <img src="docs/screenshots/edit.png" width="320" alt="EDIT page: the wave, the notes that go into the fuzz and the notes of the octave; WAVE SAW>SQR 48%, DETUNE, CHORD WIDE FIFTH, OCTAVE">
  <img src="docs/screenshots/fx.png" width="320" alt="FX page: four small pictures, GRIND's bend, the SAG, the SUB and the HALL">
</p>

> [!WARNING]
> Tested on a real FM-1, but use at your own risk.

BROWNOUT is a **drone instrument** for the **M‑VAVE FM‑1**, built round one **starved fuzz**. A key is a chord, and every
chord goes through the same pair of modelled transistors. **BIAS** is the voltage they run on. At 6 V they are fat and
always open. Around **1 V** they break: only the peaks get through, and the sound spits, chokes and comes back.

- **BIAS**: 0.80 to 8.00 V, with a live voltmeter: it sags when you play and drifts a little by itself.
- **One-finger chords**: ten kinds, from OCTAVES to CLUSTER, always in the scale. Up to three at once.
- **WAVE**: sine, triangle, saw, square and pulse, each turning smoothly into the next, then **STRING**, a tone whose
  harmonics slowly swell and fade.
- **AROUND**: an octave layer goes into the fuzz, round it, or both. Into it: thick, growling. Round it: clear chords.
- **SEL**: tap for **HOLD** (the chords go on), hold for **BROWNOUT** (the voltage collapses, and surges back when you let
  go). The collapse takes from half a second to **five minutes**.
- **FEEDBACK**: the fuzz fed back into itself on a harmonic of the chord, blooming into a howl (on the PRESETS encoder).
- **GRIND** (a second distortion), **SAG**, **SUB** (a clean octave under the chord), **HALL**, **BRIGHT**.
- **ARP**: SWELL's finger picking on the chords. **SEQ**: up to 16 steps of chords, single notes and rests.
- **Not digital-sounding**: the clipping runs at four times the sample rate, so it does not fold false notes back.
- An ADSR, an LFO (it can move BIAS, FEEDBACK or WAVE), 55 scales, PURE. **SAVE** keeps your sound, and BROWNOUT starts with it.
- **Dinghy inside**: MIDI in and out, USB audio, FM‑1 Mirror, the backup page.


[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.2** builds as `brownout_0.0.2.fwsc` (on the `build` branch; a tagged release: `brownout-0.0.2.fwsc`).

## Build

BROWNOUT builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow, the
JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS: through
Docker). `sh tests/run_host.sh` runs it on your computer: the screens as PNG, the sound as WAV; `python3
tests/sound_check.py` (with numpy) checks the tuning, how the fuzz breaks at each voltage, the chords, HOLD, BROWNOUT, the
folding, the HALL, the WAVE shapes, SUB, FEEDBACK, ARP, SEQ, SAVE and the worst case.
Every push to `main` builds the package on GitHub and leaves it on the `build` branch; a pull request leaves its own on
`build-` and its name. A release is a pull request that raises the version and adds to the changelog: merging it tags it
and publishes the release.

## Credits

BROWNOUT is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI, mirror and backup kit),
which carries the [Felucca](https://github.com/hugelton/Felucca) and [SLOOP](https://github.com/isod89/sloop-fm1) platform
work, as [ALEA](https://github.com/jaak-stjaaques/Alea) has it. The scales, HOLD, the LFO, the limiter and the look of the
pages come from ALEA and the firmwares before it; the ARP and the HALL from [SWELL](https://github.com/jaak-stjaaques/Swell). The screen font is [IBM Plex Mono](https://github.com/IBM/plex).
Two-transistor fuzzes with a bias you can turn down are an old idea; showing the voltage on the pedal is Silktone's, whose
Fuzz inspired this one. BROWNOUT is not made or endorsed by them, and its code is its own.

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices and
list the separately licensed assets.
