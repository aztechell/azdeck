# ESP8266 WebSocket Test Node

This sketch exposes a simple WebSocket control endpoint for the AzDeck Flutter app.

See also: [Arduino/ESP Firmware Guide](../ARDUINO_ESP_GUIDE.md)

Requirements:
- ESP8266 board support installed in Arduino IDE
- `arduinoWebSockets` library by Markus Sattler / Links2004

Flash:
- Open `esp8266_websocket_test.ino`
- Select your ESP8266 dev board
- Upload at `115200` serial baud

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
- `GRIP=1` turns the built-in LED on
- `GRIP=0` turns the built-in LED off

If you use a phone for testing, connect the phone to the ESP8266 access point first, then connect from AzDeck.
