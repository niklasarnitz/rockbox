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

#include "bluetooth.h"
#include "thread.h"
#include "kernel.h"
#include "mutex.h"
#include "settings.h"
#include "logf.h"
#include <string.h>
#include <stdio.h>

/* Internal state */
static enum bluetooth_state bt_state = BT_STATE_OFF;
static struct bluetooth_device paired_devices[BT_MAX_PAIRED_DEVICES];
static struct bluetooth_device discovered_devices[BT_MAX_PAIRED_DEVICES];
static struct bluetooth_device connected_device;
static int paired_count = 0;
static int discovered_count = 0;
static bool bt_connected = false;
static bool bt_audio_connected = false;
static bool bt_scanning = false;
static bool bt_powered = false;
static bool bt_discoverable = false;
static char bt_device_name[32] = "Rockbox Player";
static int bt_volume = 50;

/* Threading and synchronization */
static struct event_queue bluetooth_queue SHAREDBSS_ATTR;
static long bluetooth_stack[DEFAULT_STACK_SIZE / sizeof(long)];
static unsigned int bluetooth_thread_id;
static struct mutex bluetooth_mutex SHAREDBSS_ATTR;

/* Event callback */
static bluetooth_event_callback_t event_callback = NULL;

/* Platform driver */
static const struct bluetooth_driver *bt_driver = NULL;

/* Internal function prototypes */
static void bluetooth_thread(void);
static void bt_send_event(enum bluetooth_event event, void *data);
static bool bt_load_paired_devices(void);
static bool bt_save_paired_devices(void);

/* Thread message IDs */
enum bluetooth_msg
{
    BT_MSG_INIT = 1,
    BT_MSG_POWER_ON,
    BT_MSG_POWER_OFF,
    BT_MSG_START_SCAN,
    BT_MSG_STOP_SCAN,
    BT_MSG_PAIR_DEVICE,
    BT_MSG_CONNECT_DEVICE,
    BT_MSG_DISCONNECT_DEVICE,
    BT_MSG_AUDIO_START,
    BT_MSG_AUDIO_STOP,
    BT_MSG_HCI_DATA
};

/* Message data structures */
struct bt_msg_data
{
    uint8_t address[6];
    union
    {
        struct bluetooth_audio_config audio_config;
        uint8_t hci_data[256];
        int hci_len;
    };
};

bool bluetooth_init(void)
{
    logf("bluetooth_init");

    if (bt_state != BT_STATE_OFF)
    {
        return false;
    }

    /* Initialize mutex */
    mutex_init(&bluetooth_mutex);

    /* Load paired devices from settings */
    bt_load_paired_devices();

    /* Initialize message queue */
    queue_init(&bluetooth_queue, false);

    /* Create bluetooth thread */
    bluetooth_thread_id = create_thread(bluetooth_thread, bluetooth_stack,
                                        sizeof(bluetooth_stack), 0,
                                        "bluetooth" IF_PRIO(, PRIORITY_SYSTEM)
                                            IF_COP(, CPU));

    if (bluetooth_thread_id == 0)
    {
        logf("bluetooth: failed to create thread");
        return false;
    }

    /* Send init message to thread */
    queue_post(&bluetooth_queue, BT_MSG_INIT, 0);

    return true;
}

void bluetooth_close(void)
{
    logf("bluetooth_close");

    if (bt_state == BT_STATE_OFF)
    {
        return;
    }

    /* Power off first */
    bluetooth_power_off();

    /* Save paired devices */
    bt_save_paired_devices();

    /* Kill thread */
    if (bluetooth_thread_id)
    {
        remove_thread(bluetooth_thread_id);
        bluetooth_thread_id = 0;
    }

    bt_state = BT_STATE_OFF;
}

bool bluetooth_power_on(void)
{
    logf("bluetooth_power_on");

    if (!bt_driver)
    {
        logf("bluetooth: no driver registered");
        return false;
    }

    queue_post(&bluetooth_queue, BT_MSG_POWER_ON, 0);
    return true;
}

bool bluetooth_power_off(void)
{
    logf("bluetooth_power_off");

    queue_post(&bluetooth_queue, BT_MSG_POWER_OFF, 0);
    return true;
}

bool bluetooth_is_powered(void)
{
    return bt_powered;
}

enum bluetooth_state bluetooth_get_state(void)
{
    return bt_state;
}

bool bluetooth_start_scan(void)
{
    logf("bluetooth_start_scan");

    if (bt_state != BT_STATE_IDLE)
    {
        return false;
    }

    queue_post(&bluetooth_queue, BT_MSG_START_SCAN, 0);
    return true;
}

bool bluetooth_stop_scan(void)
{
    logf("bluetooth_stop_scan");

    queue_post(&bluetooth_queue, BT_MSG_STOP_SCAN, 0);
    return true;
}

bool bluetooth_is_scanning(void)
{
    return bt_scanning;
}

bool bluetooth_connect_device(const uint8_t address[6])
{
    logf("bluetooth_connect_device");

    if (bt_state != BT_STATE_IDLE)
    {
        return false;
    }

    struct bt_msg_data *msg = (struct bt_msg_data *)
        queue_alloc(&bluetooth_queue, sizeof(struct bt_msg_data));
    if (!msg)
    {
        return false;
    }

    memcpy(msg->address, address, 6);
    queue_post(&bluetooth_queue, BT_MSG_CONNECT_DEVICE, (intptr_t)msg);
    return true;
}

bool bluetooth_disconnect_current(void)
{
    logf("bluetooth_disconnect_current");

    if (!bt_connected)
    {
        return false;
    }

    queue_post(&bluetooth_queue, BT_MSG_DISCONNECT_DEVICE, 0);
    return true;
}

bool bluetooth_audio_is_connected(void)
{
    return bt_audio_connected;
}

bool bluetooth_audio_start(struct bluetooth_audio_config *config)
{
    logf("bluetooth_audio_start");

    if (!bt_connected || bt_audio_connected)
    {
        return false;
    }

    struct bt_msg_data *msg = (struct bt_msg_data *)
        queue_alloc(&bluetooth_queue, sizeof(struct bt_msg_data));
    if (!msg)
    {
        return false;
    }

    if (config)
    {
        msg->audio_config = *config;
    }
    else
    {
        /* Default configuration */
        msg->audio_config.codec = BT_CODEC_SBC;
        msg->audio_config.sample_rate = 44100;
        msg->audio_config.bitrate = 328;
        msg->audio_config.stereo = true;
    }

    queue_post(&bluetooth_queue, BT_MSG_AUDIO_START, (intptr_t)msg);
    return true;
}

bool bluetooth_audio_stop(void)
{
    logf("bluetooth_audio_stop");

    if (!bt_audio_connected)
    {
        return false;
    }

    queue_post(&bluetooth_queue, BT_MSG_AUDIO_STOP, 0);
    return true;
}

bool bluetooth_audio_set_volume(int volume)
{
    if (volume < 0)
        volume = 0;
    if (volume > 100)
        volume = 100;

    bt_volume = volume;
    return true;
}

int bluetooth_audio_get_volume(void)
{
    return bt_volume;
}

void bluetooth_set_event_callback(bluetooth_event_callback_t callback)
{
    event_callback = callback;
}

void bluetooth_register_driver(const struct bluetooth_driver *driver)
{
    logf("bluetooth_register_driver: %s", driver ? driver->name : "NULL");
    bt_driver = driver;
}

/* Internal helper functions */

static void bt_send_event(enum bluetooth_event event, void *data)
{
    if (!event_callback)
    {
        return;
    }

    struct bluetooth_event_data event_data;
    event_data.event = event;

    switch (event)
    {
    case BT_EVENT_STATE_CHANGED:
        event_data.data.state = bt_state;
        break;
    case BT_EVENT_DEVICE_CONNECTED:
    case BT_EVENT_DEVICE_DISCONNECTED:
    case BT_EVENT_DEVICE_FOUND:
        if (data)
        {
            event_data.data.device = *(struct bluetooth_device *)data;
        }
        break;
    default:
        break;
    }

    event_callback(&event_data);
}

static bool bt_load_paired_devices(void)
{
    /* TODO: Load from settings */
    paired_count = 0;
    return true;
}

static bool bt_save_paired_devices(void)
{
    /* TODO: Save to settings */
    return true;
}

/* Main bluetooth thread */
static void bluetooth_thread(void)
{
    struct queue_event ev;

    logf("bluetooth_thread started");

    while (1)
    {
        queue_wait(&bluetooth_queue, &ev);

        mutex_lock(&bluetooth_mutex);

        switch (ev.id)
        {
        case BT_MSG_INIT:
            logf("BT_MSG_INIT");
            if (bt_driver && bt_driver->init)
            {
                if (bt_driver->init())
                {
                    bt_state = BT_STATE_IDLE;
                    bt_send_event(BT_EVENT_STATE_CHANGED, NULL);
                }
                else
                {
                    bt_state = BT_STATE_ERROR;
                    bt_send_event(BT_EVENT_STATE_CHANGED, NULL);
                }
            }
            break;

        case BT_MSG_POWER_ON:
            logf("BT_MSG_POWER_ON");
            if (bt_driver && bt_driver->power_on)
            {
                if (bt_driver->power_on())
                {
                    bt_powered = true;
                    bt_state = BT_STATE_IDLE;
                    bt_send_event(BT_EVENT_STATE_CHANGED, NULL);
                }
            }
            break;

        case BT_MSG_POWER_OFF:
            logf("BT_MSG_POWER_OFF");
            if (bt_driver && bt_driver->power_off)
            {
                bt_driver->power_off();
                bt_powered = false;
                bt_connected = false;
                bt_audio_connected = false;
                bt_state = BT_STATE_IDLE;
                bt_send_event(BT_EVENT_STATE_CHANGED, NULL);
            }
            break;

        case BT_MSG_START_SCAN:
            logf("BT_MSG_START_SCAN");
            bt_scanning = true;
            discovered_count = 0;
            /* TODO: Start device discovery */
            break;

        case BT_MSG_STOP_SCAN:
            logf("BT_MSG_STOP_SCAN");
            bt_scanning = false;
            /* TODO: Stop device discovery */
            break;

        case BT_MSG_CONNECT_DEVICE:
            logf("BT_MSG_CONNECT_DEVICE");
            /* TODO: Connect to device */
            break;

        case BT_MSG_DISCONNECT_DEVICE:
            logf("BT_MSG_DISCONNECT_DEVICE");
            /* TODO: Disconnect device */
            break;

        case BT_MSG_AUDIO_START:
            logf("BT_MSG_AUDIO_START");
            /* TODO: Start audio streaming */
            break;

        case BT_MSG_AUDIO_STOP:
            logf("BT_MSG_AUDIO_STOP");
            /* TODO: Stop audio streaming */
            break;

        default:
            logf("bluetooth_thread: unknown message %ld", ev.id);
            break;
        }

        mutex_unlock(&bluetooth_mutex);

        /* Free allocated message data */
        if (ev.data)
        {
            queue_free(&bluetooth_queue, (void *)ev.data);
        }
    }
}

/* Utility functions */
void bluetooth_address_to_string(const uint8_t address[6], char *str, size_t len)
{
    snprintf(str, len, "%02X:%02X:%02X:%02X:%02X:%02X",
             address[0], address[1], address[2],
             address[3], address[4], address[5]);
}

bool bluetooth_string_to_address(const char *str, uint8_t address[6])
{
    int values[6];
    if (sscanf(str, "%02X:%02X:%02X:%02X:%02X:%02X",
               &values[0], &values[1], &values[2],
               &values[3], &values[4], &values[5]) == 6)
    {
        for (int i = 0; i < 6; i++)
        {
            address[i] = (uint8_t)values[i];
        }
        return true;
    }
    return false;
}

/* Stub implementations for functions that will be completed with HCI implementation */
bool bluetooth_pair_device(const uint8_t address[6])
{
    (void)address;
    return false; /* TODO: Implement with HCI */
}

bool bluetooth_unpair_device(const uint8_t address[6])
{
    (void)address;
    return false; /* TODO: Implement with HCI */
}

bool bluetooth_disconnect_device(const uint8_t address[6])
{
    (void)address;
    return false; /* TODO: Implement with HCI */
}

bool bluetooth_get_paired_devices(struct bluetooth_device devices[], int max_devices, int *count)
{
    if (!devices || !count)
    {
        return false;
    }

    int copy_count = (paired_count < max_devices) ? paired_count : max_devices;
    if (copy_count > 0)
    {
        memcpy(devices, paired_devices, copy_count * sizeof(struct bluetooth_device));
    }
    *count = copy_count;
    return true;
}

bool bluetooth_get_discovered_devices(struct bluetooth_device devices[], int max_devices, int *count)
{
    if (!devices || !count)
    {
        return false;
    }

    int copy_count = (discovered_count < max_devices) ? discovered_count : max_devices;
    if (copy_count > 0)
    {
        memcpy(devices, discovered_devices, copy_count * sizeof(struct bluetooth_device));
    }
    *count = copy_count;
    return true;
}

struct bluetooth_device *bluetooth_get_connected_device(void)
{
    return bt_connected ? &connected_device : NULL;
}

bool bluetooth_audio_send_pcm(const int16_t *samples, size_t count)
{
    (void)samples;
    (void)count;
    return false; /* TODO: Implement with audio codec */
}

bool bluetooth_set_discoverable(bool discoverable)
{
    bt_discoverable = discoverable;
    return true; /* TODO: Send HCI command */
}

bool bluetooth_is_discoverable(void)
{
    return bt_discoverable;
}

bool bluetooth_set_device_name(const char *name)
{
    if (!name)
    {
        return false;
    }

    strncpy(bt_device_name, name, sizeof(bt_device_name) - 1);
    bt_device_name[sizeof(bt_device_name) - 1] = '\0';
    return true; /* TODO: Send HCI command */
}

const char *bluetooth_get_device_name(void)
{
    return bt_device_name;
}

#endif /* HAVE_BLUETOOTH */