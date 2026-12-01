# Changelog

## 0.2.0 — Thirty Heads (new name, new panel, waveform strip)  [confirmed by the owner in Logic on the Intel Mac, 30 Nov 2026]
- Renamed from "Unofficial Beads" to **Thirty Heads**. Only the display and bundle name changed. Plug-in codes (`aumf` / `Bead` / `Ptdt`),
  parameter IDs and the saved-state format are unchanged, so saved projects keep loading. Delete the old `Unofficial Beads.component` / `.vst3`
  before installing (the easy installer removes the `.component`); Logic may need "Reset & Rescan Selection" to drop the old name.
- New panel in the Anamnesis "gold sections" look (cosmetic only; no control renamed, reordered, re-ranged or removed). 860 x 644 units with a
  Zoom menu (75 to 200 %, saved with the project).
- New waveform strip: Audio In shows the module's recording buffer with the Time marker, the grain length Size sets and a Feedback line;
  Wavetable Synth shows the 16 waves of the chosen bank. The sound code is unchanged (checked bit for bit against 0.1.0).
- Added `BeadsCheck` (host-less check of the control list, saved projects, panel fit, title in the drawn pixels, strip, drawing cost) and `picture_test`
  to the build workflow, panel pictures as a workflow download, and an AU identity check to the macOS build.
- Result: green run 46573235004 (commit e2b8878), BeadsCheck 170 checks and picture_test 67 checks pass; sound bit-identical to 0.1.0. The owner confirmed on the Intel Mac (macOS 12.7): installs under the new name, strip follows Time and Size, Zoom works, synth mode and several banks work, an old project loads as saved. Not yet tried on the M4 Mac mini.
- Open and untouched: Dirty tape / Clean tape give no wet output at default settings (see the README, "Observed, not explained").

## 0.1.0 — Unofficial Beads
- First release: granular effect, synth mode, loadable wavetables, Pitch Snap, Pitch Scale, MIDI Pitch, Drone, Soft Grain Edges, 8 factory presets.
