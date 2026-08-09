# AzDeck wire protocol

[Русская версия](./PROTOCOL.ru.md)

This document describes the protocol implemented by AzDeck 1.1.0. It is a
description of the current wire behavior, not a new versioned protocol.

Use JSON for new firmware. Plain Text remains useful for small controllers and
manual debugging.

## 1. Protocol layers

AzDeck separates transport from payload serialization:

1. A transport moves one UTF-8 payload between the app and the controller.
2. A serializer represents the current control channels as JSON or Plain Text.
3. The controller may send telemetry back to the app.
4. The ESP32 mecanum profile adds a WebSocket-only runtime-settings extension.

Control channel names are application-defined. The key configured as a rule's
`outputKey` is the key seen by firmware. Runtime message names and fields are
fixed and case-sensitive.

## 2. Encoding and message boundaries

All payloads documented here are UTF-8. Do not rely on a trailing zero byte.

| Transport | App to controller | Controller to app | Boundary rule |
|---|---|---|---|
| WebSocket | One **binary** frame per payload | Text or binary frames are accepted | One frame is one message. Firmware must accept both `WStype_TEXT` and `WStype_BIN`. |
| UDP | One datagram per payload | One datagram per payload | One datagram is one message. |
| BLE | One write to the configured Write characteristic | One notification from the optional Notify characteristic | One write or notification is treated as one message. Keep payloads within the negotiated GATT size. |
| Bluetooth SPP | UTF-8 payload followed by LF (`0x0A`) | Bytes buffered until LF; an optional preceding CR is removed | One line is one message. |
| TCP | Raw socket write, no delimiter | Every socket data chunk is currently parsed as a message | TCP is a stream and does not preserve writes. Current AzDeck has no TCP reassembly/framing layer; prefer WebSocket, UDP, BLE, or SPP when reliable message boundaries matter. |

### WebSocket callback

AzDeck writes a `Uint8List`, so the Markus Sattler WebSockets library reports
normal app commands as `WStype_BIN`. Controllers should also accept text frames
for browser and serial-test clients:

```cpp
if (type == WStype_TEXT || type == WStype_BIN) {
  handlePacket(payload, length);
}
```

Always construct the string with the supplied `length`; a WebSocket payload is
not guaranteed to be zero-terminated.

## 3. Control messages: app to controller

AzDeck sends a snapshot of all current channel values. A packet is not a single
button event or a delta. The controller should update every recognized key and
ignore unknown keys.

The app sends:

- one snapshot immediately after a connection becomes ready;
- a snapshot 45 ms after the latest control change;
- a snapshot every 120 ms while a joystick, D-pad, or slider differs from its
  initial value.

There is no acknowledgement for ordinary control snapshots. Safety-critical
firmware should stop motion if no control packet is received for roughly
300-500 ms. The mecanum reference firmware uses 350 ms.

### JSON (recommended)

A JSON control message is one flat object. It has no `type` field:

```json
{"THROTTLE":0.5,"STEER":-0.2,"GRIP":1}
```

Keys are configured in the profile. Values produced by current controls are
numbers; firmware may interpret `0`/`1` as false/true. Do not nest ordinary
control values: nested objects are reserved for runtime service messages.

Example parser:

```cpp
JsonObject values = document.as<JsonObject>();
if (values["THROTTLE"].is<float>()) {
  throttle = constrain(values["THROTTLE"].as<float>(), -1.0f, 1.0f);
}
```

### Plain Text (compatibility)

AzDeck emits space-separated `KEY:value` tokens in profile rule order:

```text
THROTTLE:0.5 STEER:-0.2 GRIP:1
```

The included firmware examples additionally accept `=`, semicolons, and commas,
but those separators are conveniences rather than required app output.

## 4. Telemetry: controller to app

JSON telemetry is recommended:

```json
{"type":"telemetry","battery":87,"speed":42,"ready":true}
```

When `type` is `telemetry`, AzDeck removes that field and exposes the remaining
values to the runtime/debug UI. A JSON object without `type` is also accepted.
Fields may contain numbers, strings, booleans, arrays, or nested objects.

Plain Text telemetry is accepted for simple targets:

```text
battery:87 speed:42 status:ready
```

AzDeck splits Plain Text on whitespace or semicolons and accepts `:` or `=`.
Malformed tokens are ignored. Send exactly one telemetry object per transport
message boundary from section 2.

Telemetry is asynchronous; it is not an acknowledgement of a control snapshot.
A 250-1000 ms interval is usually sufficient. Avoid flooding BLE or serial links.

## 5. WebSocket latency probe

For WebSocket profiles AzDeck sends a plain-text probe about every two seconds:

```text
AZDECK_PING:1723456789012
```

Return the exact token:

```text
AZDECK_PONG:1723456789012
```

The probe is optional. Ignoring it does not disconnect the controller; the app
simply cannot display latency. Ping/pong messages are not JSON and must not be
passed to the control parser.

## 6. Mecanum Runtime extension

This extension is used only when the profile is **Mecanum Car + WebSocket**.
All messages are JSON objects with a case-sensitive `type`. Each response must
be sent as a separate WebSocket frame.

### Read settings

Request:

```json
{"type":"settings_get"}
```

Response shape, required within 2 seconds (abbreviated here):

```json
{"type":"settings_state","settings":{"motorsEnabled":true}}
```

The actual `settings_state.settings` must contain the complete settings object,
not only the abbreviated field shown above or the changed values.

### Patch settings

Request:

```json
{"type":"settings_patch","settings":{"maxSpeed":70,"invertX":false}}
```

`settings` is a deep partial object. Apply recognized fields, clamp them to the
ranges below, persist them, and return a complete `settings_state` within 2
seconds. No separate `action_result` is expected.

### Apply hardware pins

Request:

```json
{
  "type":"pins_apply",
  "motors":{"frontLeft":{"pinA":19,"pinB":21}},
  "servos":{"servo1":{"pin":4}}
}
```

Reply first with:

```json
{"type":"action_result","name":"pins_apply","ok":true}
```

On success, send a complete `settings_state` as a second frame. On failure send
only an error result:

```json
{"type":"action_result","name":"pins_apply","ok":false,"error":"Pins must be unique."}
```

The reference firmware accepts only GPIO `4, 13, 14, 16, 17, 18, 19, 21, 22,
23, 25, 26, 27, 32, 33`, requires every assigned pin to be unique, and refuses
pin changes while a motor diagnostic is active.

### Actions

```json
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Valid motor targets are `front_left`, `front_right`, `rear_left`, and
`rear_right`. The final response is:

```json
{"type":"action_result","name":"test_motor","target":"front_left","ok":true}
```

If `ok` is false, include a human-readable `error`. `test_motor` must finish
within 3 seconds, `test_all_motors` within 6 seconds, and other actions within 2
seconds. After `reset_defaults`, send `action_result` and then a complete
`settings_state`.

### Settings schema and defaults

| Path | Type/range | Default |
|---|---|---|
| `motorsEnabled` | boolean | `true` |
| `maxSpeed` | integer, 0-100 | `100` |
| `maxYaw` | integer, 0-100 | `100` |
| `deadzone` | integer, 0-40 | `5` |
| `expo` | integer, 0-100 | `20` |
| `minPwm` | integer, 0-100 | `10` |
| `mixMode` | `standard` or `alt_4_axis` | `standard` |
| `invertX`, `invertY`, `invertR` | boolean | `true` |
| `motors.<motor>.pinA`, `pinB` | allowed GPIO integer | see table below |
| `motors.<motor>.reversed` | boolean | `false` |
| `servos.<servo>.pin` | allowed GPIO integer | see table below |
| `servos.<servo>.reverse` | boolean | `false` |
| `servos.<servo>.minAngle`, `maxAngle` | integer, 0-180 | `0`, `180` |
| `servos.<servo>.homeAngle` | integer between min/max | `90` |
| `servos.<servo>.stepDegrees` | integer, 1-30 | `5` |

Default hardware mapping:

| Object | Pins |
|---|---|
| `frontLeft` | `pinA: 19`, `pinB: 21` |
| `frontRight` | `pinA: 26`, `pinB: 27` |
| `rearLeft` | `pinA: 33`, `pinB: 32` |
| `rearRight` | `pinA: 14`, `pinB: 13` |
| `servo1` | `pin: 4` |
| `servo2` | `pin: 22` |

### Runtime response shapes

```json
{"type":"settings_state","settings":{}}
{"type":"action_result","name":"test_all_motors","ok":true}
{"type":"action_result","name":"test_motor","target":"front_left","ok":false,"error":"..."}
{"type":"telemetry","status":"ready","moveX":0.0,"uptimeMs":12345}
```

Controllers should ignore unknown incoming service `type` values. AzDeck treats
an unknown response object as generic telemetry and exposes it in the debug UI.

## 7. Controller checklist

- Parse by explicit byte length and validate UTF-8/JSON before using values.
- Accept binary and text WebSocket frames.
- Clamp all actuator values and reject unsafe pin assignments.
- Ignore unknown control keys and service message types.
- Keep network callbacks non-blocking; run actuators and telemetry from `loop()`.
- Stop motors on command timeout, disconnect, parser failure, and boot.
- Test with motors unpowered first and provide a physical emergency stop for
  hazardous hardware.

For a compact implementation, see
[`firmware/esp32_websocket_minimal`](./firmware/esp32_websocket_minimal).
