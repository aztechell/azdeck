# AzDeck Firmware Guide

[Русская версия](./README.md)

This repository contains firmware guides and ESP examples for the
[AzDeck](https://play.google.com/store/apps/details?id=com.aztechell.azdeck)
Android app (JSON over WebSocket, BLE, Classic Bluetooth SPP, and Pybricks).

Related repositories:

- App: [AzDeck on Google Play](https://play.google.com/store/apps/details?id=com.aztechell.azdeck)
- Arduino library: [`azdeck-lib`](https://github.com/aztechell/azdeck-lib)
- Pybricks library: [`azdeck-pybricks`](https://github.com/aztechell/azdeck-pybricks)

## Start Here

1. Read the [protocol specification](./PROTOCOL.md) for transports, JSON
   commands, telemetry, and device settings.
2. Upload the compact JSON reference
   [`esp32_websocket_minimal`](./firmware/esp32_websocket_minimal).
3. Move to a specialized example only after basic communication works.
4. Prefer [`azdeck-lib`](https://github.com/aztechell/azdeck-lib) when you want a
   small Arduino API instead of copying a full sketch.

## Choose a Firmware

| Firmware | Board | Connection | Purpose |
|---|---|---|---|
| [`esp32_websocket_minimal`](./firmware/esp32_websocket_minimal) | ESP32 | WebSocket | Minimal JSON example: controls, telemetry, ping/pong, and fail-safe |
| [`esp32_mecanum_websocket`](./firmware/esp32_mecanum_websocket) | ESP32 | WebSocket | Full specialized example: four mecanum motors, two servos, and a firmware-hosted settings page |
| [`esp32_cam_websocket_test`](./firmware/esp32_cam_websocket_test) | ESP32-CAM | WebSocket | Command, telemetry, and onboard flash LED test |
| [`esp8266_websocket_test`](./firmware/esp8266_websocket_test) | ESP8266 | WebSocket | Simple command and telemetry test |
| [`esp32_ble_azdeck_test`](./firmware/esp32_ble_azdeck_test) | ESP32 | BLE | BLE command and telemetry notification test |
| [`esp32_classic_bt_test`](./firmware/esp32_classic_bt_test) | ESP32 | Bluetooth SPP | Classic Bluetooth JSON/line test |

For LEGO hubs with Pybricks firmware, use
[`azdeck-pybricks`](https://github.com/aztechell/azdeck-pybricks) instead of
these ESP sketches.

Additional documentation:

- [complete protocol specification](./PROTOCOL.md);
- [спецификация протокола на русском](./PROTOCOL.ru.md);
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

`Preferences` and `WebServer`, used by the mecanum firmware, are included with
the ESP32 board package.

## WebSocket

The WebSocket firmware uses these defaults:

```text
Wi-Fi:       AzDeck-Test
Password:    azdeck123
WebSocket:   ws://192.168.4.1:81
Settings:    http://192.168.4.1/settings   (mecanum example)
```

Connection procedure:

1. Upload the sketch to the board.
2. Connect the Android device to the `AzDeck-Test` network.
3. Select the `WebSocket` transport in the AzDeck profile.
4. Enter `ws://192.168.4.1:81`.
5. Connect to the controller.

AzDeck uses **JSON** command snapshots. Compatible sketches may still accept a
simple `KEY:value` line for Serial debugging; that is not an app profile option.

When the firmware serves `HEAD /settings` with `X-AzDeck-Settings: 1`, the app
enables the Settings button and opens the page in Custom Tabs. See the
[protocol](./PROTOCOL.md#7-device-settings-websocket).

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

The SPP firmware sends newline-delimited UTF-8 packets.

## Pybricks

AzDeck can talk to Pybricks hubs over BLE. Save a program that uses
[`azdeck.py`](https://github.com/aztechell/azdeck-pybricks), stop Pybricks Code,
then Connect from AzDeck so the hub program starts. Channel names in the app
profile must match the Python program (`x1`, `y1`, `b1`, … by default).

## Protocol in One Minute

Channel names in the profile must match the keys handled by firmware. They are
case-sensitive. Default short names in new AzDeck layouts include `b1`, `x1` /
`y1`, `u1`/`r1`/`d1`/`l1`, and `sp1`. Custom names are fine:

```json
{"x1":0.75,"y1":-0.25,"b1":1}
```

The controller can return telemetry as a separate message:

```json
{"type":"telemetry","battery":87,"speed":42}
```

AzDeck sends WebSocket commands as binary frames. See the
[protocol specification](./PROTOCOL.md) for framing, timing, ping/pong, and
device settings.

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
