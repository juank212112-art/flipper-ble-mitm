#include <Arduino.h>
#include "protocol.h"
#include "uart_comm.h"
#include "ble_mitm.h"

UartComm uart;
BleMitm mitm;

uint8_t rx_buf[PROTO_MAX_PAYLOAD];
uint8_t rx_cmd;
uint16_t rx_len;

void setup() {
    Serial.begin(115200);
    Serial.println("[*] BLE MITM Proxy starting...");
    uart.begin();
    mitm.begin(&uart);
    Serial.println("[*] Ready. Waiting for Flipper Zero commands.");
}

void loop() {
    if (!uart.receive(&rx_cmd, rx_buf, &rx_len)) {
        delay(10);
        return;
    }

    switch (rx_cmd) {
        case CMD_PING:
            Serial.println("[*] Ping received");
            uart.sendSimple(RSP_PONG);
            break;

        case CMD_SCAN_START: {
            uint16_t duration = 10;
            if (rx_len >= 2) {
                duration = (rx_buf[0] << 8) | rx_buf[1];
            }
            Serial.printf("[*] Scanning for %d seconds...\n", duration);
            mitm.startScan(duration);
            break;
        }

        case CMD_SCAN_STOP:
            NimBLEDevice::getScan()->stop();
            break;

        case CMD_TARGET_SELECT:
            // Just an ack — actual MITM starts with CMD_MITM_START
            break;

        case CMD_MITM_START: {
            if (rx_len < 1) {
                uart.sendSimple(RSP_MITM_ERROR);
                break;
            }
            int idx = rx_buf[0];
            Serial.printf("[*] Starting MITM on target %d\n", idx);
            mitm.startMitm(idx);
            break;
        }

        case CMD_MITM_STOP:
            Serial.println("[*] Stopping MITM");
            mitm.stopMitm();
            break;

        case CMD_GET_STATUS: {
            uint8_t status = mitm.mitm_active ? 1 : 0;
            uart.send(RSP_STATUS, &status, 1);
            break;
        }

        default:
            Serial.printf("[!] Unknown command: 0x%02X\n", rx_cmd);
            uart.sendSimple(RSP_ERROR);
            break;
    }
}
