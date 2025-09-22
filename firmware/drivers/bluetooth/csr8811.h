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
 * CSR8811 Bluetooth Module Driver
 * Based on CSR8811A08 datasheet and HCI specification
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

#ifndef _CSR8811_H_
#define _CSR8811_H_

#include "config.h"
#include "bluetooth.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef HAVE_BLUETOOTH

/* CSR8811 specific constants */
#define CSR8811_DEFAULT_BAUDRATE 115200
#define CSR8811_MAX_BAUDRATE 4000000 /* Up to 4Mbps as per datasheet */

/* HCI packet types */
#define HCI_COMMAND_PKT 0x01
#define HCI_ACLDATA_PKT 0x02
#define HCI_SCODATA_PKT 0x03
#define HCI_EVENT_PKT 0x04

/* HCI command opcodes (organized by OGF) */
#define HCI_OGF_LINK_CTL 0x01
#define HCI_OGF_LINK_POLICY 0x02
#define HCI_OGF_HOST_CTL 0x03
#define HCI_OGF_INFO_PARAM 0x04
#define HCI_OGF_STATUS_PARAM 0x05
#define HCI_OGF_TESTING 0x06
#define HCI_OGF_VENDOR_SPEC 0x3F

#define HCI_OPCODE(ogf, ocf) ((uint16_t)((ogf << 10) | (ocf & 0x03ff)))

/* Common HCI commands */
#define HCI_OP_RESET HCI_OPCODE(HCI_OGF_HOST_CTL, 0x03)
#define HCI_OP_READ_LOCAL_VERSION HCI_OPCODE(HCI_OGF_INFO_PARAM, 0x01)
#define HCI_OP_READ_BD_ADDR HCI_OPCODE(HCI_OGF_INFO_PARAM, 0x09)
#define HCI_OP_WRITE_SCAN_ENABLE HCI_OPCODE(HCI_OGF_HOST_CTL, 0x1a)
#define HCI_OP_WRITE_LOCAL_NAME HCI_OPCODE(HCI_OGF_HOST_CTL, 0x13)
#define HCI_OP_INQUIRY HCI_OPCODE(HCI_OGF_LINK_CTL, 0x01)
#define HCI_OP_INQUIRY_CANCEL HCI_OPCODE(HCI_OGF_LINK_CTL, 0x02)
#define HCI_OP_CREATE_CONN HCI_OPCODE(HCI_OGF_LINK_CTL, 0x05)
#define HCI_OP_DISCONNECT HCI_OPCODE(HCI_OGF_LINK_CTL, 0x06)
#define HCI_OP_ACCEPT_CONN_REQ HCI_OPCODE(HCI_OGF_LINK_CTL, 0x09)
#define HCI_OP_LINK_KEY_REPLY HCI_OPCODE(HCI_OGF_LINK_CTL, 0x0b)
#define HCI_OP_PIN_CODE_REPLY HCI_OPCODE(HCI_OGF_LINK_CTL, 0x0d)

/* HCI events */
#define HCI_EV_INQUIRY_COMPLETE 0x01
#define HCI_EV_INQUIRY_RESULT 0x02
#define HCI_EV_CONN_COMPLETE 0x03
#define HCI_EV_CONN_REQUEST 0x04
#define HCI_EV_DISCONN_COMPLETE 0x05
#define HCI_EV_CMD_COMPLETE 0x0e
#define HCI_EV_CMD_STATUS 0x0f
#define HCI_EV_PIN_CODE_REQ 0x16
#define HCI_EV_LINK_KEY_REQ 0x17
#define HCI_EV_LINK_KEY_NOTIFY 0x18

/* HCI packet structures */
struct hci_command_hdr
{
    uint16_t opcode; /* OCF & OGF */
    uint8_t plen;
} __attribute__((packed));

struct hci_event_hdr
{
    uint8_t evt;
    uint8_t plen;
} __attribute__((packed));

struct hci_acl_hdr
{
    uint16_t handle; /* Handle & Flags (PB, BC) */
    uint16_t dlen;
} __attribute__((packed));

/* HCI error codes */
#define HCI_SUCCESS 0x00
#define HCI_UNKNOWN_COMMAND 0x01
#define HCI_NO_CONNECTION 0x02
#define HCI_HARDWARE_FAILURE 0x03
#define HCI_PAGE_TIMEOUT 0x04
#define HCI_AUTH_FAILURE 0x05
#define HCI_PIN_MISSING 0x06

/* CSR8811 module state */
enum csr8811_state
{
    CSR8811_STATE_UNINITIALIZED,
    CSR8811_STATE_INITIALIZING,
    CSR8811_STATE_READY,
    CSR8811_STATE_ERROR
};

/* CSR8811 module information */
struct csr8811_info
{
    uint8_t local_address[6]; /* Local Bluetooth address */
    uint16_t hci_version;     /* HCI version */
    uint16_t hci_revision;    /* HCI revision */
    uint16_t lmp_version;     /* LMP version */
    uint16_t manufacturer;    /* Manufacturer ID */
    uint16_t lmp_subversion;  /* LMP subversion */
    char local_name[248];     /* Local device name */
    enum csr8811_state state; /* Module state */
};

/* Audio codec configuration for A2DP */
struct csr8811_audio_config
{
    uint8_t codec_type;        /* 0x00 = SBC */
    uint16_t sample_freq;      /* Sample frequency */
    uint8_t channel_mode;      /* Stereo/Mono */
    uint8_t block_length;      /* SBC block length */
    uint8_t subbands;          /* Number of subbands */
    uint8_t allocation_method; /* Allocation method */
    uint8_t min_bitpool;       /* Minimum bitpool value */
    uint8_t max_bitpool;       /* Maximum bitpool value */
};

/* Function prototypes */

/* CSR8811 initialization and control */
bool csr8811_init(const struct bluetooth_driver *driver);
void csr8811_close(void);
bool csr8811_reset(void);
bool csr8811_is_ready(void);
struct csr8811_info *csr8811_get_info(void);

/* HCI command interface */
bool csr8811_send_command(uint16_t opcode, const uint8_t *params, uint8_t len);
bool csr8811_wait_event(uint8_t event, uint8_t *data, uint8_t max_len, int timeout_ms);
bool csr8811_wait_command_complete(uint16_t opcode, uint8_t *data, uint8_t max_len, int timeout_ms);

/* Basic HCI commands */
bool csr8811_hci_reset(void);
bool csr8811_read_local_version(void);
bool csr8811_read_bd_addr(void);
bool csr8811_set_local_name(const char *name);
bool csr8811_set_discoverable(bool discoverable);

/* Device discovery */
bool csr8811_start_inquiry(void);
bool csr8811_stop_inquiry(void);

/* Connection management */
bool csr8811_create_connection(const uint8_t address[6]);
bool csr8811_disconnect(uint16_t handle);
bool csr8811_accept_connection(const uint8_t address[6]);

/* Audio profile support */
bool csr8811_setup_audio_connection(uint16_t handle);
bool csr8811_configure_audio_codec(struct csr8811_audio_config *config);
bool csr8811_start_audio_stream(void);
bool csr8811_stop_audio_stream(void);
bool csr8811_send_audio_data(const uint8_t *data, uint16_t len);

/* Event processing */
void csr8811_process_events(void);
bool csr8811_handle_event(const uint8_t *event_data, uint8_t len);

/* UART flow control and data management */
bool csr8811_uart_send_packet(uint8_t type, const uint8_t *data, uint16_t len);
int csr8811_uart_receive_packet(uint8_t *type, uint8_t *data, uint16_t max_len, int timeout_ms);

/* Utility functions */
void csr8811_hexdump(const char *prefix, const uint8_t *data, int len);
const char *csr8811_hci_error_string(uint8_t error);
const char *csr8811_hci_event_string(uint8_t event);

#endif /* HAVE_BLUETOOTH */

#endif /* _CSR8811_H_ */