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
 * HiFiWalker H2 (AIGO ErosQ Native) Bluetooth Support Header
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

#ifndef _BLUETOOTH_EROSQNATIVE_H_
#define _BLUETOOTH_EROSQNATIVE_H_

#include "config.h"
#include "bluetooth.h"

#if defined(HAVE_BLUETOOTH) && defined(EROSQNATIVE)

/* Platform-specific Bluetooth functions for ErosQ */

/* Initialize Bluetooth support */
bool erosq_bluetooth_init(void);

/* Shutdown Bluetooth support */
void erosq_bluetooth_close(void);

/* Power control */
bool erosq_bluetooth_power_on(void);
bool erosq_bluetooth_power_off(void);

/* Status */
bool erosq_bluetooth_is_available(void);
enum bluetooth_state erosq_bluetooth_get_state(void);

/* Event handling */
void erosq_bluetooth_set_event_callback(void);

/* Periodic processing (call from main thread) */
void erosq_bluetooth_tick(void);

#endif /* HAVE_BLUETOOTH && EROSQNATIVE */

#endif /* _BLUETOOTH_EROSQNATIVE_H_ */