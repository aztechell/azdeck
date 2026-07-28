# ESP32 Mecanum WebSocket Firmware

Generic ESP32 mecanum-wheel test firmware for AzDeck.

See also: [Arduino/ESP Firmware Guide](../ARDUINO_ESP_GUIDE.md)

## Libraries
- ESP32 board package: `esp32` by `Espressif Systems`
- Library: `WebSockets` by `Markus Sattler`
- Library: `ESP32Servo` by `Kevin Harrington, John K. Bennett`
- Library: `ArduinoJson` by `Benoit Blanchon`
- Built into ESP32 core: `Preferences`

## Arduino IDE Setup
Install these before compiling:

1. `Tools` -> `Board` -> `Boards Manager`
2. Install `esp32` by `Espressif Systems`
3. `Sketch` -> `Include Library` -> `Manage Libraries`
4. Install `WebSockets` by `Markus Sattler`
5. Install `ESP32Servo` by `Kevin Harrington, John K. Bennett`
6. Install `ArduinoJson` by `Benoit Blanchon`

## Board Defaults
- AP SSID: `AzDeck-Test`
- Password: `azdeck123`
- WebSocket URL: `ws://192.168.4.1:81`

Default motor pins:
- Front Left: `19 / 21`
- Front Right: `26 / 27`
- Rear Left: `33 / 32`
- Rear Right: `14 / 13`

Default servo pins:
- Servo 1: `4`
- Servo 2: `22`

## App Commands

Drive commands:
- `MOVE_X`
- `MOVE_Y`
- `ROT_X`
- `ROT_Y`
- `DRIVE_SCALE`
- `SERVO_1_DEC`
- `SERVO_1_INC`
- `SERVO_2_DEC`
- `SERVO_2_INC`

Runtime settings protocol:
- `{"type":"settings_get"}`
- `{"type":"settings_patch","settings":{...}}`
- `{"type":"pins_apply","motors":{...},"servos":{...}}`
- `{"type":"action","name":"test_all_motors"}`
- `{"type":"action","name":"test_motor","target":"front_left"}`
- `{"type":"action","name":"reset_defaults"}`

Board responses:
- `settings_state`
- `action_result`
- `telemetry`

## Notes
- Pin changes are applied live through `pins_apply`.
- The firmware rejects duplicated or unsafe GPIO assignments.
- Servo buttons in AzDeck are handled as rising-edge step commands.
- `standard` mix uses left stick translation + right stick X rotation.
- `alt_4_axis` mix uses left stick translation + right stick X/Y.
