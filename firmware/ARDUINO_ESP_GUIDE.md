# Building AzDeck firmware with Arduino/ESP

[Русская версия](./ARDUINO_ESP_GUIDE.ru.md)

This guide is about organizing and adapting controller firmware. The exact
bytes exchanged with the app are defined in the
[AzDeck wire protocol](../PROTOCOL.md). Start with that document instead of
copying a large robot sketch.

## Toolchain

- Arduino IDE 2.x
- ESP32 board package by Espressif Systems, or ESP8266 by ESP8266 Community
- `WebSockets` by Markus Sattler for WebSocket targets
- `ArduinoJson` by Benoit Blanchon for JSON parsing
- `ESP32Servo` when an ESP32 project drives servos
- `Preferences` from the ESP32 core for persistent settings

Install only the libraries required by the sketch you choose.

## Choose a starting point

| Target | Use it for |
|---|---|
| [`esp32_websocket_minimal`](./esp32_websocket_minimal) | First connection, JSON controls, telemetry, ping/pong, and fail-safe |
| [`esp32_cam_websocket_test`](./esp32_cam_websocket_test) | ESP32-CAM command and flash LED testing |
| [`esp8266_websocket_test`](./esp8266_websocket_test) | Lightweight ESP8266 command/telemetry testing |
| [`esp32_ble_azdeck_test`](./esp32_ble_azdeck_test) | BLE Write + Notify testing from Android |
| [`esp32_classic_bt_test`](./esp32_classic_bt_test) | Bluetooth SPP line-oriented testing |
| [`esp32_mecanum_websocket`](./esp32_mecanum_websocket) | Complete mecanum hardware plus firmware-hosted `/settings` page |

The mecanum sketch is a specialized full application, not a minimal protocol
example. For LEGO Pybricks hubs see
[`azdeck-pybricks`](https://github.com/aztechell/azdeck-pybricks). Prefer
[`azdeck-lib`](https://github.com/aztechell/azdeck-lib) when you want a small
Arduino API.

## Define the channel contract first

Before writing hardware code, make a small table:

| App control | Channel name | Value/range | Firmware action |
|---|---|---|---|
| Left joystick Y | `y1` | `-1.0..1.0` | Forward/reverse request |
| Left joystick X | `x1` | `-1.0..1.0` | Steering request |
| Button | `b1` | `0` or `1` | Open/close gripper |

The profile channel name and firmware key must match. These names are your robot
interface; they are not imposed by AzDeck. Default short names in new layouts
include `b1`, `x1`/`y1`, `u1`/`r1`/`d1`/`l1`, and `sp1`.

## Recommended sketch structure

Keep transport, protocol, and hardware responsibilities separate:

1. `setup()` configures safe outputs, networking, and callbacks.
2. The transport callback copies one bounded message and validates it.
3. The JSON handler updates only recognized command state.
4. `loop()` services sockets, applies outputs, enforces command timeout, and
   sends telemetry at a controlled interval.

Do not drive motors, wait with long `delay()` calls, or write flash from a
network callback. A callback should finish quickly.

## Adapting the minimal example

1. Flash `esp32_websocket_minimal` unchanged and verify packets in Serial
   Monitor.
2. Create matching `x1`, `y1`, and `b1` (or your own) channel names in AzDeck.
3. Replace the comment in `applyOutputs()` with your motor-driver functions.
4. Clamp every incoming value again in firmware.
5. Set all outputs to a safe state in `safeStop()`.
6. Test timeout and disconnect behavior before powering the drivetrain.
7. Add only the telemetry fields needed for diagnosis.

The minimal sketch intentionally does not implement a settings page. When the
app Settings button should light up, serve `HEAD`/`GET /settings` with
`X-AzDeck-Settings: 1` (see the protocol and the mecanum example, or
`azdeck-lib` `settings()`).

## Hardware patterns

### Motors and PWM

- Keep direction/mixing logic independent from packet parsing.
- Normalize drive values before converting them to PWM duty.
- Apply deadzone, output limits, and a minimum useful PWM deliberately.
- Stop all channels on boot, disconnect, invalid input, and command timeout.
- Account for ESP32 Arduino core 2.x/3.x LEDC API differences when copying PWM
  code between projects.

### Servos

- Clamp minimum, maximum, home, and current angles.
- Treat step buttons as edges if one press should cause one movement.
- Power high-current servos separately from the ESP board and share ground.

### Persistent settings

Load defaults first, then replace them with validated stored values. Save only
after a complete update passes validation. Avoid flash writes for high-rate
control packets.

### GPIO validation

Maintain an allow-list for the exact board. Reject input-only, boot-sensitive,
flash-connected, duplicated, or otherwise unsafe pins before detaching existing
outputs. Apply a new mapping atomically so a failed update leaves the old mapping
usable.

## Debugging workflow

1. Keep motors and the high-current power stage disconnected.
2. Print the received byte length and packet text.
3. Confirm WebSocket callbacks receive `WStype_BIN` from AzDeck.
4. Verify parsed keys and clamped values.
5. Return a small telemetry object and inspect it in AzDeck Debug.
6. Test malformed JSON, unknown keys, disconnect, and command timeout.
7. Attach one output at a time, then test the whole mechanism at low power.

## Common mistakes

- Handling only `WStype_TEXT` although AzDeck sends binary WebSocket frames
- Reading a payload as a zero-terminated C string instead of using its length
- Assuming a control packet contains only the field that just changed
- Omitting LF framing on SPP responses
- Sending BLE notifications larger or faster than the link can sustain
- Blocking the socket loop while moving a motor or servo
- Continuing the previous motor command after communication is lost
- Expecting the app to speak PlainText or TCP/UDP (current AzDeck is JSON-only
  over WebSocket, BLE, SPP, or Pybricks)
- Forgetting `X-AzDeck-Settings: 1` on `HEAD`/`GET /settings` when a web
  settings page is required

## Safety

- Test command parsing without connected actuators first.
- Disconnect motor power while flashing firmware.
- Check logic voltage, pinout, common ground, and power-supply capacity.
- Never power motors or high-current servos directly from an ESP board.
- Add current limits, communication timeout, and a physical emergency stop.
- Treat every example as development firmware until it is adapted and reviewed
  for the real machine.
