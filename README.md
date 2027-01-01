# BLE MITM Testing Tool

Flipper Zero + ESP32-WROOM-32U application for authorized BLE (Bluetooth Low Energy) Man-in-the-Middle testing. Compatible with **Unleashed firmware**.

> **WARNING:** This tool is intended for authorized penetration testing and security research only. Unauthorized interception of Bluetooth communications is illegal. Always obtain proper authorization before testing.

## Architecture

```
┌─────────────┐    UART/GPIO    ┌──────────────┐
│ Flipper Zero │◄──────────────►│  ESP32-WROOM  │
│  (UI/Control)│   TX/RX 115200 │  (BLE Proxy)  │
└─────────────┘                 └──────────────┘
                                  │          │
                           BLE Client   BLE Server
                              │              │
                        ┌──────────┐   ┌──────────┐
                        │  Target  │   │  Victim  │
                        │  Device  │   │  Client  │
                        └──────────┘   └──────────┘
```

The ESP32 acts as a transparent BLE proxy:
1. Connects to the target device as a **client**
2. Clones the target's services and advertises as a **server**
3. Relays all GATT read/write/notify operations between both sides
4. Logs all intercepted data to the Flipper Zero display

## Hardware Setup

### GPIO Wiring

| Flipper Zero | ESP32-WROOM-32U |
|-------------|-----------------|
| Pin 13 (TX) | GPIO 16 (RX)   |
| Pin 14 (RX) | GPIO 17 (TX)   |
| 3.3V        | 3.3V           |
| GND         | GND            |

### Requirements
- Flipper Zero with **Unleashed firmware**
- ESP32-WROOM-32U with external antenna
- 4x Dupont jumper wires

## Building

### ESP32 Firmware

Requires [PlatformIO](https://platformio.org/):

```bash
cd esp32_firmware
pio run
pio run --target upload
```

### Flipper Zero App

Copy `flipper_app/` into your Unleashed firmware source under `applications_user/ble_mitm/`, then build:

```bash
cd flipperzero-firmware
./fbt fap_ble_mitm
```

Or compile with [ufbt](https://github.com/flipperdevices/flipperzero-ufbt):

```bash
cd flipper_app
ufbt build
ufbt install
```

## Usage

1. Flash the ESP32 firmware
2. Wire ESP32 to Flipper Zero GPIO (see table above)
3. Install the FAP on Flipper Zero
4. Open **GPIO → BLE MITM** on the Flipper
5. **Scan BLE Devices** — discovers nearby BLE peripherals
6. Select a target from the list to start MITM
7. The ESP32 clones the target and waits for a victim client
8. All relayed GATT traffic is shown in the log view
9. **Stop MITM** when done

### Log Format

```
[C->S] h:0x0012 len:4 01020304     ← Client write to server
[S->C] h:0x0015 len:8 AABB...      ← Server notification to client
```

- `C->S`: Data from the victim client to the real target (via proxy)
- `S->C`: Data from the real target forwarded to the victim client
- `h`: GATT characteristic handle
- `len`: Payload length in bytes

## Protocol

The Flipper and ESP32 communicate over UART at 115200 baud using a custom binary protocol:

```
[0xAA][CMD][LEN_H][LEN_L][PAYLOAD...][XOR_CHECKSUM]
```

See `protocol.h` for the full command/response definitions.

## Limitations

- BLE 4.2 only (ESP32 hardware constraint)
- Maximum 2 simultaneous BLE connections
- Does not handle bonded/encrypted BLE connections
- Service cloning happens at connection time — dynamic service changes are not tracked

## Legal Disclaimer

This tool is provided for educational and authorized security testing purposes only. The authors are not responsible for any misuse. Unauthorized interception of communications may violate local, state, and federal laws. Always obtain explicit written authorization before performing any security testing.

## License

MIT
