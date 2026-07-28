#include <ESP8266WiFi.h>
#include <WebSocketsServer.h>

namespace {
const char kApSsid[] = "AzDeck-Test";
const char kApPassword[] = "azdeck123";
const uint16_t kWebSocketPort = 81;
const unsigned long kTelemetryIntervalMs = 250;
const IPAddress kApIp(192, 168, 4, 1);
const IPAddress kApGateway(192, 168, 4, 1);
const IPAddress kApSubnet(255, 255, 255, 0);
}

WebSocketsServer webSocket(kWebSocketPort);

struct ControlState {
  float throttle = 0.0f;
  float steer = 0.0f;
  int limit = 0;
  bool grip = false;
  unsigned long lastCommandMs = 0;
  String lastPacket;
};

ControlState controlState;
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

String payloadToString(const uint8_t* payload, size_t length) {
  String text;
  text.reserve(length);

  for (size_t index = 0; index < length; index++) {
    text += static_cast<char>(payload[index]);
  }

  return text;
}

void updateBuiltInLed() {
  digitalWrite(LED_BUILTIN, controlState.grip ? LOW : HIGH);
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
    updateBuiltInLed();
  }
}

bool extractJsonNumber(const String& json, const char* key, String& rawValue) {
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

void parseJsonPacket(const String& packet) {
  String rawValue;

  if (extractJsonNumber(packet, "THROTTLE", rawValue)) {
    applyCommandValue("THROTTLE", rawValue);
  }
  if (extractJsonNumber(packet, "STEER", rawValue)) {
    applyCommandValue("STEER", rawValue);
  }
  if (extractJsonNumber(packet, "LIMIT", rawValue)) {
    applyCommandValue("LIMIT", rawValue);
  }
  if (extractJsonNumber(packet, "GRIP", rawValue)) {
    applyCommandValue("GRIP", rawValue);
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
        const String key = token.substring(0, separatorIndex);
        const String value = token.substring(separatorIndex + 1);
        applyCommandValue(key, value);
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
    return;
  }

  parsePlainTextPacket(packet);
}

String buildTelemetryJson() {
  String json = "{";
  json += "\"status\":\"ready\",";
  json += "\"throttle\":" + formatFloat(controlState.throttle, 2) + ",";
  json += "\"steer\":" + formatFloat(controlState.steer, 2) + ",";
  json += "\"limit\":" + String(controlState.limit) + ",";
  json += "\"grip\":" + String(controlState.grip ? 1 : 0) + ",";
  json += "\"uptimeMs\":" + String(millis()) + ",";
  json += "\"lastCommandMs\":" + String(controlState.lastCommandMs) + ",";
  json += "\"heap\":" + String(ESP.getFreeHeap());
  json += "}";
  return json;
}

void sendHello(uint8_t clientId) {
  String hello = "status:ready ip:";
  hello += WiFi.softAPIP().toString();
  hello += " port:";
  hello += String(kWebSocketPort);
  String telemetry = buildTelemetryJson();
  webSocket.sendTXT(clientId, hello);
  webSocket.sendTXT(clientId, telemetry);
}

void handleWebSocketEvent(uint8_t clientId, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      IPAddress remoteIp = webSocket.remoteIP(clientId);
      Serial.printf("[ws] client %u connected from %d.%d.%d.%d\n",
          clientId,
          remoteIp[0],
          remoteIp[1],
          remoteIp[2],
          remoteIp[3]);
      sendHello(clientId);
      break;
    }
    case WStype_DISCONNECTED:
      Serial.printf("[ws] client %u disconnected\n", clientId);
      break;

    case WStype_TEXT:
    case WStype_BIN: {
      const String packet = payloadToString(payload, length);
      Serial.printf("[rx] %s\n", packet.c_str());
      parseCommandPacket(packet);
      String telemetry = buildTelemetryJson();
      webSocket.sendTXT(clientId, telemetry);
      break;
    }

    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);

  pinMode(LED_BUILTIN, OUTPUT);
  updateBuiltInLed();

  WiFi.mode(WIFI_AP);
  WiFi.persistent(false);
  WiFi.softAPConfig(kApIp, kApGateway, kApSubnet);
  WiFi.softAP(kApSsid, kApPassword);

  webSocket.begin();
  webSocket.onEvent(handleWebSocketEvent);

  Serial.println();
  Serial.println("AzDeck ESP8266 WebSocket test node");
  Serial.printf("SSID: %s\n", kApSsid);
  Serial.printf("Password: %s\n", kApPassword);
  Serial.printf("WebSocket URL: ws://%s:%u\n",
      WiFi.softAPIP().toString().c_str(),
      kWebSocketPort);
  Serial.println("Expected commands: THROTTLE, STEER, LIMIT, GRIP");
}

void loop() {
  webSocket.loop();

  const unsigned long now = millis();
  if (now - lastTelemetryMs >= kTelemetryIntervalMs) {
    lastTelemetryMs = now;
    String telemetry = buildTelemetryJson();
    webSocket.broadcastTXT(telemetry);
  }
}
