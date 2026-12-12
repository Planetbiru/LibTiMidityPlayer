@echo off
cd /d "%~dp0..\emsdk"
if errorlevel 1 goto :build_failed
call emsdk_env.bat
if errorlevel 1 goto :build_failed
cd /d "%~dp0src\c-core\modified"
if errorlevel 1 goto :build_failed
emcc common.c instrum.c mix.c output.c playmidi.c readmidi.c tables.c timidity.c stream.c resample.c -O0 -DTIMIDITY_DEBUG -s WASM=0 -o ..\js-bindings\libtimidity.js ^
  -s ASSERTIONS=1 ^
  -s EXPORTED_FUNCTIONS=['_mid_init_no_config','_mid_init','_mid_exit','_mid_get_version','_mid_song_load','_mid_song_create','_mid_create_options','_mid_song_free','_mid_dlspatches_load','_mid_dlspatches_free','_mid_song_load_dls','_mid_istream_open_mem','_mid_istream_close','_malloc','_free','_mid_song_read_wave','_mid_song_get_patch_names','_mid_istream_seek','_mid_song_get_required_patches','_mid_song_start','_mid_song_set_event_callback','_mid_song_set_volume','_mid_song_set_transpose','_mid_song_set_instrument_panning','_mid_song_set_melody_panning','_mid_song_reset_melody_panning','_mid_song_set_drum_panning','_mid_song_reset_drum_panning','_mid_song_set_melody_amplification','_mid_song_reset_melody_amplification','_mid_song_set_drum_amplification','_mid_song_reset_drum_amplification','_mid_song_set_bass_reserve','_mid_song_set_bass_instrument','_mid_song_set_channel_mute','_mid_song_set_track_mute','_mid_song_panic','_mid_song_get_time','_mid_song_get_current_tick','_mid_song_get_info_json','_mid_song_seek','_mid_song_get_total_time','_mid_set_debug_msg_callback','_mid_set_memory_limit','_mid_note_on','_mid_note_off','_mid_song_load_program','_mid_send_event','_mid_song_resend_active_notes','_mid_song_get_controller_value_at_tick','_mid_song_get_active_voices','_mid_song_get_master_peak','_mid_song_update_events','_mid_song_force_mono_pan','_mid_song_set_effects','_mid_song_set_channel_effects','_mid_song_set_channel_reverb','_mid_song_set_channel_chorus','_mid_song_set_channel_brightness','_mid_song_set_channel_bass','_mid_song_set_channel_resonance','_mid_song_set_channel_stereo_delay','_mid_song_get_pitch_bend_range','_mid_song_set_pitch_bend_range','_mid_song_set_clipping_prevention'] ^
  -s EXPORTED_RUNTIME_METHODS=['ccall','cwrap','getValue','setValue','UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8','HEAP16','HEAP32','addFunction','FS','PATH'] ^
  -s ALLOW_MEMORY_GROWTH=1 ^
  -s ALLOW_TABLE_GROWTH
if errorlevel 1 goto :build_failed
emcc common.c instrum.c mix.c output.c playmidi.c readmidi.c tables.c timidity.c stream.c resample.c -O2 -DTIMIDITY_DEBUG -s WASM=0 -o ..\js-bindings\libtimidity.min.js ^
  -s ASSERTIONS=1 ^
  -s EXPORTED_FUNCTIONS=['_mid_init_no_config','_mid_init','_mid_exit','_mid_get_version','_mid_song_load','_mid_song_create','_mid_create_options','_mid_song_free','_mid_dlspatches_load','_mid_dlspatches_free','_mid_song_load_dls','_mid_istream_open_mem','_mid_istream_close','_malloc','_free','_mid_song_read_wave','_mid_song_get_patch_names','_mid_istream_seek','_mid_song_get_required_patches','_mid_song_start','_mid_song_set_event_callback','_mid_song_set_volume','_mid_song_set_transpose','_mid_song_set_instrument_panning','_mid_song_set_melody_panning','_mid_song_reset_melody_panning','_mid_song_set_drum_panning','_mid_song_reset_drum_panning','_mid_song_set_melody_amplification','_mid_song_reset_melody_amplification','_mid_song_set_drum_amplification','_mid_song_reset_drum_amplification','_mid_song_set_bass_reserve','_mid_song_set_bass_instrument','_mid_song_set_channel_mute','_mid_song_set_track_mute','_mid_song_panic','_mid_song_get_time','_mid_song_get_current_tick','_mid_song_get_info_json','_mid_song_seek','_mid_song_get_total_time','_mid_set_debug_msg_callback','_mid_set_memory_limit','_mid_note_on','_mid_note_off','_mid_song_load_program','_mid_send_event','_mid_song_resend_active_notes','_mid_song_get_controller_value_at_tick','_mid_song_get_active_voices','_mid_song_get_master_peak','_mid_song_update_events','_mid_song_force_mono_pan','_mid_song_set_effects','_mid_song_set_channel_effects','_mid_song_set_channel_reverb','_mid_song_set_channel_chorus','_mid_song_set_channel_brightness','_mid_song_set_channel_bass','_mid_song_set_channel_resonance','_mid_song_set_channel_stereo_delay','_mid_song_get_pitch_bend_range','_mid_song_set_pitch_bend_range','_mid_song_set_clipping_prevention'] ^
  -s EXPORTED_RUNTIME_METHODS=['ccall','cwrap','getValue','setValue','UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8','HEAP16','HEAP32','addFunction','FS','PATH'] ^
  -s ALLOW_MEMORY_GROWTH=1 ^
  -s ALLOW_TABLE_GROWTH
if errorlevel 1 goto :build_failed
emcc common.c instrum.c mix.c output.c playmidi.c readmidi.c tables.c timidity.c stream.c resample.c -O3 -o ..\js-bindings\libtimidity.wasm.js ^
  -s ASSERTIONS=1 ^
  -s EXPORTED_FUNCTIONS="['_mid_init_no_config','_mid_init','_mid_exit','_mid_get_version','_mid_song_load','_mid_song_create','_mid_create_options','_mid_song_free','_mid_dlspatches_load','_mid_dlspatches_free','_mid_song_load_dls','_mid_istream_open_mem','_mid_istream_close','_malloc','_free','_mid_song_read_wave','_mid_song_get_patch_names','_mid_istream_seek','_mid_song_get_required_patches','_mid_song_start','_mid_song_set_event_callback','_mid_song_set_volume','_mid_song_set_transpose','_mid_song_set_instrument_panning','_mid_song_set_melody_panning','_mid_song_reset_melody_panning','_mid_song_set_drum_panning','_mid_song_reset_drum_panning','_mid_song_set_melody_amplification','_mid_song_reset_melody_amplification','_mid_song_set_drum_amplification','_mid_song_reset_drum_amplification','_mid_song_set_bass_reserve','_mid_song_set_bass_instrument','_mid_song_set_channel_mute','_mid_song_set_track_mute','_mid_song_panic','_mid_song_get_time','_mid_song_get_current_tick','_mid_song_get_info_json','_mid_song_seek','_mid_song_get_total_time','_mid_set_debug_msg_callback','_mid_set_memory_limit','_mid_note_on','_mid_note_off','_mid_song_load_program','_mid_send_event','_mid_song_resend_active_notes','_mid_song_get_controller_value_at_tick','_mid_song_get_active_voices','_mid_song_get_master_peak','_mid_song_update_events','_mid_song_force_mono_pan','_mid_song_set_effects','_mid_song_set_channel_effects','_mid_song_set_channel_reverb','_mid_song_set_channel_chorus','_mid_song_set_channel_brightness','_mid_song_set_channel_bass','_mid_song_set_channel_resonance','_mid_song_set_channel_stereo_delay','_mid_song_get_pitch_bend_range','_mid_song_set_pitch_bend_range','_mid_song_set_clipping_prevention']" ^
  -s EXPORTED_RUNTIME_METHODS="['ccall','cwrap','getValue','setValue','UTF8ToString','stringToUTF8','lengthBytesUTF8','HEAPU8','HEAP16','HEAP32','addFunction','FS','PATH']" ^
  -s FORCE_FILESYSTEM=1 ^
  -s ALLOW_MEMORY_GROWTH=1 ^
  -s ALLOW_TABLE_GROWTH=1

if errorlevel 1 goto :build_failed

copy /Y "..\js-bindings\libtimidity.js" "%~dp0libtimidity.js" >nul
if errorlevel 1 goto :build_failed
copy /Y "..\js-bindings\libtimidity.min.js" "%~dp0libtimidity.min.js" >nul
if errorlevel 1 goto :build_failed
copy /Y "..\js-bindings\libtimidity.wasm.js" "%~dp0libtimidity.wasm.js" >nul
if errorlevel 1 goto :build_failed
copy /Y "..\js-bindings\libtimidity.wasm.wasm" "%~dp0libtimidity.wasm.wasm" >nul
if errorlevel 1 goto :build_failed

echo Build completed successfully.

cd /d "%~dp0"
exit /b 0

:build_failed
echo Build failed. See the error above.
cd /d "%~dp0"
exit /b 1
