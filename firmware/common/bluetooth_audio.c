/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2025 by Niklas Arnitz
 *
 * Bluetooth Audio Output Handler
 * Integrates Bluetooth audio streaming with Rockbox PCM system
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This software is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY
 * KIND, either express or implied.
 *
 ****************************************************************************/

#include "config.h"

#ifdef HAVE_BLUETOOTH

#include "bluetooth_audio.h"
#include "bluetooth.h"
#include "pcm.h"
#include "pcmbuf.h"
#include "settings.h"
#include "logf.h"
#include "thread.h"
#include "kernel.h"
#include "system.h"
#include <string.h>

/* Debug logging */
#define BT_AUDIO_DEBUG
#ifdef BT_AUDIO_DEBUG
#define bt_audio_logf(...) logf(__VA_ARGS__)
#else
#define bt_audio_logf(...) \
    do                     \
    {                      \
    } while (0)
#endif

/* Audio buffer and encoding */
#define BT_AUDIO_BUFFER_SIZE 4096
#define BT_AUDIO_SAMPLE_RATE 44100
#define BT_AUDIO_CHANNELS 2
#define BT_AUDIO_FRAME_SAMPLES 128

/* Bluetooth audio state */
static bool bt_audio_enabled = false;
static bool bt_audio_active = false;
static bool bt_audio_muted = false;
static int bt_audio_volume = 50;

/* Audio buffer for Bluetooth streaming */
static int16_t bt_audio_buffer[BT_AUDIO_BUFFER_SIZE];
static size_t bt_audio_buffer_head = 0;
static size_t bt_audio_buffer_tail = 0;
static size_t bt_audio_buffer_count = 0;

/* Threading */
static struct event_queue bt_audio_queue SHAREDBSS_ATTR;
static long bt_audio_stack[DEFAULT_STACK_SIZE / sizeof(long)];
static unsigned int bt_audio_thread_id = 0;

/* Audio configuration */
static struct bluetooth_audio_config bt_audio_config = {
    .codec = BT_CODEC_SBC,
    .sample_rate = BT_AUDIO_SAMPLE_RATE,
    .bitrate = 328, /* 328 kbps for SBC */
    .stereo = true};

/* Function prototypes */
static void bt_audio_thread(void);
static void bt_audio_get_more(const void **start, size_t *size);
static bool bt_audio_buffer_put(const int16_t *samples, size_t count);
static size_t bt_audio_buffer_get(int16_t *samples, size_t max_samples);
static void bt_audio_encode_and_send(const int16_t *samples, size_t count);

/* Thread messages */
enum bt_audio_msg
{
    BT_AUDIO_MSG_START = 1,
    BT_AUDIO_MSG_STOP,
    BT_AUDIO_MSG_VOLUME,
    BT_AUDIO_MSG_MUTE
};

bool bluetooth_audio_init(void)
{
    bt_audio_logf("bluetooth_audio_init");

    if (bt_audio_enabled)
    {
        return true;
    }

    /* Initialize audio buffer */
    bt_audio_buffer_head = 0;
    bt_audio_buffer_tail = 0;
    bt_audio_buffer_count = 0;

    /* Initialize message queue */
    queue_init(&bt_audio_queue, false);

    /* Create audio thread */
    bt_audio_thread_id = create_thread(bt_audio_thread, bt_audio_stack,
                                       sizeof(bt_audio_stack), 0,
                                       "bt_audio" IF_PRIO(, PRIORITY_PLAYBACK)
                                           IF_COP(, CPU));

    if (bt_audio_thread_id == 0)
    {
        bt_audio_logf("bt_audio: failed to create thread");
        return false;
    }

    bt_audio_enabled = true;
    bt_audio_logf("bluetooth_audio_init: success");
    return true;
}

void bluetooth_audio_close(void)
{
    bt_audio_logf("bluetooth_audio_close");

    if (!bt_audio_enabled)
    {
        return;
    }

    /* Stop audio if active */
    bluetooth_audio_stop();

    /* Kill thread */
    if (bt_audio_thread_id)
    {
        remove_thread(bt_audio_thread_id);
        bt_audio_thread_id = 0;
    }

    bt_audio_enabled = false;
}

bool bluetooth_audio_start(void)
{
    bt_audio_logf("bluetooth_audio_start");

    if (!bt_audio_enabled)
    {
        bt_audio_logf("bt_audio: not initialized");
        return false;
    }

    if (bt_audio_active)
    {
        bt_audio_logf("bt_audio: already active");
        return true;
    }

    /* Check if Bluetooth audio is connected */
    if (!bluetooth_audio_is_connected())
    {
        bt_audio_logf("bt_audio: no Bluetooth audio connection");
        return false;
    }

    /* Start Bluetooth audio streaming */
    if (!bluetooth_audio_start(&bt_audio_config))
    {
        bt_audio_logf("bt_audio: failed to start Bluetooth audio");
        return false;
    }

    /* Send start message to thread */
    queue_post(&bt_audio_queue, BT_AUDIO_MSG_START, 0);

    bt_audio_active = true;
    bt_audio_logf("bluetooth_audio_start: success");
    return true;
}

bool bluetooth_audio_stop(void)
{
    bt_audio_logf("bluetooth_audio_stop");

    if (!bt_audio_active)
    {
        return true;
    }

    /* Send stop message to thread */
    queue_post(&bt_audio_queue, BT_AUDIO_MSG_STOP, 0);

    /* Stop Bluetooth audio streaming */
    bluetooth_audio_stop();

    bt_audio_active = false;
    bt_audio_logf("bluetooth_audio_stop: success");
    return true;
}

bool bluetooth_audio_is_active(void)
{
    return bt_audio_active;
}

void bluetooth_audio_set_volume(int volume)
{
    if (volume < 0)
        volume = 0;
    if (volume > 100)
        volume = 100;

    bt_audio_volume = volume;

    if (bt_audio_enabled)
    {
        queue_post(&bt_audio_queue, BT_AUDIO_MSG_VOLUME, volume);
    }

    /* Also set the Bluetooth module volume */
    bluetooth_audio_set_volume(volume);
}

int bluetooth_audio_get_volume(void)
{
    return bt_audio_volume;
}

void bluetooth_audio_mute(bool mute)
{
    bt_audio_muted = mute;

    if (bt_audio_enabled)
    {
        queue_post(&bt_audio_queue, BT_AUDIO_MSG_MUTE, mute ? 1 : 0);
    }
}

bool bluetooth_audio_is_muted(void)
{
    return bt_audio_muted;
}

/* PCM callback function */
static void bt_audio_get_more(const void **start, size_t *size)
{
    static int16_t silence[BT_AUDIO_FRAME_SAMPLES * 2] = {0};

    if (!bt_audio_active || bt_audio_muted)
    {
        /* Return silence if not active or muted */
        *start = silence;
        *size = sizeof(silence);
        return;
    }

    /* Get audio data from buffer */
    size_t samples_available = bt_audio_buffer_get((int16_t *)silence,
                                                   BT_AUDIO_FRAME_SAMPLES * 2);

    if (samples_available == 0)
    {
        /* No data available, return silence */
        memset(silence, 0, sizeof(silence));
        samples_available = BT_AUDIO_FRAME_SAMPLES * 2;
    }

    *start = silence;
    *size = samples_available * sizeof(int16_t);
}

/* Audio thread */
static void bt_audio_thread(void)
{
    struct queue_event ev;

    bt_audio_logf("bt_audio_thread started");

    while (1)
    {
        queue_wait(&bt_audio_queue, &ev);

        switch (ev.id)
        {
        case BT_AUDIO_MSG_START:
            bt_audio_logf("BT_AUDIO_MSG_START");
            /* Register PCM callback */
            pcm_play_data(bt_audio_get_more, NULL, 0);
            break;

        case BT_AUDIO_MSG_STOP:
            bt_audio_logf("BT_AUDIO_MSG_STOP");
            /* Stop PCM playback */
            pcm_play_stop();
            break;

        case BT_AUDIO_MSG_VOLUME:
            bt_audio_logf("BT_AUDIO_MSG_VOLUME: %ld", ev.data);
            /* Volume is handled in the set_volume function */
            break;

        case BT_AUDIO_MSG_MUTE:
            bt_audio_logf("BT_AUDIO_MSG_MUTE: %ld", ev.data);
            /* Muting is handled in the PCM callback */
            break;

        default:
            bt_audio_logf("bt_audio_thread: unknown message %ld", ev.id);
            break;
        }
    }
}

/* Audio buffer management */
static bool bt_audio_buffer_put(const int16_t *samples, size_t count)
{
    if (!samples || count == 0)
    {
        return false;
    }

    /* Check if buffer has enough space */
    size_t available_space = BT_AUDIO_BUFFER_SIZE - bt_audio_buffer_count;
    if (count > available_space)
    {
        /* Buffer overflow, drop oldest samples */
        size_t drop_count = count - available_space;
        bt_audio_buffer_tail = (bt_audio_buffer_tail + drop_count) % BT_AUDIO_BUFFER_SIZE;
        bt_audio_buffer_count -= drop_count;
    }

    /* Add samples to buffer */
    for (size_t i = 0; i < count; i++)
    {
        bt_audio_buffer[bt_audio_buffer_head] = samples[i];
        bt_audio_buffer_head = (bt_audio_buffer_head + 1) % BT_AUDIO_BUFFER_SIZE;
    }

    bt_audio_buffer_count += count;
    return true;
}

static size_t bt_audio_buffer_get(int16_t *samples, size_t max_samples)
{
    if (!samples || max_samples == 0)
    {
        return 0;
    }

    size_t samples_to_get = (bt_audio_buffer_count < max_samples) ? bt_audio_buffer_count : max_samples;

    /* Copy samples from buffer */
    for (size_t i = 0; i < samples_to_get; i++)
    {
        samples[i] = bt_audio_buffer[bt_audio_buffer_tail];
        bt_audio_buffer_tail = (bt_audio_buffer_tail + 1) % BT_AUDIO_BUFFER_SIZE;
    }

    bt_audio_buffer_count -= samples_to_get;
    return samples_to_get;
}

/* PCM data callback from audio system */
void bluetooth_audio_pcm_callback(const void *data, size_t size)
{
    if (!bt_audio_active || !data || size == 0)
    {
        return;
    }

    const int16_t *samples = (const int16_t *)data;
    size_t sample_count = size / sizeof(int16_t);

    /* Apply volume scaling */
    if (bt_audio_volume != 100)
    {
        /* Volume scaling could be done here, but for now we'll rely on
         * the Bluetooth module's volume control */
    }

    /* Add samples to buffer for Bluetooth transmission */
    bt_audio_buffer_put(samples, sample_count);

    /* Encode and send via Bluetooth */
    bt_audio_encode_and_send(samples, sample_count);
}

static void bt_audio_encode_and_send(const int16_t *samples, size_t count)
{
    /* For now, this is a stub. In a complete implementation, this would:
     * 1. Encode PCM data to SBC/aptX/AAC format
     * 2. Package into A2DP packets
     * 3. Send via Bluetooth connection
     */

    /* Convert to bytes for transmission */
    const uint8_t *data = (const uint8_t *)samples;
    size_t data_size = count * sizeof(int16_t);

    /* Send raw PCM data (this would normally be encoded) */
    bluetooth_audio_send_pcm(samples, count);
}

/* Integration with PCM mixer */
bool bluetooth_audio_register_mixer_channel(void)
{
#ifdef HAVE_MIXER
    /* Register with PCM mixer if available */
    /* This would allow Bluetooth audio to be mixed with other audio sources */
    return true;
#else
    return false;
#endif
}

/* Status and configuration */
bool bluetooth_audio_is_enabled(void)
{
    return bt_audio_enabled;
}

struct bluetooth_audio_config *bluetooth_audio_get_config(void)
{
    return &bt_audio_config;
}

bool bluetooth_audio_set_config(struct bluetooth_audio_config *config)
{
    if (!config)
    {
        return false;
    }

    bt_audio_config = *config;

    /* If audio is active, restart with new configuration */
    if (bt_audio_active)
    {
        bluetooth_audio_stop();
        return bluetooth_audio_start();
    }

    return true;
}

/* Get audio statistics */
void bluetooth_audio_get_stats(struct bluetooth_audio_stats *stats)
{
    if (!stats)
    {
        return;
    }

    stats->buffer_size = BT_AUDIO_BUFFER_SIZE;
    stats->buffer_used = bt_audio_buffer_count;
    stats->buffer_free = BT_AUDIO_BUFFER_SIZE - bt_audio_buffer_count;
    stats->is_active = bt_audio_active;
    stats->is_muted = bt_audio_muted;
    stats->volume = bt_audio_volume;
}

#endif /* HAVE_BLUETOOTH */