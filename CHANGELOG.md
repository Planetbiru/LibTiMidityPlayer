# Changelog

All notable changes to this project will be documented in this file.

The changes in this release were specifically made to meet the requirements for integrating the **MIDI Player into a Digital Audio Workstation (DAW)**.

## [0.1.0] - 2026-11-01

### Added

**JavaScript API / Instrument Loading**
- Added the `timidityCfgLoader()` option and `setTimidityCfgLoader(loader)` method to provide `timidity.cfg` contents from a custom source instead of fetching the file from `patchUrlBase`.
- Added the `instrumentLoader(bank, isDrum, program, file)` option to load GUS patch data from a custom source instead of downloading patch files from the server. Supports synchronous or asynchronous providers returning binary patch data.
- Added `setInstrumentLoader(loader)` to configure or clear the custom instrument provider after player creation.
- Documented each instrument loader argument to support GUS Patch editors, including manually created patches and patches imported from soundfonts.

## [Unreleased]

### Added

**C API / Core Engine**
- Added per-channel MIDI RPN 0,0 Pitch Bend Sensitivity, including semitone/cents Data Entry, realtime control-change handling, and pitch-bend range get/set APIs.
- Fixed same-tick MIDI ordering so Note Off events (including Note On with velocity zero) precede Note On events, preventing a boundary Note Off from stopping a repeated note.
- Fixed same-tick MIDI event ordering so RPN Data Entry MSB/LSB values are applied in stream order, and allowed `mid_song_create` to initialize a realtime synthesizer without a MIDI stream.
- Added per-song `mid_song_set_clipping_prevention` with a 5 ms look-ahead limiter, gradual gain attack, and 80 ms release to control peaks while leaving audio below the clipping threshold unchanged.
- `timidity.cfg` patch entries support `amp=0..800` as a gain percentage; unspecified patch gain remains at the normal `100` (1.0x) level.
- Added per-song melody and drum amplification override/reset APIs. Overrides update active voices and default to each entry's configured `amp` when reset.
- Added per-song melody and drum pan override/reset APIs. Overrides update active voices and are relative to MIDI channel pan.
- Added `mid_song_set_instrument_panning` to enable per-instrument `pan` settings from `timidity.cfg`, offset relative to the MIDI channel pan. Instruments without a configured pan default to center. Numeric `pan` settings now use MIDI values `0..127`, with `64` at center.
- Added `mid_create_options` function to dynamically create `MidSongOptions` struct, required for offline rendering capabilities.
- Added `mid_song_create` function to initialize an empty `MidSong` structure without requiring a MIDI file. Crucial for creating persistent background synthesizers (real-time synths).
- Added `mid_note_on`, `mid_note_off`, and `mid_send_event` functions in `playmidi.c/h` to inject notes and MIDI Control Change events in *real-time* into the synthesizer engine.
- Added new parameters to `mid_note_on`: `bank`, `pan`, `bend`, `modulation`, and `sustain` to give the DAW full control over note properties during real-time playback. Reverb and chorus are handled as independent channel sends.
- Added `mid_song_get_required_patches` and `mid_song_get_patch_names` to dynamically analyze a MIDI stream and retrieve a list of required GUS patches before playback.
- Added `mid_song_load_program` (with an `is_drum` parameter) to dynamically load a specific instrument program into the active synthesizer.
- Added `mid_song_get_current_tick` to retrieve the current tick position of the playback.
- Added `mid_song_get_info_json` to retrieve essential song metadata (number of note tracks, active channels, max tick, duration in seconds, sample rate, bit depth, and estimated PCM size) as a JSON string.
- Added `mid_song_get_controller_value_at_tick` function to simulate playback up to a tick and query the state of a specific controller (volume, pan, pitch bend, expression, sustain) for any channel.
- Added `mid_song_set_volume` to adjust global song amplification dynamically.
- Added `mid_song_resend_active_notes` to forcefully trigger the callback for all currently playing notes, allowing the UI to refresh its state.
- Added `mid_song_set_transpose` to instantly transpose all incoming notes (except drum channels) up or down by a specified number of semitones. Useful for quickly changing the key of the playback without modifying the original MIDI data.
- Added bass-reserve transpose settings for selected melodic programs, with configurable pitch bounds and octave folding. Changing the transpose or bass range also retunes active bass voices.
- Added `mid_song_set_channel_mute` to independently mute or unmute any of the 16 MIDI channels. Muting a channel instantly kills any active notes on that channel to save CPU and polyphony, making it perfect for DAW 'Solo/Mute' track features.
- Added `mid_song_set_track_mute` to mute or unmute specific tracks (0-255) for MIDI Type 1 files. This allows true per-track muting in a multi-track MIDI file.
- Added `mid_song_panic` as a MIDI "Panic" feature. This instantly sends a `VOICE_DIE` command to all active polyphony voices, which is extremely useful to stop hanging notes when a DAW seeks abruptly.
- Added `mid_song_get_active_voices` to query the exact number of polyphony voices currently sounding in the synthesizer.
- Added `mid_song_get_master_peak` to query the highest absolute sample value generated since the last reset, perfect for building a true DAW Master VU/Peak Meter.
- Added `mid_song_update_events` to allow for hot-swapping the MIDI event list of a currently playing song without interrupting playback. This is crucial for DAWs where users can edit MIDI data in real-time.
- Added per-channel **Reverb (MIDI CC 91)** and **Chorus (MIDI CC 93)** sends. Each effect can be controlled independently through MIDI automation, real-time events, and offline rendering; channel DSP is applied before the master mix.
- Added `mid_song_set_channel_effects`, `mid_song_set_channel_reverb`, and `mid_song_set_channel_chorus` for combined or independent channel-send updates.
- Added per-channel resonance (`MIDI CC71`) to the C core, live MIDI input, offline rendering, and JavaScript APIs.
- Added `mid_song_set_channel_stereo_delay` and Planetbiru Composer CC102 stereo micro-delay: a per-channel, one-way 0–20 ms right-channel delay in PCM rendering, with no feedback or repeats.
- Added **Event Callback** hook (`mid_song_set_event_callback`) to forward specific MIDI events (Note On/Off, Control Changes, lyric changes, tempo, meta-events) back to the JavaScript layer during the audio rendering loop.
- Added **Debug Callback** hook (`mid_set_debug_msg_callback`) and `timi_debug_msg` in `common.c` to bridge internal libTiMidity debug output to the web browser console instead of `stderr`.

**JavaScript API / TimidityPlayer**
- Added the `preventClipping` constructor option (disabled by default) for MIDI playback, real-time `noteOn`, and offline rendering, using look-ahead peak limiting with gradual gain changes.
- Added `setMelodyAmplification`, `setDrumAmplification`, `resetMelodyAmplification`, and `resetDrumAmplification`; live overrides apply to MIDI playback, realtime `noteOn`, and offline rendering.
- `getInstrumentList()` and `getDrumList()` now return each patch's `amp` gain percentage from `timidity.cfg`; omitted values default to `100` (normal `1.0x` level).
- Added `setMelodyPanning`, `setDrumPanning`, `resetMelodyPanning`, and `resetDrumPanning` for live DAW panning, with overrides persisted across playback and offline song instances.
- Added the `instrumentPanning` player option and `setInstrumentPanning(enabled)` method to enable configured instrument panning; disabled by default.
- Exposed all newly added C functions (`mid_song_create`, `mid_note_on`, `mid_song_set_transpose`, `mid_song_set_channel_mute`, `mid_song_set_track_mute`, `mid_song_panic`, `mid_song_get_info_json`, etc.) via Emscripten `cwrap`.
- Added the `sendEvent()` method to forward DAW slider/control interactions simultaneously to `songPtr` (main song) and `realtimeSongPtr` (real-time synth).
- Added `setChannelEffects()`, `setChannelReverbLevel()`, `setChannelChorusLevel()`, and `getChannelEffects()` for independent per-channel effect sends. MIDI CC91/CC93 and live DAW events update the selected channel without reloading the song.
- Added `setChannelResonance()` and `ME_RESONANCE` for direct JavaScript control of per-channel MIDI CC71 resonance.
- Added `setChannelStereoDelay()` and `ME_STEREO_DELAY` for live per-channel CC102 control from application code; Web MIDI CC102 input is routed through the same API.
- Extended `setTranspose(semitones, options)` with optional bass reservation (`bassReserveEnabled`, `bassInstruments`, and `bassRange`). It applies to MIDI playback, real-time `noteOn`, offline renders, and stem exports; bass reservation is disabled by default and defaults to GM programs 32–39 in MIDI pitch range 28–55.
- Added `setChannelMute(channel, mute)` method to toggle the mute state of any MIDI channel.
- Added `setTrackMute(track, mute)` method to toggle the mute state of any MIDI track.
- Added `getInfo()` method to parse and return song metadata (tracks, channels, PCM size, etc.) from the new C API.
- Added `getActiveVoices()` wrappers to feed real-time performance and audio level data to the UI.
- Added `panic()` method mapped to the new C Panic API.
- Added a full **Mixer Solo** button logic to the web UI. Selecting Solo on a channel automatically mutes all other un-soloed channels, simulating professional DAW behavior.
- Added independent Reverb and Chorus faders to every mixer channel strip. Per-channel settings persist in local storage and follow CC91/CC93 automation when mixer synchronization is enabled; numeric value labels were removed to match the other mixer faders.
- Added `updateMidiData(midi)` method to expose the new C function `mid_song_update_events`, enabling seamless, on-the-fly updates to the MIDI sequence during playback.
- Added the `initRealtimeSong()` method to create a persistent background *synthesizer* (`realtimeSongPtr`) utilizing the new `mid_song_create` C API.
- Expanded `renderOffline(options)` to support custom `sampleRate`, `isMono`, `isSpatial`, `isSpatialInterpolation`, and `monoToStereo`.
- Added support for 3D spatial audio rendering using Web Audio API's `PannerNode`, automated by MIDI CC 20 (Y-axis) and CC 21 (Z-axis) events.
- Added stereo widening effect (detune + delay via Haas effect) for stem exports using the `monoToStereo` option, compensating for mono GUS patches.
- Added `exportStems(trackList, options, callback)` function to automatically iterate and render multi-track stems offline based on MIDI tracks instead of channels.
- Added `soloTrack` option to `renderOffline` to easily isolate MIDI tracks during rendering.
- Added a native C function `mid_song_force_mono_pan` to efficiently center all pan events when rendering in Mono.
- Added JavaScript-based MIDI parser to extract Tempo Map and Time Signatures upon loading.
- Added `goTo(ticks)` for accurate seeking based on MIDI ticks by utilizing the extracted Tempo Map.
- Added `timeToTick(seconds)` to convert a time in seconds to an approximate tick position, useful for synchronizing a DAW playhead.
- Added `tickToBeat(tick)` API to calculate the absolute beat (useful for metronomes).
- Added `tickToMeasure(tick)` API to calculate the absolute measure/bar (useful for vocal training synchronization).
- Added `getMetronome(tick)` API to accurately determine if a tick falls on a metronome click (including downbeat and measure info).

### Changed

**Behavior & Audio Management**
- Added per-channel **Brightness** (`CC74`) and **Bass** (`CC31`) tone controls. Both default to `0`, meaning no boost; values `1..127` increase treble or bass. Controls are independent, work in realtime and offline rendering, and are available through C/JavaScript channel APIs.
- Fixed MIDI-file brightness/bass automation so CC74/CC31 events update the per-channel DSP during playback and offline rendering; bass processing also runs when brightness is left at its default.
- **Per-channel Effects Efficiency**: Chorus modulation uses an interpolated LFO lookup table and single-precision phase/delay math; reverb comb stages are unrolled, and per-sample peak scans were removed from tail tracking. DSP and effect-tail processing skip channels without active voices or pending tails.
- **Low-latency Mixer Buffer**: Corrected the demo's `bufferSize` option name and set the ScriptProcessor buffer to 512 frames instead of silently using the 4096-frame default.
- **Build Guidance**: Clarified that the `-O0` asm.js build is for debugging and that real-time playback should use an optimized `-O2` WebAssembly build without `TIMIDITY_DEBUG`.
- Active-note panning now crossfades to new pan positions over approximately 150 ms instead of switching channels abruptly.
- **Drum Channel Adjustment**: Modified `DEFAULT_DRUMCHANNELS` in `options.h`. Channel 15 (0-based) is no longer hardcoded as a drum channel and is reverted to a standard melodic instrument channel. The engine now strictly adheres to the General MIDI standard (only 0-indexed Channel 9 is the Drum Channel).
- **Removal of Silence Trimming**: Modified `readmidi.c` so the engine no longer forcibly discards seconds of silence at the beginning of the song, maintaining strict time alignment with other DAW tracks.
- **Instrument Loading Signature**: Modified `load_instrument` in `instrum.c` to return an integer status (`0` for success, `-1` for failure) instead of `void`, allowing error handling when dynamically loading missing patches.
- **AudioContext Suspend Separation**: Modified `pause()` in JS so it does **not** disable (`suspend`) the Web Audio API. This allows real-time `noteOn` and Control Change events to operate smoothly even when the main MIDI file is paused.
- **Offline Render Protection**: The `noteOn`, `noteOff`, and `sendEvent` functions in JS are now automatically disabled if they detect the use of an `OfflineAudioContext`, preventing user inputs from corrupting the render buffer when bouncing/exporting audio.
- **MIDI Overflow Checking**: Fixed overflow checks while reading MIDI data.
- **Offline Rendering Tails**: Fixed offline rendering so instrument release tails continue after the final MIDI note-off event.

**Callbacks & Accuracy**
- **Callback Timing Accuracy**: Modified `mid_song_read_wave` in `playmidi.c` to fire the Event Callback exactly when events are processed in the sample generation loop, drastically improving timing accuracy over the old static model.
- **Expanded Event Callback Signature**: Modified the internal `MidEvent` structure to use `uintptr_t` instead of `uint8` for parameters `a` and `b`. This safely passes memory pointers (like string addresses for lyrics) back to JS. The callback now includes absolute time (milliseconds), event status, event type, and text.
- **Offline Rendering Optimization**: Added a `skip_callback` parameter to `mid_song_read_wave` in `playmidi.c` and `timidity.h`. When set to 1, this prevents the `global_event_callback` from firing during audio sample generation. This is specifically used during offline WAV rendering to prevent excessive UI events and significantly speed up the processing time.

### Fixed

**Instrument Loading**
- Fixed a pre-existing core bug inherited from the unmodified libTiMidity code: preload analysis could miss instruments when a selected bank or drumset did not define the requested program/note and playback fell back to bank 0. Preloading now follows the same fallback and collects required patches across bank and program changes before playback.

**Callbacks & VU Meters**
- Fixed MIDI event callbacks reporting audio sample positions as MIDI ticks. Callbacks now use the event's actual MIDI tick, and the JavaScript player reads the active song tick for compatibility with the existing compiled library. This keeps controller lookups such as volume, pan, and expression aligned with the event timeline, preventing channel VU meters from incorrectly dropping to zero.
- Fixed active-note resend callbacks to report the current MIDI tick instead of the audio sample position.
