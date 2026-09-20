# ESP32 minimal WebSocket target

A compact JSON-only reference for the universal AzDeck protocol. Read the
[protocol specification](../../PROTOCOL.md) before adapting the sketch.

## Dependencies

- ESP32 board package by Espressif Systems
- `WebSockets` by Markus Sattler
- `ArduinoJson` by Benoit Blanchon

## Connection

1. Upload `esp32_websocket_minimal.ino` to an ESP32.
2. Connect the Android device to Wi-Fi `AzDeck-Test`, password `azdeck123`.
3. In AzDeck choose WebSocket and URL `ws://192.168.4.1:81`.
4. Configure channel names `THROTTLE`, `STEER`, and `GRIP` (or rename both
   sides to short defaults such as `y1` / `x1` / `b1`).

The built-in LED on GPIO 2 follows `GRIP`. `THROTTLE` and `STEER` are stored and
reported as telemetry; connect them to the motor driver only after adding the
correct pin mapping, power limits, and emergency-stop behavior for your robot.

Example app packet:

```json
{"THROTTLE":0.5,"STEER":-0.2,"GRIP":1}
```

Example board response:

```json
{"type":"telemetry","status":"ready","throttle":0.5,"steer":-0.2,"grip":true,"uptimeMs":12345}
```

The sketch accepts both text and binary WebSocket frames, echoes AzDeck latency
probes, and resets all outputs after 350 ms without a valid control packet.

