# Thirty Heads — AU / VST3 port (formerly "Unofficial Beads")

A plugin wrapper around the Mutable Instruments **Beads** DSP, taken from the open-source
release (`insolentconstruct/eurorack`, `beads/` + `stmlib/`). Not a Mutable Instruments product.
Don't contact Emilie Gillet or Mutable Instruments about it.

## Status (30 Nov 2026)
**Version 0.2.0 (Thirty Heads: new name, new panel, waveform strip) is confirmed by the owner in Logic Pro on the Intel Mac (macOS 12.7), 30 Nov 2026:** it installs and shows under the new name; the strip fills with the played sound and follows Time and Size; the Zoom menu resizes the window and keeps it in proportion; Wavetable Synth mode shows the 16 waves, Time moves the bright one, Feedback greys out and several banks work; an older project opens with its knobs as saved. **Not yet tried on the M4 Mac mini.** Green build: run 46573235004 (commit e2b8878), 170 panel checks and 67 strip checks.
The sound code is unchanged (checked: 2.4 million output samples are bit-for-bit the same as before, in all four Qualities, mono and stereo, both sources).
Earlier confirmations (0.1.0, "Unofficial Beads", M4 Mac mini and Intel Mac): it loads and works; MIDI-gated grains work (Instrument slot plus Side Chain routing); in synth mode the grains are audible, two GrainKontrol wavetable exports and other loaded wavetables play, and settings survive saving and reopening; the Pitch Snap readout shows the snapped note; MIDI Pitch, Drone and Pitch Scale work (29 Nov).
**Not yet reported by ear:** Soft Grain Edges and the eight factory presets. **Open:** Dirty tape and Clean tape give no wet sound in Audio In mode (see "Observed, not explained"). **Not possible:** an A/B against the hardware (the owner does not have a Beads module).
The detailed lists of what the automated tests cover are further down.

## Easiest: let GitHub build it
Push this folder to a GitHub repo. `.github/workflows/build.yml` builds the AU and VST3 on a macOS runner;
download `Thirty-Heads-macOS` from the run's Artifacts (Actions tab > latest run). `INSTALL.txt` inside covers the install.

## Build it yourself (macOS, for Logic Pro)

```
brew install cmake        # if you don't have it
cd beads-plugin
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release -j
```
First configure downloads JUCE 8.0.6 (about 100 s). With `COPY_PLUGIN_AFTER_BUILD` on, the AU lands in
`~/Library/Audio/Plug-Ins/Components/` and the VST3 in `~/Library/Audio/Plug-Ins/VST3/`.
Then in Logic: Settings > Plug-in Manager > rescan, or run `killall -9 AudioComponentRegistrar`.
It shows up as "particledots: Thirty Heads" (the plugin and manufacturer codes, `Bead` / `Ptdt`, are the same as for "Unofficial Beads", so saved projects keep loading; remove the old `Unofficial Beads.component` first, see `INSTALL.txt` in the download). The AU is declared as a *MIDI-controlled effect*
(`aumf`), so Logic offers it in the MIDI-controlled-effects slot of a channel strip (needed for the MIDI gate).

An unsigned local build may need `xattr -dr com.apple.quarantine` on the bundle, or ad-hoc signing:
`codesign --force --deep -s - "<bundle>"`.

Headless DSP test (any OS): `cmake --build build --target engine_test && build/engine_test`
Headless test of the waveform strip's picture of the buffer: `cmake --build build --target picture_test && build/picture_test`
Panel and plugin-layer check without a host (needs JUCE's Linux libraries): `cmake -S . -B check-build -DBEADS_BUILD_PLUGIN=OFF -DBEADS_BUILD_CHECK=ON && cmake --build check-build --target BeadsCheck && check-build/BeadsCheck_artefacts/Release/BeadsCheck`;
add `--snapshot <folder>` to write pictures of the panel.

## The panel (0.2.0)

The look is the Anamnesis "gold sections" look (black panel, gold hairline frames with titles set into the top line, cream knobs in gold range arcs, blue lamps only for what is on or chosen, Marcellus title, Space Grotesk labels; fonts are built in, licences in `Fonts/`).
It is 860 x 644 units and scaled by the **Zoom** menu at the top right (75 / 100 / 125 / 150 / 200 %; 100 % by default; saved with the project, an old project opens at 100 %).
Only the look changed: every control keeps its name, order, range and behaviour (the control list is compared with the shipped one on every build). The factory presets stay in Logic's own preset menu.
Sections: WAVEFORM, GRAINS (the four main knobs with their Mod knobs), SEEDING (Density, Grain Gate, Seed), MIX (Feedback, Dry/Wet, Reverb), MEMORY (Quality, Freeze, Mono), TUNING (Pitch Snap, Pitch Scale), SOURCE (Source, Bank, Load wavetable, Reset bank, and the bank's text) and OPTIONS (Soft grain edges, MIDI pitch, Drone).
Greyed as before: Feedback in synth mode; Bank, MIDI Pitch and Drone while the source is Audio In; Quality, Mono and Source while Freeze is on.

**The waveform strip** (what the lines mean):
* *Audio In:* the strip is a picture of the module's own recording buffer, read straight from it (so it is what the grains can play, in the Quality's format), oldest at the left, "now" at the right; its length is the buffer's (Digital 4 s, Vintage digital 8 s, Clean tape 10.7 s, Dirty tape 16 s; twice that in Mono). The blue line is where **Time** points (Time x the length, counted back from now); the pale block from it towards "now" is the **grain length that Size sets** (the stretch of the buffer a grain covers, before Pitch); the gold lines from the Time and Size knobs lead to them. The dotted gold line from **Feedback** runs to the "now" end because Feedback is what is written back into the buffer. When Size is fully up the module enters its delay mode (Time then sets delay times, not a place in the buffer), and the strip says so instead of drawing a marker.
* *Wavetable Synth:* the strip shows the 16 waves of the chosen bank (your own loaded wavetable if there is one); the blue lamp and bright wave are the one **Time** points at (Time sweeps the bank). The picture shows the wave nearest the Time knob: Time Mod's random wandering is not drawn.
* Reading the buffer while the audio runs is read-only and cannot change the sound. It can show one slice wrong for one update at worst.

## Parameters (mapped from the panel)

| Plugin | Module |
|---|---|
| Time, Size, Shape | the three main knobs (Size fully up = delay mode, as on the module) |
| Pitch | semitones, ±48 |
| Time/Size/Shape/Pitch Mod | the four attenuverters. With nothing patched, they set the amount of internal randomness; the sign changes its character |
| Density | density knob (at noon grains stop in Free-run mode, as on the module) |
| Feedback, Dry/Wet, Reverb | the three mix knobs |
| Freeze | freeze button |
| Quality | Dirty tape / Clean tape / Vintage digital / Digital (switching clears the buffer, like the module). Held back while Freeze is on so a frozen buffer is never wiped; the change applies when you release Freeze |
| Mono | mono/stereo buffer (also held back while Freeze is on) |
| Source | **Audio In** = the granular effect on the input (default). **Wavetable Synth** = the module's idle mode: a wavetable oscillator plus wavetable grains, with the audio input ignored. Grain Gate, Density, Time/Size/Shape/Pitch, Dry/Wet (oscillator vs grains), Reverb and Freeze all work in both. Held back while Freeze is on, like Quality |
| Wavetable Bank | 1–12, synth mode only. The module picks the bank with the Feedback knob in this mode; the plugin has a dedicated control instead, and Feedback is greyed out in synth mode. Time sweeps through the 16 waves of the bank. In synth mode Quality sets the bit depth (Dirty tape = 4-bit, Clean tape = 16/6-bit, Vintage digital = 7-bit, Digital = 16-bit) |
| MIDI Pitch | **Our addition, on by default, synth mode only.** MIDI notes set the oscillator's pitch: note 48 (C3) plays the oscillator's own pitch (130.81 Hz) and the Pitch knob is added on top, one semitone per key. Last-note priority (the most recent key still held; when all keys are up the pitch stays on the last note). Pitch changes are applied once per audio buffer, so a very large buffer makes note changes slightly less tight. The module does this with its V/oct input |
| Drone | **Our addition, off by default, synth mode only.** Off = the oscillator only sounds while a MIDI note is held (3 ms fade in, 50 ms fade out). On = the oscillator sounds all the time, as the module's idle mode does. Drone does not touch the grains: they follow Grain Gate as before. Note that in synth mode Dry/Wet blends the oscillator (dry) with the grains (wet), so at 100% wet you hear grains only |
| Pitch Scale | **Our addition, off by default, works in both sources.** Off or one of 28 scales (Major/Ionian, Dorian, Phrygian, Lydian, Mixolydian, Aeolian, Locrian, Harmonic Minor, Melodic Minor, Harmonic Major, Hungarian Minor, Phrygian Dominant, Double Harmonic, Neapolitan Minor and Major, Enigmatic, Major and Minor Pentatonic, Blues, Hirajoshi, In Sen, Kumoi, Iwato, Whole Tone, both Octatonics, Prometheus, Chromatic; the note lists are in `src/Scales.h`). With a scale on, the random pitch jumps that the Pitch Mod knob creates land only on notes of that scale, built on the base pitch: the Pitch knob plus, in synth mode, the MIDI note being played. Play C and the grains scatter over C in that scale; play E and over E. The Pitch knob and the MIDI note themselves are not quantised. In synth mode it affects the grains only, since the oscillator has no random pitch |
| Load wavetable... / Reset bank | Replaces the selected bank with a WAV file, or puts the factory bank back. See "Loading your own wavetables" below |
| Pitch Snap | **Our addition, off by default.** A menu for the Pitch knob: **Off** (smooth), **Steps** (octaves and fifths across the knob's whole range: 0, 7, 12, 19, 24, 31, 36, 43, 48 semitones, up and down) or **Semitones** (whole semitones). The knob value snaps; the MIDI note and the random jumps are added afterwards. With Steps or Semitones on, the Pitch readout shows the note that actually plays (a whole number such as -12 or +7), not the raw knob position; with Off it shows the smooth value to two decimals. The readout is in the editor only, not checked in Logic. This replaces the old on/off Pitch Snap switch (which only settled near intervals); projects saved with that switch on come back with Pitch Snap Off |
| Soft Grain Edges | **Our addition, off by default.** Lengthens the shortest grain fades (0.5 ms in / 10 ms out becomes 4 ms in / 20 ms out) to smooth the ticks from very short, hard-edged grains. Applies to grains started after you switch it |

**Presets:** 8 factory presets (Init, Slow Bloom, Glass Dust, Tape Smear, Stutter Grid, Octave Fog, Long Haze, Broken Cassette) appear in the host's preset menu (Logic's AU preset list). They set the sound knobs and Quality, not Freeze, Mono or Grain Gate. They are starting points written from the knob meanings and **have not been tuned by ear yet**.
| Grain Gate | **Free-run** = seed button locked; **MIDI gate** = grains only while a MIDI note is held (the module's SEED gate input); **Manual** = the "Seed (manual)" switch |

## How it works / honest limits

* The module DSP is called exactly as the firmware does: 4 kHz block rate (12 frames at 48 kHz),
  at the module's internal rate (24 kHz dirty tape, 32 kHz vintage digital, 48 kHz otherwise). A windowed-sinc
  resampler converts to and from the host rate (bypassed at 48 kHz for the 48 kHz modes).
  Reported latency is about 1–2 ms.
* The host's CV inputs are not modelled; the module's CV and attenuverter logic is reached only through the "Mod" parameters
  (no CV, internal randomness). The assignable CV input, gate-output mode, calibration, and the pot/UI code are left out.
* Synth mode (added Oct 2026) runs the module's own `Synth` code at its fixed 48 kHz, whatever the Quality setting, through the same
  resampler. The oscillator's pitch is C3 (130.81 Hz) plus the Pitch knob plus, with MIDI Pitch on, the held MIDI note (see the table). The total is limited to +-100 semitones. Quality maps to the
  synth's bit depth in the module's order, which is my reading of the code and **not checked against hardware**.
* The wavetables start as the 12 factory banks, compiled in (`resources.cc`: 12 banks x 16 waves x 256 samples, stored as running totals).
  Each plugin instance plays from its own copy, so a loaded bank only affects that instance.

## Loading your own wavetables

In synth mode, pick a Bank (1-12), press **Load wavetable...** and choose a `.wav`. That bank is replaced until you press **Reset bank**.
Loaded banks are saved inside the Logic project (about 11 KB each), so the project still works if the WAV moves or is deleted.
The change takes effect within one audio block; a note or grain that is sounding at that moment may click once.

What the loader accepts:
* 16/24/32-bit integer or 32-bit float WAV, mono or stereo (channels are averaged).
* A Serum-style cycle-length marker (the `clm ` chunk, which GrainKontrol writes) sets the cycle length. Without one: exactly 4096 samples
  = 16 cycles of 256; a multiple of 2048 = cycles of 2048; a multiple of 256 = cycles of 256; a short file = one cycle.
* Cycles of any other length are resampled to 256 samples without aliasing (rebuilt from their harmonics). If the file holds more or fewer
  than 16 cycles, the 16 waves are spread evenly through it with cross-fades between neighbours.
* Each wave has its DC removed and its peak set to the level the factory waves use. A silent or flat file is refused with a message.
* Not supported: compressed WAV (ADPCM, MP3-in-WAV), files over 64 MB, cycle lengths under 8 or over 65536 samples.

**Verified (headless test, `engine_test`):** the bank exported from GrainKontrol as factory bank 12 (`tests/data/bank-12-fm-8-1.wav`) loads
into exactly the table values the firmware stores for that bank (all 4160 match), and played from slot 12 it is sample-for-sample identical
to the factory bank. A second export, a custom morph (`tests/data/bank-07-braids-digital-and-metallic.wav`), loads well formed; its last
wave, which is factory bank 7's wave 16, comes out bit-exact, and every wave converts back to the file's samples to within rounding.
**Not verified:** how banks made from other WAVs sound compared with the hardware or with GrainKontrol's own playback, and whether
GrainKontrol would store a custom wave with exactly the same rounding (the loader matches it wherever the source is a factory wave; for
a custom morph the values can differ by one step of 1/512 of the peak). The exporter's 3-sample rotation and the zero-mean centring were
worked out from these files and the factory table, not from GrainKontrol's source.
* Verified here: the VST3 builds on Linux (Oct 2026 changes included); the DSP wrapper runs at 44.1/48/96 kHz in all four modes with finite
  output; dry-path noise floor around -72 dB; the Freeze lock holds a Quality change back and applies it on release; Soft Grain Edges
  and Pitch Snap keep the output finite in all four modes, and Soft Grain Edges lowers a roughness measure on a sine test (a measurement,
  not a listening test). Synth mode (headless test): makes sound from silent input, finite and bounded, at 44.1/48/96 kHz in all four
  Quality settings; all 12 banks are audible and differ from each other; switching Source back and forth keeps working and is held back
  while frozen. MIDI Pitch and Drone (headless test): +12 semitones doubles the oscillator frequency and +7 gives the equal-tempered fifth (measured by zero crossings); extreme offsets stay finite; with Drone off the oscillator is silent with no note, sounds while one is held and fades out after release without a click larger than its normal waveform step; Drone off leaves fully-wet grains audible. Pitch Scale (headless test, on the module's own random-parameter code): 2000 random jumps at each of 3 base pitches (one not a whole semitone) and 3 mod settings, for every one of the 28 scales, all land on scale notes (and each scale's mask has the listed number of notes); a full-mod setting reaches several different scale notes, Off stays continuous, and a scale setting keeps the engine finite in both sources. **Not verified:** Pitch Scale in Logic and how it sounds, MIDI Pitch and Drone in Logic, the AU build, loading in Logic, MIDI-gate behaviour in a real host, how the presets sound,
  how synth mode sounds or whether it matches the hardware's idle mode, whether Pitch Snap feels right, and how closely anything sounds
  like the hardware. No A/B against a module was possible.
* Observed, not explained: in the original audio mode, Dirty tape and Clean tape give no wet output at all with Dry/Wet fully up and the
  default knob positions (the headless test sees silence; Vintage digital and Digital do not). This predates synth mode. It may be
  how the tape modes behave with those settings, or a bug. It needs a listen in Logic before anyone changes anything.
* The vendored source is the `insolentconstruct/eurorack` master as of Oct 2026. The zip's README says its firmware has "one change to
  grain stealing"; I couldn't find that changelog in the repo, so I haven't confirmed the vendored source includes it.
* The panel has been checked by a program that draws it at every size (text fit, title fit in the drawn pixels, the live-update cost), not by eye on a Mac until the owner has looked at it in Logic.

## Licensing

`third_party/` is MIT-licensed code by Emilie Gillet (copyright notices kept in the file headers; `third_party/stmlib/LICENSE`).
Keep those notices if you redistribute. `THIRD-PARTY-LICENSES.txt` (also copied into the downloadable zip) carries the MIT text.
A few small files under `third_party/beads/dsp/` were extended with a `SetSoftEdges` option (marked "Plugin addition" in the source). Since 0.2.0 `granular_processor.h` and `processor.h` also have three read-only accessors (`duration`, `delay_mode`, `delay_duration`) so the panel can draw the buffer; they change no sound. `wavetable_granular_player.h` has its debug `printf` switched off, and the wavetable voice, grain, player and `synth.h` read their wavetables from a settable pointer instead of the fixed array (all marked "Plugin addition" / "Plugin change"). `tests/data/bank-12-fm-8-1.wav` is a test file derived from the MIT-licensed factory wavetables. The hardware design is CC-BY-SA; none of it is used here. The panel fonts (Space Grotesk, Marcellus) are SIL Open Font Licence 1.1 (`Fonts/OFL-*.txt`; copied into the download). The wrapper code in `src/` has
no licence assigned yet. JUCE is used under its own licence terms (AGPLv3 / commercial); check them before distributing builds.
