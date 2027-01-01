#pragma once
#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_serial.h>
#include "protocol.h"

#define UART_CH      FuriHalSerialIdUsart
#define UART_BAUD    115200

typedef struct {
    FuriHalSerialHandle* serial;
    FuriStreamBuffer* rx_stream;
    uint8_t rx_buf[PROTO_MAX_PAYLOAD + 8];
} UartHelper;

static void uart_rx_callback(
    FuriHalSerialHandle* handle,
    FuriHalSerialRxEvent event,
    void* context) {
    UNUSED(handle);
    UartHelper* helper = context;
    if(event == FuriHalSerialRxEventData) {
        uint8_t byte = furi_hal_serial_async_rx(helper->serial);
        furi_stream_buffer_send(helper->rx_stream, &byte, 1, 0);
    }
}

static UartHelper* uart_helper_alloc(void) {
    UartHelper* helper = malloc(sizeof(UartHelper));
    helper->rx_stream = furi_stream_buffer_alloc(1024, 1);
    helper->serial = furi_hal_serial_control_acquire(UART_CH);
    furi_hal_serial_init(helper->serial, UART_BAUD);
    furi_hal_serial_async_rx_start(helper->serial, uart_rx_callback, helper, false);
    return helper;
}

static void uart_helper_free(UartHelper* helper) {
    furi_hal_serial_async_rx_stop(helper->serial);
    furi_hal_serial_deinit(helper->serial);
    furi_hal_serial_control_release(helper->serial);
    furi_stream_buffer_free(helper->rx_stream);
    free(helper);
}

static void uart_send_cmd(UartHelper* helper, uint8_t cmd, const uint8_t* payload, uint16_t len) {
    uint8_t header[4] = {
        PROTO_START_BYTE,
        cmd,
        (uint8_t)(len >> 8),
        (uint8_t)(len & 0xFF)
    };

    uint8_t cs = cmd ^ header[2] ^ header[3];
    for(uint16_t i = 0; i < len; i++) cs ^= payload[i];

    furi_hal_serial_tx(helper->serial, header, 4);
    if(len > 0 && payload) {
        furi_hal_serial_tx(helper->serial, payload, len);
    }
    furi_hal_serial_tx(helper->serial, &cs, 1);
}

static void uart_send_simple(UartHelper* helper, uint8_t cmd) {
    uart_send_cmd(helper, cmd, NULL, 0);
}

static bool uart_receive(UartHelper* helper, uint8_t* cmd, uint8_t* payload, uint16_t* len, uint32_t timeout_ms) {
    uint8_t header[4];
    size_t received = 0;

    // Read header
    for(int i = 0; i < 4; i++) {
        size_t got = furi_stream_buffer_receive(helper->rx_stream, &header[i], 1, timeout_ms);
        if(got == 0) return false;
        if(i == 0 && header[0] != PROTO_START_BYTE) {
            i = -1;
            continue;
        }
    }

    *cmd = header[1];
    *len = ((uint16_t)header[2] << 8) | header[3];

    if(*len > PROTO_MAX_PAYLOAD) {
        *len = 0;
        return false;
    }

    if(*len > 0) {
        received = furi_stream_buffer_receive(helper->rx_stream, payload, *len, timeout_ms);
        if(received != *len) return false;
    }

    uint8_t rx_cs;
    if(furi_stream_buffer_receive(helper->rx_stream, &rx_cs, 1, timeout_ms) == 0) return false;

    uint8_t calc_cs = header[1] ^ header[2] ^ header[3];
    for(uint16_t i = 0; i < *len; i++) calc_cs ^= payload[i];

    return rx_cs == calc_cs;
}
