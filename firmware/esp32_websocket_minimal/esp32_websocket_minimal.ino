#include <ArduinoJson.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

namespace {
const char kApSsid[] = "AzDeck-Test";
const char kApPassword[] = "azdeck123";
const uint16_t kWebSocketPort = 81;
const int kStatusLedPin = 2;
const unsigned long kCommandTimeoutMs = 350;
const unsigned long kTelemetryIntervalMs = 500;
}

WebSocketsServer webSocket(kWebSocketPort);

float throttle = 0.0f;
float steer = 0.0f;
bool grip = false;
unsigned long lastCommandMs = 0;
unsigned long lastTelemetryMs = 0;

void applyOutputs() {
  digitalWrite(kStatusLedPin, grip ? HIGH : LOW);
  // Apply throttle and steer to your motor driver here.
}

void safeStop() {
  throttle = 0.0f;
  steer = 0.0f;
  grip = false;
  applyOutputs();
}

String payloadToString(const uint8_t* payload, size_t length) {
  String text;
  text.reserve(length);
  for (size_t i = 0; i < length; i++) {
    text += static_cast<char>(payload[i]);
  }
  return text;
}

String buildTelemetry() {
  DynamicJsonDocument document(256);
  document["type"] = "telemetry";
  document["status"] = "ready";
  document["throttle"] = throttle;
  document["steer"] = steer;
  document["grip"] = grip;
  document["uptimeMs"] = millis();

  String output;
  serializeJson(document, output);
  return output;
}

void sendTelemetry(uint8_t clientId) {
  String payload = buildTelemetry();
  webSocket.sendTXT(clientId, payload);
}

void broadcastTelemetry() {
  String payload = buildTelemetry();
  webSocket.broadcastTXT(payload);
}

bool applyControlJson(const String& packet) {
  DynamicJsonDocument document(256);
  if (deserializeJson(document, packet) != DeserializationError::Ok ||
      !document.is<JsonObject>() || document.containsKey("type")) {
    return false;
  }

  bool recognized = false;
  if (document["THROTTLE"].is<float>() || document["THROTTLE"].is<int>()) {
    throttle = constrain(document["THROTTLE"].as<float>(), -1.0f, 1.0f);
    recognized = true;
  }
  if (document["STEER"].is<float>() || document["STEER"].is<int>()) {
    steer = constrain(document["STEER"].as<float>(), -1.0f, 1.0f);
    recognized = true;
  }
  if (document["GRIP"].is<bool>()) {
    grip = document["GRIP"].as<bool>();
    recognized = true;
  } else if (document["GRIP"].is<float>() || document["GRIP"].is<int>()) {
    grip = document["GRIP"].as<float>() > 0.5f;
    recognized = true;
  }

  if (recognized) {
    lastCommandMs = millis();
    applyOutputs();
  }
  return recognized;
}

void handlePacket(uint8_t clientId, const uint8_t* payload, size_t length) {
  const String packet = payloadToString(payload, length);
  const String pingPrefix = "AZDECK_PING:";

  if (packet.startsWith(pingPrefix)) {
    webSocket.sendTXT(clientId, "AZDECK_PONG:" + packet.substring(pingPrefix.length()));
    return;
  }

  if (!applyControlJson(packet)) {
    Serial.println("Ignored invalid or unknown packet: " + packet);
    safeStop();
    return;
  }

  sendTelemetry(clientId);
}

void onWebSocketEvent(uint8_t clientId, WStype_t type,
                      uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED:
      sendTelemetry(clientId);
      break;
    case WStype_TEXT:
    case WStype_BIN:
      handlePacket(clientId, payload, length);
      break;
    case WStype_DISCONNECTED:
      safeStop();
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(kStatusLedPin, OUTPUT);
  safeStop();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(kApSsid, kApPassword);

  webSocket.begin();
  webSocket.onEvent(onWebSocketEvent);
  Serial.println("AzDeck minimal WebSocket target: ws://192.168.4.1:81");
}

void loop() {
  webSocket.loop();

  const unsigned long now = millis();
  if (lastCommandMs != 0 && now - lastCommandMs > kCommandTimeoutMs) {
    lastCommandMs = 0;
    safeStop();
  }
  if (now - lastTelemetryMs >= kTelemetryIntervalMs) {
    lastTelemetryMs = now;
    broadcastTelemetry();
  }
}
