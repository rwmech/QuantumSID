/*
 * usb_host.h
 * Description: the USB host library of ESP-IDF for the PC tests. usb_test.cpp has the code
 * Status: complete, only what main/ uses
 * Required: fake_idf.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "fake_idf.h"

struct FakeDevice;
using usb_device_handle_t = FakeDevice *;
using usb_host_client_handle_t = struct FakeClient *;

enum usb_transfer_status_t {
    USB_TRANSFER_STATUS_COMPLETED,
    USB_TRANSFER_STATUS_ERROR,
    USB_TRANSFER_STATUS_TIMED_OUT,
    USB_TRANSFER_STATUS_CANCELED,
    USB_TRANSFER_STATUS_STALL,
    USB_TRANSFER_STATUS_OVERFLOW,
    USB_TRANSFER_STATUS_SKIPPED,
    USB_TRANSFER_STATUS_NO_DEVICE
};
struct usb_transfer_t {
    uint8_t *data_buffer;
    size_t data_buffer_size;
    int num_bytes, actual_num_bytes;
    usb_device_handle_t device_handle;
    uint8_t bEndpointAddress;
    usb_transfer_status_t status;
    void (*callback)(usb_transfer_t *);
};
struct usb_setup_packet_t {
    uint8_t bmRequestType, bRequest;
    uint16_t wValue, wIndex, wLength;
};
#define USB_BM_REQUEST_TYPE_DIR_OUT 0
#define USB_BM_REQUEST_TYPE_TYPE_STANDARD 0
#define USB_BM_REQUEST_TYPE_RECIP_INTERFACE 1
#define USB_BM_REQUEST_TYPE_RECIP_ENDPOINT 2
#define USB_B_REQUEST_CLEAR_FEATURE 1
#define USB_B_REQUEST_SET_INTERFACE 11

struct usb_device_desc_t {
    uint16_t idVendor, idProduct;
    uint8_t bNumConfigurations;
};
struct __attribute__((packed)) usb_config_desc_t {
    uint8_t bLength, bDescriptorType;
    uint16_t wTotalLength;
};
struct usb_str_desc_t {
    uint8_t bLength, bDescriptorType;
    uint16_t wData[40];
};
struct usb_device_info_t {
    const usb_str_desc_t *str_desc_manufacturer, *str_desc_product;
};

enum usb_host_client_event_t { USB_HOST_CLIENT_EVENT_NEW_DEV, USB_HOST_CLIENT_EVENT_DEV_GONE };
struct usb_host_client_event_msg_t {
    usb_host_client_event_t event;
    struct {
        uint8_t address;
    } new_dev;
    struct {
        usb_device_handle_t dev_hdl;
    } dev_gone;
};
struct usb_host_client_config_t {
    bool is_synchronous;
    int max_num_event_msg;
    struct {
        void (*client_event_callback)(const usb_host_client_event_msg_t *, void *);
        void *callback_arg;
    } async;
};
struct usb_host_config_t {
    bool skip_phy_setup, root_port_unpowered;
    int intr_flags;
    bool (*enum_filter_cb)(const usb_device_desc_t *, uint8_t *);
};

int usb_host_install(const usb_host_config_t *);
int usb_host_lib_handle_events(TickType_t, uint32_t *);
int usb_host_lib_set_root_port_power(bool);
int usb_host_client_register(const usb_host_client_config_t *, usb_host_client_handle_t *);
int usb_host_client_handle_events(usb_host_client_handle_t, TickType_t);
int usb_host_client_unblock(usb_host_client_handle_t);
int usb_host_device_open(usb_host_client_handle_t, uint8_t, usb_device_handle_t *);
int usb_host_device_close(usb_host_client_handle_t, usb_device_handle_t);
int usb_host_get_device_descriptor(usb_device_handle_t, const usb_device_desc_t **);
int usb_host_get_active_config_descriptor(usb_device_handle_t, const usb_config_desc_t **);
int usb_host_device_info(usb_device_handle_t, usb_device_info_t *);
int usb_host_interface_claim(usb_host_client_handle_t, usb_device_handle_t, uint8_t, uint8_t);
int usb_host_interface_release(usb_host_client_handle_t, usb_device_handle_t, uint8_t);
int usb_host_endpoint_halt(usb_device_handle_t, uint8_t);
int usb_host_endpoint_flush(usb_device_handle_t, uint8_t);
int usb_host_transfer_alloc(size_t, int, usb_transfer_t **);
int usb_host_transfer_free(usb_transfer_t *);
int usb_host_transfer_submit(usb_transfer_t *);
int usb_host_transfer_submit_control(usb_host_client_handle_t, usb_transfer_t *);
