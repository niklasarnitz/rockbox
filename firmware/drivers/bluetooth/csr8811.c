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
 * CSR8811 Bluetooth Module Driver Implementation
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

#include "csr8811.h"
#include "logf.h"
#include "kernel.h"
#include "system.h"
#include <string.h>
#include <stdio.h>

/* Debug logging */
#define CSR8811_DEBUG
#ifdef CSR8811_DEBUG
#define csr8811_logf(...) logf(__VA_ARGS__)
#else
#define csr8811_logf(...) \
    do                    \
    {                     \
    } while (0)
#endif

/* Module state */
static struct csr8811_info csr8811_info;
static const struct bluetooth_driver *bt_driver = NULL;
static bool initialized = false;

/* HCI event buffer */
#define HCI_MAX_EVENT_SIZE 260
static uint8_t hci_event_buffer[HCI_MAX_EVENT_SIZE];

/* Internal function prototypes */
static bool csr8811_uart_init(void);
static void csr8811_uart_close(void);
static bool csr8811_wait_for_startup(void);
static void csr8811_parse_local_version(const uint8_t *data);
static void csr8811_parse_bd_addr(const uint8_t *data);

bool csr8811_init(const struct bluetooth_driver *driver)
{
    csr8811_logf("csr8811_init");

    if (initialized)
    {
        csr8811_logf("csr8811: already initialized");
        return true;
    }

    if (!driver)
    {
        csr8811_logf("csr8811: no driver provided");
        return false;
    }

    bt_driver = driver;

    /* Initialize module info */
    memset(&csr8811_info, 0, sizeof(csr8811_info));
    csr8811_info.state = CSR8811_STATE_INITIALIZING;
    strcpy(csr8811_info.local_name, "Rockbox Player");

    /* Configure hardware pins */
    if (bt_driver->configure_pins)
    {
        bt_driver->configure_pins();
    }

    /* Reset the module */
    if (bt_driver->reset_module)
    {
        bt_driver->reset_module();
    }

    /* Initialize UART */
    if (!csr8811_uart_init())
    {
        csr8811_logf("csr8811: UART initialization failed");
        csr8811_info.state = CSR8811_STATE_ERROR;
        return false;
    }

    /* Wait for module to start up */
    if (!csr8811_wait_for_startup())
    {
        csr8811_logf("csr8811: startup timeout");
        csr8811_info.state = CSR8811_STATE_ERROR;
        return false;
    }

    /* Send HCI reset command */
    if (!csr8811_hci_reset())
    {
        csr8811_logf("csr8811: HCI reset failed");
        csr8811_info.state = CSR8811_STATE_ERROR;
        return false;
    }

    /* Read local version information */
    if (!csr8811_read_local_version())
    {
        csr8811_logf("csr8811: failed to read version info");
        csr8811_info.state = CSR8811_STATE_ERROR;
        return false;
    }

    /* Read local Bluetooth address */
    if (!csr8811_read_bd_addr())
    {
        csr8811_logf("csr8811: failed to read BD address");
        csr8811_info.state = CSR8811_STATE_ERROR;
        return false;
    }

    csr8811_info.state = CSR8811_STATE_READY;
    initialized = true;

    csr8811_logf("csr8811: initialization complete");
    return true;
}

void csr8811_close(void)
{
    csr8811_logf("csr8811_close");

    if (!initialized)
    {
        return;
    }

    csr8811_uart_close();
    csr8811_info.state = CSR8811_STATE_UNINITIALIZED;
    initialized = false;
}

bool csr8811_reset(void)
{
    csr8811_logf("csr8811_reset");

    if (!initialized)
    {
        return false;
    }

    return csr8811_hci_reset();
}

bool csr8811_is_ready(void)
{
    return initialized && (csr8811_info.state == CSR8811_STATE_READY);
}

struct csr8811_info *csr8811_get_info(void)
{
    return initialized ? &csr8811_info : NULL;
}

/* HCI command interface */
bool csr8811_send_command(uint16_t opcode, const uint8_t *params, uint8_t len)
{
    uint8_t packet[256];
    struct hci_command_hdr *hdr;

    if (!initialized || !bt_driver)
    {
        return false;
    }

    if (len > 250)
    { /* Leave room for header */
        csr8811_logf("csr8811: command too long: %d", len);
        return false;
    }

    /* Build HCI command packet */
    hdr = (struct hci_command_hdr *)packet;
    hdr->opcode = opcode;
    hdr->plen = len;

    if (len > 0 && params)
    {
        memcpy(packet + sizeof(struct hci_command_hdr), params, len);
    }

    csr8811_logf("csr8811: sending command 0x%04x, len=%d", opcode, len);

    /* Send packet via UART */
    return csr8811_uart_send_packet(HCI_COMMAND_PKT, packet,
                                    sizeof(struct hci_command_hdr) + len);
}

bool csr8811_wait_event(uint8_t event, uint8_t *data, uint8_t max_len, int timeout_ms)
{
    int remaining_time = timeout_ms;
    uint8_t packet_type;
    int len;

    while (remaining_time > 0)
    {
        len = csr8811_uart_receive_packet(&packet_type, hci_event_buffer,
                                          HCI_MAX_EVENT_SIZE, 10);

        if (len > 0 && packet_type == HCI_EVENT_PKT)
        {
            struct hci_event_hdr *hdr = (struct hci_event_hdr *)hci_event_buffer;

            if (hdr->evt == event)
            {
                int copy_len = (hdr->plen < max_len) ? hdr->plen : max_len;
                if (data && copy_len > 0)
                {
                    memcpy(data, hci_event_buffer + sizeof(struct hci_event_hdr),
                           copy_len);
                }
                return true;
            }

            /* Process other events */
            csr8811_handle_event(hci_event_buffer, len);
        }

        remaining_time -= 10;
    }

    csr8811_logf("csr8811: timeout waiting for event 0x%02x", event);
    return false;
}

bool csr8811_wait_command_complete(uint16_t opcode, uint8_t *data, uint8_t max_len, int timeout_ms)
{
    uint8_t event_data[256];

    if (!csr8811_wait_event(HCI_EV_CMD_COMPLETE, event_data, sizeof(event_data), timeout_ms))
    {
        return false;
    }

    /* Check if this is the right command complete */
    uint16_t completed_opcode = *(uint16_t *)(event_data + 1); /* Skip num_hci_command_packets */

    if (completed_opcode != opcode)
    {
        csr8811_logf("csr8811: wrong command complete: expected 0x%04x, got 0x%04x",
                     opcode, completed_opcode);
        return false;
    }

    /* Copy return parameters */
    if (data && max_len > 0)
    {
        int available = event_data[0] - 3; /* Total length minus header */
        int copy_len = (available < max_len) ? available : max_len;
        if (copy_len > 0)
        {
            memcpy(data, event_data + 3, copy_len);
        }
    }

    return true;
}

/* Basic HCI commands */
bool csr8811_hci_reset(void)
{
    csr8811_logf("csr8811_hci_reset");

    if (!csr8811_send_command(HCI_OP_RESET, NULL, 0))
    {
        return false;
    }

    uint8_t status;
    if (!csr8811_wait_command_complete(HCI_OP_RESET, &status, 1, 1000))
    {
        return false;
    }

    if (status != HCI_SUCCESS)
    {
        csr8811_logf("csr8811: HCI reset failed with status 0x%02x", status);
        return false;
    }

    csr8811_logf("csr8811: HCI reset successful");
    return true;
}

bool csr8811_read_local_version(void)
{
    csr8811_logf("csr8811_read_local_version");

    if (!csr8811_send_command(HCI_OP_READ_LOCAL_VERSION, NULL, 0))
    {
        return false;
    }

    uint8_t response[9];
    if (!csr8811_wait_command_complete(HCI_OP_READ_LOCAL_VERSION, response,
                                       sizeof(response), 1000))
    {
        return false;
    }

    if (response[0] != HCI_SUCCESS)
    {
        csr8811_logf("csr8811: read version failed with status 0x%02x", response[0]);
        return false;
    }

    csr8811_parse_local_version(response + 1);
    return true;
}

bool csr8811_read_bd_addr(void)
{
    csr8811_logf("csr8811_read_bd_addr");

    if (!csr8811_send_command(HCI_OP_READ_BD_ADDR, NULL, 0))
    {
        return false;
    }

    uint8_t response[7];
    if (!csr8811_wait_command_complete(HCI_OP_READ_BD_ADDR, response,
                                       sizeof(response), 1000))
    {
        return false;
    }

    if (response[0] != HCI_SUCCESS)
    {
        csr8811_logf("csr8811: read BD addr failed with status 0x%02x", response[0]);
        return false;
    }

    csr8811_parse_bd_addr(response + 1);
    return true;
}

bool csr8811_set_local_name(const char *name)
{
    uint8_t params[248];

    if (!name)
    {
        return false;
    }

    memset(params, 0, sizeof(params));
    strncpy((char *)params, name, sizeof(params) - 1);

    if (!csr8811_send_command(HCI_OP_WRITE_LOCAL_NAME, params, sizeof(params)))
    {
        return false;
    }

    uint8_t status;
    if (!csr8811_wait_command_complete(HCI_OP_WRITE_LOCAL_NAME, &status, 1, 1000))
    {
        return false;
    }

    if (status == HCI_SUCCESS)
    {
        strncpy(csr8811_info.local_name, name, sizeof(csr8811_info.local_name) - 1);
    }

    return status == HCI_SUCCESS;
}

bool csr8811_set_discoverable(bool discoverable)
{
    uint8_t scan_enable = discoverable ? 0x03 : 0x00; /* Inquiry + Page scan */

    if (!csr8811_send_command(HCI_OP_WRITE_SCAN_ENABLE, &scan_enable, 1))
    {
        return false;
    }

    uint8_t status;
    if (!csr8811_wait_command_complete(HCI_OP_WRITE_SCAN_ENABLE, &status, 1, 1000))
    {
        return false;
    }

    return status == HCI_SUCCESS;
}

/* Internal helper functions */
static bool csr8811_uart_init(void)
{
    if (!bt_driver || !bt_driver->uart_init)
    {
        return false;
    }

    return bt_driver->uart_init(CSR8811_DEFAULT_BAUDRATE);
}

static void csr8811_uart_close(void)
{
    if (bt_driver && bt_driver->uart_close)
    {
        bt_driver->uart_close();
    }
}

static bool csr8811_wait_for_startup(void)
{
    /* CSR8811 typically takes a few ms to initialize after reset */
    sleep(HZ / 10); /* 100ms */
    return true;
}

static void csr8811_parse_local_version(const uint8_t *data)
{
    csr8811_info.hci_version = data[0];
    csr8811_info.hci_revision = *(uint16_t *)(data + 1);
    csr8811_info.lmp_version = data[3];
    csr8811_info.manufacturer = *(uint16_t *)(data + 4);
    csr8811_info.lmp_subversion = *(uint16_t *)(data + 6);

    csr8811_logf("csr8811: HCI ver %d.%d, LMP ver %d, mfg 0x%04x, LMP sub 0x%04x",
                 csr8811_info.hci_version, csr8811_info.hci_revision,
                 csr8811_info.lmp_version, csr8811_info.manufacturer,
                 csr8811_info.lmp_subversion);
}

static void csr8811_parse_bd_addr(const uint8_t *data)
{
    memcpy(csr8811_info.local_address, data, 6);

    csr8811_logf("csr8811: BD addr %02x:%02x:%02x:%02x:%02x:%02x",
                 data[5], data[4], data[3], data[2], data[1], data[0]);
}

bool csr8811_uart_send_packet(uint8_t type, const uint8_t *data, uint16_t len)
{
    if (!bt_driver || !bt_driver->uart_write)
    {
        return false;
    }

    /* Send packet type first */
    if (bt_driver->uart_write(&type, 1) != 1)
    {
        return false;
    }

    /* Send packet data */
    if (len > 0 && data)
    {
        if (bt_driver->uart_write(data, len) != (int)len)
        {
            return false;
        }
    }

    return true;
}

int csr8811_uart_receive_packet(uint8_t *type, uint8_t *data, uint16_t max_len, int timeout_ms)
{
    if (!bt_driver || !bt_driver->uart_read)
    {
        return -1;
    }

    /* Read packet type */
    if (bt_driver->uart_read(type, 1, timeout_ms) != 1)
    {
        return 0; /* Timeout */
    }

    int header_size = 0;
    int total_len = 0;

    /* Determine header size based on packet type */
    switch (*type)
    {
    case HCI_EVENT_PKT:
        header_size = sizeof(struct hci_event_hdr);
        break;
    case HCI_ACLDATA_PKT:
        header_size = sizeof(struct hci_acl_hdr);
        break;
    default:
        csr8811_logf("csr8811: unknown packet type 0x%02x", *type);
        return -1;
    }

    /* Read header */
    if (bt_driver->uart_read(data, header_size, timeout_ms) != header_size)
    {
        return -1;
    }

    /* Calculate total packet length */
    if (*type == HCI_EVENT_PKT)
    {
        struct hci_event_hdr *hdr = (struct hci_event_hdr *)data;
        total_len = header_size + hdr->plen;
    }
    else if (*type == HCI_ACLDATA_PKT)
    {
        struct hci_acl_hdr *hdr = (struct hci_acl_hdr *)data;
        total_len = header_size + hdr->dlen;
    }

    /* Check if we have enough buffer space */
    if (total_len > max_len)
    {
        csr8811_logf("csr8811: packet too large: %d > %d", total_len, max_len);
        return -1;
    }

    /* Read remaining data */
    int remaining = total_len - header_size;
    if (remaining > 0)
    {
        if (bt_driver->uart_read(data + header_size, remaining, timeout_ms) != remaining)
        {
            return -1;
        }
    }

    return total_len;
}

bool csr8811_handle_event(const uint8_t *event_data, uint8_t len)
{
    if (len < sizeof(struct hci_event_hdr))
    {
        return false;
    }

    struct hci_event_hdr *hdr = (struct hci_event_hdr *)event_data;
    const uint8_t *data = event_data + sizeof(struct hci_event_hdr);

    csr8811_logf("csr8811: event 0x%02x (%s), len=%d",
                 hdr->evt, csr8811_hci_event_string(hdr->evt), hdr->plen);

#ifdef CSR8811_DEBUG
    csr8811_hexdump("event", event_data, len);
#endif

    /* Handle specific events here */
    switch (hdr->evt)
    {
    case HCI_EV_CMD_COMPLETE:
    case HCI_EV_CMD_STATUS:
        /* These are handled by wait functions */
        break;

    case HCI_EV_CONN_COMPLETE:
        /* TODO: Handle connection complete */
        break;

    case HCI_EV_DISCONN_COMPLETE:
        /* TODO: Handle disconnection */
        break;

    case HCI_EV_INQUIRY_RESULT:
        /* TODO: Handle inquiry results */
        break;

    default:
        csr8811_logf("csr8811: unhandled event 0x%02x", hdr->evt);
        break;
    }

    return true;
}

void csr8811_hexdump(const char *prefix, const uint8_t *data, int len)
{
    char line[80];
    int pos = 0;

    for (int i = 0; i < len; i++)
    {
        if (i % 16 == 0)
        {
            if (i > 0)
            {
                logf("%s: %s", prefix, line);
            }
            pos = 0;
        }
        pos += snprintf(line + pos, sizeof(line) - pos, "%02x ", data[i]);
    }

    if (len > 0)
    {
        logf("%s: %s", prefix, line);
    }
}

const char *csr8811_hci_error_string(uint8_t error)
{
    switch (error)
    {
    case HCI_SUCCESS:
        return "Success";
    case HCI_UNKNOWN_COMMAND:
        return "Unknown Command";
    case HCI_NO_CONNECTION:
        return "No Connection";
    case HCI_HARDWARE_FAILURE:
        return "Hardware Failure";
    case HCI_PAGE_TIMEOUT:
        return "Page Timeout";
    case HCI_AUTH_FAILURE:
        return "Authentication Failure";
    case HCI_PIN_MISSING:
        return "PIN Missing";
    default:
        return "Unknown Error";
    }
}

const char *csr8811_hci_event_string(uint8_t event)
{
    switch (event)
    {
    case HCI_EV_INQUIRY_COMPLETE:
        return "Inquiry Complete";
    case HCI_EV_INQUIRY_RESULT:
        return "Inquiry Result";
    case HCI_EV_CONN_COMPLETE:
        return "Connection Complete";
    case HCI_EV_CONN_REQUEST:
        return "Connection Request";
    case HCI_EV_DISCONN_COMPLETE:
        return "Disconnection Complete";
    case HCI_EV_CMD_COMPLETE:
        return "Command Complete";
    case HCI_EV_CMD_STATUS:
        return "Command Status";
    case HCI_EV_PIN_CODE_REQ:
        return "PIN Code Request";
    case HCI_EV_LINK_KEY_REQ:
        return "Link Key Request";
    case HCI_EV_LINK_KEY_NOTIFY:
        return "Link Key Notification";
    default:
        return "Unknown Event";
    }
}

/* Stub implementations for audio and advanced features */
bool csr8811_start_inquiry(void)
{
    /* TODO: Implement inquiry */
    return false;
}

bool csr8811_stop_inquiry(void)
{
    /* TODO: Implement inquiry cancel */
    return false;
}

bool csr8811_create_connection(const uint8_t address[6])
{
    (void)address;
    /* TODO: Implement connection creation */
    return false;
}

bool csr8811_disconnect(uint16_t handle)
{
    (void)handle;
    /* TODO: Implement disconnection */
    return false;
}

bool csr8811_accept_connection(const uint8_t address[6])
{
    (void)address;
    /* TODO: Implement connection acceptance */
    return false;
}

bool csr8811_setup_audio_connection(uint16_t handle)
{
    (void)handle;
    /* TODO: Implement A2DP setup */
    return false;
}

bool csr8811_configure_audio_codec(struct csr8811_audio_config *config)
{
    (void)config;
    /* TODO: Implement audio codec configuration */
    return false;
}

bool csr8811_start_audio_stream(void)
{
    /* TODO: Implement audio streaming start */
    return false;
}

bool csr8811_stop_audio_stream(void)
{
    /* TODO: Implement audio streaming stop */
    return false;
}

bool csr8811_send_audio_data(const uint8_t *data, uint16_t len)
{
    (void)data;
    (void)len;
    /* TODO: Implement audio data transmission */
    return false;
}

void csr8811_process_events(void)
{
    uint8_t packet_type;
    int len;

    if (!initialized || !bt_driver)
    {
        return;
    }

    /* Process any pending events */
    while (bt_driver->uart_available && bt_driver->uart_available())
    {
        len = csr8811_uart_receive_packet(&packet_type, hci_event_buffer,
                                          HCI_MAX_EVENT_SIZE, 0);

        if (len > 0 && packet_type == HCI_EVENT_PKT)
        {
            csr8811_handle_event(hci_event_buffer, len);
        }
    }
}

#endif /* HAVE_BLUETOOTH */