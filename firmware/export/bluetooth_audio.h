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
 * Bluetooth Audio Output Header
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

#ifndef _BLUETOOTH_AUDIO_H_
#define _BLUETOOTH_AUDIO_H_

#include "config.h"
#include "bluetooth.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef HAVE_BLUETOOTH

/* Audio statistics structure */
struct bluetooth_audio_stats
{
    size_t buffer_size; /* Total buffer size */
    size_t buffer_used; /* Used buffer space */
    size_t buffer_free; /* Free buffer space */
    bool is_active;     /* Audio streaming active */
    bool is_muted;      /* Audio muted */
    int volume;         /* Current volume (0-100) */
};

/* Initialize Bluetooth audio subsystem */
bool bluetooth_audio_init(void);

/* Shutdown Bluetooth audio subsystem */
void bluetooth_audio_close(void);

/* Start/stop audio streaming */
bool bluetooth_audio_start(void);
bool bluetooth_audio_stop(void);
bool bluetooth_audio_is_active(void);

/* Volume and mute control */
void bluetooth_audio_set_volume(int volume); /* 0-100 */
int bluetooth_audio_get_volume(void);
void bluetooth_audio_mute(bool mute);
bool bluetooth_audio_is_muted(void);

/* PCM data callback (called by audio system) */
void bluetooth_audio_pcm_callback(const void *data, size_t size);

/* Mixer integration */
bool bluetooth_audio_register_mixer_channel(void);

/* Status and configuration */
bool bluetooth_audio_is_enabled(void);
struct bluetooth_audio_config *bluetooth_audio_get_config(void);
bool bluetooth_audio_set_config(struct bluetooth_audio_config *config);

/* Statistics */
void bluetooth_audio_get_stats(struct bluetooth_audio_stats *stats);

#endif /* HAVE_BLUETOOTH */

#endif /* _BLUETOOTH_AUDIO_H_ */