/**
 *  Copyright Notice:
 *  Copyright 2026 DMTF. All rights reserved.
 *  License: BSD 3-Clause License. For full text see link: https://github.com/DMTF/SPDM-Responder-Validator/blob/main/LICENSE.md
 **/

/* One USB device with a bulk OUT and a bulk IN endpoint. */

#ifndef __USB_LINK_H__
#define __USB_LINK_H__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    /* Device interface path. When NULL, the device is found by vid and pid. */
    const char *path;
    uint16_t vid;
    uint16_t pid;
    uint8_t out_endpoint;
    uint8_t in_endpoint;
    uint32_t timeout_ms;
} usb_link_config_t;

/* On failure, usb_link_error() tells why. */
bool usb_link_open(const usb_link_config_t *config);
void usb_link_close(void);

bool usb_link_write(const uint8_t *data, size_t size);

/* Reads one transfer: up to capacity bytes, ended by a short packet. */
bool usb_link_read(uint8_t *data, size_t capacity, size_t *size);

const char *usb_link_error(void);

/* Path of the open device. */
const char *usb_link_path(void);

#endif
