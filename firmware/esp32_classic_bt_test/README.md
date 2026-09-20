# esp32_classic_bt_test

Minimal ESP32 Classic Bluetooth / SPP target for AzDeck Android testing.

## What It Does

- advertises as `AzDeck Classic`
- uses the standard SPP / RFCOMM service UUID
- accepts AzDeck JSON command packets
- sends JSON telemetry back as newline-delimited UTF-8 packets every `250 ms`
- also accepts simple `KEY:value` lines for debugging (not an app profile option)

## App Setup

1. Pair `AzDeck Classic` in Android first.
2. In AzDeck, set the profile transport to `SPP`.
3. Use `Pick Bluetooth Device` and select the paired device.
4. Keep the service UUID as `00001101-0000-1000-8000-00805F9B34FB`.

## Notes

- SPP in AzDeck is newline-delimited UTF-8 text on the wire.
- This sketch is intentionally small and is meant for transport/protocol validation.
- The status LED on GPIO `2` follows the `GRIP` channel.
