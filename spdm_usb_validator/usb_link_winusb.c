/**
 *  Copyright Notice:
 *  Copyright 2026 DMTF. All rights reserved.
 *  License: BSD 3-Clause License. For full text see link: https://github.com/DMTF/SPDM-Responder-Validator/blob/main/LICENSE.md
 **/

/* usb_link on Windows, through WinUSB. The device must have WinUSB as its
 * function driver; its device interface GUID is read from the registry. */

#include "usb_link.h"

#include <windows.h>
#include <setupapi.h>
#include <winusb.h>
#include <stdio.h>
#include <string.h>

#define PATH_CAPACITY 512

static HANDLE m_file = INVALID_HANDLE_VALUE;
static WINUSB_INTERFACE_HANDLE m_usb;
static uint8_t m_out_endpoint;
static uint8_t m_in_endpoint;
static char m_path[PATH_CAPACITY];
static char m_error[256];

static void set_error(const char *what)
{
    snprintf(m_error, sizeof(m_error), "%s (Windows error %lu)", what, GetLastError());
}

const char *usb_link_error(void)
{
    return m_error;
}

const char *usb_link_path(void)
{
    return m_path;
}

/* The first device interface of the given class that this device exposes. */
static bool interface_path(const char *instance_id, const GUID *guid, char *path, size_t capacity)
{
    HDEVINFO set;
    SP_DEVICE_INTERFACE_DATA item;
    union {
        SP_DEVICE_INTERFACE_DETAIL_DATA_A detail;
        char room[PATH_CAPACITY + sizeof(DWORD)];
    } buffer;
    bool found = false;

    set = SetupDiGetClassDevsA(guid, instance_id, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        return false;
    }
    item.cbSize = sizeof(item);
    if (SetupDiEnumDeviceInterfaces(set, NULL, guid, 0, &item)) {
        buffer.detail.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (SetupDiGetDeviceInterfaceDetailA(set, &item, &buffer.detail, sizeof(buffer), NULL,
                                             NULL) &&
            strlen(buffer.detail.DevicePath) < capacity) {
            strcpy(path, buffer.detail.DevicePath);
            found = true;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

/* The device interface GUID that the WinUSB INF registered for this device. */
static bool winusb_guid(HDEVINFO set, SP_DEVINFO_DATA *device, GUID *guid)
{
    static const char *const names[] = { "DeviceInterfaceGUIDs", "DeviceInterfaceGUID" };
    HKEY key;
    char text[256];
    WCHAR wide[64];
    DWORD size;
    size_t index;
    bool found = false;

    key = SetupDiOpenDevRegKey(set, device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE) {
        return false;
    }
    for (index = 0; index < 2 && !found; index++) {
        size = sizeof(text) - 2;
        memset(text, 0, sizeof(text));
        /* A multi-string: the first string is the first GUID. */
        if (RegQueryValueExA(key, names[index], NULL, NULL, (BYTE *)text, &size) == ERROR_SUCCESS &&
            MultiByteToWideChar(CP_ACP, 0, text, -1, wide, 64) > 0 &&
            IIDFromString(wide, guid) == S_OK) {
            found = true;
        }
    }
    RegCloseKey(key);
    return found;
}

static bool find_by_ids(uint16_t vid, uint16_t pid, char *path, size_t capacity)
{
    HDEVINFO set;
    SP_DEVINFO_DATA device;
    char wanted[32];
    char instance_id[256];
    GUID guid;
    DWORD index;
    bool seen = false;
    bool found = false;

    snprintf(wanted, sizeof(wanted), "VID_%04X&PID_%04X", vid, pid);
    set = SetupDiGetClassDevsA(NULL, "USB", NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        set_error("cannot list USB devices");
        return false;
    }
    device.cbSize = sizeof(device);
    for (index = 0; !found && SetupDiEnumDeviceInfo(set, index, &device); index++) {
        if (!SetupDiGetDeviceInstanceIdA(set, &device, instance_id, sizeof(instance_id), NULL)) {
            continue;
        }
        CharUpperA(instance_id);
        if (strstr(instance_id, wanted) == NULL) {
            continue;
        }
        seen = true;
        if (winusb_guid(set, &device, &guid)) {
            found = interface_path(instance_id, &guid, path, capacity);
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!found) {
        snprintf(m_error, sizeof(m_error),
                 seen ? "device %s is present but has no WinUSB interface; bind WinUSB to it"
                 : "no present device %s",
                 wanted);
    }
    return found;
}

bool usb_link_open(const usb_link_config_t *config)
{
    ULONG timeout = config->timeout_ms;

    usb_link_close();
    m_error[0] = 0;
    if (config->path != NULL) {
        if (strlen(config->path) >= sizeof(m_path)) {
            snprintf(m_error, sizeof(m_error), "device path is too long");
            return false;
        }
        strcpy(m_path, config->path);
    } else if (!find_by_ids(config->vid, config->pid, m_path, sizeof(m_path))) {
        return false;
    }

    m_file = CreateFileA(m_path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, NULL);
    if (m_file == INVALID_HANDLE_VALUE) {
        set_error("cannot open the device");
        return false;
    }
    if (!WinUsb_Initialize(m_file, &m_usb)) {
        set_error("WinUsb_Initialize failed; is WinUSB the driver of this device?");
        CloseHandle(m_file);
        m_file = INVALID_HANDLE_VALUE;
        return false;
    }
    m_out_endpoint = config->out_endpoint;
    m_in_endpoint = config->in_endpoint;
    if (!WinUsb_SetPipePolicy(m_usb, m_out_endpoint, PIPE_TRANSFER_TIMEOUT, sizeof(timeout),
                              &timeout) ||
        !WinUsb_SetPipePolicy(m_usb, m_in_endpoint, PIPE_TRANSFER_TIMEOUT, sizeof(timeout),
                              &timeout)) {
        set_error("cannot set the endpoint timeout; check the endpoint addresses");
        usb_link_close();
        return false;
    }
    return true;
}

void usb_link_close(void)
{
    if (m_file != INVALID_HANDLE_VALUE) {
        WinUsb_Free(m_usb);
        CloseHandle(m_file);
        m_file = INVALID_HANDLE_VALUE;
    }
}

bool usb_link_write(const uint8_t *data, size_t size)
{
    ULONG written = 0;

    if (m_file == INVALID_HANDLE_VALUE || size > 0xFFFFFFFFu) {
        return false;
    }
    if (!WinUsb_WritePipe(m_usb, m_out_endpoint, (PUCHAR)data, (ULONG)size, &written, NULL) ||
        written != size) {
        set_error("bulk OUT transfer failed");
        return false;
    }
    return true;
}

bool usb_link_read(uint8_t *data, size_t capacity, size_t *size)
{
    ULONG read = 0;

    if (m_file == INVALID_HANDLE_VALUE || capacity > 0xFFFFFFFFu) {
        return false;
    }
    if (!WinUsb_ReadPipe(m_usb, m_in_endpoint, data, (ULONG)capacity, &read, NULL)) {
        set_error("bulk IN transfer failed");
        return false;
    }
    *size = read;
    return true;
}
