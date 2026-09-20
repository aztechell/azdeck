# esp32_ble_azdeck_test

Minimal ESP32 BLE target for AzDeck Android BLE testing.

## What It Does

- advertises as `AzDeck BLE`
- exposes one UART-style BLE service
- accepts AzDeck JSON command packets on the write characteristic
- notifies simple JSON telemetry back to the app every `250 ms`
- also accepts simple `KEY:value` lines for Serial-style debugging (not an app
  profile option)

## UUIDs

- Service: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- Write: `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
- Notify: `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`

## App Setup

1. In AzDeck, set the profile transport to `BLE`.
2. Use `Select BLE Device` and pick `AzDeck BLE`.
3. Use `Choose GATT Endpoints`.
4. Select the UUIDs above if the picker does not already preselect them.

## Notes

- This sketch is for Android testing with the app BLE picker.
- It is intentionally simple and does not implement robot settings.
- The status LED on GPIO `2` follows the `GRIP` channel (or a matching custom
  key if you rename it in both places).
