GUS Patch Generator — Output Package
=====================================

Sample rate : 22050 Hz
Format      : Gravis Ultrasound Patch (.pat, 16-bit signed PCM, little-endian)
PAT files   : 258

Package contents:
  timidity.cfg   TiMidity++ configuration
  manifest.json  Bank, type, instrument, and file-path details
  README.txt     This file
  <bank>/        Bank-specific patch folders:
  0/
    tone/  128 melodic patches
    drum/  63 drum patches
  1/
    tone/  1 melodic patches
    drum/  53 drum patches
  2/
    tone/  1 melodic patches
    drum/  10 drum patches
  3/
    tone/  1 melodic patches
  4/
    tone/  1 melodic patches

─── Usage with TiMidity++ ─────────────────
  1. Extract the entire ZIP into one folder.
  2. cd into that folder.
  3. Run:
        timidity -c timidity.cfg song.mid

  Render to WAV:
        timidity -c timidity.cfg -Ow -o out.wav song.mid

  Render to OGG:
        timidity -c timidity.cfg -Ov -o out.ogg song.mid

─── Usage with WildMIDI ───────────────────
  Select a bank folder, then copy its tone/ or drum/ files
  into the corresponding WildMIDI folders as required.

─── Usage with DOSBox ─────────────────────
  Set the ULTRASND environment variable to the patch folder:
    ULTRASND=240,1,1,3,3
  Copy the selected bank’s tone/ and drum/ files into the
  matching ULTRASND melodic and drum-set directories.

─── Technical notes ───────────────────────
  - All patches are generated purely from JavaScript oscillators.
  - Melodic: each preset defines whether its sample uses sustain looping.
    Loops are used for sustained instruments (organs, synth bass, bowed
    strings, ensembles, brass, reeds, pipes, leads, pads, bagpipe, fiddle,
    shanai, guitar harmonics, and overdriven/distortion guitars).
    Other struck, plucked, and one-shot presets use non-looped samples.
  - Looped samples include MENV and a default envelope (attack ~10ms,
    release ~148ms) so note-off releases notes correctly.
  - Drum   : one-shot, no loop.
  - Vibrato and performance envelopes are handled by the GUS synth
    during playback, not baked into the sample (avoids
    "telephone ring" artifacts in loops).
