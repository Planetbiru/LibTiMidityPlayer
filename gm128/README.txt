GUS Patch Generator - Output Package
=====================================

Sample rate : Varies by instrument state
Format      : Gravis Ultrasound Patch (.pat, 16-bit signed PCM, little-endian)
PAT files   : 258

Package contents:
  timidity.cfg   TiMidity++ configuration
  manifest.json  Bank, type, instrument, and file-path details
  README.txt     This file
  <bank>/        Bank-specific tone/ and drum/ patch folders:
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

Usage with TiMidity++:
  1. Change to this directory.
  2. Run: timidity -c timidity.cfg song.mid
  3. To render WAV: timidity -c timidity.cfg -Ow -o out.wav song.mid

Patches are generated from the supplied preset JSON files; no recorded samples are included.
