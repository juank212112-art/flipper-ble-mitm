#pragma once
#include <Arduino.h>
#include "protocol.h"

#define UART_FLIPPER Serial2
#define UART_RX_PIN  16
#define UART_TX_PIN  17
#define UART_BAUD    115200

class UartComm {
public:
    void begin() {
        UART_FLIPPER.begin(UART_BAUD, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);
    }

    bool receive(uint8_t* cmd, uint8_t* payload, uint16_t* payload_len) {
        if (UART_FLIPPER.available() < 4) return false;

        if (UART_FLIPPER.peek() != PROTO_START_BYTE) {
            UART_FLIPPER.read();
            return false;
        }

        uint8_t header[4];
        UART_FLIPPER.readBytes(header, 4);

        *cmd = header[1];
        *payload_len = ((uint16_t)header[2] << 8) | header[3];

        if (*payload_len > PROTO_MAX_PAYLOAD) {
            *payload_len = 0;
            return false;
        }

        if (*payload_len > 0) {
            unsigned long start = millis();
            while (UART_FLIPPER.available() < (int)(*payload_len + 1)) {
                if (millis() - start > 1000) return false;
                delay(1);
            }
            UART_FLIPPER.readBytes(payload, *payload_len);
        }

        uint8_t rx_cs = UART_FLIPPER.read();
        uint8_t calc_cs = header[1] ^ header[2] ^ header[3];
        for (uint16_t i = 0; i < *payload_len; i++) calc_cs ^= payload[i];

        return rx_cs == calc_cs;
    }

    void send(uint8_t cmd, const uint8_t* payload, uint16_t len) {
        uint8_t header[4] = {
            PROTO_START_BYTE,
            cmd,
            (uint8_t)(len >> 8),
            (uint8_t)(len & 0xFF)
        };

        uint8_t cs = cmd ^ header[2] ^ header[3];
        for (uint16_t i = 0; i < len; i++) cs ^= payload[i];

        UART_FLIPPER.write(header, 4);
        if (len > 0 && payload) UART_FLIPPER.write(payload, len);
        UART_FLIPPER.write(cs);
        UART_FLIPPER.flush();
    }

    void sendSimple(uint8_t cmd) {
        send(cmd, nullptr, 0);
    }
};
