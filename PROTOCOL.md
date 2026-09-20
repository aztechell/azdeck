# AzDeck wire protocol

[Русская версия](./PROTOCOL.ru.md)

This document describes the protocol implemented by AzDeck **1.5.x**. It is a
description of the current wire behavior, not a separately versioned protocol
number.

The app sends **JSON** control snapshots. Firmware examples may also accept a
simple `KEY:value` line for Serial debugging; that is not an AzDeck profile
option.

Supported app transports: **WebSocket**, **BLE**, **Classic Bluetooth SPP**, and
**Pybricks** (BLE to a hub program). TCP and UDP are not used by current AzDeck.

## 1. Protocol layers

1. A transport moves one UTF-8 payload between the app and the controller.
2. The app serializes the current control channels as a flat JSON object.
3. The controller may send telemetry back to the app.
4. WebSocket devices may expose a firmware-hosted settings page over HTTP
   (section 7). Older mecanum sketches also speak a legacy WebSocket JSON
   settings API (section 8); current AzDeck opens Custom Tabs instead.

Control channel names are application-defined and case-sensitive. The key
configured on a control is the key seen by firmware. Runtime service field names
are fixed and case-sensitive.

Default short names in new AzDeck layouts: buttons `b1`…, D-Pad `u1`/`r1`/`d1`/
`l1`, sticks `x1`/`y1`, slider `sp1`, servo buttons `s1-`/`s1+`, labels `v1`.

## 2. Encoding and message boundaries

All payloads documented here are UTF-8. Do not rely on a trailing zero byte.

| Transport | App to controller | Controller to app | Boundary rule |
|---|---|---|---|
| WebSocket | One **binary** frame per payload | Text or binary frames are accepted | One frame is one message. Firmware must accept both `WStype_TEXT` and `WStype_BIN`. |
| BLE | One write to the configured Write characteristic | One notification from the optional Notify characteristic | One write or notification is one message. Keep payloads within the negotiated GATT size. |
| Bluetooth SPP | UTF-8 payload followed by LF (`0x0A`) | Bytes buffered until LF; an optional preceding CR is removed | One line is one message. |
| Pybricks | Chunked stdin over the Pybricks BLE Command/Event service | stdout lines from the hub program | See [`azdeck-pybricks`](https://github.com/aztechell/azdeck-pybricks). |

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

### JSON

A JSON control message is one flat object. It has no `type` field:

```json
{"x1":0.5,"y1":-0.2,"b1":1}
```

Keys are configured in the profile. Values produced by current controls are
numbers; firmware may interpret `0`/`1` as false/true. Do not nest ordinary
control values: nested objects are reserved for runtime service messages.

Example parser:

```cpp
JsonObject values = document.as<JsonObject>();
if (values["x1"].is<float>()) {
  x1 = constrain(values["x1"].as<float>(), -1.0f, 1.0f);
}
```

Objects that contain a `"type"` field are not ordinary control snapshots; ignore
them in the drive parser (or handle known service types).

### Firmware convenience (not an app option)

Some ESP examples also accept space-separated `KEY:value` tokens for Serial
tests. Current AzDeck does not emit that format.

## 4. Telemetry: controller to app

JSON telemetry:

```json
{"type":"telemetry","battery":87,"speed":42,"ready":true}
```

When `type` is `telemetry`, AzDeck removes that field and exposes the remaining
values to the runtime/debug UI. A JSON object without `type` is also accepted.
Fields may contain numbers, strings, booleans, arrays, or nested objects.

Send exactly one telemetry object per transport message boundary from section 2.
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

## 6. Pybricks

Pybricks hubs use the AzDeck **Pybricks** transport (BLE GATT only). The hub
runs a saved MicroPython program that speaks stdin/stdout JSON via
[`azdeck.py`](https://github.com/aztechell/azdeck-pybricks). AzDeck starts that
program on Connect. Channel names must match the Python side.

## 7. Device settings (WebSocket)

Current AzDeck opens robot settings in Android Custom Tabs. The runtime Settings
button stays disabled for BLE, SPP, and Pybricks. For WebSocket it is enabled
only after the connected device confirms a settings page.

### Fixed address

The endpoint is always `/settings` on the WebSocket host's standard HTTP(S)
port:

| Control endpoint | Settings endpoint |
|---|---|
| `ws://192.168.4.1:81` | `http://192.168.4.1/settings` |
| `ws://robot.local:8080/control` | `http://robot.local/settings` |
| `wss://robot.example:8443/ws` | `https://robot.example/settings` |

WebSocket ports, paths, credentials, query parameters, and fragments are not
copied. HTTP uses port 80; HTTPS uses 443.

### Discovery

After each successful WebSocket connection, AzDeck sends **one** HTTP
`HEAD /settings` request (about 2 seconds timeout). Firmware with web settings
must respond:

```http
HTTP/1.1 200 OK
X-AzDeck-Settings: 1
Content-Type: text/html; charset=utf-8
Cache-Control: no-store
```

The HEAD response has no body. Only status 200 with marker `1` enables the
button. `GET /settings` must serve the HTML page and include the same marker.
Firmware without this feature can return 404.

The page owns fields, validation, persistence, and actions. Bundle assets on the
device. On opening Settings, AzDeck sends the profile's initial channel values
and pauses control packets; on return it resumes from those values. Keep a
firmware command watchdog.

Reference implementation:
[`firmware/esp32_mecanum_websocket`](./firmware/esp32_mecanum_websocket)
(`WebServer` on port 80 next to WebSockets on 81). A smaller pattern lives in
[`azdeck-lib` Settings_Minimal](https://github.com/aztechell/azdeck-lib).

## 8. Legacy Mecanum WebSocket settings API

**Deprecated for the app UI.** Current AzDeck does not open an in-app settings
sheet; it uses section 7. The mecanum example still accepts these WebSocket JSON
messages for older clients and tools.

Used only with a **Mecanum Car + WebSocket** style profile. Each response is a
separate WebSocket frame.

### Read / patch settings

```json
{"type":"settings_get"}
{"type":"settings_patch","settings":{"maxSpeed":70,"invertX":false}}
```

Reply with a complete `settings_state` within 2 seconds:

```json
{"type":"settings_state","settings":{"motorsEnabled":true}}
```

### Apply pins / actions

```json
{"type":"pins_apply","motors":{"frontLeft":{"pinA":19,"pinB":21}},"servos":{"servo1":{"pin":4}}}
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Reply with `action_result`, and on success usually a full `settings_state`.
Allowed GPIO in the reference firmware: `4, 13, 14, 16, 17, 18, 19, 21, 22, 23,
25, 26, 27, 32, 33`. Pins must be unique.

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

## 9. Controller checklist

- Parse by explicit byte length and validate UTF-8/JSON before using values.
- Accept binary and text WebSocket frames.
- Clamp all actuator values and reject unsafe pin assignments.
- Ignore unknown control keys and service message types.
- Keep network callbacks non-blocking; run actuators and telemetry from `loop()`.
- Stop motors on command timeout, disconnect, parser failure, and boot.
- For WebSocket settings, implement `HEAD`/`GET /settings` with
  `X-AzDeck-Settings: 1`.
- Test with motors unpowered first and provide a physical emergency stop for
  hazardous hardware.

For a compact implementation, see
[`firmware/esp32_websocket_minimal`](./firmware/esp32_websocket_minimal) or
[`azdeck-lib`](https://github.com/aztechell/azdeck-lib).
