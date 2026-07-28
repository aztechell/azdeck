#include "BluetoothSerial.h"

namespace {
const char kDeviceName[] = "AzDeck Classic";
const unsigned long kTelemetryIntervalMs = 250;
const int kStatusLedPin = 2;
}

BluetoothSerial SerialBT;

struct ControlState {
  float throttle = 0.0f;
  float steer = 0.0f;
  int limit = 0;
  bool grip = false;
  unsigned long lastCommandMs = 0;
  String lastPacket;
};

ControlState controlState;
String incomingBuffer;
unsigned long lastTelemetryMs = 0;

float clampFloat(float value, float minimum, float maximum) {
  if (value < minimum) {
    return minimum;
  }
  if (value > maximum) {
    return maximum;
  }
  return value;
}

int clampInt(int value, int minimum, int maximum) {
  if (value < minimum) {
    return minimum;
  }
  if (value > maximum) {
    return maximum;
  }
  return value;
}

String formatFloat(float value, uint8_t decimals) {
  char buffer[20];
  dtostrf(value, 0, decimals, buffer);
  String text(buffer);
  text.trim();
  return text;
}

bool extractJsonValue(const String& json, const char* key, String& rawValue) {
  const String quotedKey = "\"" + String(key) + "\"";
  const int keyIndex = json.indexOf(quotedKey);
  if (keyIndex < 0) {
    return false;
  }

  const int colonIndex = json.indexOf(':', keyIndex + quotedKey.length());
  if (colonIndex < 0) {
    return false;
  }

  int valueStart = colonIndex + 1;
  while (valueStart < static_cast<int>(json.length())) {
    const char current = json[valueStart];
    if (current != ' ' && current != '\r' && current != '\n' && current != '\t') {
      break;
    }
    valueStart++;
  }

  int valueEnd = valueStart;
  while (valueEnd < static_cast<int>(json.length())) {
    const char current = json[valueEnd];
    if (current == ',' || current == '}' || current == ' ' || current == '\r' ||
        current == '\n' || current == '\t') {
      break;
    }
    valueEnd++;
  }

  if (valueEnd <= valueStart) {
    return false;
  }

  rawValue = json.substring(valueStart, valueEnd);
  rawValue.replace("\"", "");
  rawValue.trim();
  return rawValue.length() > 0;
}

void updateStatusLed() {
  digitalWrite(kStatusLedPin, controlState.grip ? HIGH : LOW);
}

void applyCommandValue(const String& key, const String& rawValue) {
  if (key.equalsIgnoreCase("THROTTLE")) {
    controlState.throttle = clampFloat(rawValue.toFloat(), -1.0f, 1.0f);
    return;
  }
  if (key.equalsIgnoreCase("STEER")) {
    controlState.steer = clampFloat(rawValue.toFloat(), -1.0f, 1.0f);
    return;
  }
  if (key.equalsIgnoreCase("LIMIT")) {
    controlState.limit = clampInt(rawValue.toInt(), 0, 255);
    return;
  }
  if (key.equalsIgnoreCase("GRIP")) {
    controlState.grip = rawValue.toFloat() > 0.5f;
    updateStatusLed();
  }
}

void parseJsonPacket(const String& packet) {
  String rawValue;
  for (const char* key : {"THROTTLE", "STEER", "LIMIT", "GRIP"}) {
    if (extractJsonValue(packet, key, rawValue)) {
      applyCommandValue(String(key), rawValue);
    }
  }
}

void parsePlainTextPacket(String packet) {
  packet.replace(";", " ");
  packet.replace(",", " ");

  int start = 0;
  while (start < static_cast<int>(packet.length())) {
    while (start < static_cast<int>(packet.length()) && packet[start] == ' ') {
      start++;
    }

    int end = packet.indexOf(' ', start);
    if (end < 0) {
      end = packet.length();
    }

    String token = packet.substring(start, end);
    token.trim();
    if (token.length() > 0) {
      int separatorIndex = token.indexOf(':');
      if (separatorIndex < 0) {
        separatorIndex = token.indexOf('=');
      }
      if (separatorIndex > 0 && separatorIndex < static_cast<int>(token.length()) - 1) {
        applyCommandValue(
          token.substring(0, separatorIndex),
          token.substring(separatorIndex + 1),
        );
      }
    }

    start = end + 1;
  }
}

void parseCommandPacket(const String& packet) {
  controlState.lastPacket = packet;
  controlState.lastCommandMs = millis();
  if (packet.startsWith("{")) {
    parseJsonPacket(packet);
  } else {
    parsePlainTextPacket(packet);
  }
}

String buildTelemetryJson() {
  String json = "{";
  json += "\"status\":\"ready\",";
  json += "\"transport\":\"classic\",";
  json += "\"throttle\":" + formatFloat(controlState.throttle, 2) + ",";
  json += "\"steer\":" + formatFloat(controlState.steer, 2) + ",";
  json += "\"limit\":" + String(controlState.limit) + ",";
  json += "\"grip\":" + String(controlState.grip ? 1 : 0) + ",";
  json += "\"uptimeMs\":" + String(millis());
  json += "}";
  return json;
}

void handleIncomingByte(char current) {
  if (current == '\r') {
    return;
  }
  if (current == '\n') {
    incomingBuffer.trim();
    if (incomingBuffer.length() > 0) {
      parseCommandPacket(incomingBuffer);
    }
    incomingBuffer = "";
    return;
  }
  incomingBuffer += current;
}

void setup() {
  Serial.begin(115200);
  pinMode(kStatusLedPin, OUTPUT);
  updateStatusLed();

  if (!SerialBT.begin(kDeviceName)) {
    Serial.println("Failed to start Classic Bluetooth");
    while (true) {
      delay(1000);
    }
  }

  Serial.println("AzDeck Classic test target ready");
  Serial.println(kDeviceName);
}

void loop() {
  while (SerialBT.available()) {
    handleIncomingByte(static_cast<char>(SerialBT.read()));
  }

  const unsigned long now = millis();
  if (now - lastTelemetryMs >= kTelemetryIntervalMs) {
    lastTelemetryMs = now;
    SerialBT.println(buildTelemetryJson());
  }

  delay(10);
}
