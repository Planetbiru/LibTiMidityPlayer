/* libTiMidity is licensed under the terms of the GNU Lesser General
 * Public License: see COPYING for details.
 *
 * Note that the included TiMidity source, based on timidity-0.2i, was
 * originally licensed under the GPL, but the author extended it so it
 * can also be used separately under the GNU LGPL or the Perl Artistic
 * License: see the notice by Tuukka Toivonen as it appears on the web
 * at http://ieee.uwaterloo.ca/sca/www.cgs.fi/tt/timidity/ .
 */

/*
 * TiMidity -- Experimental MIDI to WAVE converter
 * Copyright (C) 1995 Tuukka Toivonen <toivonen@clinet.fi>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or (at
 * your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 *
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * playmidi.c -- random stuff in need of rearrangement
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "timidity.h"
#include "timidity_internal.h"
#include "options.h"
#include "instrum.h"
#include "playmidi.h"
#include "output.h"
#include "mix.h"
#include "tables.h"
#include "readmidi.h"
#include "instrum.h"

static void adjust_amplification(MidSong *song)
{
  song->master_volume = (float)(song->amplification) / 100.0f;
}

static void reset_voices(MidSong *song)
{
  int i;
  for (i=0; i<MID_MAX_VOICES; i++)
    song->voice[i].status=VOICE_FREE;
}
static void kill_note(MidSong *song, int i);

static int find_free_voice(MidSong *song, MidEvent *e)
{
    int i = song->voices, lowest = -1;
    sint32 lv = 0x7FFFFFFF, v;

    while (i--)
    {
        if (song->voice[i].status == VOICE_FREE)
            return i; /* Found a free voice. */

        if (song->voice[i].channel == e->channel && (song->voice[i].note == e->a || song->channel[song->voice[i].channel].mono))
        {
            kill_note(song, i);
            return i; /* Use the voice we just killed */
        }
    }
    return -1; /* No voice available */
}

static void clear_channel_effect_buffers(MidSong *song, int channel,
                                         int clear_reverb, int clear_chorus);
static sint32 effect_tail_limit(MidSong *song, int channel);
static void refresh_effect_tail_remaining(MidSong *song);
static void adjust_panning_channel(MidSong *song, int channel);
static void update_voice_panning(MidSong *song, int voice_index);
static int stereo_delay_samples(MidSong *song, int value);
static void set_channel_stereo_delay(MidSong *song, int channel, int value);
static void process_channel_stereo_delay(MidSong *song, int channel,
                                         sint32 *buffer, int count,
                                         int audio_channels);
static int stereo_delay_has_tail(MidSong *song);

#define PAN_OVERRIDE_USE_CONFIG -2

static int configured_instrument_pan(MidSong *song, int channel, int note)
{
  int is_drum = ISDRUMCHANNEL(song, channel);
  int bank_number = song->channel[channel].bank;
  int instrument = is_drum ? note : song->channel[channel].program;
  if (instrument < 0 || instrument >= 128)
    return -1;
  MidToneBank *bank = is_drum
    ? ((bank_number >= 0 && bank_number < 128) ? song->drumset[bank_number] : NULL)
    : ((bank_number >= 0 && bank_number < 128) ? song->tonebank[bank_number] : NULL);

  if ((!bank || !bank->tone[instrument].name) && bank_number != 0)
    bank = is_drum ? song->drumset[0] : song->tonebank[0];
  if (!bank)
    return -1;
  return bank->tone[instrument].pan;
}

static int configured_instrument_amplification(MidSong *song, int bank_number,
                                               int is_drum, int instrument)
{
  MidToneBank *bank;
  if (instrument < 0 || instrument >= 128)
    return 100;
  bank = is_drum
    ? ((bank_number >= 0 && bank_number < 128) ? song->drumset[bank_number] : NULL)
    : ((bank_number >= 0 && bank_number < 128) ? song->tonebank[bank_number] : NULL);
  if ((!bank || !bank->tone[instrument].name) && bank_number != 0)
    bank = is_drum ? song->drumset[0] : song->tonebank[0];
  if (!bank || bank->tone[instrument].amp < 0)
    return 100;
  return bank->tone[instrument].amp;
}

static int instrument_amplification(MidSong *song, MidVoice *voice)
{
  int is_drum = ISDRUMCHANNEL(song, voice->channel);
  int instrument = is_drum ? voice->note : voice->program;
  int override = -1;
  if (voice->instrument_bank < 128)
    override = is_drum
      ? song->drum_amp_override[voice->instrument_bank][instrument]
      : song->melody_amp_override[voice->instrument_bank][instrument];
  if (override >= 0)
    return override;
  return configured_instrument_amplification(song, voice->instrument_bank,
                                             is_drum, instrument);
}

static int clamp_panning(int panning)
{
  if (panning < 0)
    return 0;
  if (panning > 127)
    return 127;
  return panning;
}

static int voice_panning(MidSong *song, int channel, MidVoice *voice)
{
  int channel_pan = song->channel[channel].panning;
  int pan_override = -1;
  if (voice->instrument_bank < 128)
  {
    if (ISDRUMCHANNEL(song, channel))
      pan_override = song->drum_pan_override[voice->instrument_bank][voice->note];
    else if (voice->program < 128)
      pan_override = song->melody_pan_override[voice->instrument_bank][voice->program];
  }

  if (pan_override >= 0 || pan_override == PAN_OVERRIDE_USE_CONFIG ||
      song->instrument_panning)
  {
    int instrument_pan = pan_override >= 0
      ? pan_override
      : (voice->instrument_pan >= 0 ? voice->instrument_pan : 64);
    if (channel_pan == NO_PANNING)
      channel_pan = 64;
    return clamp_panning(instrument_pan + channel_pan - 64);
  }
  if (channel_pan != NO_PANNING)
    return channel_pan;
  return voice->sample->panning;
}

/* Process the Reset All Controllers event */
static void reset_controllers(MidSong *song, int c)
{
  int clear_effects = song->channel[c].reverb_send || song->channel[c].chorus_send;
  song->channel[c].volume=90; /* Some standard says, although the SCC docs say 0. */
  song->channel[c].expression=127; /* SCC-1 does this. */
  song->channel[c].sustain=0;
  song->channel[c].pitchbend=0x2000;
  song->channel[c].pitchfactor=0; /* to be computed */
  song->channel[c].reverb_send=0;
  song->channel[c].chorus_send=0;
  song->channel[c].brightness=0;
  song->channel[c].bass=0;
  song->channel[c].resonance=0;
  set_channel_stereo_delay(song, c, 0);
  song->brightness_lowpass[c][0]=0.0f;
  song->brightness_lowpass[c][1]=0.0f;
  song->bass_lowpass[c][0]=0.0f;
  song->bass_lowpass[c][1]=0.0f;
  memset(song->resonance_filter[c], 0, sizeof(song->resonance_filter[c]));
  if (clear_effects)
    clear_channel_effect_buffers(song, c, 1, 1);
  song->channel_effect_tail_remaining[c] = 0;
  refresh_effect_tail_remaining(song);
}

static int stereo_delay_samples(MidSong *song, int value)
{
  return (int)(((uint64)song->rate * value * 20 + 63500) / 127000);
}

static void set_channel_stereo_delay(MidSong *song, int channel, int value)
{
  MidChannel *state = &song->channel[channel];
  if (state->stereo_delay == value && value != 0)
    return;

  state->stereo_delay = value;
  if (value == 0 && song->stereo_delay_buffer)
    {
      memset(song->stereo_delay_buffer +
             channel * song->stereo_delay_buffer_length, 0,
             song->stereo_delay_buffer_length * sizeof(sint32));
      song->stereo_delay_buffer_position[channel] = 0;
      song->stereo_delay_tail_remaining[channel] = 0;
    }
}

int mid_song_set_channel_stereo_delay(MidSong *song, int channel, int delay)
{
  if (!song || channel < 0 || channel >= 16 || delay < 0 || delay > 127)
    return 0;

  set_channel_stereo_delay(song, channel, delay);
  return 1;
}

static void process_channel_stereo_delay(MidSong *song, int channel,
                                         sint32 *buffer, int count,
                                         int audio_channels)
{
  int delay_samples, position, frame;
  int buffer_length;
  sint32 *delay_buffer;

  if (audio_channels != 2 || song->channel[channel].stereo_delay == 0)
    return;

  delay_samples = stereo_delay_samples(song,
                                       song->channel[channel].stereo_delay);
  buffer_length = song->stereo_delay_buffer_length;
  position = song->stereo_delay_buffer_position[channel];
  delay_buffer = song->stereo_delay_buffer + channel * buffer_length;

  for (frame = 0; frame < count; frame++)
    {
      int read_position;
      delay_buffer[position] = buffer[frame * 2 + 1];
      read_position = position + buffer_length - delay_samples;
      if (read_position >= buffer_length)
        read_position -= buffer_length;
      buffer[frame * 2 + 1] = delay_buffer[read_position];
      position++;
      if (position == buffer_length)
        position = 0;
    }

  song->stereo_delay_buffer_position[channel] = position;
}

static int stereo_delay_has_tail(MidSong *song)
{
  int channel;
  for (channel = 0; channel < 16; channel++)
    if (song->stereo_delay_tail_remaining[channel] > 0)
      return 1;
  return 0;
}

static void reset_midi(MidSong *song)
{
  int i;
  for (i=0; i<16; i++)
    {
      reset_controllers(song, i);
      /* The rest of these are unaffected by the Reset All Controllers event */
      song->channel[i].program=song->default_program;
      song->channel[i].panning=NO_PANNING;
      if (!song->channel[i].pitchsens_override)
        {
          song->channel[i].pitchsens=2;
          song->channel[i].pitchcents=0;
        }
      song->channel[i].rpn_msb=127;
      song->channel[i].rpn_lsb=127;
      song->channel[i].nrpn_msb=127;
      song->channel[i].nrpn_lsb=127;
      song->channel[i].rpn_selected=0;
      song->channel[i].bank=0; /* tone bank or drum set */
    }
  reset_voices(song);
}

static void clear_channel_effect_buffers(MidSong *song, int channel,
                                         int clear_reverb, int clear_chorus)
{
  int side, comb;
  for (side = 0; side < 2; side++)
    {
      if (clear_reverb)
        for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
          {
            if (song->reverb_buffer[channel][side][comb])
              memset(song->reverb_buffer[channel][side][comb], 0,
                     song->reverb_buffer_length[channel][comb] * sizeof(float));
            song->reverb_buffer_position[channel][side][comb] = 0;
          }
      if (clear_chorus && song->chorus_buffer[channel][side] && song->chorus_buffer_length)
        memset(song->chorus_buffer[channel][side], 0,
               song->chorus_buffer_length * sizeof(float));
    }
  if (clear_chorus)
    {
      song->chorus_buffer_position[channel] = 0;
      song->chorus_phase[channel] = 0.0;
    }
}

static int ensure_effect_buffers(MidSong *song, int channel)
{
  static const float reverb_delay_seconds[MID_REVERB_COMB_COUNT] = {
    0.0297f, 0.0371f, 0.0411f, 0.0437f
  };
  float *reverb_buffers[2][MID_REVERB_COMB_COUNT] = {{0}};
  float *chorus_buffers[2] = {0, 0};
  uint32 reverb_lengths[MID_REVERB_COMB_COUNT] = {0};
  uint32 chorus_length = (uint32)(song->rate * 0.05f) + 4;
  int side, comb;

  if (channel < 0 || channel >= 16)
    return 0;
  if (song->effect_buffers_allocated[channel])
    return 1;
  if (!song->chorus_lfo_initialized)
    {
      const double two_pi = 6.28318530717958647692;
      int i;
      for (i = 0; i < MID_CHORUS_LFO_TABLE_SIZE; i++)
        song->chorus_lfo_table[i] =
          (float)sin(two_pi * i / MID_CHORUS_LFO_TABLE_SIZE);
      song->chorus_lfo_initialized = 1;
    }
  if (!song->channel_buffer)
    {
      song->channel_buffer = (sint32 *)timi_calloc(song->buffer_size * 2, sizeof(sint32));
      if (!song->channel_buffer)
        return 0;
    }

  for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
    reverb_lengths[comb] = (uint32)(song->rate * reverb_delay_seconds[comb]) + 1;
  for (side = 0; side < 2; side++)
    {
      for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
        {
          reverb_buffers[side][comb] =
            (float *)timi_calloc(reverb_lengths[comb], sizeof(float));
          if (!reverb_buffers[side][comb])
            goto fail;
        }
      chorus_buffers[side] = (float *)timi_calloc(chorus_length, sizeof(float));
      if (!chorus_buffers[side])
        goto fail;
    }

  for (side = 0; side < 2; side++)
    {
      for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
        song->reverb_buffer[channel][side][comb] = reverb_buffers[side][comb];
      song->chorus_buffer[channel][side] = chorus_buffers[side];
    }
  for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
    song->reverb_buffer_length[channel][comb] = reverb_lengths[comb];
  song->chorus_buffer_length = chorus_length;
  song->effect_buffers_allocated[channel] = 1;
  return 1;

fail:
  for (side = 0; side < 2; side++)
    {
      for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
        timi_free(reverb_buffers[side][comb]);
      timi_free(chorus_buffers[side]);
    }
  return 0;
}

int mid_song_prepare_effects(MidSong *song, int channel)
{
  return song && ensure_effect_buffers(song, channel);
}

void mid_song_free_effects(MidSong *song)
{
  int channel, side, comb;
  if (!song)
    return;

  for (channel = 0; channel < 16; channel++)
    {
      for (side = 0; side < 2; side++)
        {
          for (comb = 0; comb < MID_REVERB_COMB_COUNT; comb++)
            {
              timi_free(song->reverb_buffer[channel][side][comb]);
              song->reverb_buffer[channel][side][comb] = NULL;
              song->reverb_buffer_position[channel][side][comb] = 0;
            }
          timi_free(song->chorus_buffer[channel][side]);
          song->chorus_buffer[channel][side] = NULL;
        }
      song->effect_buffers_allocated[channel] = 0;
      song->chorus_buffer_position[channel] = 0;
      song->chorus_phase[channel] = 0.0;
      song->channel_effect_tail_remaining[channel] = 0;
    }
  /* channel_buffer is a core scratch buffer owned by MidSong. */
  song->chorus_buffer_length = 0;
  song->effect_tail_remaining = 0;
}

static void reset_song_effects(MidSong *song)
{
  int channel;
  for (channel = 0; channel < 16; channel++)
    {
      clear_channel_effect_buffers(song, channel, 1, 1);
      song->channel_effect_tail_remaining[channel] = 0;
      if (song->stereo_delay_buffer)
        memset(song->stereo_delay_buffer +
               channel * song->stereo_delay_buffer_length, 0,
               song->stereo_delay_buffer_length * sizeof(sint32));
      song->stereo_delay_buffer_position[channel] = 0;
      song->stereo_delay_tail_remaining[channel] = 0;
    }
  song->effect_tail_remaining = 0;
}

static sint32 effect_tail_limit(MidSong *song, int channel)
{
  if (channel < 0 || channel >= 16)
    return 0;
  if (song->channel[channel].reverb_send)
    return song->rate * 2;
  if (song->channel[channel].chorus_send)
    return (sint32)(song->rate * 0.12f);
  return 0;
}

static void refresh_effect_tail_remaining(MidSong *song)
{
  int channel;
  song->effect_tail_remaining = 0;
  for (channel = 0; channel < 16; channel++)
    if (song->channel_effect_tail_remaining[channel] > song->effect_tail_remaining)
      song->effect_tail_remaining = song->channel_effect_tail_remaining[channel];
}

int mid_song_set_channel_effects(MidSong *song, int channel, int reverb, int chorus)
{
  MidChannel *state;
  int previous_reverb, previous_chorus;
  sint32 tail_limit;
  if (!song || channel < 0 || channel >= 16 ||
      reverb < 0 || reverb > 127 || chorus < 0 || chorus > 127)
    return 0;
  if ((reverb || chorus) && !ensure_effect_buffers(song, channel))
    return 0;

  state = &song->channel[channel];
  previous_reverb = state->reverb_send;
  previous_chorus = state->chorus_send;
  if (!reverb && previous_reverb)
    clear_channel_effect_buffers(song, channel, 1, 0);
  if (!chorus && previous_chorus)
    clear_channel_effect_buffers(song, channel, 0, 1);
  state->reverb_send = reverb;
  state->chorus_send = chorus;

  tail_limit = effect_tail_limit(song, channel);
  if (!tail_limit || song->channel_effect_tail_remaining[channel] > tail_limit)
    song->channel_effect_tail_remaining[channel] = tail_limit;
  refresh_effect_tail_remaining(song);
  return 1;
}

int mid_song_set_channel_reverb(MidSong *song, int channel, int reverb)
{
  if (!song || channel < 0 || channel >= 16)
    return 0;
  return mid_song_set_channel_effects(song, channel, reverb,
                                     song->channel[channel].chorus_send);
}

int mid_song_set_channel_chorus(MidSong *song, int channel, int chorus)
{
  if (!song || channel < 0 || channel >= 16)
    return 0;
  return mid_song_set_channel_effects(song, channel,
                                     song->channel[channel].reverb_send,
                                     chorus);
}

int mid_song_set_channel_brightness(MidSong *song, int channel, int brightness)
{
  if (!song || channel < 0 || channel >= 16 ||
      brightness < 0 || brightness > 127)
    return 0;
  song->channel[channel].brightness = brightness;
  if (brightness == 0)
    {
      song->brightness_lowpass[channel][0] = 0.0f;
      song->brightness_lowpass[channel][1] = 0.0f;
    }
  return 1;
}

int mid_song_set_channel_bass(MidSong *song, int channel, int bass)
{
  if (!song || channel < 0 || channel >= 16 ||
      bass < 0 || bass > 127)
    return 0;
  song->channel[channel].bass = bass;
  if (bass == 0)
    {
      song->bass_lowpass[channel][0] = 0.0f;
      song->bass_lowpass[channel][1] = 0.0f;
    }
  return 1;
}

int mid_song_set_channel_resonance(MidSong *song, int channel, int resonance)
{
  if (!song || channel < 0 || channel >= 16 ||
      resonance < 0 || resonance > 127)
    return 0;
  song->channel[channel].resonance = resonance;
  if (resonance == 0)
    memset(song->resonance_filter[channel], 0,
           sizeof(song->resonance_filter[channel]));
  return 1;
}

int mid_song_set_effects(MidSong *song, int reverb, int chorus)
{
  int channel;
  if (!song || reverb < 0 || reverb > 127 || chorus < 0 || chorus > 127)
    return 0;
  if (reverb || chorus)
    for (channel = 0; channel < 16; channel++)
      if (!ensure_effect_buffers(song, channel))
        return 0;
  for (channel = 0; channel < 16; channel++)
    if (!mid_song_set_channel_effects(song, channel, reverb, chorus))
      return 0;
  return 1;
}

static void process_channel_brightness(MidSong *song, int midi_channel,
                                       sint32 *buffer, sint32 count, int channels)
{
  MidChannel *state = &song->channel[midi_channel];
  int brightness = state->brightness;
  sint32 frame;

  if (brightness == 0)
    return;

  {
    const float alpha = 1.0f -
      (float)exp(-6.28318530717958647692 * 220.0 / song->rate);
    float tone_gain;
    int side;

    tone_gain = brightness * (0.65f / 127.0f);

    for (frame = 0; frame < count; frame++)
      {
        for (side = 0; side < channels; side++)
          {
            float dry = (float)buffer[frame * channels + side];
            float lowpass =
              song->brightness_lowpass[midi_channel][side] +
              alpha * (dry - song->brightness_lowpass[midi_channel][side]);
            float processed;

            song->brightness_lowpass[midi_channel][side] = lowpass;
            processed = dry + tone_gain * (dry - lowpass);

            if (processed > 2147483647.0f)
              processed = 2147483647.0f;
            else if (processed < -2147483648.0f)
              processed = -2147483648.0f;
            buffer[frame * channels + side] = (sint32)processed;
          }
      }
  }
}

static void process_channel_bass(MidSong *song, int midi_channel,
                                 sint32 *buffer, sint32 count, int channels)
{
  int bass = song->channel[midi_channel].bass;
  sint32 frame;
  int side;

  if (bass == 0)
    return;

  {
    const float alpha = 1.0f -
      (float)exp(-6.28318530717958647692 * 220.0 / song->rate);
    float bass_gain = bass * (0.75f / 127.0f);

    for (frame = 0; frame < count; frame++)
      {
        for (side = 0; side < channels; side++)
          {
            float dry = (float)buffer[frame * channels + side];
            float lowpass =
              song->bass_lowpass[midi_channel][side] +
              alpha * (dry - song->bass_lowpass[midi_channel][side]);
            float processed = dry + bass_gain * lowpass;

            song->bass_lowpass[midi_channel][side] = lowpass;
            if (processed > 2147483647.0f)
              processed = 2147483647.0f;
            else if (processed < -2147483648.0f)
              processed = -2147483648.0f;
            buffer[frame * channels + side] = (sint32)processed;
          }
      }
  }
}

static void process_channel_resonance(MidSong *song, int midi_channel,
                                      sint32 *buffer, sint32 count, int channels)
{
  int resonance = song->channel[midi_channel].resonance;
  double center_frequency, omega, alpha, amplitude, a0;
  float b0, b1, b2, a1, a2;
  sint32 frame;
  int side;

  if (resonance == 0)
    return;

  center_frequency = song->rate * 0.20;
  if (center_frequency > 1200.0)
    center_frequency = 1200.0;
  omega = 6.28318530717958647692 * center_frequency / song->rate;
  alpha = sin(omega) * 0.5;
  amplitude = pow(10.0, resonance * (9.0 / (127.0 * 40.0)));
  a0 = 1.0 + alpha / amplitude;
  b0 = (float)((1.0 + alpha * amplitude) / a0);
  b1 = (float)((-2.0 * cos(omega)) / a0);
  b2 = (float)((1.0 - alpha * amplitude) / a0);
  a1 = b1;
  a2 = (float)((1.0 - alpha / amplitude) / a0);

  for (frame = 0; frame < count; frame++)
    {
      for (side = 0; side < channels; side++)
        {
          MidBiquadState *state = &song->resonance_filter[midi_channel][side];
          float dry = (float)buffer[frame * channels + side];
          double processed = b0 * dry + b1 * state->x1 + b2 * state->x2 -
                            a1 * state->y1 - a2 * state->y2;

          if (processed > 2147483647.0)
            processed = 2147483647.0;
          else if (processed < -2147483648.0)
            processed = -2147483648.0;

          state->x2 = state->x1;
          state->x1 = dry;
          state->y2 = state->y1;
          state->y1 = (float)processed;
          buffer[frame * channels + side] = (sint32)processed;
        }
    }
}

static float chorus_lfo_value(MidSong *song, int channel)
{
  const float two_pi = 6.28318530717958647692f;
  float table_position = song->chorus_phase[channel] *
                         (MID_CHORUS_LFO_TABLE_SIZE / two_pi);
  uint32 index = (uint32)table_position;
  uint32 next;
  float fraction;
  if (index >= MID_CHORUS_LFO_TABLE_SIZE)
    {
      index = 0;
      table_position = 0.0;
    }
  next = (index + 1) & (MID_CHORUS_LFO_TABLE_SIZE - 1);
  fraction = (float)(table_position - index);
  return song->chorus_lfo_table[index] +
         (song->chorus_lfo_table[next] - song->chorus_lfo_table[index]) * fraction;
}

static void process_song_effects(MidSong *song, int midi_channel,
                                 sint32 *buffer, sint32 count, int channels)
{
  const float two_pi = 6.28318530717958647692f;
  const float comb_feedback = 0.72f;
  const float chorus_depth = song->rate * 0.004f;
  const float chorus_base_delay = song->rate * 0.012f;
  const float chorus_phase_increment = two_pi * 0.8f / song->rate;
  MidChannel *state = &song->channel[midi_channel];
  float chorus_gain = (float)state->chorus_send * (0.35f / 127.0f);
  float reverb_gain = (float)state->reverb_send * (0.25f * 0.45f / 127.0f);
  sint32 frame;
  int side;

  for (frame = 0; frame < count; frame++)
    {
      float output[2];
      float chorus_modulation = chorus_gain
        ? chorus_lfo_value(song, midi_channel)
        : 0.0f;
      for (side = 0; side < channels; side++)
        {
          float dry = (float)buffer[frame * channels + side];
          float processed = dry;
          if (state->chorus_send && song->chorus_buffer[midi_channel][side])
            {
              float delay = chorus_base_delay +
                            chorus_depth * (side ? -chorus_modulation : chorus_modulation);
              float read_position;
              uint32 read_index_a, read_index_b;
              float fraction, delayed;
              uint32 length = song->chorus_buffer_length;
              uint32 write_position = song->chorus_buffer_position[midi_channel];

              song->chorus_buffer[midi_channel][side][write_position] = dry;
              read_position = (float)write_position + length - delay;
              if (read_position >= length)
                read_position -= length;
              read_index_a = (uint32)read_position;
              read_index_b = read_index_a + 1;
              if (read_index_b >= length)
                read_index_b = 0;
              fraction = (float)(read_position - read_index_a);
              delayed = song->chorus_buffer[midi_channel][side][read_index_a] * (1.0f - fraction) +
                        song->chorus_buffer[midi_channel][side][read_index_b] * fraction;
              processed += delayed * chorus_gain;
            }

          if (state->reverb_send)
            {
              float reverb_sum = 0.0f;
              uint32 position, length;
              float delayed;

              position = song->reverb_buffer_position[midi_channel][side][0];
              length = song->reverb_buffer_length[midi_channel][0];
              delayed = song->reverb_buffer[midi_channel][side][0][position];
              song->reverb_buffer[midi_channel][side][0][position] =
                processed + delayed * comb_feedback;
              song->reverb_buffer_position[midi_channel][side][0] =
                position + 1 >= length ? 0 : position + 1;
              reverb_sum += delayed;

              position = song->reverb_buffer_position[midi_channel][side][1];
              length = song->reverb_buffer_length[midi_channel][1];
              delayed = song->reverb_buffer[midi_channel][side][1][position];
              song->reverb_buffer[midi_channel][side][1][position] =
                processed + delayed * comb_feedback;
              song->reverb_buffer_position[midi_channel][side][1] =
                position + 1 >= length ? 0 : position + 1;
              reverb_sum += delayed;

              position = song->reverb_buffer_position[midi_channel][side][2];
              length = song->reverb_buffer_length[midi_channel][2];
              delayed = song->reverb_buffer[midi_channel][side][2][position];
              song->reverb_buffer[midi_channel][side][2][position] =
                processed + delayed * comb_feedback;
              song->reverb_buffer_position[midi_channel][side][2] =
                position + 1 >= length ? 0 : position + 1;
              reverb_sum += delayed;

              position = song->reverb_buffer_position[midi_channel][side][3];
              length = song->reverb_buffer_length[midi_channel][3];
              delayed = song->reverb_buffer[midi_channel][side][3][position];
              song->reverb_buffer[midi_channel][side][3][position] =
                processed + delayed * comb_feedback;
              song->reverb_buffer_position[midi_channel][side][3] =
                position + 1 >= length ? 0 : position + 1;
              reverb_sum += delayed;

              processed += reverb_sum * reverb_gain;
            }
          output[side] = processed;
        }

      for (side = 0; side < channels; side++)
        {
          double sample = output[side];
          if (sample > 2147483647.0)
            sample = 2147483647.0;
          else if (sample < -2147483648.0)
            sample = -2147483648.0;
          buffer[frame * channels + side] = (sint32)sample;
        }

      if (state->chorus_send && song->chorus_buffer_length)
        {
          song->chorus_buffer_position[midi_channel]++;
          if (song->chorus_buffer_position[midi_channel] >= song->chorus_buffer_length)
            song->chorus_buffer_position[midi_channel] = 0;
          song->chorus_phase[midi_channel] += chorus_phase_increment;
          if (song->chorus_phase[midi_channel] >= two_pi)
            song->chorus_phase[midi_channel] -= two_pi;
        }
    }
}

static void select_sample(MidSong *song, int v, MidInstrument *ip)
{
  sint32 f, cdiff, diff;
  int s,i;
  MidSample *sp, *closest;

  s=ip->samples;
  sp=ip->sample;

  if (s==1)
    {
      song->voice[v].sample=sp;
      return;
    }

  f=song->voice[v].orig_frequency;
  for (i=0; i<s; i++, sp++)
    {
      if (sp->low_freq <= f && sp->high_freq >= f)
	{
	  song->voice[v].sample=sp;
	  return;
	}
    }

  /*
     No suitable sample found! We'll select the sample whose root
     frequency is closest to the one we want. (Actually we should
     probably convert the low, high, and root frequencies to MIDI
     note values and compare those.)
   */
  cdiff=0x7FFFFFFF;
  closest=sp=ip->sample;
  for(i=0; i<s; i++, sp++)
    {
      diff=sp->root_freq - f;
      if (diff<0) diff=-diff;
      if (diff<cdiff)
	{
	  cdiff=diff;
	  closest=sp;
	}
    }
  song->voice[v].sample=closest;
}

static void recompute_freq(MidSong *song, int v)
{
  int 
    sign=(song->voice[v].sample_increment < 0), /* for bidirectional loops */
    pb=song->channel[song->voice[v].channel].pitchbend;
  double a;

  if (!song->voice[v].sample->sample_rate)
    return;

  if (song->voice[v].vibrato_control_ratio)
    {
      /* This instrument has vibrato. Invalidate any precomputed
         sample_increments. */

      int i=MID_VIBRATO_SAMPLE_INCREMENTS;
      while (i--)
	song->voice[v].vibrato_sample_increment[i]=0;
    }

  if (pb==0x2000 || pb<0 || pb>0x3FFF)
    song->voice[v].frequency = song->voice[v].orig_frequency;
  else
    {
      pb-=0x2000;
      if (!(song->channel[song->voice[v].channel].pitchfactor))
	{
	  /* Damn. Somebody bent the pitch. */
	  MidChannel *channel = &song->channel[song->voice[v].channel];
	  int magnitude = pb < 0 ? -pb : pb;
	  double bend_range = channel->pitchsens + channel->pitchcents / 100.0;
	  double bend_limit = pb > 0 ? 8191.0 : 8192.0;
	  double semitones = magnitude * bend_range / bend_limit;
	  channel->pitchfactor =
	    (float)pow(2.0, semitones / 12.0);
	}
      if (pb>0)
	song->voice[v].frequency=
	  (sint32)(song->channel[song->voice[v].channel].pitchfactor *
		  (double)(song->voice[v].orig_frequency));
      else
	song->voice[v].frequency=
	  (sint32)((double)(song->voice[v].orig_frequency) /
		  song->channel[song->voice[v].channel].pitchfactor);
    }

  a = TIM_FSCALE(((double)(song->voice[v].sample->sample_rate) *
		  (double)(song->voice[v].frequency)) /
		 ((double)(song->voice[v].sample->root_freq) *
		  (double)(song->rate)),
		 FRACTION_BITS);

  if (sign)
    a = -a; /* need to preserve the loop direction */

  song->voice[v].sample_increment = (sint32)(a);
}

static int transpose_note(MidSong *song, int channel, int program, int note)
{
  if (song->transpose_semitones != 0) {
    note += song->transpose_semitones;
    if (!ISDRUMCHANNEL(song, channel) && song->bass_reserve_enabled &&
        program >= 0 && program < 128 && song->bass_instruments[program]) {
      while (note > song->bass_range_max)
        note -= 12;
      while (note < song->bass_range_min)
        note += 12;
    } else {
      if (note < 0) note = 0;
      if (note > 127) note = 127;
    }
  }
  return note;
}

static void refresh_active_bass_voices(MidSong *song)
{
  int i = song->voices;

  while (i--) {
    MidVoice *voice = &song->voice[i];
    if ((voice->status == VOICE_ON || voice->status == VOICE_SUSTAINED) &&
        !ISDRUMCHANNEL(song, voice->channel) && voice->program < 128 &&
        song->bass_instruments[voice->program] &&
        !voice->sample->note_to_use) {
      int note = transpose_note(song, voice->channel, voice->program, voice->note);
      voice->orig_frequency = freq_table[note & 0x7F];
      recompute_freq(song, i);
    }
  }
}

static void recompute_amp(MidSong *song, int v)
{
  sint32 tempamp;
  double instrument_volume =
    (double)song->voice[v].sample->volume *
    song->voice[v].instrument_amplification *
    song->master_volume / 100.0;

  /* TODO: use fscale */

  tempamp= (song->voice[v].velocity *
	    song->channel[song->voice[v].channel].volume * 
	    song->channel[song->voice[v].channel].expression); /* 21 bits */

  if (!(song->encoding & PE_MONO))
    {
      if (!song->voice[v].pan_ramp_remaining &&
	  song->voice[v].panning > 60 && song->voice[v].panning < 68)
	{
	  song->voice[v].panned=PANNED_CENTER;

	  song->voice[v].left_amp=
	    TIM_FSCALENEG((double)(tempamp) * instrument_volume,
			  21);
	}
      else if (!song->voice[v].pan_ramp_remaining &&
	       song->voice[v].panning<5)
	{
	  song->voice[v].panned = PANNED_LEFT;

	  song->voice[v].left_amp=
	    TIM_FSCALENEG((double)(tempamp) * instrument_volume,
			  20);
	}
      else if (!song->voice[v].pan_ramp_remaining &&
	       song->voice[v].panning>123)
	{
	  song->voice[v].panned = PANNED_RIGHT;

	  song->voice[v].left_amp= /* left_amp will be used */
	    TIM_FSCALENEG((double)(tempamp) * instrument_volume,
			  20);
	}
      else
	{
	  song->voice[v].panned = PANNED_MYSTERY;

	  song->voice[v].left_amp=
	    TIM_FSCALENEG((double)(tempamp) * instrument_volume,
			  27);
	  song->voice[v].right_amp = song->voice[v].left_amp * (song->voice[v].panning);
	  song->voice[v].left_amp *= (float)(127 - song->voice[v].panning);
	}
    }
  else
    {
      song->voice[v].panned = PANNED_CENTER;

      song->voice[v].left_amp=
	TIM_FSCALENEG((double)(tempamp) * instrument_volume,
		      21);
    }
}

static void start_note(MidSong *song, MidEvent *e, int i)
{
  MidInstrument *ip;
  MidToneBank *bank;
  int j;

  if (ISDRUMCHANNEL(song, e->channel))
    {
      int bank_number = song->channel[e->channel].bank;
      bank = (bank_number >= 0 && bank_number < 128)
        ? song->drumset[bank_number]
        : NULL;
      if (!bank || !(ip=bank->instrument[e->a]) ||
	  ip == MAGIC_LOAD_INSTRUMENT)
	{
	  bank = song->drumset[0];
	  if (!bank || !(ip=bank->instrument[e->a]) ||
	      ip == MAGIC_LOAD_INSTRUMENT)
	    return; /* No instrument? Then we can't play. */
	}
      if (ip->samples != 1)
	{
	  DEBUG_MSG("Strange: percussion instrument with %d samples!\n",
		  ip->samples);
	}

      if (ip->sample->note_to_use) /* Do we have a fixed pitch? */
	song->voice[i].orig_frequency = freq_table[(int)(ip->sample->note_to_use)];
      else
	song->voice[i].orig_frequency = freq_table[e->a & 0x7F];

      /* drums are supposed to have only one sample */
      song->voice[i].sample = ip->sample;
    }
  else
    {
      if (song->channel[e->channel].program == SPECIAL_PROGRAM)
	ip=song->default_instrument;
      else
	{
	  int bank_number = song->channel[e->channel].bank;
	  bank = (bank_number >= 0 && bank_number < 128)
	    ? song->tonebank[bank_number]
	    : NULL;
	  if (!bank || !(ip=bank->instrument[song->channel[e->channel].program]) ||
	      ip == MAGIC_LOAD_INSTRUMENT)
	    {
	      bank = song->tonebank[0];
	      if (!bank || !(ip=bank->instrument[song->channel[e->channel].program]) ||
		  ip == MAGIC_LOAD_INSTRUMENT)
		return; /* No instrument? Then we can't play. */
	    }
	}

      if (ip->sample->note_to_use) /* Fixed-pitch instrument? */
	song->voice[i].orig_frequency = freq_table[(int)(ip->sample->note_to_use)];
      else {
        int note = transpose_note(song, e->channel,
                                  song->channel[e->channel].program, e->a);
	song->voice[i].orig_frequency = freq_table[note & 0x7F];
      }
      select_sample(song, i, ip);
    }

  song->voice[i].status = VOICE_ON;
  song->voice[i].channel = e->channel;
  song->voice[i].program = song->channel[e->channel].program;
  song->voice[i].instrument_bank = song->channel[e->channel].bank;
  song->voice[i].track = e->track;
  song->voice[i].note = e->a;
  song->voice[i].velocity = e->b;
  song->voice[i].pan_ramp_remaining = 0;
  song->voice[i].sample_offset = 0;
  song->voice[i].sample_increment = 0; /* make sure it isn't negative */

  song->voice[i].tremolo_phase = 0;
  song->voice[i].tremolo_phase_increment = song->voice[i].sample->tremolo_phase_increment;
  song->voice[i].tremolo_sweep = song->voice[i].sample->tremolo_sweep_increment;
  song->voice[i].tremolo_sweep_position = 0;

  song->voice[i].vibrato_sweep = song->voice[i].sample->vibrato_sweep_increment;
  song->voice[i].vibrato_sweep_position = 0;
  song->voice[i].vibrato_control_ratio = song->voice[i].sample->vibrato_control_ratio;
  song->voice[i].vibrato_control_counter = song->voice[i].vibrato_phase = 0;
  for (j=0; j<MID_VIBRATO_SAMPLE_INCREMENTS; j++)
    song->voice[i].vibrato_sample_increment[j] = 0;

  song->voice[i].instrument_pan =
    configured_instrument_pan(song, e->channel, e->a);
  song->voice[i].instrument_amplification =
    instrument_amplification(song, &song->voice[i]);
  song->voice[i].panning = voice_panning(song, e->channel, &song->voice[i]);

  recompute_freq(song, i);
  recompute_amp(song, i);
  if (song->voice[i].sample->modes & MODES_ENVELOPE)
    {
      /* Ramp up from 0 */
      song->voice[i].envelope_stage = 0;
      song->voice[i].envelope_volume = 0;
      song->voice[i].control_counter = 0;
      recompute_envelope(song, i);
      apply_envelope_to_amp(song, i);
    }
  else
    {
      song->voice[i].envelope_increment = 0;
      apply_envelope_to_amp(song, i);
    }
}

static void kill_note(MidSong *song, int i)
{
  song->voice[i].status = VOICE_DIE;
}

/* Only one instance of a note can be playing on a single channel. */
static void note_on(MidSong *song)
{
  int i = song->voices, lowest=-1;
  sint32 lv=0x7FFFFFFF, v;
  MidEvent *e = song->current_event;

  if (song->channel_mute & (1 << e->channel))
    return;

  if (e->track < 256 && song->track_mute[e->track])
    return;

  while (i--)
    {
      if (song->voice[i].status == VOICE_FREE)
	lowest=i; /* Can't get a lower volume than silence */
      else if (song->voice[i].channel==e->channel && 
	       (song->voice[i].note==e->a || song->channel[song->voice[i].channel].mono))
	kill_note(song, i);
    }

  if (lowest != -1)
    {
      /* Found a free voice. */
      start_note(song,e,lowest);
      return;
    }

  /* Look for the decaying note with the lowest volume */
  i = song->voices;
  while (i--)
    {
      if ((song->voice[i].status != VOICE_ON) &&
	  (song->voice[i].status != VOICE_DIE))
	{
	  v = song->voice[i].left_mix;
	  if ((song->voice[i].panned == PANNED_MYSTERY)
	      && (song->voice[i].right_mix > v))
	    v = song->voice[i].right_mix;
	  if (v<lv)
	    {
	      lv=v;
	      lowest=i;
	    }
	}
    }

  if (lowest != -1)
    {
      /* This can still cause a click, but if we had a free voice to
	 spare for ramping down this note, we wouldn't need to kill it
	 in the first place... Still, this needs to be fixed. Perhaps
	 we could use a reserve of voices to play dying notes only. */

      song->cut_notes++;
      song->voice[lowest].status=VOICE_FREE;
      start_note(song,e,lowest);
    }
  else
    song->lost_notes++;
}

static void finish_note(MidSong *song, int i)
{
  if (song->voice[i].sample->modes & MODES_ENVELOPE)
    {
      /* We need to get the envelope out of Sustain stage */
      song->voice[i].envelope_stage = 3;
      song->voice[i].status = VOICE_OFF;
      recompute_envelope(song, i);
      apply_envelope_to_amp(song, i);
    }
  else
    {
      /* Set status to OFF so resample_voice() will let this voice out
	 of its loop, if any. In any case, this voice dies when it
	 hits the end of its data (ofs>=data_length). */
      song->voice[i].status = VOICE_OFF;
    }
}

static void note_off(MidSong *song)
{
  int i = song->voices;
  MidEvent *e = song->current_event;

  while (i--)
    if (song->voice[i].status == VOICE_ON &&
	song->voice[i].channel == e->channel &&
	song->voice[i].note == e->a)
      {
	if (song->channel[e->channel].sustain)
	  {
	    song->voice[i].status = VOICE_SUSTAINED;
	  }
	else
	  finish_note(song, i);
	return;
      }
}

/* Process the All Notes Off event */
static void all_notes_off(MidSong *song)
{
  int i = song->voices;
  int c = song->current_event->channel;

  DEBUG_MSG("All notes off on channel %d\n", c);
  while (i--)
    if (song->voice[i].status == VOICE_ON &&
	song->voice[i].channel == c)
      {
	if (song->channel[c].sustain) 
	  song->voice[i].status = VOICE_SUSTAINED;
	else
	  finish_note(song, i);
      }
}

/* Process the All Sounds Off event */
static void all_sounds_off(MidSong *song)
{
  int i = song->voices;
  int c = song->current_event->channel;

  while (i--)
    if (song->voice[i].channel == c && 
	song->voice[i].status != VOICE_FREE &&
	song->voice[i].status != VOICE_DIE)
      {
	kill_note(song, i);
      }
}

static void adjust_pressure(MidSong *song)
{
  MidEvent *e = song->current_event;
  int i = song->voices;

  while (i--)
    if (song->voice[i].status == VOICE_ON &&
	song->voice[i].channel == e->channel &&
	song->voice[i].note == e->a)
      {
	song->voice[i].velocity = e->b;
	recompute_amp(song, i);
	apply_envelope_to_amp(song, i);
	return;
      }
}

static void drop_sustain(MidSong *song)
{
  int i = song->voices;
  int c = song->current_event->channel;

  while (i--)
    if (song->voice[i].status == VOICE_SUSTAINED && song->voice[i].channel == c)
      finish_note(song, i);
}

static void adjust_pitchbend_channel(MidSong *song, int c)
{
  int i = song->voices;

  while (i--)
    if (song->voice[i].status != VOICE_FREE && song->voice[i].channel == c)
      {
	recompute_freq(song, i);
      }
}

static void adjust_pitchbend(MidSong *song)
{
  adjust_pitchbend_channel(song, song->current_event->channel);
}

static int set_channel_pitch_bend_range(MidSong *song, int channel,
                                        int semitones, int cents,
                                        int user_override)
{
  if (!song || channel < 0 || channel >= 16 ||
      semitones < 0 || semitones > 127 || cents < 0 || cents > 99)
    return 0;

  song->channel[channel].pitchsens = semitones;
  song->channel[channel].pitchcents = cents;
  song->channel[channel].pitchfactor = 0;
  if (user_override)
    song->channel[channel].pitchsens_override = 1;
  adjust_pitchbend_channel(song, channel);
  return 1;
}

static void handle_realtime_control_change(MidSong *song, int channel,
                                           int controller, int value)
{
  MidChannel *state = &song->channel[channel];
  int semitones = state->pitchsens;
  int cents = state->pitchcents;

  if (value < 0 || value > 127)
    return;

  switch (controller)
    {
    case 101:
      state->rpn_selected=1;
      state->rpn_msb=value;
      return;
    case 100:
      state->rpn_selected=1;
      state->rpn_lsb=value;
      return;
    case 99:
      state->rpn_selected=2;
      state->nrpn_msb=value;
      return;
    case 98:
      state->rpn_selected=2;
      state->nrpn_lsb=value;
      return;
    case 121:
      state->rpn_selected=0;
      state->rpn_msb=127;
      state->rpn_lsb=127;
      state->nrpn_msb=127;
      state->nrpn_lsb=127;
      reset_controllers(song, channel);
      return;
    case 102:
      set_channel_stereo_delay(song, channel, value);
      return;
    case 6:
    case 38:
      if (state->rpn_selected != 1 ||
          state->rpn_msb != 0 || state->rpn_lsb != 0)
        return;
      if (controller == 6)
        semitones=value;
      else
        cents=value > 99 ? 99 : value;
      set_channel_pitch_bend_range(song, channel, semitones, cents, 0);
      return;
    }
}

static void adjust_volume(MidSong *song)
{
  int c = song->current_event->channel;
  int i = song->voices;

  while (i--)
    if (song->voice[i].channel == c &&
	(song->voice[i].status==VOICE_ON || song->voice[i].status==VOICE_SUSTAINED))
      {
	recompute_amp(song, i);
	apply_envelope_to_amp(song, i);
      }
}

static void adjust_panning(MidSong *song)
{
  int c = song->current_event->channel;
  adjust_panning_channel(song, c);
}

static void adjust_panning_channel(MidSong *song, int c)
{
  int i = song->voices;

  while (i--)
    if (song->voice[i].channel == c &&
	song->voice[i].status != VOICE_FREE &&
	song->voice[i].status != VOICE_DIE)
      update_voice_panning(song, i);
}

static void update_voice_panning(MidSong *song, int voice_index)
{
  MidVoice *voice = &song->voice[voice_index];
  int channel = voice->channel;

  switch (voice->panned)
  {
  case PANNED_CENTER:
    voice->right_mix = voice->left_mix;
    break;
  case PANNED_LEFT:
    voice->right_mix = 0;
    break;
  case PANNED_RIGHT:
    voice->right_mix = voice->left_mix;
    voice->left_mix = 0;
    break;
  }
  voice->panned = PANNED_MYSTERY;
  voice->panning = voice_panning(song, channel, voice);
  voice->pan_ramp_remaining = song->rate * 3 / 20;
  if (voice->pan_ramp_remaining < 1)
    voice->pan_ramp_remaining = 1;
  voice->pan_ramp_duration = voice->pan_ramp_remaining;
  voice->left_mix_start = voice->left_mix;
  voice->right_mix_start = voice->right_mix;
  recompute_amp(song, voice_index);
  apply_envelope_to_amp(song, voice_index);
}

static void seek_forward(MidSong *song, sint32 until_time)
{
  reset_voices(song);
  while (song->current_event->time < until_time)
    {
      switch(song->current_event->type)
	{
	  /* All notes stay off. Just handle the parameter changes. */

	case ME_PITCH_SENS:
	  set_channel_pitch_bend_range(song, song->current_event->channel,
	                               (int)song->current_event->a,
	                               (int)song->current_event->b, 0);
	  break;

	case ME_PITCHWHEEL:
	  song->channel[song->current_event->channel].pitchbend =
	    song->current_event->a + song->current_event->b * 128;
	  song->channel[song->current_event->channel].pitchfactor = 0;
	  break;

	case ME_MAINVOLUME:
	  song->channel[song->current_event->channel].volume =
	    song->current_event->a;
	  break;

	case ME_PAN:
	  song->channel[song->current_event->channel].panning =
	    song->current_event->a;
	  break;

	case ME_EXPRESSION:
	  song->channel[song->current_event->channel].expression =
	    song->current_event->a;
	  break;

	case ME_PROGRAM:
	  if (ISDRUMCHANNEL(song, song->current_event->channel))
	    /* Change drum set */
	    song->channel[song->current_event->channel].bank =
	      song->current_event->a;
	  else
	    song->channel[song->current_event->channel].program =
	      song->current_event->a;
	  break;

	case ME_SUSTAIN:
	  song->channel[song->current_event->channel].sustain =
	    song->current_event->a;
	  break;

	case ME_REVERB:
	  mid_song_set_channel_reverb(song, song->current_event->channel,
	                              song->current_event->a);
	  break;

	case ME_CHORUS:
	  mid_song_set_channel_chorus(song, song->current_event->channel,
	                              song->current_event->a);
	  break;

	case ME_BRIGHTNESS:
	  mid_song_set_channel_brightness(song, song->current_event->channel,
	                                  song->current_event->a);
	  break;

	case ME_BASS:
	  mid_song_set_channel_bass(song, song->current_event->channel,
	                            song->current_event->a);
	  break;

	case ME_RESONANCE:
	  mid_song_set_channel_resonance(song, song->current_event->channel,
	                                 song->current_event->a);
	  break;

	case ME_STEREO_DELAY:
	  set_channel_stereo_delay(song, song->current_event->channel,
	                           song->current_event->a);
	  break;

	case ME_RESET_CONTROLLERS:
	  reset_controllers(song, song->current_event->channel);
	  break;

	case ME_TONE_BANK:
	  song->channel[song->current_event->channel].bank =
	    song->current_event->a;
	  break;

	case ME_EOT:
	  song->current_sample = song->current_event->time;
	  return;
	}
      song->current_event++;
    }
  /*song->current_sample=song->current_event->time;*/
  if (song->current_event != song->events)
    song->current_event--;
  song->current_sample=until_time;
}

static void skip_to(MidSong *song, sint32 until_time)
{
  if (song->current_sample > until_time)
    song->current_sample = 0;

  song->clipping_gain = 1.0f;
  reset_midi(song);
  song->current_event = song->events;
  song->events_finished = 0;
  reset_song_effects(song);

  if (until_time)
    seek_forward(song, until_time);
}

static double clipping_frame_peak(MidSong *song, sint32 frame, int channels)
{
  double peak = 0.0;
  int side;

  for (side = 0; side < channels; side++)
    {
      double magnitude = fabs((double)
        song->common_buffer[frame * channels + side]);
      if (magnitude > peak)
        peak = magnitude;
    }

  return peak;
}

static void do_compute_data(MidSong *song, sint32 count)
{
  int i;
  int channel;
  int any_effect_send = 0;
  int audio_channels = (song->encoding & PE_MONO) ? 1 : 2;
  int max_delay_samples = song->stereo_delay_buffer_length - 1;

  for (channel = 0; channel < 16; channel++)
    {
      int has_channel_audio =
        song->channel_effect_tail_remaining[channel] > 0;
      if (audio_channels == 2 && song->channel[channel].stereo_delay > 0)
        {
          for (i = 0; i < song->voices; i++)
            if (song->voice[i].status != VOICE_FREE &&
                song->voice[i].channel == channel)
              {
                has_channel_audio = 1;
                break;
              }
          if (has_channel_audio)
            song->stereo_delay_tail_remaining[channel] = max_delay_samples;
          else
            {
              song->stereo_delay_tail_remaining[channel] -= count;
              if (song->stereo_delay_tail_remaining[channel] < 0)
                song->stereo_delay_tail_remaining[channel] = 0;
            }
        }
      else
        song->stereo_delay_tail_remaining[channel] = 0;
    }

  memset(song->common_buffer, 0, count * audio_channels * 4);
  for (channel = 0; channel < 16; channel++)
    if (song->channel[channel].reverb_send || song->channel[channel].chorus_send)
      any_effect_send = 1;

  if (!any_effect_send)
    {
      for (channel = 0; channel < 16; channel++)
        {
          if (song->channel[channel].brightness == 0 &&
              song->channel[channel].bass == 0 &&
              song->channel[channel].resonance == 0 &&
              (audio_channels != 2 ||
               song->channel[channel].stereo_delay == 0))
            {
              for (i = 0; i < song->voices; i++)
                if (song->voice[i].status != VOICE_FREE &&
                    song->voice[i].channel == channel)
                  mix_voice(song, song->common_buffer, i, count);
            }
          else
            {
              sint32 sample_count = count * audio_channels;
              memset(song->channel_buffer, 0,
                     sample_count * sizeof(sint32));
              for (i = 0; i < song->voices; i++)
                if (song->voice[i].status != VOICE_FREE &&
                    song->voice[i].channel == channel)
                  mix_voice(song, song->channel_buffer, i, count);
              process_channel_brightness(song, channel,
                                         song->channel_buffer, count,
                                         audio_channels);
              if (song->channel[channel].bass > 0)
                process_channel_bass(song, channel,
                                     song->channel_buffer, count,
                                     audio_channels);
              if (song->channel[channel].resonance > 0)
                process_channel_resonance(song, channel,
                                          song->channel_buffer, count,
                                          audio_channels);
              process_channel_stereo_delay(song, channel,
                                           song->channel_buffer, count,
                                           audio_channels);
              for (i = 0; i < sample_count; i++)
                song->common_buffer[i] += song->channel_buffer[i];
            }
        }
    }
  else
    {
      for (channel = 0; channel < 16; channel++)
        {
          if (!song->channel[channel].reverb_send &&
              !song->channel[channel].chorus_send)
            {
              if (song->channel[channel].brightness == 0 &&
                  song->channel[channel].bass == 0 &&
                  song->channel[channel].resonance == 0 &&
                  (audio_channels != 2 ||
                   song->channel[channel].stereo_delay == 0))
                {
                  for (i = 0; i < song->voices; i++)
                    if (song->voice[i].status != VOICE_FREE &&
                        song->voice[i].channel == channel)
                      mix_voice(song, song->common_buffer, i, count);
                }
              else
                {
                  sint32 sample_count = count * audio_channels;
                  memset(song->channel_buffer, 0,
                         sample_count * sizeof(sint32));
                  for (i = 0; i < song->voices; i++)
                    if (song->voice[i].status != VOICE_FREE &&
                        song->voice[i].channel == channel)
                      mix_voice(song, song->channel_buffer, i, count);
                  process_channel_brightness(song, channel,
                                             song->channel_buffer, count,
                                             audio_channels);
                  if (song->channel[channel].bass > 0)
                    process_channel_bass(song, channel,
                                         song->channel_buffer, count,
                                         audio_channels);
                  if (song->channel[channel].resonance > 0)
                    process_channel_resonance(song, channel,
                                              song->channel_buffer, count,
                                              audio_channels);
                  process_channel_stereo_delay(song, channel,
                                               song->channel_buffer, count,
                                               audio_channels);
                  for (i = 0; i < sample_count; i++)
                    song->common_buffer[i] += song->channel_buffer[i];
                }
            }
          else
            {
              int has_channel_voices = 0;
              sint32 sample_count = count * audio_channels;
              memset(song->channel_buffer, 0,
                     sample_count * sizeof(sint32));
              for (i = 0; i < song->voices; i++)
                if (song->voice[i].status != VOICE_FREE &&
                    song->voice[i].channel == channel)
                  {
                    has_channel_voices = 1;
                    mix_voice(song, song->channel_buffer, i, count);
                  }

              if (song->channel[channel].brightness > 0)
                process_channel_brightness(song, channel,
                                           song->channel_buffer, count,
                                           audio_channels);
              if (song->channel[channel].bass > 0)
                process_channel_bass(song, channel,
                                     song->channel_buffer, count,
                                     audio_channels);
              if (song->channel[channel].resonance > 0)
                process_channel_resonance(song, channel,
                                          song->channel_buffer, count,
                                          audio_channels);

              if (has_channel_voices ||
                  song->channel_effect_tail_remaining[channel] > 0 ||
                  song->stereo_delay_tail_remaining[channel] > 0)
                {
                  process_song_effects(song, channel, song->channel_buffer,
                                       count, audio_channels);
                  if (has_channel_voices)
                    song->channel_effect_tail_remaining[channel] =
                      effect_tail_limit(song, channel);
                  else if (song->channel_effect_tail_remaining[channel] > 0)
                    {
                      song->channel_effect_tail_remaining[channel] -= count;
                      if (song->channel_effect_tail_remaining[channel] < 0)
                        song->channel_effect_tail_remaining[channel] = 0;
                    }
                  process_channel_stereo_delay(song, channel,
                                               song->channel_buffer, count,
                                               audio_channels);
                  for (i = 0; i < sample_count; i++)
                    song->common_buffer[i] += song->channel_buffer[i];
                }
            }
        }
      refresh_effect_tail_remaining(song);
    }

  if (!any_effect_send)
    {
      int c;
      song->effect_tail_remaining = 0;
      for (c = 0; c < 16; c++)
        song->channel_effect_tail_remaining[c] = 0;
    }

  if (song->prevent_clipping)
    {
      const double clip_limit =
        32766.0 * (double)(1 << (32 - 16 - GUARD_BITS));
      const float release = 1.0f -
        expf(-1.0f / ((float)song->rate * 0.08f));
      sint32 lookahead = (sint32)((float)song->rate * 0.005f);
      sint32 peak_queue[count];
      double frame_peaks[count];
      sint32 queue_head = 0, queue_tail = 0;
      sint32 frame;
      float attack_step;

      for (frame = 0; frame < count; frame++)
        frame_peaks[frame] =
          clipping_frame_peak(song, frame, audio_channels);

      if (lookahead < 1)
        lookahead = 1;
      if (lookahead >= count)
        lookahead = count - 1;
      attack_step = lookahead > 0 ? 1.0f / (float)lookahead : 1.0f;

      for (frame = 0; frame <= lookahead; frame++)
        {
          double peak = frame_peaks[frame];
          while (queue_tail > queue_head &&
                 frame_peaks[peak_queue[queue_tail - 1]] <= peak)
            queue_tail--;
          peak_queue[queue_tail++] = frame;
        }

      for (frame = 0; frame < count; frame++)
        {
          double peak = frame_peaks[peak_queue[queue_head]];
          double target_gain;
          int side;

          target_gain = peak > clip_limit ? clip_limit / peak : 1.0;
          if (target_gain < song->clipping_gain)
            {
              song->clipping_gain -= attack_step;
              if (song->clipping_gain < target_gain)
                song->clipping_gain = (float)target_gain;
            }
          else
            song->clipping_gain +=
              (1.0f - song->clipping_gain) * release;

          peak = frame_peaks[frame];
          if (peak * song->clipping_gain > clip_limit)
            song->clipping_gain = (float)(clip_limit / peak);

          for (side = 0; side < audio_channels; side++)
            {
              int index = frame * audio_channels + side;
              song->common_buffer[index] =
                (sint32)((double)song->common_buffer[index] *
                         song->clipping_gain);
            }

          while (queue_head < queue_tail &&
                 peak_queue[queue_head] <= frame)
            queue_head++;
          if (frame + lookahead + 1 < count)
            {
              sint32 next_frame = frame + lookahead + 1;
              peak = frame_peaks[next_frame];
              while (queue_tail > queue_head &&
                     frame_peaks[peak_queue[queue_tail - 1]] <= peak)
                queue_tail--;
              peak_queue[queue_tail++] = next_frame;
            }
        }
    }

  /* Master Peak Tracking */
  if (audio_channels == 2) {
      for (i = 0; i < count * 2; i += 2) {
          sint32 val_l = song->common_buffer[i];
          sint32 val_r = song->common_buffer[i+1];
          if (val_l < 0) val_l = -val_l;
          if (val_r < 0) val_r = -val_r;
          if (val_l > song->master_peak_l) song->master_peak_l = val_l;
          if (val_r > song->master_peak_r) song->master_peak_r = val_r;
      }
  } else {
      for (i = 0; i < count; i++) {
          sint32 val = song->common_buffer[i];
          if (val < 0) val = -val;
          if (val > song->master_peak_l) song->master_peak_l = val;
          if (val > song->master_peak_r) song->master_peak_r = val;
      }
  }
    
  song->current_sample += count;
}

/* count=0 means flush remaining buffered data to output device, then
   flush the device itself */
static void compute_data(MidSong *song, sint8 **stream, sint32 count)
{
  int channels;

  if ( song->encoding & PE_MONO )
    channels = 1;
  else
    channels = 2;

  while (count) {
    sint32 block = count;
    if (block > song->buffer_size)
      block = song->buffer_size;
    do_compute_data(song, block);
    song->write(*stream, song->common_buffer, channels * block);
    *stream += song->bytes_per_sample * block;
    count -= block;
  }
}

void mid_song_start(MidSong *song)
{
  song->playing = 1;
  adjust_amplification(song);
  skip_to(song, 0);
}

void mid_song_seek(MidSong *song, uint32 ms)
{
  skip_to(song, (ms * (song->rate / 100)) / 10);
}

uint32 mid_song_get_total_time(MidSong *song)
{
  MidEvent *last_event = &song->events[song->groomed_event_count - 1];
  /* We want last_event->time * 1000 / song->rate */
  uint32 retvalue = (last_event->time / song->rate) * 1000;
  retvalue       += (last_event->time % song->rate) * 1000 / song->rate;
  return retvalue;
}

void mid_song_force_mono_pan(MidSong *song)
{
  int i, bank, instrument;
  if (!song)
    return;
  for (i = 0; i < song->groomed_event_count; i++) {
    if (song->events[i].type == ME_PAN) {
      song->events[i].a = 64;
    }
  }
  for (bank = 0; bank < 128; bank++)
    for (instrument = 0; instrument < 128; instrument++)
    {
      song->melody_pan_override[bank][instrument] = 64;
      song->drum_pan_override[bank][instrument] = 64;
    }
}

void mid_song_set_instrument_panning(MidSong *song, int enabled)
{
  int channel;
  if (!song)
    return;
  song->instrument_panning = enabled != 0;
  for (channel = 0; channel < 16; channel++)
    adjust_panning_channel(song, channel);
}

static int valid_pan_target(MidSong *song, int bank, int instrument)
{
  return song && bank >= 0 && bank < 128 &&
         instrument >= 0 && instrument < 128;
}

static void update_instrument_voices(MidSong *song, int is_drum,
                                     int bank, int instrument)
{
  int i = song->voices;
  while (i--)
  {
    MidVoice *voice = &song->voice[i];
    if (voice->status == VOICE_FREE || voice->status == VOICE_DIE ||
        voice->instrument_bank != bank ||
        !!ISDRUMCHANNEL(song, voice->channel) != is_drum)
      continue;
    if ((is_drum && voice->note != instrument) ||
        (!is_drum && voice->program != instrument))
      continue;
    update_voice_panning(song, i);
  }
}

static void update_instrument_amplification_voices(MidSong *song, int is_drum,
                                                   int bank, int instrument)
{
  int i = song->voices;
  while (i--)
  {
    MidVoice *voice = &song->voice[i];
    if (voice->status == VOICE_FREE || voice->status == VOICE_DIE ||
        voice->instrument_bank != bank ||
        !!ISDRUMCHANNEL(song, voice->channel) != is_drum)
      continue;
    if ((is_drum && voice->note != instrument) ||
        (!is_drum && voice->program != instrument))
      continue;
    voice->instrument_amplification = instrument_amplification(song, voice);
    recompute_amp(song, i);
    apply_envelope_to_amp(song, i);
  }
}

int mid_song_set_melody_panning(MidSong *song, int bank, int program, int pan)
{
  if (!valid_pan_target(song, bank, program) || pan < 0 || pan > 127)
    return -1;
  song->melody_pan_override[bank][program] = (sint8)pan;
  update_instrument_voices(song, 0, bank, program);
  return 0;
}

int mid_song_reset_melody_panning(MidSong *song, int bank, int program)
{
  if (!valid_pan_target(song, bank, program))
    return -1;
  song->melody_pan_override[bank][program] = PAN_OVERRIDE_USE_CONFIG;
  update_instrument_voices(song, 0, bank, program);
  return 0;
}

int mid_song_set_drum_panning(MidSong *song, int bank, int note, int pan)
{
  if (!valid_pan_target(song, bank, note) || pan < 0 || pan > 127)
    return -1;
  song->drum_pan_override[bank][note] = (sint8)pan;
  update_instrument_voices(song, 1, bank, note);
  return 0;
}

int mid_song_reset_drum_panning(MidSong *song, int bank, int note)
{
  if (!valid_pan_target(song, bank, note))
    return -1;
  song->drum_pan_override[bank][note] = PAN_OVERRIDE_USE_CONFIG;
  update_instrument_voices(song, 1, bank, note);
  return 0;
}

int mid_song_set_melody_amplification(MidSong *song, int bank, int program,
                                      int amp)
{
  if (!valid_pan_target(song, bank, program) || amp < 0 || amp > 800)
    return -1;
  song->melody_amp_override[bank][program] = (sint16)amp;
  update_instrument_amplification_voices(song, 0, bank, program);
  return 0;
}

int mid_song_reset_melody_amplification(MidSong *song, int bank, int program)
{
  if (!valid_pan_target(song, bank, program))
    return -1;
  song->melody_amp_override[bank][program] = -1;
  update_instrument_amplification_voices(song, 0, bank, program);
  return 0;
}

int mid_song_set_drum_amplification(MidSong *song, int bank, int note, int amp)
{
  if (!valid_pan_target(song, bank, note) || amp < 0 || amp > 800)
    return -1;
  song->drum_amp_override[bank][note] = (sint16)amp;
  update_instrument_amplification_voices(song, 1, bank, note);
  return 0;
}

int mid_song_reset_drum_amplification(MidSong *song, int bank, int note)
{
  if (!valid_pan_target(song, bank, note))
    return -1;
  song->drum_amp_override[bank][note] = -1;
  update_instrument_amplification_voices(song, 1, bank, note);
  return 0;
}

uint32 mid_song_get_time(MidSong *song)
{
  uint32 retvalue = (song->current_sample / song->rate) * 1000;
  retvalue       += (song->current_sample % song->rate) * 1000 / song->rate;
  return retvalue;
}

char *mid_song_get_meta(MidSong *song, MidSongMetaId what)
{
  return (what < 0 || what >= MID_META_MAX)? NULL : song->meta_data[what];
}

size_t mid_song_read_wave(MidSong *song, sint8 *ptr, size_t size, int skip_callback)
{
  sint32 start_sample, end_sample, samples;

  if (!song->playing)
    return 0;

  /* Once the event stream and all release tails are finished, no more audio
     needs to be produced. The final block is returned by the call that
     releases the last voice below. */
  if (song->events_finished && mid_song_get_active_voices(song) == 0 &&
      song->effect_tail_remaining == 0 && !stereo_delay_has_tail(song))
    {
      song->playing = 0;
      return 0;
    }

  samples = size / song->bytes_per_sample;

  start_sample = song->current_sample;
  end_sample = song->current_sample+samples;
  do {
    /* Handle all events that should happen at this time */
    while (!song->events_finished &&
           song->current_event->time <= song->current_sample) {
      if (!skip_callback && global_event_callback && song->rate != 0) {
          uint32 current_ms = (uint32)(((uint64)song->current_event->time * 1000) / song->rate);
          uint8 callback_midi_status = song->current_event->midi_event_type;
          uint8 midi_channel     = song->current_event->channel;
          const char *text   = NULL;

          // Meta-event handling
          if (song->current_event->type == ME_TEMPO) {
            callback_midi_status = 0xFF;   // Meta-event
            midi_channel     = 16;    // Non-channel event
          } else if (song->current_event->type == ME_LYRIC) {
            callback_midi_status = 0xFF;   // Meta-event
            midi_channel     = 16;    // Non-channel event
            text = (const char*) song->current_event->a;
          }

          global_event_callback(song->current_event->tick, current_ms,
                        callback_midi_status, midi_channel, song->current_event->type,
                        song->current_event->a, song->current_event->b,
                        text);
      }

      switch(song->current_event->type) {
	/* Effects affecting a single note */
	case ME_NOTEON:
	  if (!(song->current_event->b)) /* Velocity 0? */
	    note_off(song);
	  else
	    note_on(song);
	  break;

	case ME_NOTEOFF:
	  note_off(song);
	  break;

	case ME_KEYPRESSURE:
	  adjust_pressure(song);
	  break;

	/* Effects affecting a single channel */
	case ME_PITCH_SENS:
	  set_channel_pitch_bend_range(song, song->current_event->channel,
	                               (int)song->current_event->a,
	                               (int)song->current_event->b, 0);
	  break;

	case ME_PITCHWHEEL:
	  song->channel[song->current_event->channel].pitchbend =
	    song->current_event->a + song->current_event->b * 128;
	  song->channel[song->current_event->channel].pitchfactor = 0;
	  /* Adjust pitch for notes already playing */
	  adjust_pitchbend(song);
	  break;

	case ME_MAINVOLUME:
	  song->channel[song->current_event->channel].volume =
	    song->current_event->a;
	  adjust_volume(song);
	  break;

	case ME_PAN:
	  song->channel[song->current_event->channel].panning =
	    song->current_event->a;
	  adjust_panning(song);
	  break;

	case ME_EXPRESSION:
	  song->channel[song->current_event->channel].expression =
	    song->current_event->a;
	  adjust_volume(song);
	  break;

	case ME_PROGRAM:
	  if (ISDRUMCHANNEL(song, song->current_event->channel)) {
	    /* Change drum set */
	    song->channel[song->current_event->channel].bank =
	      song->current_event->a;
	  }
	  else
	    song->channel[song->current_event->channel].program =
	      song->current_event->a;
	  break;

	case ME_SUSTAIN:
	  song->channel[song->current_event->channel].sustain =
	    song->current_event->a;
	  if (!song->current_event->a)
	    drop_sustain(song);
	  break;

	case ME_REVERB:
	  mid_song_set_channel_reverb(song, song->current_event->channel,
	                              song->current_event->a);
	  break;

	case ME_CHORUS:
	  mid_song_set_channel_chorus(song, song->current_event->channel,
	                              song->current_event->a);
	  break;

	case ME_BRIGHTNESS:
	  mid_song_set_channel_brightness(song, song->current_event->channel,
	                                  song->current_event->a);
	  break;

	case ME_BASS:
	  mid_song_set_channel_bass(song, song->current_event->channel,
	                            song->current_event->a);
	  break;

	case ME_RESONANCE:
	  mid_song_set_channel_resonance(song, song->current_event->channel,
	                                 song->current_event->a);
	  break;

	case ME_STEREO_DELAY:
	  set_channel_stereo_delay(song, song->current_event->channel,
	                           song->current_event->a);
	  break;

	case ME_RESET_CONTROLLERS:
	  reset_controllers(song, song->current_event->channel);
	  break;

	case ME_ALL_NOTES_OFF:
	  all_notes_off(song);
	  break;

	case ME_ALL_SOUNDS_OFF:
	  all_sounds_off(song);
	  break;

	case ME_TONE_BANK:
	  song->channel[song->current_event->channel].bank =
	    song->current_event->a;
	  break;

	case ME_EOT:
    /* The MIDI event stream is finished, but release tails still need
       audio blocks. Keep rendering until the last voice becomes free. */
	  DEBUG_MSG("Playing time: ~%d seconds\n",
		     song->current_sample/song->rate+2);
	  DEBUG_MSG("Notes cut: %d\n", song->cut_notes);
	  DEBUG_MSG("Notes lost totally: %d\n", song->lost_notes);
	  song->events_finished = 1;
	  break;
        }
      if (!song->events_finished)
        song->current_event++;
    }
    if (song->events_finished)
      compute_data(song, &ptr, end_sample-song->current_sample);
    else if (song->current_event->time > end_sample)
      compute_data(song, &ptr, end_sample-song->current_sample);
    else
      compute_data(song, &ptr, song->current_event->time-song->current_sample);
  } while ( song->current_sample < end_sample );
  if (song->events_finished && mid_song_get_active_voices(song) == 0 &&
      song->effect_tail_remaining == 0 && !stereo_delay_has_tail(song))
    song->playing = 0;

  return (song->current_sample - start_sample) * song->bytes_per_sample;
}

void mid_song_set_volume(MidSong *song, int volume)
{
  int i;
  if (volume > MAX_AMPLIFICATION)
    song->amplification = MAX_AMPLIFICATION;
  else
  if (volume < 0)
    song->amplification = 0;
  else
    song->amplification = volume;
  adjust_amplification(song);
  for (i = 0; i < song->voices; i++)
    if (song->voice[i].status != VOICE_FREE)
      {
	recompute_amp(song, i);
	apply_envelope_to_amp(song, i);
      }
}

void mid_song_set_clipping_prevention(MidSong *song, int enabled)
{
  if (song)
    {
      int prevent_clipping = enabled != 0;
      if (song->prevent_clipping != prevent_clipping)
        {
          song->prevent_clipping = prevent_clipping;
          song->clipping_gain = 1.0f;
        }
    }
}

void mid_song_set_transpose(MidSong *song, int semitones)
{
  if (song) {
    song->transpose_semitones = semitones;
    refresh_active_bass_voices(song);
  }
}

void mid_song_set_bass_reserve(MidSong *song, int enabled, int range_min, int range_max)
{
  if (song && range_min >= 0 && range_max <= 127 && range_min <= range_max &&
      range_max - range_min >= 11) {
    song->bass_reserve_enabled = enabled != 0;
    song->bass_range_min = range_min;
    song->bass_range_max = range_max;
    refresh_active_bass_voices(song);
  }
}

void mid_song_set_bass_instrument(MidSong *song, int program, int enabled)
{
  if (song && program >= 0 && program < 128) {
    song->bass_instruments[program] = enabled != 0;
  }
}

void mid_song_set_channel_mute(MidSong *song, int channel, int mute)
{
  if (song && channel >= 0 && channel < 16) {
    if (mute) {
      song->channel_mute |= (1 << channel);
      /* Kill all active notes on this channel immediately */
      int i = song->voices;
      while (i--) {
        if (song->voice[i].status != VOICE_FREE && song->voice[i].channel == channel) {
          song->voice[i].status = VOICE_DIE;
        }
      }
    } else {
      song->channel_mute &= ~(1 << channel);
      /* After unmuting, we need to resend active notes. This ensures that any
       * notes that should be playing on this channel are immediately triggered,
       * avoiding silence until the next note-on event. */
      mid_song_resend_active_notes(song);
    }
  }
}

void mid_song_set_track_mute(MidSong *song, int track, int mute)
{
  if (song && track >= 0 && track < 256) {
    if (mute) {
      song->track_mute[track] = 1;
      /* Kill all active notes on this track immediately */
      int i = song->voices;
      while (i--) {
        if (song->voice[i].status != VOICE_FREE && song->voice[i].track == track) {
          song->voice[i].status = VOICE_DIE;
        }
      }
    } else {
      song->track_mute[track] = 0;
    }
  }
}

void mid_song_panic(MidSong *song)
{
  if (song) {
    int i = song->voices;
    while (i--) {
      if (song->voice[i].status != VOICE_FREE) {
        song->voice[i].status = VOICE_DIE;
      }
    }
  }
}

int mid_song_get_active_voices(MidSong *song)
{
    int active = 0;
    if (song) {
        for (int i = 0; i < song->voices; i++) {
            if (song->voice[i].status != VOICE_FREE) {
                active++;
            }
        }
    }
    return active;
}

int mid_song_get_pitch_bend_range(MidSong *song, int channel)
{
  if (!song || channel < 0 || channel >= 16)
    return -1;
  return song->channel[channel].pitchsens * 100 +
         song->channel[channel].pitchcents;
}

int mid_song_set_pitch_bend_range(MidSong *song, int channel,
                                  int semitones, int cents)
{
  return set_channel_pitch_bend_range(song, channel, semitones, cents, 1);
}

int mid_song_get_master_peak(MidSong *song, int channel, int reset)
{
    int peak = 0;
    if (song) {
        peak = (channel == 0) ? song->master_peak_l : song->master_peak_r;
        
        /* Shift down from internal 32-bit mix to 16-bit PCM level */
        peak >>= (32 - 16 - GUARD_BITS);
        
        /* Clamp to roughly 16-bit PCM equivalent peak */
        if (peak > 32767) peak = 32767;
        
        /* Map to 0-127 range */
        peak = (peak * 127) / 32767;
        
        if (reset) {
            if (channel == 0) {
                song->master_peak_l = 0;
            } else {
                song->master_peak_r = 0;
            }
        }
    }
    return peak;
}

int mid_note_on(MidSong *song, int channel, int bank, int program, int note, int velocity, int pan, int bend, int modulation, int sustain)
{
  MidEvent e;
  MidInstrument *ip;
  int i;

  if (!song || !song->playing || channel < 0 || channel >= 16 ||
      bank < 0 || bank >= 128 || program < 0 || program >= 128 ||
      note < 0 || note >= 128) return -1;
  if (song->channel_mute & (1 << channel)) return -1;

  if (channel == 9) {
    song->drumchannels |= (1 << 9);
  }

  song->channel[channel].panning = pan;
  song->channel[channel].pitchbend = bend;
  song->channel[channel].sustain = sustain;
  song->channel[channel].pitchfactor = 0; /* force recompute */
  song->channel[channel].bank = bank; /* Apply bank */

  if (ISDRUMCHANNEL(song, channel))
  {
    MidToneBank *drumset = song->drumset[song->channel[channel].bank];
    ip = drumset ? drumset->instrument[note] : NULL;
    if (ip == MAGIC_LOAD_INSTRUMENT ||
        (!ip && drumset && drumset->tone[note].name))
      return note + 1; /* Request loading the mapped drum instrument. */
    if (!ip)
    {
      drumset = song->drumset[0];
      if (!drumset || !(ip = drumset->instrument[note]))
        return note + 1; /* Positive result signals a missing drum instrument. */
    }
    if (ip == MAGIC_LOAD_INSTRUMENT)
      return note + 1; /* Positive result signals a missing drum instrument. */
  }
  else
  {
    /* Change program if needed */
    if (song->channel[channel].program != program)
    {
      song->channel[channel].program = program;
    }
    if (song->channel[channel].program == SPECIAL_PROGRAM)
      ip = song->default_instrument;
    else
    {
      MidToneBank *tonebank = song->tonebank[song->channel[channel].bank];
      ip = tonebank ? tonebank->instrument[song->channel[channel].program] : NULL;
      if (ip == MAGIC_LOAD_INSTRUMENT ||
          (!ip && tonebank && tonebank->tone[song->channel[channel].program].name))
        return program + 1; /* Request loading the mapped instrument. */
      if (!ip)
      {
        tonebank = song->tonebank[0];
        if (!tonebank || !(ip = tonebank->instrument[song->channel[channel].program]))
        {
          return program + 1; /* Positive result signals a missing instrument. */
        }
      }
      if (ip == MAGIC_LOAD_INSTRUMENT)
        return program + 1; /* Request loading the fallback instrument. */
    }
  }

  e.type = ME_NOTEON;
  e.channel = channel;
  e.a = note;
  e.b = velocity;

  /* Find a free voice and start the note */
  i = find_free_voice(song, &e);
  if (i != -1)
  {
    start_note(song, &e, i);
  }
  return 0; /* Success */
}

void mid_note_off(MidSong *song, int channel, int note)
{
  if (!song || !song->playing) return;

  MidEvent e;
  e.type = ME_NOTEOFF;
  e.channel = channel;
  e.a = note;
  e.b = 0; // Velocity for note-off is typically 0

  /* Temporarily set the current_event to our new event */
  MidEvent *original_event = song->current_event;
  song->current_event = &e;
  note_off(song);
  song->current_event = original_event;
}

void mid_send_event(MidSong *song, int type, int channel, int a, int b)
{
  if (!song || !song->playing || channel < 0 || channel >= 16) return;
  
  MidEvent e;
  e.type = type;
  e.channel = channel;
  e.a = a;
  e.b = b;

  MidEvent *original_event = song->current_event;
  song->current_event = &e;

  switch(e.type) {
    case ME_PITCH_SENS:
      set_channel_pitch_bend_range(song, channel, a, b, 0);
      break;

    case ME_CONTROL_CHANGE:
      handle_realtime_control_change(song, channel, a, b);
      break;

    case ME_PITCHWHEEL:
      song->channel[channel].pitchbend = a + b * 128;
      song->channel[channel].pitchfactor = 0;
      adjust_pitchbend(song);
      break;

    case ME_MAINVOLUME:
      song->channel[channel].volume = a;
      adjust_volume(song);
      break;

    case ME_PAN:
      song->channel[channel].panning = a;
      adjust_panning(song);
      break;

    case ME_EXPRESSION:
      song->channel[channel].expression = a;
      adjust_volume(song);
      break;

    case ME_SUSTAIN:
      song->channel[channel].sustain = a;
      if (!a)
        drop_sustain(song);
      break;

    case ME_REVERB:
      mid_song_set_channel_reverb(song, channel, a);
      break;

    case ME_CHORUS:
      mid_song_set_channel_chorus(song, channel, a);
      break;

    case ME_BRIGHTNESS:
      mid_song_set_channel_brightness(song, channel, a);
      break;

    case ME_BASS:
      mid_song_set_channel_bass(song, channel, a);
      break;

    case ME_RESONANCE:
      mid_song_set_channel_resonance(song, channel, a);
      break;

    case ME_STEREO_DELAY:
      set_channel_stereo_delay(song, channel, a);
      break;

    case ME_PROGRAM:
      if (ISDRUMCHANNEL(song, channel))
        song->channel[channel].bank = a;
      else
        song->channel[channel].program = a;
      break;
      
    case ME_RESET_CONTROLLERS:
      reset_controllers(song, channel);
      break;
      
    case ME_ALL_NOTES_OFF:
      all_notes_off(song);
      break;

    case ME_ALL_SOUNDS_OFF:
      all_sounds_off(song);
      break;

    case ME_TONE_BANK:
      song->channel[channel].bank = a;
      break;
  }

  song->current_event = original_event;
}

/* Resend all active notes to the event callback.
 * This is useful for UIs that need to refresh their state. */
void mid_song_resend_active_notes(MidSong *song)
{
  int i;
  uint32 current_tick;
  if (!song || !global_event_callback) return;

  current_tick = mid_song_get_current_tick(song);
  for (i = 0; i < song->voices; i++)
  {
    if (song->voice[i].status == VOICE_ON)
    {
      uint32 current_ms = (uint32)(((uint64)song->current_sample * 1000) / song->rate);
      uint8 midi_status_byte = 0x90; // Status for Note On, channel is separate

      global_event_callback(current_tick, current_ms,
                            midi_status_byte, song->voice[i].channel, ME_NOTEON,
                            song->voice[i].note, song->voice[i].velocity, NULL);
    }
  }
}

/*
 * Simulates playback up to a certain tick and returns the value of a specific
 * controller for a given channel. This does not affect the actual playback state.
 * Returns the controller value, or -1 if not found or invalid.
 */
sint32 mid_song_get_controller_value_at_tick(MidSong *song, int channel, int cc, sint32 tick)
{
    if (!song || !song->events || channel < 0 || channel > 15)
    {
        return -1;
    }

    MidEvent *e = song->events;
    MidChannel temp_channel_state;

    /* Initialize a temporary channel state with defaults */
    temp_channel_state.volume = 90;
    temp_channel_state.expression = 127;
    temp_channel_state.sustain = 0;
    temp_channel_state.reverb_send = 0;
    temp_channel_state.chorus_send = 0;
    temp_channel_state.brightness = 0;
    temp_channel_state.bass = 0;
    temp_channel_state.resonance = 0;
    temp_channel_state.stereo_delay = 0;
    temp_channel_state.pitchbend = 0x2000;
    temp_channel_state.panning = 64; /* Center panning */

    /* Iterate through events up to the specified tick */
    while (e->type != ME_EOT && e->time <= tick)
    {
        if (e->channel == channel)
        {
            switch (e->type)
            {
            case ME_MAINVOLUME:
                temp_channel_state.volume = e->a;
                break;
            case ME_PAN:
                temp_channel_state.panning = e->a;
                break;
            case ME_PITCHWHEEL:
                temp_channel_state.pitchbend = e->a + e->b * 128;
                break;
            case ME_EXPRESSION:
                temp_channel_state.expression = e->a;
                break;
            case ME_SUSTAIN:
                temp_channel_state.sustain = e->a;
                break;
            case ME_REVERB:
                temp_channel_state.reverb_send = e->a;
                break;
            case ME_CHORUS:
                temp_channel_state.chorus_send = e->a;
                break;
            case ME_BRIGHTNESS:
                temp_channel_state.brightness = e->a;
                break;
            case ME_BASS:
                temp_channel_state.bass = e->a;
                break;
            case ME_RESONANCE:
                temp_channel_state.resonance = e->a;
                break;
            case ME_STEREO_DELAY:
                temp_channel_state.stereo_delay = e->a;
                break;
            case ME_RESET_CONTROLLERS:
                temp_channel_state.volume = 90;
                temp_channel_state.expression = 127;
                temp_channel_state.sustain = 0;
                temp_channel_state.pitchbend = 0x2000;
                temp_channel_state.reverb_send = 0;
                temp_channel_state.chorus_send = 0;
                temp_channel_state.brightness = 0;
                temp_channel_state.bass = 0;
                temp_channel_state.resonance = 0;
                temp_channel_state.stereo_delay = 0;
                break;
            /* Ignore events that do not represent tracked controllers. */
            }
        }
        e++;
    }

    /* Return the requested value */
    switch (cc)
    {
    case 7: /* Volume */
        return temp_channel_state.volume;
    case 10: /* Pan */
        return temp_channel_state.panning;
    case 11: /* Expression */
        return temp_channel_state.expression;
    case 64: /* Sustain Pedal */
        return temp_channel_state.sustain;
    case 91: /* Reverb Send */
        return temp_channel_state.reverb_send;
    case 93: /* Chorus Send */
        return temp_channel_state.chorus_send;
    case 74: /* Brightness/Tone Control */
        return temp_channel_state.brightness;
    case 31: /* Bass Boost */
        return temp_channel_state.bass;
    case 71: /* Resonance */
        return temp_channel_state.resonance;
    case 102: /* Stereo Delay */
        return temp_channel_state.stereo_delay;
    case 256: /* Pitch Bend - Using a custom CC number for this special case */
        return temp_channel_state.pitchbend;
    default:
        /* For other CCs, we would need to extend MidChannel struct */
        return -1; /* Not tracked / supported yet */
    }
}
