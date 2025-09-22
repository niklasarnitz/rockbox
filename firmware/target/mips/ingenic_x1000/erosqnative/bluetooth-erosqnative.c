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
 * HiFiWalker H2 (AIGO ErosQ Native) Bluetooth Support
 * Platform-specific implementation for CSR8811 module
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

#if defined(HAVE_BLUETOOTH) && defined(EROSQNATIVE)

#include "bluetooth.h"
#include "csr8811.h"
#include "logf.h"
#include "system.h"
#include "kernel.h"
#include "devicedata.h"
#include "gpio-x1000.h"
#include "uart-x1000.h"
#include "cpufreq-x1000.h"
#include "i2c-x1000.h"
#include <string.h>

/* GPIO definitions for Bluetooth (from gpio-target.h) */
/* These are defined for HW4+ versions */

/* UART port to use for Bluetooth (ttyS2 based on dmesg) */
#define BT_UART_PORT 2

/* Bluetooth UART configuration */
#define BT_UART_BAUDRATE 115200
#define BT_UART_DATABITS 8
#define BT_UART_STOPBITS 1
#define BT_UART_PARITY UART_PARITY_NONE

/* Internal state */
static bool bt_initialized = false;
static bool bt_uart_open = false;
static bool bt_powered = false;

/* Function prototypes */
static bool erosq_bt_init(void);
static void erosq_bt_close(void);
static bool erosq_bt_power_on(void);
static bool erosq_bt_power_off(void);
static bool erosq_bt_uart_init(int baudrate);
static void erosq_bt_uart_close(void);
static int erosq_bt_uart_read(uint8_t *buffer, size_t size, int timeout_ms);
static int erosq_bt_uart_write(const uint8_t *buffer, size_t size);
static bool erosq_bt_uart_available(void);
static void erosq_bt_host_wake_bt(bool wake);
static bool erosq_bt_bt_wake_host(void);
static void erosq_bt_configure_pins(void);
static void erosq_bt_reset_module(void);

/* Platform driver implementation */
static const struct bluetooth_driver erosq_bt_driver = {
    .name = "ErosQ CSR8811",
    .init = erosq_bt_init,
    .close = erosq_bt_close,
    .power_on = erosq_bt_power_on,
    .power_off = erosq_bt_power_off,
    .uart_init = erosq_bt_uart_init,
    .uart_close = erosq_bt_uart_close,
    .uart_read = erosq_bt_uart_read,
    .uart_write = erosq_bt_uart_write,
    .uart_available = erosq_bt_uart_available,
    .host_wake_bt = erosq_bt_host_wake_bt,
    .bt_wake_host = erosq_bt_bt_wake_host,
    .configure_pins = erosq_bt_configure_pins,
    .reset_module = erosq_bt_reset_module};

/* Initialize platform-specific Bluetooth support */
bool erosq_bluetooth_init(void)
{
    logf("erosq_bluetooth_init");

    /* Check hardware version - Bluetooth only available on HW4+ */
    if (device_data.hw_rev < 4)
    {
        logf("erosq_bt: hardware version %d does not support Bluetooth",
             device_data.hw_rev);
        return false;
    }

    /* Register the platform driver */
    bluetooth_register_driver(&erosq_bt_driver);

    /* Initialize the generic Bluetooth subsystem */
    if (!bluetooth_init())
    {
        logf("erosq_bt: failed to initialize Bluetooth subsystem");
        return false;
    }

    /* Initialize the CSR8811 module */
    if (!csr8811_init(&erosq_bt_driver))
    {
        logf("erosq_bt: failed to initialize CSR8811 module");
        bluetooth_close();
        return false;
    }

    logf("erosq_bt: initialization complete");
    return true;
}

void erosq_bluetooth_close(void)
{
    logf("erosq_bluetooth_close");

    csr8811_close();
    bluetooth_close();
    bt_initialized = false;
}

/* Platform driver implementation */

static bool erosq_bt_init(void)
{
    logf("erosq_bt_init");

    if (bt_initialized)
    {
        return true;
    }

    /* Configure GPIO pins for Bluetooth */
    erosq_bt_configure_pins();

    /* Reset the Bluetooth module */
    erosq_bt_reset_module();

    bt_initialized = true;
    return true;
}

static void erosq_bt_close(void)
{
    logf("erosq_bt_close");

    if (!bt_initialized)
    {
        return;
    }

    erosq_bt_power_off();
    erosq_bt_uart_close();

    bt_initialized = false;
}

static bool erosq_bt_power_on(void)
{
    logf("erosq_bt_power_on");

    if (bt_powered)
    {
        return true;
    }

    /* Enable UART clock */
    jz_writef(CPM_CLKGR, UART2(0));

    /* Power on sequence for CSR8811 */
    /* According to datasheet, VREG_EN_RST# should be driven high */
    /* This is typically handled by the power management chip */

    /* Configure UART for Bluetooth communication */
    if (!erosq_bt_uart_init(BT_UART_BAUDRATE))
    {
        logf("erosq_bt: failed to initialize UART");
        return false;
    }

    /* Wake up the Bluetooth module */
    erosq_bt_host_wake_bt(true);

    /* Give the module time to initialize */
    sleep(HZ / 10); /* 100ms */

    bt_powered = true;
    logf("erosq_bt: power on complete");
    return true;
}

static bool erosq_bt_power_off(void)
{
    logf("erosq_bt_power_off");

    if (!bt_powered)
    {
        return true;
    }

    /* Put Bluetooth module to sleep */
    erosq_bt_host_wake_bt(false);

    /* Close UART */
    erosq_bt_uart_close();

    /* Disable UART clock to save power */
    jz_writef(CPM_CLKGR, UART2(1));

    bt_powered = false;
    logf("erosq_bt: power off complete");
    return true;
}

static bool erosq_bt_uart_init(int baudrate)
{
    logf("erosq_bt_uart_init: baudrate=%d", baudrate);

    if (bt_uart_open)
    {
        erosq_bt_uart_close();
    }

    /* Configure GPIO pins for UART2 function */
    /* Based on X1000 documentation and existing UART code */
    gpioz_configure(GPIO_C, 3 << 30, GPIOF_DEVICE(1)); /* UART2 pins */

    /* Disable all interrupts */
    jz_write(UART_UIER(BT_UART_PORT), 0);

    /* FIFO configuration */
    jz_overwritef(UART_UFCR(BT_UART_PORT),
                  RDTR(3), /* FIFO trigger level */
                  UME(0),  /* UART module disable during config */
                  DME(0),  /* DMA mode disable */
                  TFRT(1), /* transmit FIFO reset */
                  RFRT(1), /* receive FIFO reset */
                  FME(1)); /* FIFO mode enable */

    /* Line control: 8 data bits, 1 stop bit, no parity */
    jz_overwritef(UART_ULCR(BT_UART_PORT),
                  WLS(3),    /* 8 data bits */
                  STOP(0),   /* 1 stop bit */
                  PARITY(0), /* no parity */
                  SB(0),     /* normal mode */
                  DLAB(1));  /* enable divisor latch */

    /* Set baud rate */
    uint32_t uart_clk = X1000_EXCLK_FREQ; /* 24MHz external clock */
    uint32_t divisor = uart_clk / (16 * baudrate);

    jz_write(UART_UDLLR(BT_UART_PORT), divisor & 0xff);
    jz_write(UART_UDLHR(BT_UART_PORT), (divisor >> 8) & 0xff);

    /* Disable divisor latch access */
    jz_writef(UART_ULCR(BT_UART_PORT), DLAB(0));

    /* Enable UART */
    jz_writef(UART_UFCR(BT_UART_PORT), UME(1));

    bt_uart_open = true;
    logf("erosq_bt_uart_init: success");
    return true;
}

static void erosq_bt_uart_close(void)
{
    logf("erosq_bt_uart_close");

    if (!bt_uart_open)
    {
        return;
    }

    /* Disable UART */
    jz_writef(UART_UFCR(BT_UART_PORT), UME(0));

    /* Disable interrupts */
    jz_write(UART_UIER(BT_UART_PORT), 0);

    bt_uart_open = false;
}

static int erosq_bt_uart_read(uint8_t *buffer, size_t size, int timeout_ms)
{
    if (!bt_uart_open || !buffer || size == 0)
    {
        return -1;
    }

    size_t bytes_read = 0;
    uint32_t start_time = current_tick;
    uint32_t timeout_ticks = (timeout_ms * HZ) / 1000;

    while (bytes_read < size)
    {
        /* Check for timeout */
        if (timeout_ms > 0 && TIME_AFTER(current_tick, start_time + timeout_ticks))
        {
            break;
        }

        /* Check if data is available */
        if (jz_readf(UART_ULSR(BT_UART_PORT), DRY))
        {
            buffer[bytes_read++] = jz_read(UART_URBR(BT_UART_PORT)) & 0xff;
        }
        else if (timeout_ms > 0)
        {
            /* Yield CPU if waiting with timeout */
            yield();
        }
        else
        {
            /* No timeout, return what we have */
            break;
        }
    }

    return bytes_read;
}

static int erosq_bt_uart_write(const uint8_t *buffer, size_t size)
{
    if (!bt_uart_open || !buffer || size == 0)
    {
        return -1;
    }

    for (size_t i = 0; i < size; i++)
    {
        /* Wait for transmit FIFO to be ready */
        while (!jz_readf(UART_ULSR(BT_UART_PORT), TDRQ))
        {
            yield();
        }

        /* Send byte */
        jz_write(UART_UTHR(BT_UART_PORT), buffer[i]);
    }

    return size;
}

static bool erosq_bt_uart_available(void)
{
    if (!bt_uart_open)
    {
        return false;
    }

    return jz_readf(UART_ULSR(BT_UART_PORT), DRY);
}

static void erosq_bt_host_wake_bt(bool wake)
{
    logf("erosq_bt_host_wake_bt: %s", wake ? "wake" : "sleep");

    /* Control HOST_WAKE_BT GPIO (GPIO_PC(19)) */
    gpio_set_level(GPIO_PC(19), wake ? 1 : 0);
}

static bool erosq_bt_bt_wake_host(void)
{
    /* Read BT_WAKE_HOST GPIO (GPIO_PC(20)) */
    return gpio_get_level(GPIO_PC(20));
}

static void erosq_bt_configure_pins(void)
{
    logf("erosq_bt_configure_pins");

    /* Configure Bluetooth wake signals */
    /* BT_WAKE_HOST - input (GPIO_PC(20)) */
    gpio_config(GPIO_PC(20), GPIOF_INPUT);

    /* HOST_WAKE_BT - output, initially low (GPIO_PC(19)) */
    gpio_config(GPIO_PC(19), GPIOF_OUTPUT(0));

    /* Configure UART2 pins for Bluetooth communication */
    /* This is handled in uart_init function */
}

static void erosq_bt_reset_module(void)
{
    logf("erosq_bt_reset_module");

    /* CSR8811 reset sequence */
    /* According to the datasheet, VREG_EN_RST# acts as reset when low */
    /* However, this might be controlled by the power management chip */
    /* For now, we'll use the wake signals to ensure proper state */

    /* Put module to sleep first */
    erosq_bt_host_wake_bt(false);
    sleep(HZ / 50); /* 20ms */

    /* Wake up module */
    erosq_bt_host_wake_bt(true);
    sleep(HZ / 20); /* 50ms - give module time to initialize */
}

/* Public API for ErosQ Bluetooth */
bool erosq_bluetooth_power_on(void)
{
    if (!bt_initialized)
    {
        if (!erosq_bluetooth_init())
        {
            return false;
        }
    }

    return bluetooth_power_on();
}

bool erosq_bluetooth_power_off(void)
{
    return bluetooth_power_off();
}

bool erosq_bluetooth_is_available(void)
{
    /* Check if hardware supports Bluetooth */
    return device_data.hw_rev >= 4;
}

enum bluetooth_state erosq_bluetooth_get_state(void)
{
    if (!bt_initialized)
    {
        return BT_STATE_OFF;
    }

    return bluetooth_get_state();
}

/* Event handling for UI integration */
static void erosq_bt_event_handler(struct bluetooth_event_data *event)
{
    logf("erosq_bt_event: %d", event->event);

    switch (event->event)
    {
    case BT_EVENT_STATE_CHANGED:
        logf("erosq_bt: state changed to %d", event->data.state);
        break;

    case BT_EVENT_DEVICE_FOUND:
        logf("erosq_bt: device found: %s", event->data.device.name);
        break;

    case BT_EVENT_DEVICE_CONNECTED:
        logf("erosq_bt: device connected: %s", event->data.device.name);
        break;

    case BT_EVENT_DEVICE_DISCONNECTED:
        logf("erosq_bt: device disconnected");
        break;

    case BT_EVENT_AUDIO_CONNECTED:
        logf("erosq_bt: audio connected");
        break;

    case BT_EVENT_AUDIO_DISCONNECTED:
        logf("erosq_bt: audio disconnected");
        break;

    default:
        break;
    }
}

void erosq_bluetooth_set_event_callback(void)
{
    bluetooth_set_event_callback(erosq_bt_event_handler);
}

/* Process Bluetooth events in main thread */
void erosq_bluetooth_tick(void)
{
    if (bt_initialized && bt_powered)
    {
        csr8811_process_events();
    }
}

#endif /* HAVE_BLUETOOTH && EROSQNATIVE */