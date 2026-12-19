# NUUT - Celestial Harmonic Synthesizer

NUUT is an experimental polyphonic generative synthesizer for the Synthux Academy Touch 2, built on the Electro-Smith Daisy Seed.

Inspired by celestial harmony, planetary motion, astrological aspects and crystals.

- Web interface (follows your Touch live): <https://ametistawaves.com/nuut/>
- Manual (PDF): <https://ametistawaves.com/nuut/Nuut-Manual-v0.4.pdf>

## What's new in v0.4

- **Arpeggio**: keep Hold (P11) pressed for half a second. The notes of the chord play one at a time, then an octave up
- **Melody** from one single note (to play along with other instruments) to motifs that evolve
- **Modulation** (Shift + Arc): how much the sound moves by itself
- **Alchemy breathes** slowly around the fader position, at the pace of the root planet
- **The signs**: the sign of the root planet colours the sound, and a planet entering a new sign brings a short swell of its element
- Cleaner, lighter events with softer tails, lower CPU, and a watchdog: the Touch restarts by itself if the sound ever stops
- The web page plays like the firmware, and follows the arpeggio and the Shift layer of the Touch

## Video

[![NUUT on the Synthux Academy Touch 2](https://img.youtube.com/vi/MZNOIBfPbqk/hqdefault.jpg)](https://www.youtube.com/watch?v=MZNOIBfPbqk)

## Controls

<img src="assets/touch_nuut.png" alt="NUUT" width="300">

<h3>Switches</h3>

- S07-S08 - **Crystal Effect Chain** (Obsidian - down | Amethyst - center | Aquamarine - top) | Selects the active Crystal processing chain
- S09-S10 - **Transit Mode** (On - down | Off - center | Linger - top) | Selects how the sky moves. **On**: the Transit fader sets the speed of the sky. **Off**: the sky stands still and the Transit fader moves it. **Linger**: like On, but the sky slows down when two planets approach an aspect

<h3>Knobs</h3>

- S30 - **Celestia** | Adds additional planetary voices beyond the 3 main voices (up to 7)
- S31 - **Origin** | Controls the harmonic root / pitch center and shifts the whole system around the central tuning. It moves in semitone steps: the centre is the original tuning, and the extremes are one octave down and one octave up
- S32 - **Kosmos** | Builds a chord on the first planet you press and moves the other voices onto its notes. Zone 0 leaves the planets as they are; the other nine zones are Power, Sus4, Sus2, Minor, Min7, Major, Maj7, Add9 and Lydian
- S33 - **Arc** | Controls the envelope of all active voices, shaping global attack and release time
- S34 - **Refraction** | Controls the depth and the distinctive activity of the selected Crystal effect. Amethyst: longer climbing echoes and a louder octave halo. Aquamarine: faster ping-pong bounces. Obsidian: wider resonance and louder echoes
- S35 - **Crystal Mix** | Controls the balance between the dry signal and the Crystal-processed signal

<h3>Faders</h3>

- S36 (left) - **Transit** | Controls the movement of the planets through the 360° sky, enabling astrological events (aspects) that trigger instruments and chords. The sky is seen from the Earth, so planets also slow down, stop and move backwards (retrograde), and it starts from the real sky at the spring equinox of 1985. Time keeps moving forward and never restarts at each cycle. In Off mode the fader moves the sky; in On and Linger it sets the speed
- S37 (right) - **Alchemy** | Shapes the tonal character and timbral response of the voices: up, the comb, echo and resonance of the Alchemy stage; down, brightness (FM and air). It also breathes slowly by itself around the fader position (see Modulation)

<h3>Pads</h3>

- P00...P09 - **Planets** | Represent the 10 planetary bodies and determine the main planetary voices and their harmonic relationships. The first planet you press is the root of the chord
- P10 - **Shift** | Second-layer modifier. While held, the faders, three knobs and the Hold pad have a second function (see below)
- P11 - **Hold** | Tap: sustains the selected planetary voices after releasing the corresponding pads. In Hold, touching a held pad releases it. With 3 pads already held, touching a new pad replaces the oldest one. Keep it pressed for half a second: **Arpeggio** on / off (Hold stays as it is)

<h3>Sky events</h3>

When two planets form an aspect, the sky plays an event with its own instrument and chord:

| Aspect | Instrument | Chord (semitones above the root) |
|--------|------------|----------------------------------|
| Conjunction (0°) | Crystal bell | 0, +5, +9 |
| Sextile (60°) | Strings | 0, +5, +10 |
| Square (90°) | Tribal drum | 0, +4, +9 |
| Trine (120°) | Flute | 0, +4, +7 |
| Opposition (180°) | Gong | 0, +3, +7 |

The root planet sets the pace and the touch, the second planet sets the voicing of the chord. How much the events play is the **Melody amount** (Shift + Transit):

- **Bottom (0-12%)**: one single note, once, when the aspect begins, and no melody after it, so NUUT can play together with other instruments
- **Low (12-35%)**: single notes now and then while the aspect lasts (the root or another note of the chord); the drum and the gong strike once
- **Middle to top (35-100%)**: a short motif of the two planets, always the same for that pair and aspect. It comes back again and again, a little changed each time (moved, mirrored, backwards, a note more or less, another rhythm), and now and then in its first form. Mercury and the Moon change it a lot, Saturn and Pluto little

<h3>Arpeggio</h3>

Keep Hold (P11) pressed for half a second to turn it on or off. The notes of the chord (the planets you play and their silent companions) sound one at a time, from low to high, then the same notes an octave up. Shift + Celestia sets the speed (0.5 to 8 notes a second), Shift + Kosmos the pattern (up, down, up and down, random); Arc gives soft or dry notes. With Hold on as well, the arpeggio keeps going by itself when your hands leave the pads.

<h3>Modulation and the signs</h3>

Shift + Arc sets how much the sound moves by itself: bottom nothing, middle as before, top twice as much. It drives the slow swell and brightness of the events, **Alchemy breathing** (a slow movement of Alchemy around the fader, quick with Mercury and the Moon, very slow with Saturn and Pluto) and **the colour of the signs**: the sign of the root planet colours the sound while it stays there (fire brighter, earth darker, air more echo, water more reverb), and when a planet you play enters a new sign, its element swells for a few seconds.

<h3>Second-layer functions</h3>

Some controls have a second function that is reached by holding the Shift pad (P10) while using them.

| Hold | Control | Function |
|------|---------|----------|
| P10  | S37 Alchemy fader | Wave Morph: sine (up), triangle (middle), sawtooth (down) |
| P10  | S36 Transit fader | Melody amount: one single note, single notes, or evolving motifs (see Sky events) |
| P10  | S33 Arc | Modulation: how much the sound moves by itself |
| P10  | S32 Kosmos | Arpeggio pattern: up, down, up and down, random |
| P10  | S30 Celestia | Arpeggio speed: 0.5 to 8 notes a second |
| P10  | P11 Hold pad | Freeze: the sky stops where it is. Touch again to release |

Each control keeps its own value when you switch layer. After pressing or releasing P10, a control picks the stored value up again only when it reaches it (or passes over it), so the sound never jumps.

<h3>LED Indicator</h3>
The onboard LED lights up when Hold is active, and blinks with the notes while the arpeggio is on.

## Build and upload

Requires the [Daisy Toolchain](https://docs.daisy.audio/tutorials/cpp-dev-env/) (ARM GCC + make). On Windows, use Git Bash.

```
git clone --recurse-submodules https://github.com/elaviolet/nuut.git
make clean && make
```

NUUT is larger than the 128 KB internal flash of the Daisy Seed, so it is stored in the external QSPI flash and started by the **Daisy bootloader**. This is the standard Electro-Smith bootloader, the same one used by any large Daisy program. Once it is installed, updating NUUT only means loading a new `nuut.bin`. If you load a different firmware in between, install the bootloader again before returning to NUUT.

### Install the bootloader

Put the Daisy Seed in DFU mode (hold BOOT, press RESET, release both) and run, from the project folder:

```
make program-boot
```

The messages *Error during download get_status* and *make: Error 74* at the end are normal.

### Load NUUT

Connect the Daisy Seed by USB **without** holding BOOT. While the LED pulses (about two seconds after power-up), press BOOT once. Check that the DFU device shows *QSPI Flash*, then either build and run `make program-dfu`, or load the prebuilt file (see Download below). The binary you build is `build/nuut.bin`.

## Download

Prebuilt beta firmware: [nuut.bin (v0.4)](https://github.com/elaviolet/nuut/releases/download/v0.4/nuut.bin). The easiest way to install it is from the browser: open <https://ametistawaves.com/nuut/> in Chrome or Edge and click **Install NUUT firmware on Touch 2**. All versions are listed under [Releases](https://github.com/elaviolet/nuut/releases).

The prebuilt file is for the bootloader build: install the bootloader first (see above), then load it with `dfu-util`:

```
dfu-util -a 0 -s 0x90040000:leave -D nuut.bin -d ,0483:df11
```

## Web interface and MIDI

Open <https://ametistawaves.com/nuut/> in Chrome or Edge (Web MIDI is needed) and connect the Touch by USB: the page follows the pads, faders, switches, sky position and events. The MIDI box shows the audio CPU load of the Touch. Without the Touch, the page plays on its own in the browser, like the firmware: same events, melodies, arpeggio and modulation.

The Touch sends USB MIDI on channel 1 (state) and channel 2 (sky events):

| Message | Meaning |
|---------|---------|
| Note 36-45 | Pads P00-P09 (velocity 100 on, 0 off) |
| Note 46 / 47 / 48 | Shift / Hold / Freeze |
| CC 30-37 | Celestia, Origin, Kosmos, Arc, Refraction, Crystal Mix, Transit, Alchemy |
| CC 38 / 39 | Melody amount / Wave Morph |
| CC 40 | Crystal (0 Obsidian, 64 Amethyst, 127 Aquamarine) |
| CC 41 | Transit mode (0 Linger, 64 Off, 127 On) |
| CC 42 + 74 | Position of the sky inside the cycle (14 bit: MSB and LSB) |
| CC 43 | Number of the whole cycle (0-127), to be used with CC 42 + 74 |
| CC 44 | Arpeggio (0 off, 127 on) |
| CC 45 / 46 / 47 | Modulation / Arpeggio pattern / Arpeggio speed (Shift layer of Arc, Kosmos, Celestia) |
| CC 50 / 51 | Audio CPU peak / average |
| Channel 2, CC 20-23 | Aspect (0 none, 1-5), planet A, planet B, proximity |
| Channel 2, notes | Notes struck by the event instrument |

## License

NUUT is released under the MIT License. See the [LICENSE](LICENSE) file.

## Credits

- [libDaisy](https://github.com/electro-smith/libDaisy) - Electro-Smith, MIT License
- [DaisySP](https://github.com/electro-smith/DaisySP) - Electro-Smith, MIT License. The LGPL modules (enabled with `USE_DAISYSP_LGPL`, which include the ReverbSc reverb) are licensed under the LGPL
- [Synthux Academy](https://github.com/Synthux-Academy) - Touch 2