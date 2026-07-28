# AzDeck Arduino/ESP Firmware Guide

[Русская версия](./ARDUINO_ESP_GUIDE.ru.md)

This guide is for writing Arduino/ESP firmware that works cleanly with AzDeck.

It is not a general Arduino course. It shows the patterns already used in this repo so you can build a new sketch without fighting the app protocol.

## What This Guide Is For

Use this guide when you want to:

- write a new ESP32 or ESP8266 sketch that AzDeck can control
- add telemetry or runtime settings support
- understand how the existing sketches are structured
- copy the right starting point instead of beginning from zero

If you only need board-specific flashing steps, use the README inside that sketch folder. This guide is the shared playbook.

## Toolchain And Libraries

Primary workflow:

- Arduino IDE
- ESP32 board package: `esp32` by `Espressif Systems`
- ESP8266 board package: `esp8266` by `ESP8266 Community`

Libraries used in this repo:

- `WebSockets` by `Markus Sattler`
- `ArduinoJson` by `Benoit Blanchon`
- `ESP32Servo` by `Kevin Harrington, John K. Bennett` for ESP32 servo work
- `Preferences` for ESP32 persistent settings, built into the ESP32 core

Notes:

- Some older docs call the WebSockets library `arduinoWebSockets`. In Arduino IDE Library Manager, install the `WebSockets` package by `Markus Sattler`.
- ESP8266 sketches in this repo do not use `ESP32Servo` or `Preferences`.

## How AzDeck Talks To Firmware

Common network defaults used by the current sketches:

- AP SSID: `AzDeck-Test`
- Password: `azdeck123`
- WebSocket URL: `ws://192.168.4.1:81`

AzDeck sends control data over WebSocket.

The important rule is simple:

`channel name in the app == key name in the firmware`

That means you can choose names that fit your robot, for example:

- `LED`
- `SPEED`
- `TURN`
- `GAS`
- `SERVO_ANGLE`
- `ARM_UP`

What matters is that the AzDeck profile sends those keys and your firmware reads those same keys.

### Runtime Settings Messages

If your firmware supports the runtime settings panel in AzDeck, it should handle these JSON messages from the app:

```json
{"type":"settings_get"}
{"type":"settings_patch","settings":{...}}
{"type":"pins_apply","motors":{...},"servos":{...}}
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Expected board responses:

```json
{"type":"settings_state","settings":{...}}
{"type":"action_result","name":"...","ok":true}
{"type":"telemetry", ...}
```

If you do not send `settings_state`, the AzDeck runtime settings panel will stay stuck waiting for device state.

## Recommended Sketch Structure

The current repo sketches follow a structure like this:

1. Includes
2. Constants
3. Config structs
4. Runtime state structs
5. Global service objects
6. Small helper functions
7. JSON builders/parsers
8. Hardware apply functions
9. Transport event handlers
10. `setup()`
11. `loop()`

That shape works well for Arduino code because it keeps the hot loop simple and pushes complexity into testable helper functions.

Recommended sections:

- `const` values for SSID, password, ports, timeouts, allowed pins
- structs for persistent settings and current drive state
- one place that builds outbound JSON
- one place that parses inbound commands
- one place that applies motor outputs
- one place that applies servo state
- one place that handles WebSocket events
- `setup()` only for init and boot logging
- `loop()` only for servicing sockets, telemetry cadence, and timeout safety

## Hardware Patterns Used In This Repo

### PWM Motors

For ESP32, the current mecanum sketch uses LEDC channels for motor PWM. The pattern is:

- assign each output pin a PWM channel
- configure channels during startup
- convert logical motor power to PWM duty
- clamp values before writing
- force all outputs off on command timeout

Keep motor write logic separate from command parsing. Parse first, mix next, then apply outputs.

### Servos

Use `ESP32Servo` on ESP32 when you need real servo outputs.

Recommended pattern:

- keep servo config and current angle in a `ServoConfig` struct
- clamp every requested angle to `minAngle` and `maxAngle`
- store `homeAngle` and `stepDegrees`
- for button-based servo control, trigger movement on rising edge instead of raw pressed state

That last point matters. If you move a servo every loop while a button is held, it will jump too fast.

### Persistent Settings

The current ESP32 mecanum sketch stores runtime settings with `Preferences`.

Good pattern:

- create `defaults()`
- load saved values over the defaults
- validate before applying new settings
- save only after successful validation
- emit a fresh `settings_state` after successful change

### GPIO Validation

Do not trust pin values from the app.

Validate:

- pin is in an allowed output-safe list
- pin is not duplicated
- pin is not an input-only or flash-sensitive GPIO
- motor and servo pins do not collide

Reject invalid assignments and return a structured `action_result` error.

## How To Add A New Robot Sketch

Best workflow:

1. Pick the closest existing sketch.
2. Copy that folder as the base.
3. Rename the folder, `.ino`, and top-level constants.
4. Keep the WebSocket server and telemetry loop working first.
5. Add your control mapping.
6. Add hardware output code.
7. Add settings support only after basic control works.

Choose a starting point like this:

- `esp32_mecanum_websocket`: use when you need motors, servos, persistent settings, pin remap, or the runtime settings sheet
- `esp32_cam_websocket_test`: use when you need a simple ESP32 WebSocket target with very light hardware behavior
- `esp8266_websocket_test`: use when the board is ESP8266 and you only need simple command/telemetry testing

When cloning a sketch, change these early:

- AP credentials if needed
- WebSocket port if needed
- command key names
- telemetry fields
- pin constants and allowed pin policy
- timeout behavior

## Debugging Workflow

Use this order:

1. Boot log over Serial Monitor
2. Wi-Fi/AP startup confirmation
3. WebSocket client connect event
4. Raw packet logging
5. Parsed command state
6. Applied hardware output
7. Telemetry output back to AzDeck

Recommended Serial Monitor checks:

- board booted and did not crash-loop
- AP IP is correct
- WebSocket server started
- incoming packets are visible
- JSON parse errors are printed
- pin validation errors are printed
- timeout shutdown path is visible when commands stop

If the app connects but settings stay on loading, the usual cause is that the board does not reply with `settings_state`.

## Common Mistakes

- Using unsafe GPIOs without validation
- Reusing the same GPIO twice
- Doing heavy work or long `delay()` calls inside `loop()`
- Parsing commands and directly writing hardware in the same giant block
- Forgetting command timeout safety
- Sending telemetry too fast and flooding the link
- Mismatching AzDeck command names and firmware parser names
- Supporting `settings_get` but forgetting to send `settings_state`
- Moving servos every loop instead of on button edge
- Storing settings without reloading or reapplying them cleanly

## Minimal AzDeck-Compatible Template

This is a stripped starter outline, not a full sketch:

```cpp
#include <ArduinoJson.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

const char kApSsid[] = "AzDeck-Test";
const char kApPassword[] = "azdeck123";
const uint16_t kWebSocketPort = 81;

struct RuntimeState {
  float x = 0.0f;
  float y = 0.0f;
  unsigned long lastCommandMs = 0;
};

WebSocketsServer webSocket(kWebSocketPort);
RuntimeState state;

String buildTelemetryJson() {
  DynamicJsonDocument document(128);
  document["type"] = "telemetry";
  document["x"] = state.x;
  document["y"] = state.y;
  String output;
  serializeJson(document, output);
  return output;
}

void applyCommandKey(const String& key, float value) {
  if (key.equalsIgnoreCase("TURN")) {
    state.x = value;
  } else if (key.equalsIgnoreCase("GAS")) {
    state.y = value;
  }
  state.lastCommandMs = millis();
}

void handleTextPacket(const String& packet) {
  // Parse packet here, update state, then apply hardware outputs.
}

void handleWebSocketEvent(uint8_t clientId, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    String telemetry = buildTelemetryJson();
    webSocket.sendTXT(clientId, telemetry);
    return;
  }

  if (type == WStype_TEXT) {
    String packet = String(reinterpret_cast<char*>(payload)).substring(0, length);
    handleTextPacket(packet);
  }
}

void setup() {
  Serial.begin(115200);
  WiFi.softAP(kApSsid, kApPassword);
  webSocket.begin();
  webSocket.onEvent(handleWebSocketEvent);
}

void loop() {
  webSocket.loop();

  // Enforce timeout safety here.
  // Broadcast telemetry at a controlled interval here.
}
```

Use this as the skeleton only. For anything more advanced, copy one of the real sketches from this repo.

## Which Existing Sketch To Copy

### `esp32_mecanum_websocket`

Use this when you need:

- four DC motors
- two servos
- live settings from the app
- persistent settings with `Preferences`
- motor and servo pin remapping
- test actions and structured settings responses

### `esp32_cam_websocket_test`

Use this when you need:

- an ESP32 WebSocket test target
- simple incoming command parsing
- telemetry echo back to the app
- minimal visible feedback like LED toggling

### `esp8266_websocket_test`

Use this when you need:

- an ESP8266 board
- simple AzDeck command testing
- lightweight telemetry without ESP32-only features

## Practical Rule

If you are not sure where to start:

- start from `esp32_mecanum_websocket` for real robot work
- start from `esp32_cam_websocket_test` or `esp8266_websocket_test` for quick transport/protocol tests

Copy the closest sketch, keep the transport working, then change hardware behavior in small steps.

## Android Bluetooth Test Sketches

### `esp32_ble_azdeck_test`

Use this when you need:

- Android BLE testing with the in-app BLE picker
- one writable BLE characteristic for commands
- one notify BLE characteristic for telemetry
- simple AzDeck plain-text or JSON command parsing

Defaults:

- device name: `AzDeck BLE`
- service UUID: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- write UUID: `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
- notify UUID: `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`

Recommended app setup:

- transport: `BLE`
- pick the `AzDeck BLE` device in the editor
- choose the matching service and characteristics in the GATT picker
- serializer: `Plain Text` or `JSON`

### `esp32_classic_bt_test`

Use this when you need:

- Android Classic Bluetooth / SPP testing
- a paired-device flow in the app
- newline-delimited UTF-8 command packets
- simple JSON telemetry echo back to AzDeck

Defaults:

- device name: `AzDeck Classic`
- SPP UUID: `00001101-0000-1000-8000-00805F9B34FB`

Recommended app setup:

- pair `AzDeck Classic` in Android first
- transport: `SPP`
- use `Pick Bluetooth Device` in the editor
- keep the default SPP UUID
- serializer: `Plain Text` or `JSON`
