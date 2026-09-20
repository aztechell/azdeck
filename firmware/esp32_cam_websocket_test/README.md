# ESP32-CAM WebSocket Test Node

This sketch turns an ESP32-CAM into a simple AzDeck WebSocket target.

See also: [Arduino/ESP Firmware Guide](../ARDUINO_ESP_GUIDE.md)

Requirements:
- ESP32 board support installed in Arduino IDE
- `arduinoWebSockets` library by Markus Sattler / Links2004

Recommended board setting:
- `AI Thinker ESP32-CAM`

Default network:
- SSID: `AzDeck-Test`
- Password: `azdeck123`
- WebSocket URL: `ws://192.168.4.1:81`

AzDeck app settings:
- Transport: `WebSocket`
- URL: `ws://192.168.4.1:81`

Supported incoming keys:
- `THROTTLE` from `-1.0` to `1.0`
- `STEER` from `-1.0` to `1.0`
- `LIMIT` from `0` to `255`
- `GRIP` as `0` or `1`

The app sends JSON. The sketch also accepts `KEY:value` lines for Serial-style
debugging (not an AzDeck profile option).

Examples the sketch accepts:
- `{"THROTTLE":0.75,"STEER":-0.25,"LIMIT":180,"GRIP":1}`
- `THROTTLE:0.75 STEER:-0.25 LIMIT:180 GRIP:1` (debug convenience)

What it sends back:
- immediate status on connect
- JSON telemetry frames every 250 ms
- updated JSON telemetry after each command packet

Visible feedback:
- On AI Thinker ESP32-CAM, `GRIP=1` turns the flash LED on via GPIO 4
- `GRIP=0` turns it off

Typical upload wiring for ESP32-CAM:
- `5V` -> adapter `5V`
- `GND` -> adapter `GND`
- `U0R` -> adapter `TX`
- `U0T` -> adapter `RX`
- `IO0` -> `GND` while flashing

Typical upload flow:
1. Wire the USB-to-serial adapter.
2. Hold `IO0` low.
3. Upload the sketch.
4. Remove `IO0` from `GND`.
5. Press `RST`.
6. Open Serial Monitor at `115200`.
7. Connect your phone to `AzDeck-Test`.
8. Connect from AzDeck.

If your ESP32-CAM board revision does not have a usable flash LED on GPIO 4, set `kStatusLedPin` to `-1` in the sketch.
