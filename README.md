# Heltec CubeCell HTCC-AB02S LoRa + LoRaWAN + CAN Bus Gateway

This project adds support for the Heltec CubeCell HTCC-AB02S to:

- send and receive data using peer-to-peer LoRa
- automatically revert to LoRaWAN when the device moves farther than 1 km from its home location or LoRa communication fails
- query a CAN bus for all connected devices and collect their state
- forward CAN device state over LoRa/LoRaWAN on demand

## Key Features

- **Home location assignment** during setup, stored in flash
- **Distance-based mode switching** using Haversine distance from home
- **Direct LoRa** for nearby devices with low latency
- **LoRaWAN fallback** when >1 km from home or when peer-to-peer LoRa fails
- **CAN bus polling and state aggregation** for distributed devices
- **Low-cost CAN hardware** using `MCP2515 + TJA1050`

## Hardware Selection

### Required hardware

- Heltec CubeCell HTCC-AB02S
- MCP2515 CAN Bus Module with TJA1050 transceiver
- CAN bus wiring and termination resistors (120 Ω)

### Why MCP2515 + TJA1050?

- Low cost and widely available
- 3.3 V compatible with CubeCell
- SPI interface works well in parallel with the onboard SX1262 LoRa radio
- Many Arduino libraries available for quick integration

## Wiring

### CAN module to CubeCell

- `VCC` → `3V3`
- `GND` → `GND`
- `CS`  → `GPIO5` (or any free SPI CS pin)
- `INT` → `GPIO26` (interrupt pin)
- `SCK` → `SPI SCK`
- `MISO` → `SPI MISO`
- `MOSI` → `SPI MOSI`

> If the CubeCell already uses SPI for LoRa, share `SCK`, `MISO`, and `MOSI` while keeping separate chip select lines.

### LoRa / LoRaWAN

The onboard SX1262 radio is used for both direct LoRa and LoRaWAN.

## Software Architecture

1. **Home location setup**: assigned during initial setup via serial commands and stored in `Preferences`.
2. **Distance check**: current location is compared with home location using the Haversine formula.
3. **LoRa send strategy**:
   - use direct LoRa when the node is within 1 km and peer-to-peer link is healthy
   - switch to LoRaWAN when >1 km from home or direct LoRa fails repeatedly
4. **CAN bus scan**: broadcast a state query on the CAN bus, collect replies, and summarize the device state.
5. **On-demand LoRa forwarding**: transmit CAN state messages over LoRa or LoRaWAN.

## Build and Library Requirements

- Arduino IDE or PlatformIO
- `LoRa` library
- `MCP_CAN_lib`
- `Preferences` (built in ESP32 Arduino)
- `MCCI LoRaWAN LMIC` or equivalent LoRaWAN library

## Usage

### Serial commands

- `SET_HOME lat lon` — assign home location
- `SHOW_HOME` — print saved home coordinates
- `TEST_DIRECT` — send a direct LoRa ping
- `TEST_CAN` — query CAN bus devices and print state
- `SEND_STATE` — forward current CAN state via LoRa/LoRaWAN
- `SET_LORAWAN` — switch to LoRaWAN mode manually

### Behavior

- The device will attempt direct LoRa communication first.
- If direct LoRa fails or the device is >1 km from home, it falls back to LoRaWAN.
- CAN bus state is discovered on demand and then transmitted.

## Files

- `HTCCAB02S_LoRa_LoRaWAN_CAN.ino` — main sketch implementing the gateway logic
