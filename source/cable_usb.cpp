// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The device setup follows _usbCommsInterfaceInit5x and usbCommsInitializeEx of libnx
// (nx/source/runtime/devices/usb_comms.c, ISC licence, Copyright (c) 2017-2026 libnx Authors).
#include "cable_usb.hpp"

#include "log.hpp"

#include <switch.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace nxdock::cable {
namespace {

constexpr size_t kBuffer = 128 * 1024;
constexpr size_t kPage = 0x1000;
constexpr u64 kSlice = 50'000'000ull;
constexpr u8 kIn = 0x81, kOut = 0x01, kEvents = 0x82;

UsbDsInterface *g_comm = nullptr, *g_data = nullptr;
UsbDsEndpoint *g_in = nullptr, *g_out = nullptr, *g_events = nullptr;
Thread g_thread;

struct Config {
    u8 data[128];
    size_t size = 0;

    void Put(std::initializer_list<u8> bytes) {
        for (const u8 b : bytes) data[size++] = b;
    }
    void Endpoint(u8 address, u8 type, u16 packet, u8 interval, bool super) {
        Put({USB_DT_ENDPOINT_SIZE, USB_DT_ENDPOINT, address, type, u8(packet), u8(packet >> 8), interval});
        const bool bulk = type == USB_TRANSFER_TYPE_BULK;
        if (super) Put({USB_DT_SS_ENDPOINT_COMPANION_SIZE, USB_DT_SS_ENDPOINT_COMPANION, u8(bulk ? 0x0F : 0), 0, u8(bulk ? 0 : packet), 0});
    }
};

Result Device() {
    u8 manufacturer = 0, product = 0, serial = 0;
    static const u16 langs[1] = {0x0409};
    Result rc = usbDsAddUsbLanguageStringDescriptor(nullptr, langs, 1);
    if (R_SUCCEEDED(rc)) rc = usbDsAddUsbStringDescriptor(&manufacturer, "DeLFuS77");
    if (R_SUCCEEDED(rc)) rc = usbDsAddUsbStringDescriptor(&product, "NXDock");
    if (R_SUCCEEDED(rc)) rc = usbDsAddUsbStringDescriptor(&serial, "NXDOCKCABLE1");
    usb_device_descriptor d = {
        .bLength = USB_DT_DEVICE_SIZE,
        .bDescriptorType = USB_DT_DEVICE,
        .bcdUSB = 0x0110,
        .bDeviceClass = 0xEF, // its interfaces go together, told by an association
        .bDeviceSubClass = 0x02,
        .bDeviceProtocol = 0x01,
        .bMaxPacketSize0 = 0x40,
        .idVendor = UsbPort::kVendor,
        .idProduct = UsbPort::kProduct,
        .bcdDevice = 0x0100,
        .iManufacturer = manufacturer,
        .iProduct = product,
        .iSerialNumber = serial,
        .bNumConfigurations = 0x01,
    };
    if (R_SUCCEEDED(rc)) rc = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Full, &d);
    d.bcdUSB = 0x0200;
    if (R_SUCCEEDED(rc)) rc = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_High, &d);
    d.bcdUSB = 0x0300;
    d.bMaxPacketSize0 = 0x09;
    if (R_SUCCEEDED(rc)) rc = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Super, &d);
    const u8 bos[0x16] = {0x05, USB_DT_BOS, 0x16, 0x00, 0x02, 0x07, USB_DT_DEVICE_CAPABILITY, 0x02, 0x02, 0x00, 0x00, 0x00,
                          0x0A, USB_DT_DEVICE_CAPABILITY, 0x03, 0x00, 0x0E, 0x00, 0x03, 0x00, 0x00, 0x00};
    if (R_SUCCEEDED(rc)) rc = usbDsSetBinaryObjectStore(bos, sizeof(bos));
    return rc;
}

Result Interfaces() {
    Result rc = usbDsRegisterInterface(&g_comm);
    if (R_SUCCEEDED(rc)) rc = usbDsRegisterInterface(&g_data);
    if (R_FAILED(rc)) return rc;
    const u8 comm = g_comm->interface_index, data = g_data->interface_index;
    for (const auto speed : {UsbDeviceSpeed_Full, UsbDeviceSpeed_High, UsbDeviceSpeed_Super}) {
        const bool super = speed == UsbDeviceSpeed_Super;
        const u16 packet = speed == UsbDeviceSpeed_Full ? 0x40 : super ? 0x400 : 0x200;
        Config c;
        c.Put({0x08, USB_DT_INTERFACE_ASSOCIATION, comm, 0x02, 0x02, 0x02, 0x00, 0x00}); // both are one port
        c.Put({0x09, USB_DT_INTERFACE, comm, 0x00, 0x01, 0x02, 0x02, 0x00, 0x00});       // communications, abstract control model
        c.Put({0x05, 0x24, 0x00, 0x10, 0x01});                                           // CDC 1.10
        c.Put({0x05, 0x24, 0x01, 0x00, data});                                           // calls: none
        c.Put({0x04, 0x24, 0x02, 0x02});                                                 // line coding and line state
        c.Put({0x05, 0x24, 0x06, comm, data});
        c.Endpoint(kEvents, USB_TRANSFER_TYPE_INTERRUPT, 0x10, speed == UsbDeviceSpeed_Full ? 0x20 : 0x09, super);
        if (R_SUCCEEDED(rc)) rc = usbDsInterface_AppendConfigurationData(g_comm, speed, c.data, c.size);
        Config d;
        d.Put({0x09, USB_DT_INTERFACE, data, 0x00, 0x02, 0x0A, 0x00, 0x00, 0x00});
        d.Endpoint(kIn, USB_TRANSFER_TYPE_BULK, packet, 0, super);
        d.Endpoint(kOut, USB_TRANSFER_TYPE_BULK, packet, 0, super);
        if (R_SUCCEEDED(rc)) rc = usbDsInterface_AppendConfigurationData(g_data, speed, d.data, d.size);
    }
    if (R_SUCCEEDED(rc)) rc = usbDsInterface_RegisterEndpoint(g_comm, &g_events, kEvents);
    if (R_SUCCEEDED(rc)) rc = usbDsInterface_RegisterEndpoint(g_data, &g_in, kIn);
    if (R_SUCCEEDED(rc)) rc = usbDsInterface_RegisterEndpoint(g_data, &g_out, kOut);
    if (R_SUCCEEDED(rc)) rc = usbDsInterface_EnableInterface(g_comm);
    if (R_SUCCEEDED(rc)) rc = usbDsInterface_EnableInterface(g_data);
    return rc;
}

bool Configured() {
    UsbState state = UsbState_Detached;
    return R_SUCCEEDED(usbDsGetState(&state)) && state == UsbState_Configured;
}

} // namespace

UsbPort::~UsbPort() {
    End();
}

bool UsbPort::Start() {
    if (m_started) return true;
    m_quit = m_stop = m_closed = false;
    m_buffer = static_cast<unsigned char*>(aligned_alloc(kPage, kBuffer));
    m_control = static_cast<unsigned char*>(aligned_alloc(kPage, kPage));
    Result rc = m_buffer && m_control ? usbDsInitialize() : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    m_started = R_SUCCEEDED(rc);
    if (R_SUCCEEDED(rc)) rc = Device();
    if (R_SUCCEEDED(rc)) rc = Interfaces();
    if (R_SUCCEEDED(rc)) rc = usbDsEnable();
    if (R_SUCCEEDED(rc)) rc = threadCreate(&g_thread, ControlThread, this, nullptr, 0x8000, 0x2B, -2);
    if (R_SUCCEEDED(rc)) {
        rc = threadStart(&g_thread);
        m_listening = R_SUCCEEDED(rc);
        if (!m_listening) threadClose(&g_thread);
    }
    if (R_FAILED(rc)) {
        log_write("[USB] the serial port was not made: 0x%X\n", rc);
        End();
        return false;
    }
    return true;
}

void UsbPort::Quit() {
    m_quit = true;
}

void UsbPort::End() {
    m_quit = true;
    if (m_listening) {
        threadWaitForExit(&g_thread);
        threadClose(&g_thread);
        m_listening = false;
    }
    if (m_started) {
        for (const auto ep : {g_in, g_out}) {
            if (ep) usbDsEndpoint_Cancel(ep);
        }
        usbDsExit();
        m_started = false;
    }
    g_comm = g_data = nullptr;
    g_in = g_out = g_events = nullptr;
    std::free(m_buffer);
    std::free(m_control);
    m_buffer = m_control = nullptr;
    m_plugged = false;
}

bool UsbPort::WaitOpen() {
    // a computer that tells nothing when it opens the port is taken as one that has it open: what
    // is written waits until it reads
    while (!m_quit && (!Look() || m_closed)) svcSleepThread(kSlice);
    m_session = m_closes;
    m_stop = false;
    return !m_quit;
}

bool UsbPort::Look() {
    m_plugged = Configured();
    return m_plugged;
}

bool UsbPort::Alive() {
    return Look() && !m_quit && !m_stop && m_closes == m_session;
}

bool UsbPort::Transfer(bool in, void* buf, size_t size, size_t* done) {
    UsbDsEndpoint* ep = in ? g_in : g_out;
    u32 urb = 0;
    if (!Alive() || R_FAILED(usbDsEndpoint_PostBufferAsync(ep, buf, size, &urb))) return false;
    while (R_FAILED(eventWait(&ep->CompletionEvent, kSlice))) {
        if (Alive()) continue;
        usbDsEndpoint_Cancel(ep);
        eventWait(&ep->CompletionEvent, kSlice);
        eventClear(&ep->CompletionEvent);
        return false;
    }
    eventClear(&ep->CompletionEvent);
    UsbDsReportData report;
    u32 moved = 0;
    if (R_FAILED(usbDsEndpoint_GetReportData(ep, &report)) || R_FAILED(usbDsParseReportData(&report, urb, nullptr, &moved))) return false;
    *done = moved;
    return true;
}

bool UsbPort::Read(void* buf, size_t size, size_t* got) {
    return Transfer(false, buf, size, got);
}

bool UsbPort::Write(const void* buf, size_t size) {
    for (auto p = static_cast<const unsigned char*>(buf); size;) {
        const size_t n = std::min(size, kBuffer);
        std::memcpy(m_buffer, p, n);
        size_t done = 0;
        if (!Transfer(true, m_buffer, n, &done) || done != n) return false;
        p += n;
        size -= n;
    }
    return true;
}

void UsbPort::ControlThread(void* self) {
    static_cast<UsbPort*>(self)->Control();
}

// The requests of the driver of the computer: the speed of the port, which nothing uses, and
// whether a program has it open.
void UsbPort::Control() {
    u8 coding[7] = {0x00, 0xC2, 0x01, 0x00, 0x00, 0x00, 0x08}; // 115200 baud, 8N1
    const auto finished = [](Event* event) {
        const bool ok = R_SUCCEEDED(eventWait(event, 20 * kSlice));
        eventClear(event);
        return ok;
    };
    // Never without a buffer, not even for an empty transfer: libnx flushes the cache of the address
    // it is given whatever the size, and at address 0 that closes NXDock.
    const auto in = [&](size_t size) {
        u32 urb = 0;
        return R_SUCCEEDED(usbDsInterface_CtrlInPostBufferAsync(g_comm, m_control, size, &urb)) && finished(&g_comm->CtrlInCompletionEvent);
    };
    const auto out = [&](size_t size) {
        u32 urb = 0;
        return R_SUCCEEDED(usbDsInterface_CtrlOutPostBufferAsync(g_comm, m_control, size, &urb)) && finished(&g_comm->CtrlOutCompletionEvent);
    };
    while (!m_quit) {
        if (R_FAILED(eventWait(&g_comm->SetupEvent, kSlice))) continue;
        eventClear(&g_comm->SetupEvent);
        usb_control_setup setup = {};
        if (R_FAILED(usbDsInterface_GetSetupPacket(g_comm, &setup, sizeof(setup)))) continue;
        const u16 what = u16(setup.bmRequestType << 8 | setup.bRequest);
        if (!what) continue; // the cable was pulled: no request at all
        // a request ends with an empty transfer the other way of its data. Without it the computer
        // waits half a minute and gives up on the port
        bool ended = false;
        if (what == 0xA121) { // GET_LINE_CODING
            std::memcpy(m_control, coding, sizeof(coding));
            ended = in(std::min<size_t>(setup.wLength, sizeof(coding))) && out(0);
        } else if (what == 0x2120 && setup.wLength == sizeof(coding)) { // SET_LINE_CODING
            if (out(sizeof(coding))) {
                std::memcpy(coding, m_control, sizeof(coding));
                ended = in(0);
            }
        } else if (what == 0x2122) { // SET_CONTROL_LINE_STATE
            ended = in(0);
            const bool closed = !(setup.wValue & 1);
            if (closed && !m_closed) m_closes++;
            m_closed = closed;
        } else if (what == 0x2123) { // SEND_BREAK
            ended = in(0);
        }
        if (!ended) usbDsInterface_StallCtrl(g_comm);
    }
}

} // namespace nxdock::cable
