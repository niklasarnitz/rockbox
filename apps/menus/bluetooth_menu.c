/***************************************************************************
 *             __________               __   ___.
 *   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
 *   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
 *   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
 *   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
 *                     \/            \/     \/    \/            \/
 * $Id$
 *
 * Copyright (C) 2024 Rockbox Contributors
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

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "lang.h"
#include "action.h"
#include "settings.h"
#include "menu.h"
#include "sound_menu.h"
#include "exported_menus.h"
#include "menu_common.h"
#include "splash.h"
#include "kernel.h"
#include "talk.h"
#include "option_select.h"
#include "misc.h"
#include "bluetooth.h"
#include "bluetooth_audio.h"

/* Bluetooth device scan and pairing */
static int bluetooth_scan_devices(void *param)
{
    (void)param;

    if (!global_settings.bluetooth_enabled)
    {
        splash(HZ * 2, "Bluetooth Disabled");
        return 0;
    }

    splash(HZ, "Scanning for devices...");

    /* Start device discovery */
    if (bluetooth_discover_devices() == BT_SUCCESS)
    {
        splash(HZ * 2, "Scan completed");
    }
    else
    {
        splash(HZ * 2, "Scan failed");
    }

    return 0;
}

/* Connect to last paired device */
static int bluetooth_connect_last(void *param)
{
    (void)param;

    if (!global_settings.bluetooth_enabled)
    {
        splash(HZ * 2, "Bluetooth Disabled");
        return 0;
    }

    if (strlen(global_settings.bluetooth_device_address) == 0)
    {
        splash(HZ * 2, "No paired device");
        return 0;
    }

    splash(HZ, "Connecting...");

    if (bluetooth_connect_address(global_settings.bluetooth_device_address) == BT_SUCCESS)
    {
        splash(HZ * 2, "Connected successfully");
    }
    else
    {
        splash(HZ * 2, "Connection failed");
    }

    return 0;
}

/* Disconnect current device */
static int bluetooth_disconnect(void *param)
{
    (void)param;

    if (!global_settings.bluetooth_enabled)
    {
        splash(HZ * 2, "Bluetooth Disabled");
        return 0;
    }

    if (bluetooth_disconnect_current() == BT_SUCCESS)
    {
        splash(HZ * 2, "Disconnected");
    }
    else
    {
        splash(HZ * 2, "Disconnect failed");
    }

    return 0;
}

/* Clear paired device */
static int bluetooth_clear_pairing(void *param)
{
    (void)param;

    global_settings.bluetooth_device_name[0] = '\0';
    global_settings.bluetooth_device_address[0] = '\0';
    settings_save();

    splash(HZ * 2, "Pairing cleared");
    return 0;
}

MENUITEM_FUNCTION(bt_scan_item, 0, "Scan for devices", bluetooth_scan_devices, NULL, NULL, Icon_NOICON);
MENUITEM_FUNCTION(bt_connect_item, 0, "Connect to last device", bluetooth_connect_last, NULL, NULL, Icon_NOICON);
MENUITEM_FUNCTION(bt_disconnect_item, 0, "Disconnect", bluetooth_disconnect, NULL, NULL, Icon_NOICON);
MENUITEM_FUNCTION(bt_clear_item, 0, "Clear pairing", bluetooth_clear_pairing, NULL, NULL, Icon_NOICON);

MAKE_MENU(bluetooth_device_menu, "Bluetooth Devices", NULL, Icon_NOICON,
          &bt_scan_item, &bt_connect_item, &bt_disconnect_item, &bt_clear_item);

#endif /* HAVE_BLUETOOTH */