#pragma once
#include <stdint.h>
#include <stdbool.h>

#define PROTO_START_BYTE   0xAA
#define PROTO_MAX_PAYLOAD  512

// Commands: Flipper -> ESP32
#define CMD_PING           0x01
#define CMD_SCAN_START     0x10
#define CMD_SCAN_STOP      0x11
#define CMD_TARGET_SELECT  0x12
#define CMD_MITM_START     0x20
#define CMD_MITM_STOP      0x21
#define CMD_GET_STATUS     0x30

// Responses: ESP32 -> Flipper
#define RSP_PONG           0x81
#define RSP_SCAN_RESULT    0x90
#define RSP_SCAN_DONE      0x91
#define RSP_MITM_DATA      0xA0
#define RSP_MITM_STARTED   0xA1
#define RSP_MITM_STOPPED   0xA2
#define RSP_MITM_ERROR     0xA3
#define RSP_STATUS         0xB0
#define RSP_ERROR          0xFF

typedef struct {
    uint8_t addr[6];
    int8_t rssi;
    uint8_t addr_type;
    uint8_t name_len;
    char name[32];
    uint8_t svc_uuid_count;
    uint16_t svc_uuids[8];
} ScanResult;

typedef struct {
    uint8_t direction;
    uint16_t handle;
    uint16_t data_len;
    uint8_t data[256];
} MitmData;
