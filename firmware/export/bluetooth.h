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

#ifndef _BLUETOOTH_H_
#define _BLUETOOTH_H_

#include "config.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef HAVE_BLUETOOTH

/* Bluetooth connection states */
enum bluetooth_state
{
    BT_STATE_OFF,           /* Bluetooth is turned off */
    BT_STATE_INITIALIZING,  /* Bluetooth is initializing */
    BT_STATE_IDLE,          /* Bluetooth is on but not connected */
    BT_STATE_CONNECTING,    /* Bluetooth is trying to connect */
    BT_STATE_CONNECTED,     /* Bluetooth is connected to a device */
    BT_STATE_DISCONNECTING, /* Bluetooth is disconnecting */
    BT_STATE_ERROR          /* Bluetooth is in an error state */
};

/* Bluetooth device types */
enum bluetooth_device_type
{
    BT_DEVICE_HEADPHONES,
    BT_DEVICE_SPEAKER,
    BT_DEVICE_UNKNOWN
};

/* Bluetooth audio codecs */
enum bluetooth_audio_codec
{
    BT_CODEC_SBC,  /* Standard SBC codec */
    BT_CODEC_APTX, /* aptX codec (if supported) */
    BT_CODEC_AAC,  /* AAC codec (if supported) */
    BT_CODEC_UNKNOWN
};

/* Maximum number of paired devices to remember */
#define BT_MAX_PAIRED_DEVICES 8

/* Bluetooth device information */
struct bluetooth_device
{
    uint8_t address[6];              /* MAC address */
    char name[32];                   /* Device name */
    enum bluetooth_device_type type; /* Device type */
    bool is_paired;                  /* Whether device is paired */
    bool is_connected;               /* Whether device is connected */
    int8_t rssi;                     /* Signal strength */
    uint32_t last_seen;              /* Timestamp of last connection */
};

/* Bluetooth audio configuration */
struct bluetooth_audio_config
{
    enum bluetooth_audio_codec codec; /* Audio codec to use */
    int sample_rate;                  /* Sample rate in Hz */
    int bitrate;                      /* Bitrate in kbps */
    bool stereo;                      /* Stereo or mono */
};

/* Bluetooth event types */
enum bluetooth_event
{
    BT_EVENT_STATE_CHANGED,       /* Bluetooth state changed */
    BT_EVENT_DEVICE_FOUND,        /* Device discovered during scan */
    BT_EVENT_DEVICE_CONNECTED,    /* Device connected */
    BT_EVENT_DEVICE_DISCONNECTED, /* Device disconnected */
    BT_EVENT_PAIRING_REQUEST,     /* Pairing request received */
    BT_EVENT_PAIRING_COMPLETE,    /* Pairing completed */
    BT_EVENT_AUDIO_CONNECTED,     /* Audio profile connected */
    BT_EVENT_AUDIO_DISCONNECTED   /* Audio profile disconnected */
};

/* Bluetooth event data */
struct bluetooth_event_data
{
    enum bluetooth_event event;
    union
    {
        enum bluetooth_state state;
        struct bluetooth_device device;
        struct
        {
            uint8_t address[6];
            uint32_t passkey;
        } pairing;
    } data;
};

/* Bluetooth event callback function */
typedef void (*bluetooth_event_callback_t)(struct bluetooth_event_data *event);

/* Generic Bluetooth interface functions */

/* Initialize Bluetooth subsystem */
bool bluetooth_init(void);

/* Shutdown Bluetooth subsystem */
void bluetooth_close(void);

/* Power control */
bool bluetooth_power_on(void);
bool bluetooth_power_off(void);
bool bluetooth_is_powered(void);

/* Get current state */
enum bluetooth_state bluetooth_get_state(void);

/* Device scanning */
bool bluetooth_start_scan(void);
bool bluetooth_stop_scan(void);
bool bluetooth_is_scanning(void);

/* Device pairing and connection */
bool bluetooth_pair_device(const uint8_t address[6]);
bool bluetooth_unpair_device(const uint8_t address[6]);
bool bluetooth_connect_device(const uint8_t address[6]);
bool bluetooth_disconnect_device(const uint8_t address[6]);
bool bluetooth_disconnect_current(void);

/* Get device information */
bool bluetooth_get_paired_devices(struct bluetooth_device devices[], int max_devices, int *count);
bool bluetooth_get_discovered_devices(struct bluetooth_device devices[], int max_devices, int *count);
struct bluetooth_device *bluetooth_get_connected_device(void);

/* Audio functions */
bool bluetooth_audio_is_connected(void);
bool bluetooth_audio_start(struct bluetooth_audio_config *config);
bool bluetooth_audio_stop(void);
bool bluetooth_audio_set_volume(int volume); /* 0-100 */
int bluetooth_audio_get_volume(void);

/* Audio data streaming */
bool bluetooth_audio_send_pcm(const int16_t *samples, size_t count);

/* Event handling */
void bluetooth_set_event_callback(bluetooth_event_callback_t callback);

/* Settings and preferences */
bool bluetooth_set_discoverable(bool discoverable);
bool bluetooth_is_discoverable(void);
bool bluetooth_set_device_name(const char *name);
const char *bluetooth_get_device_name(void);

/* Utility functions */
void bluetooth_address_to_string(const uint8_t address[6], char *str, size_t len);
bool bluetooth_string_to_address(const char *str, uint8_t address[6]);

/* Platform-specific interface that must be implemented by each target */

/* Hardware abstraction layer */
struct bluetooth_driver
{
    /* Driver identification */
    const char *name;

    /* Initialize hardware */
    bool (*init)(void);

    /* Shutdown hardware */
    void (*close)(void);

    /* Power control */
    bool (*power_on)(void);
    bool (*power_off)(void);

    /* UART/serial communication */
    bool (*uart_init)(int baudrate);
    void (*uart_close)(void);
    int (*uart_read)(uint8_t *buffer, size_t size, int timeout_ms);
    int (*uart_write)(const uint8_t *buffer, size_t size);
    bool (*uart_available)(void);

    /* GPIO control for wake signals */
    void (*host_wake_bt)(bool wake);
    bool (*bt_wake_host)(void);

    /* Platform-specific configuration */
    void (*configure_pins)(void);
    void (*reset_module)(void);
};

/* Register platform-specific driver */
void bluetooth_register_driver(const struct bluetooth_driver *driver);

#endif /* HAVE_BLUETOOTH */

#endif /* _BLUETOOTH_H_ */