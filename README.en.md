# AzDeck Firmware Guide

[Русская версия](./README.md)

This repository contains a firmware guide for connecting ESP32 and ESP8266 boards to the AzDeck app.

The AzDeck application source code is not published and is not part of this repository.

## Choose a Firmware

| Firmware | Board | Connection | Purpose |
|---|---|---|---|
| [`esp32_mecanum_websocket`](./firmware/esp32_mecanum_websocket) | ESP32 | WebSocket | Four mecanum motors, two servos, telemetry, and pin configuration |
| [`esp32_cam_websocket_test`](./firmware/esp32_cam_websocket_test) | ESP32-CAM | WebSocket | Command, telemetry, and onboard flash LED test |
| [`esp8266_websocket_test`](./firmware/esp8266_websocket_test) | ESP8266 | WebSocket | Simple command and telemetry test |
| [`esp32_ble_azdeck_test`](./firmware/esp32_ble_azdeck_test) | ESP32 | BLE | BLE command and telemetry notification test |
| [`esp32_classic_bt_test`](./firmware/esp32_classic_bt_test) | ESP32 | Bluetooth SPP | Classic Bluetooth text-packet test |

Additional documentation:

- [detailed English guide](./firmware/ARDUINO_ESP_GUIDE.md);
- [detailed Russian guide](./firmware/ARDUINO_ESP_GUIDE.ru.md).

## Arduino IDE Setup

1. Install [Arduino IDE](https://www.arduino.cc/en/software).
2. Install the appropriate package through Boards Manager:
   - `esp32` by Espressif Systems for ESP32 boards;
   - `esp8266` by ESP8266 Community for ESP8266 boards.
3. Install the libraries required by the selected sketch through Library Manager:
   - `WebSockets` by Markus Sattler;
   - `ArduinoJson` by Benoit Blanchon;
   - `ESP32Servo` for the mecanum firmware with servo outputs.
4. Open the `.ino` file from the selected firmware directory.
5. Select the board and serial port.
6. Upload the sketch.

`Preferences`, used by the mecanum firmware for persistent settings, is included with the ESP32 board package.

## WebSocket

The `esp32_mecanum_websocket`, `esp32_cam_websocket_test`, and `esp8266_websocket_test` firmware uses these defaults:

```text
Wi-Fi:       AzDeck-Test
Password:    azdeck123
WebSocket:   ws://192.168.4.1:81
```

Connection procedure:

1. Upload the sketch to the board.
2. Connect the Android device to the `AzDeck-Test` network.
3. Select the `WebSocket` transport in the AzDeck profile.
4. Enter `ws://192.168.4.1:81`.
5. Select the `Plain Text` or `JSON` serializer.
6. Connect to the controller.

Board-specific wiring and upload instructions are provided in the README inside each firmware directory.

## BLE

The [`esp32_ble_azdeck_test`](./firmware/esp32_ble_azdeck_test) sketch advertises as `AzDeck BLE`.

```text
Service: 6E400001-B5A3-F393-E0A9-E50E24DCCA9E
Write:   6E400002-B5A3-F393-E0A9-E50E24DCCA9E
Notify:  6E400003-B5A3-F393-E0A9-E50E24DCCA9E
```

In the AzDeck profile:

1. Select the `BLE` transport.
2. Select the `AzDeck BLE` device.
3. Select the Write and Notify GATT characteristics shown above.
4. Use the `Plain Text` or `JSON` serializer.

## Classic Bluetooth / SPP

The [`esp32_classic_bt_test`](./firmware/esp32_classic_bt_test) sketch advertises as `AzDeck Classic`.

Standard SPP UUID:

```text
00001101-0000-1000-8000-00805F9B34FB
```

Connection procedure:

1. Pair with `AzDeck Classic` in Android settings.
2. Select the `SPP` transport in the AzDeck profile.
3. Select the paired device.
4. Keep the standard SPP UUID.
5. Use the `Plain Text` or `JSON` serializer.

The SPP firmware sends newline-delimited UTF-8 packets.

## Control Channels

The channel name in the AzDeck profile must match the key handled by the firmware:

```text
AzDeck channel name = firmware key
```

For example, the `THROTTLE`, `STEER`, and `GRIP` channels can be sent as Plain Text:

```text
THROTTLE:0.75 STEER:-0.25 GRIP:1
```

or JSON:

```json
{"THROTTLE":0.75,"STEER":-0.25,"GRIP":1}
```

The WebSocket test firmware supports:

| Channel | Range | Purpose |
|---|---:|---|
| `THROTTLE` | `-1.0 … 1.0` | forward and reverse movement |
| `STEER` | `-1.0 … 1.0` | steering |
| `LIMIT` | `0 … 255` | output limit |
| `GRIP` | `0` or `1` | test digital output |

Custom firmware can use any channel names as long as they match the profile configuration.

## Telemetry

The controller can send JSON telemetry back to AzDeck:

```json
{"type":"telemetry","battery":87,"speed":42}
```

The test firmware sends status after connection, after receiving a command, and periodically while running.

## Mecanum Firmware Settings

The [`esp32_mecanum_websocket`](./firmware/esp32_mecanum_websocket) firmware supports these service messages:

```json
{"type":"settings_get"}
{"type":"settings_patch","settings":{}}
{"type":"pins_apply","motors":{},"servos":{}}
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Controller responses:

- `settings_state` — current settings state;
- `action_result` — action result;
- `telemetry` — telemetry data.

The firmware stores settings with `Preferences`, validates GPIO assignments, and rejects duplicate pins.

## Safety

- Verify incoming commands in Serial Monitor before connecting motors.
- Disconnect the motor power stage while flashing firmware.
- Check pin assignments, logic voltage, and common ground.
- Do not power motors or high-current servos directly from an ESP board.
- Use a separate power supply rated for the load.
- Always stop motors after a communication timeout.
- Validate GPIO safety and prevent duplicate assignments before applying settings.
- Add a physical emergency stop for dangerous or high-power mechanisms.

These examples are intended for development and testing. Before using them on a real robot, adapt the pinout, power limits, and safety mechanisms to the specific hardware.
