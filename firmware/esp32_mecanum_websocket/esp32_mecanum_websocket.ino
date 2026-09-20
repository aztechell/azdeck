#include <ArduinoJson.h>
#include <ESP32Servo.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

namespace {
const char kApSsid[] = "AzDeck-Test";
const char kApPassword[] = "azdeck123";
const uint16_t kWebSocketPort = 81;
const uint16_t kHttpPort = 80;
const unsigned long kTelemetryIntervalMs = 250;
const unsigned long kCommandTimeoutMs = 350;
const unsigned long kMotorTestForwardMs = 250;
const unsigned long kMotorTestPauseMs = 120;
const unsigned long kMotorTestReverseMs = 250;
const IPAddress kApIp(192, 168, 4, 1);
const IPAddress kApGateway(192, 168, 4, 1);
const IPAddress kApSubnet(255, 255, 255, 0);
const int kAllowedPins[] = {4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
const uint8_t kDiagnosticPhaseForward = 1;
const uint8_t kDiagnosticPhasePause = 2;
const uint8_t kDiagnosticPhaseReverse = 3;
const uint8_t kHttpDiagnosticClientId = 255;
}

struct MotorConfig {
  int pinA;
  int pinB;
  uint8_t chanA;
  uint8_t chanB;
  bool reversed;
};

struct ServoConfig {
  int pin;
  bool reverse;
  int minAngle;
  int maxAngle;
  int homeAngle;
  int stepDegrees;
  int currentAngle;
  Servo servo;
};

struct RuntimeSettings {
  bool motorsEnabled;
  int maxSpeed;
  int maxYaw;
  int deadzone;
  int expo;
  int minPwm;
  String mixMode;
  bool invertX;
  bool invertY;
  bool invertR;
  MotorConfig frontLeft;
  MotorConfig frontRight;
  MotorConfig rearLeft;
  MotorConfig rearRight;
  ServoConfig servo1;
  ServoConfig servo2;
};

struct DriveState {
  float moveX = 0.0f;
  float moveY = 0.0f;
  float rotX = 0.0f;
  float rotY = 0.0f;
  int driveScale = 100;
  bool servo1Dec = false;
  bool servo1Inc = false;
  bool servo2Dec = false;
  bool servo2Inc = false;
  bool lastServo1Dec = false;
  bool lastServo1Inc = false;
  bool lastServo2Dec = false;
  bool lastServo2Inc = false;
  unsigned long lastCommandMs = 0;
  String lastPacket;
};

struct MotorDiagnosticState {
  bool active = false;
  uint8_t clientId = 0;
  bool runAll = false;
  int currentMotorIndex = -1;
  uint8_t phase = 0;
  unsigned long phaseStartedMs = 0;
};

WebSocketsServer webSocket(kWebSocketPort);
WebServer httpServer(kHttpPort);
Preferences preferences;
RuntimeSettings settings;
DriveState driveState;
MotorDiagnosticState diagnosticState;
unsigned long lastTelemetryMs = 0;

static const uint32_t kPwmFreq = 20000;
static const uint8_t kPwmBits = 8;
static const uint16_t kPwmMax = (1 << kPwmBits) - 1;

#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
static inline void setupChannel(int pin, uint8_t channel) {
  ledcAttachChannel(pin, kPwmFreq, kPwmBits, channel);
}
static inline void writeChannel(uint8_t channel, uint32_t duty) {
  ledcWriteChannel(channel, duty);
}
static inline void detachChannelPin(int pin) {
  ledcDetach(pin);
}
#else
static inline void setupChannel(int pin, uint8_t channel) {
  ledcSetup(channel, kPwmFreq, kPwmBits);
  ledcAttachPin(pin, channel);
}
static inline void writeChannel(uint8_t channel, uint32_t duty) {
  ledcWrite(channel, duty);
}
static inline void detachChannelPin(int pin) {
  ledcDetachPin(pin);
}
#endif

float clampFloat(float value, float minimum, float maximum) {
  if (value < minimum) return minimum;
  if (value > maximum) return maximum;
  return value;
}

int clampInt(int value, int minimum, int maximum) {
  if (value < minimum) return minimum;
  if (value > maximum) return maximum;
  return value;
}

void swapInts(int& left, int& right) {
  const int value = left;
  left = right;
  right = value;
}

float applyDeadzone(float value, float deadzone) {
  const float absoluteValue = fabsf(value);
  if (absoluteValue <= deadzone) return 0.0f;
  const float sign = value < 0.0f ? -1.0f : 1.0f;
  return sign * ((absoluteValue - deadzone) / (1.0f - deadzone));
}

float applyExpo(float value, float expo) {
  return (1.0f - expo) * value + expo * value * value * value;
}

bool isAllowedPin(int pin) {
  for (int allowedPin : kAllowedPins) {
    if (allowedPin == pin) return true;
  }
  return false;
}

String normalizeMixMode(const String& value) {
  if (value == "alt_4_axis") return "alt_4_axis";
  return "standard";
}

void normalizeServoConfig(ServoConfig& servo, bool resetCurrentToHome) {
  servo.minAngle = clampInt(servo.minAngle, 0, 180);
  servo.maxAngle = clampInt(servo.maxAngle, 0, 180);
  if (servo.minAngle > servo.maxAngle) swapInts(servo.minAngle, servo.maxAngle);
  servo.homeAngle = clampInt(servo.homeAngle, servo.minAngle, servo.maxAngle);
  servo.stepDegrees = clampInt(servo.stepDegrees, 1, 30);
  if (resetCurrentToHome) servo.currentAngle = servo.homeAngle;
  servo.currentAngle = clampInt(servo.currentAngle, servo.minAngle, servo.maxAngle);
}

void normalizeSettings(bool resetServoAngles) {
  settings.mixMode = normalizeMixMode(settings.mixMode);
  normalizeServoConfig(settings.servo1, resetServoAngles);
  normalizeServoConfig(settings.servo2, resetServoAngles);
}

template <typename TDocument>
String makeJson(TDocument& document) {
  String output;
  serializeJson(document, output);
  return output;
}

String buildActionResultJson(const char* name, bool ok, const char* error = nullptr, const char* target = nullptr) {
  DynamicJsonDocument document(256);
  document["type"] = "action_result";
  document["name"] = name;
  document["ok"] = ok;
  if (error != nullptr && strlen(error) > 0) document["error"] = error;
  if (target != nullptr && strlen(target) > 0) document["target"] = target;
  return makeJson(document);
}

RuntimeSettings defaults() {
  RuntimeSettings next;
  next.motorsEnabled = true;
  next.maxSpeed = 100;
  next.maxYaw = 100;
  next.deadzone = 5;
  next.expo = 20;
  next.minPwm = 10;
  next.mixMode = "standard";
  next.invertX = true;
  next.invertY = true;
  next.invertR = true;
  next.frontLeft = {19, 21, 0, 1, false};
  next.frontRight = {26, 27, 2, 3, false};
  next.rearLeft = {33, 32, 4, 5, false};
  next.rearRight = {14, 13, 6, 7, false};
  next.servo1 = {4, false, 0, 180, 90, 5, 90};
  next.servo2 = {22, false, 0, 180, 90, 5, 90};
  return next;
}

void saveSettings() {
  preferences.putBool("motorsEnabled", settings.motorsEnabled);
  preferences.putUInt("maxSpeed", settings.maxSpeed);
  preferences.putUInt("maxYaw", settings.maxYaw);
  preferences.putUInt("deadzone", settings.deadzone);
  preferences.putUInt("expo", settings.expo);
  preferences.putUInt("minPwm", settings.minPwm);
  preferences.putString("mixMode", settings.mixMode);
  preferences.putBool("invertX", settings.invertX);
  preferences.putBool("invertY", settings.invertY);
  preferences.putBool("invertR", settings.invertR);
  preferences.putUInt("flA", settings.frontLeft.pinA);
  preferences.putUInt("flB", settings.frontLeft.pinB);
  preferences.putUInt("frA", settings.frontRight.pinA);
  preferences.putUInt("frB", settings.frontRight.pinB);
  preferences.putUInt("rlA", settings.rearLeft.pinA);
  preferences.putUInt("rlB", settings.rearLeft.pinB);
  preferences.putUInt("rrA", settings.rearRight.pinA);
  preferences.putUInt("rrB", settings.rearRight.pinB);
  preferences.putBool("flRev", settings.frontLeft.reversed);
  preferences.putBool("frRev", settings.frontRight.reversed);
  preferences.putBool("rlRev", settings.rearLeft.reversed);
  preferences.putBool("rrRev", settings.rearRight.reversed);
  preferences.putUInt("s1Pin", settings.servo1.pin);
  preferences.putUInt("s2Pin", settings.servo2.pin);
  preferences.putBool("s1Rev", settings.servo1.reverse);
  preferences.putBool("s2Rev", settings.servo2.reverse);
  preferences.putUInt("s1Min", settings.servo1.minAngle);
  preferences.putUInt("s1Max", settings.servo1.maxAngle);
  preferences.putUInt("s1Home", settings.servo1.homeAngle);
  preferences.putUInt("s1Step", settings.servo1.stepDegrees);
  preferences.putUInt("s2Min", settings.servo2.minAngle);
  preferences.putUInt("s2Max", settings.servo2.maxAngle);
  preferences.putUInt("s2Home", settings.servo2.homeAngle);
  preferences.putUInt("s2Step", settings.servo2.stepDegrees);
}

void loadSettings() {
  settings = defaults();
  settings.motorsEnabled = preferences.getBool("motorsEnabled", settings.motorsEnabled);
  settings.maxSpeed = preferences.getUInt("maxSpeed", settings.maxSpeed);
  settings.maxYaw = preferences.getUInt("maxYaw", settings.maxYaw);
  settings.deadzone = preferences.getUInt("deadzone", settings.deadzone);
  settings.expo = preferences.getUInt("expo", settings.expo);
  settings.minPwm = preferences.getUInt("minPwm", settings.minPwm);
  settings.mixMode = preferences.getString("mixMode", settings.mixMode);
  settings.invertX = preferences.getBool("invertX", settings.invertX);
  settings.invertY = preferences.getBool("invertY", settings.invertY);
  settings.invertR = preferences.getBool("invertR", settings.invertR);
  settings.frontLeft.pinA = preferences.getUInt("flA", settings.frontLeft.pinA);
  settings.frontLeft.pinB = preferences.getUInt("flB", settings.frontLeft.pinB);
  settings.frontRight.pinA = preferences.getUInt("frA", settings.frontRight.pinA);
  settings.frontRight.pinB = preferences.getUInt("frB", settings.frontRight.pinB);
  settings.rearLeft.pinA = preferences.getUInt("rlA", settings.rearLeft.pinA);
  settings.rearLeft.pinB = preferences.getUInt("rlB", settings.rearLeft.pinB);
  settings.rearRight.pinA = preferences.getUInt("rrA", settings.rearRight.pinA);
  settings.rearRight.pinB = preferences.getUInt("rrB", settings.rearRight.pinB);
  settings.frontLeft.reversed = preferences.getBool("flRev", settings.frontLeft.reversed);
  settings.frontRight.reversed = preferences.getBool("frRev", settings.frontRight.reversed);
  settings.rearLeft.reversed = preferences.getBool("rlRev", settings.rearLeft.reversed);
  settings.rearRight.reversed = preferences.getBool("rrRev", settings.rearRight.reversed);
  settings.servo1.pin = preferences.getUInt("s1Pin", settings.servo1.pin);
  settings.servo2.pin = preferences.getUInt("s2Pin", settings.servo2.pin);
  settings.servo1.reverse = preferences.getBool("s1Rev", settings.servo1.reverse);
  settings.servo2.reverse = preferences.getBool("s2Rev", settings.servo2.reverse);
  settings.servo1.minAngle = preferences.getUInt("s1Min", settings.servo1.minAngle);
  settings.servo1.maxAngle = preferences.getUInt("s1Max", settings.servo1.maxAngle);
  settings.servo1.homeAngle = preferences.getUInt("s1Home", settings.servo1.homeAngle);
  settings.servo1.stepDegrees = preferences.getUInt("s1Step", settings.servo1.stepDegrees);
  settings.servo2.minAngle = preferences.getUInt("s2Min", settings.servo2.minAngle);
  settings.servo2.maxAngle = preferences.getUInt("s2Max", settings.servo2.maxAngle);
  settings.servo2.homeAngle = preferences.getUInt("s2Home", settings.servo2.homeAngle);
  settings.servo2.stepDegrees = preferences.getUInt("s2Step", settings.servo2.stepDegrees);
  normalizeSettings(true);
}

String validateAllPins(int flA, int flB, int frA, int frB, int rlA, int rlB, int rrA, int rrB, int s1Pin, int s2Pin) {
  const size_t count = 10;
  int pins[count] = {flA, flB, frA, frB, rlA, rlB, rrA, rrB, s1Pin, s2Pin};
  for (size_t index = 0; index < count; index++) {
    if (!isAllowedPin(pins[index])) {
      return "GPIO " + String(pins[index]) + " is not allowed.";
    }
  }
  for (size_t left = 0; left < count; left++) {
    for (size_t right = left + 1; right < count; right++) {
      if (pins[left] == pins[right]) {
        return "GPIO " + String(pins[left]) + " is duplicated.";
      }
    }
  }
  return "";
}

void logActivePins() {
  Serial.printf("Active pins FL=%d/%d FR=%d/%d RL=%d/%d RR=%d/%d S1=%d S2=%d\n",
                settings.frontLeft.pinA, settings.frontLeft.pinB,
                settings.frontRight.pinA, settings.frontRight.pinB,
                settings.rearLeft.pinA, settings.rearLeft.pinB,
                settings.rearRight.pinA, settings.rearRight.pinB,
                settings.servo1.pin, settings.servo2.pin);
}

void stopAllMotors() {
  writeChannel(settings.frontLeft.chanA, 0);
  writeChannel(settings.frontLeft.chanB, 0);
  writeChannel(settings.frontRight.chanA, 0);
  writeChannel(settings.frontRight.chanB, 0);
  writeChannel(settings.rearLeft.chanA, 0);
  writeChannel(settings.rearLeft.chanB, 0);
  writeChannel(settings.rearRight.chanA, 0);
  writeChannel(settings.rearRight.chanB, 0);
}

void motorWriteInternal(const MotorConfig& motor, float value, bool forceEnabled) {
  if (!forceEnabled && !settings.motorsEnabled) {
    writeChannel(motor.chanA, 0);
    writeChannel(motor.chanB, 0);
    return;
  }

  float output = motor.reversed ? -value : value;
  output = clampFloat(output, -1.0f, 1.0f);
  const float absoluteValue = fabsf(output);
  uint16_t duty = static_cast<uint16_t>(absoluteValue * kPwmMax);
  if (absoluteValue > 0.001f) {
    const uint16_t minimumDuty = static_cast<uint16_t>((settings.minPwm / 100.0f) * kPwmMax);
    if (duty < minimumDuty) duty = minimumDuty;
  }

  if (output >= 0.0f) {
    writeChannel(motor.chanA, duty);
    writeChannel(motor.chanB, 0);
  } else {
    writeChannel(motor.chanA, 0);
    writeChannel(motor.chanB, duty);
  }
}

void motorWrite(const MotorConfig& motor, float value) {
  motorWriteInternal(motor, value, false);
}

void motorWriteForced(const MotorConfig& motor, float value) {
  motorWriteInternal(motor, value, true);
}

void attachServo(ServoConfig& servo) {
  servo.servo.detach();
  servo.servo.setPeriodHertz(50);
  servo.servo.attach(servo.pin, 500, 2400);
  servo.currentAngle = clampInt(servo.currentAngle, servo.minAngle, servo.maxAngle);
  servo.servo.write(servo.currentAngle);
}

bool applyHardwarePins(String& error) {
  error = validateAllPins(
    settings.frontLeft.pinA, settings.frontLeft.pinB,
    settings.frontRight.pinA, settings.frontRight.pinB,
    settings.rearLeft.pinA, settings.rearLeft.pinB,
    settings.rearRight.pinA, settings.rearRight.pinB,
    settings.servo1.pin, settings.servo2.pin);
  if (error.length() > 0) {
    return false;
  }

  stopAllMotors();
  for (int allowedPin : kAllowedPins) {
    detachChannelPin(allowedPin);
  }

  pinMode(settings.frontLeft.pinA, OUTPUT);
  pinMode(settings.frontLeft.pinB, OUTPUT);
  pinMode(settings.frontRight.pinA, OUTPUT);
  pinMode(settings.frontRight.pinB, OUTPUT);
  pinMode(settings.rearLeft.pinA, OUTPUT);
  pinMode(settings.rearLeft.pinB, OUTPUT);
  pinMode(settings.rearRight.pinA, OUTPUT);
  pinMode(settings.rearRight.pinB, OUTPUT);

  setupChannel(settings.frontLeft.pinA, settings.frontLeft.chanA);
  setupChannel(settings.frontLeft.pinB, settings.frontLeft.chanB);
  setupChannel(settings.frontRight.pinA, settings.frontRight.chanA);
  setupChannel(settings.frontRight.pinB, settings.frontRight.chanB);
  setupChannel(settings.rearLeft.pinA, settings.rearLeft.chanA);
  setupChannel(settings.rearLeft.pinB, settings.rearLeft.chanB);
  setupChannel(settings.rearRight.pinA, settings.rearRight.chanA);
  setupChannel(settings.rearRight.pinB, settings.rearRight.chanB);
  stopAllMotors();

  attachServo(settings.servo1);
  attachServo(settings.servo2);
  Serial.println("Applied hardware pins.");
  logActivePins();
  return true;
}

void addMotorJson(JsonObject parent, const char* key, const MotorConfig& motor) {
  JsonObject object = parent.createNestedObject(key);
  object["pinA"] = motor.pinA;
  object["pinB"] = motor.pinB;
  object["reversed"] = motor.reversed;
}

void addServoJson(JsonObject parent, const char* key, const ServoConfig& servo) {
  JsonObject object = parent.createNestedObject(key);
  object["pin"] = servo.pin;
  object["reverse"] = servo.reverse;
  object["minAngle"] = servo.minAngle;
  object["maxAngle"] = servo.maxAngle;
  object["homeAngle"] = servo.homeAngle;
  object["stepDegrees"] = servo.stepDegrees;
}

String buildSettingsStateJson() {
  DynamicJsonDocument document(1024);
  document["type"] = "settings_state";
  JsonObject state = document.createNestedObject("settings");
  state["motorsEnabled"] = settings.motorsEnabled;
  state["maxSpeed"] = settings.maxSpeed;
  state["maxYaw"] = settings.maxYaw;
  state["deadzone"] = settings.deadzone;
  state["expo"] = settings.expo;
  state["minPwm"] = settings.minPwm;
  state["mixMode"] = settings.mixMode;
  state["invertX"] = settings.invertX;
  state["invertY"] = settings.invertY;
  state["invertR"] = settings.invertR;
  JsonObject motors = state.createNestedObject("motors");
  addMotorJson(motors, "frontLeft", settings.frontLeft);
  addMotorJson(motors, "frontRight", settings.frontRight);
  addMotorJson(motors, "rearLeft", settings.rearLeft);
  addMotorJson(motors, "rearRight", settings.rearRight);
  JsonObject servos = state.createNestedObject("servos");
  addServoJson(servos, "servo1", settings.servo1);
  addServoJson(servos, "servo2", settings.servo2);
  return makeJson(document);
}

String buildTelemetryJson() {
  DynamicJsonDocument document(512);
  document["type"] = "telemetry";
  document["status"] = "ready";
  document["moveX"] = driveState.moveX;
  document["moveY"] = driveState.moveY;
  document["rotX"] = driveState.rotX;
  document["rotY"] = driveState.rotY;
  document["driveScale"] = driveState.driveScale;
  document["servo1Angle"] = settings.servo1.currentAngle;
  document["servo2Angle"] = settings.servo2.currentAngle;
  document["motorsEnabled"] = settings.motorsEnabled;
  document["uptimeMs"] = millis();
  document["lastCommandMs"] = driveState.lastCommandMs;
  document["heap"] = ESP.getFreeHeap();
  return makeJson(document);
}

void sendText(uint8_t clientId, String text) {
  if (clientId == kHttpDiagnosticClientId) return;
  webSocket.sendTXT(clientId, text);
}

void broadcastTelemetry() {
  String telemetry = buildTelemetryJson();
  webSocket.broadcastTXT(telemetry);
}

void stepServo(ServoConfig& servo, int direction) {
  int delta = servo.stepDegrees * direction;
  if (servo.reverse) delta *= -1;
  servo.currentAngle = clampInt(servo.currentAngle + delta, servo.minAngle, servo.maxAngle);
  servo.servo.write(servo.currentAngle);
}

void updateServoButtons() {
  if (driveState.servo1Dec && !driveState.lastServo1Dec) stepServo(settings.servo1, -1);
  if (driveState.servo1Inc && !driveState.lastServo1Inc) stepServo(settings.servo1, 1);
  if (driveState.servo2Dec && !driveState.lastServo2Dec) stepServo(settings.servo2, -1);
  if (driveState.servo2Inc && !driveState.lastServo2Inc) stepServo(settings.servo2, 1);
  driveState.lastServo1Dec = driveState.servo1Dec;
  driveState.lastServo1Inc = driveState.servo1Inc;
  driveState.lastServo2Dec = driveState.servo2Dec;
  driveState.lastServo2Inc = driveState.servo2Inc;
}

void mixAndDrive(float x, float y, float rotation) {
  float fl = y + x + rotation;
  float fr = y - x - rotation;
  float rl = y - x + rotation;
  float rr = y + x - rotation;
  const float maximum = max(max(fabsf(fl), fabsf(fr)), max(fabsf(rl), fabsf(rr)));
  if (maximum > 1.0f) {
    fl /= maximum;
    fr /= maximum;
    rl /= maximum;
    rr /= maximum;
  }
  motorWrite(settings.frontLeft, fl);
  motorWrite(settings.frontRight, fr);
  motorWrite(settings.rearLeft, rl);
  motorWrite(settings.rearRight, rr);
}

void mixAndDriveAlt(float lx, float ly, float rx, float ry) {
  float fr = ly + lx + ry - rx;
  float fl = ly - lx + ry + rx;
  float rr = ly - lx + ry - rx;
  float rl = ly + lx + ry + rx;
  const float maximum = max(max(fabsf(fl), fabsf(fr)), max(fabsf(rl), fabsf(rr)));
  if (maximum > 1.0f) {
    fl /= maximum;
    fr /= maximum;
    rl /= maximum;
    rr /= maximum;
  }
  motorWrite(settings.frontLeft, fl);
  motorWrite(settings.frontRight, fr);
  motorWrite(settings.rearLeft, rl);
  motorWrite(settings.rearRight, rr);
}

const MotorConfig& motorConfigForIndex(int index) {
  switch (index) {
    case 0:
      return settings.frontLeft;
    case 1:
      return settings.frontRight;
    case 2:
      return settings.rearLeft;
    case 3:
      return settings.rearRight;
    default:
      return settings.frontLeft;
  }
}

const char* motorTargetKey(int index) {
  switch (index) {
    case 0:
      return "front_left";
    case 1:
      return "front_right";
    case 2:
      return "rear_left";
    case 3:
      return "rear_right";
    default:
      return "";
  }
}

const char* motorLabel(int index) {
  switch (index) {
    case 0:
      return "Front Left";
    case 1:
      return "Front Right";
    case 2:
      return "Rear Left";
    case 3:
      return "Rear Right";
    default:
      return "Unknown";
  }
}

int motorIndexForTarget(const char* target) {
  if (strcmp(target, "front_left") == 0) return 0;
  if (strcmp(target, "front_right") == 0) return 1;
  if (strcmp(target, "rear_left") == 0) return 2;
  if (strcmp(target, "rear_right") == 0) return 3;
  return -1;
}

void clearMotorDiagnostic() {
  diagnosticState.active = false;
  diagnosticState.clientId = 0;
  diagnosticState.runAll = false;
  diagnosticState.currentMotorIndex = -1;
  diagnosticState.phase = 0;
  diagnosticState.phaseStartedMs = 0;
}

void beginMotorDiagnosticPulse(int motorIndex) {
  diagnosticState.currentMotorIndex = motorIndex;
  diagnosticState.phase = kDiagnosticPhaseForward;
  diagnosticState.phaseStartedMs = millis();
  stopAllMotors();
  motorWriteForced(motorConfigForIndex(motorIndex), 1.0f);
  Serial.printf("Motor diagnostic pulse started: %s\n", motorLabel(motorIndex));
}

void finishMotorDiagnostic(bool ok, const char* error = nullptr) {
  const char* actionName = diagnosticState.runAll ? "test_all_motors" : "test_motor";
  const char* target = diagnosticState.runAll ? nullptr : motorTargetKey(diagnosticState.currentMotorIndex);
  stopAllMotors();
  if (ok) {
    Serial.printf("Motor diagnostic completed: %s\n", actionName);
  } else {
    Serial.printf("Motor diagnostic failed: %s", actionName);
    if (error != nullptr && strlen(error) > 0) Serial.printf(" error=%s", error);
    Serial.println();
  }
  String result = buildActionResultJson(actionName, ok, error, target);
  sendText(diagnosticState.clientId, result);
  String response = buildSettingsStateJson();
  sendText(diagnosticState.clientId, response);
  clearMotorDiagnostic();
}

bool startMotorDiagnostic(uint8_t clientId, bool runAll, int motorIndex, String& error) {
  if (diagnosticState.active) {
    error = "A motor diagnostic action is already running.";
    return false;
  }
  diagnosticState.active = true;
  diagnosticState.clientId = clientId;
  diagnosticState.runAll = runAll;
  diagnosticState.phase = 0;
  diagnosticState.phaseStartedMs = 0;
  Serial.printf("Motor diagnostic started: %s", runAll ? "test_all_motors" : "test_motor");
  if (!runAll) Serial.printf(" target=%s", motorTargetKey(motorIndex));
  Serial.println();
  beginMotorDiagnosticPulse(runAll ? 0 : motorIndex);
  return true;
}

void updateMotorDiagnostic() {
  if (!diagnosticState.active) return;

  const unsigned long now = millis();
  switch (diagnosticState.phase) {
    case kDiagnosticPhaseForward:
      if (now - diagnosticState.phaseStartedMs >= kMotorTestForwardMs) {
        stopAllMotors();
        diagnosticState.phase = kDiagnosticPhasePause;
        diagnosticState.phaseStartedMs = now;
      }
      break;
    case kDiagnosticPhasePause:
      if (now - diagnosticState.phaseStartedMs >= kMotorTestPauseMs) {
        motorWriteForced(motorConfigForIndex(diagnosticState.currentMotorIndex), -1.0f);
        diagnosticState.phase = kDiagnosticPhaseReverse;
        diagnosticState.phaseStartedMs = now;
      }
      break;
    case kDiagnosticPhaseReverse:
      if (now - diagnosticState.phaseStartedMs >= kMotorTestReverseMs) {
        stopAllMotors();
        if (diagnosticState.runAll && diagnosticState.currentMotorIndex < 3) {
          beginMotorDiagnosticPulse(diagnosticState.currentMotorIndex + 1);
        } else {
          finishMotorDiagnostic(true);
        }
      }
      break;
    default:
      finishMotorDiagnostic(false, "Motor diagnostic entered an invalid state.");
      break;
  }
}

void updateDrive() {
  updateServoButtons();
  updateMotorDiagnostic();
  if (diagnosticState.active) return;

  if (millis() - driveState.lastCommandMs > kCommandTimeoutMs) {
    stopAllMotors();
    return;
  }

  float x = clampFloat(driveState.moveX, -1.0f, 1.0f);
  float y = clampFloat(driveState.moveY, -1.0f, 1.0f);
  float rx = clampFloat(driveState.rotX, -1.0f, 1.0f);
  float ry = clampFloat(driveState.rotY, -1.0f, 1.0f);
  if (settings.invertX) x *= -1.0f;
  if (settings.invertY) y *= -1.0f;
  if (settings.invertR) rx *= -1.0f;

  const float deadzone = settings.deadzone / 100.0f;
  x = applyDeadzone(x, deadzone);
  y = applyDeadzone(y, deadzone);
  rx = applyDeadzone(rx, deadzone);
  ry = applyDeadzone(ry, deadzone);
  const float expo = settings.expo / 100.0f;
  const float scale = clampFloat(driveState.driveScale / 100.0f, 0.0f, 1.0f);
  const float speed = (settings.maxSpeed / 100.0f) * scale;
  const float yaw = (settings.maxYaw / 100.0f) * scale;
  x = applyExpo(x, expo) * speed;
  y = applyExpo(y, expo) * speed;
  rx = applyExpo(rx, expo) * yaw;
  ry = applyExpo(ry, expo) * yaw;

  if (settings.mixMode == "alt_4_axis") {
    mixAndDriveAlt(x, y, rx, ry);
  } else {
    mixAndDrive(x, y, rx);
  }
}

void applyDriveField(const String& key, float value) {
  if (key.equalsIgnoreCase("MOVE_X") || key.equalsIgnoreCase("STEER")) {
    driveState.moveX = clampFloat(value, -1.0f, 1.0f);
  } else if (key.equalsIgnoreCase("MOVE_Y") || key.equalsIgnoreCase("THROTTLE")) {
    driveState.moveY = clampFloat(value, -1.0f, 1.0f);
  } else if (key.equalsIgnoreCase("ROT_X") || key.equalsIgnoreCase("AUX_X")) {
    driveState.rotX = clampFloat(value, -1.0f, 1.0f);
  } else if (key.equalsIgnoreCase("ROT_Y") || key.equalsIgnoreCase("AUX_Y")) {
    driveState.rotY = clampFloat(value, -1.0f, 1.0f);
  } else if (key.equalsIgnoreCase("DRIVE_SCALE")) {
    driveState.driveScale = clampInt(static_cast<int>(value), 0, 100);
  } else if (key.equalsIgnoreCase("LIMIT")) {
    driveState.driveScale = clampInt(static_cast<int>((value / 255.0f) * 100.0f), 0, 100);
  } else if (key.equalsIgnoreCase("SERVO_1_DEC") || key.equalsIgnoreCase("BTN_A")) {
    driveState.servo1Dec = value > 0.5f;
  } else if (key.equalsIgnoreCase("SERVO_1_INC") || key.equalsIgnoreCase("BTN_B")) {
    driveState.servo1Inc = value > 0.5f;
  } else if (key.equalsIgnoreCase("SERVO_2_DEC") || key.equalsIgnoreCase("BTN_C")) {
    driveState.servo2Dec = value > 0.5f;
  } else if (key.equalsIgnoreCase("SERVO_2_INC") || key.equalsIgnoreCase("BTN_D")) {
    driveState.servo2Inc = value > 0.5f;
  }
}

void parsePlainTextDrive(String packet) {
  packet.replace(";", " ");
  packet.replace(",", " ");
  int start = 0;
  while (start < packet.length()) {
    while (start < packet.length() && packet[start] == ' ') start++;
    int end = packet.indexOf(' ', start);
    if (end < 0) end = packet.length();
    String token = packet.substring(start, end);
    token.trim();
    if (token.length() > 0) {
      int separator = token.indexOf(':');
      if (separator < 0) separator = token.indexOf('=');
      if (separator > 0 && separator < token.length() - 1) {
        applyDriveField(token.substring(0, separator), token.substring(separator + 1).toFloat());
      }
    }
    start = end + 1;
  }
}

void parseJsonDrive(JsonObject object) {
  for (JsonPair pair : object) {
    if (pair.key().c_str() == nullptr || pair.value().is<JsonObject>()) continue;
    if (strcmp(pair.key().c_str(), "type") == 0) continue;
    if (pair.value().is<bool>()) {
      applyDriveField(pair.key().c_str(), pair.value().as<bool>() ? 1.0f : 0.0f);
    } else if (pair.value().is<int>() || pair.value().is<float>() || pair.value().is<double>()) {
      applyDriveField(pair.key().c_str(), pair.value().as<float>());
    }
  }
}

void applySettingsPatch(JsonObject patch) {
  bool servoSettingsChanged = false;

  if (patch.containsKey("motorsEnabled")) settings.motorsEnabled = patch["motorsEnabled"].as<bool>();
  if (patch.containsKey("maxSpeed")) settings.maxSpeed = clampInt(patch["maxSpeed"].as<int>(), 0, 100);
  if (patch.containsKey("maxYaw")) settings.maxYaw = clampInt(patch["maxYaw"].as<int>(), 0, 100);
  if (patch.containsKey("deadzone")) settings.deadzone = clampInt(patch["deadzone"].as<int>(), 0, 40);
  if (patch.containsKey("expo")) settings.expo = clampInt(patch["expo"].as<int>(), 0, 100);
  if (patch.containsKey("minPwm")) settings.minPwm = clampInt(patch["minPwm"].as<int>(), 0, 100);
  if (patch.containsKey("mixMode")) settings.mixMode = patch["mixMode"].as<String>();
  if (patch.containsKey("invertX")) settings.invertX = patch["invertX"].as<bool>();
  if (patch.containsKey("invertY")) settings.invertY = patch["invertY"].as<bool>();
  if (patch.containsKey("invertR")) settings.invertR = patch["invertR"].as<bool>();

  JsonObject motors = patch["motors"].as<JsonObject>();
  if (!motors.isNull()) {
    if (motors["frontLeft"]["reversed"].is<bool>()) settings.frontLeft.reversed = motors["frontLeft"]["reversed"].as<bool>();
    if (motors["frontRight"]["reversed"].is<bool>()) settings.frontRight.reversed = motors["frontRight"]["reversed"].as<bool>();
    if (motors["rearLeft"]["reversed"].is<bool>()) settings.rearLeft.reversed = motors["rearLeft"]["reversed"].as<bool>();
    if (motors["rearRight"]["reversed"].is<bool>()) settings.rearRight.reversed = motors["rearRight"]["reversed"].as<bool>();
  }

  JsonObject servos = patch["servos"].as<JsonObject>();
  if (!servos.isNull()) {
    servoSettingsChanged = true;
    JsonObject servo1 = servos["servo1"].as<JsonObject>();
    if (!servo1.isNull()) {
      if (servo1["reverse"].is<bool>()) settings.servo1.reverse = servo1["reverse"].as<bool>();
      if (servo1["minAngle"].is<int>()) settings.servo1.minAngle = servo1["minAngle"].as<int>();
      if (servo1["maxAngle"].is<int>()) settings.servo1.maxAngle = servo1["maxAngle"].as<int>();
      if (servo1["homeAngle"].is<int>()) settings.servo1.homeAngle = servo1["homeAngle"].as<int>();
      if (servo1["stepDegrees"].is<int>()) settings.servo1.stepDegrees = servo1["stepDegrees"].as<int>();
    }
    JsonObject servo2 = servos["servo2"].as<JsonObject>();
    if (!servo2.isNull()) {
      if (servo2["reverse"].is<bool>()) settings.servo2.reverse = servo2["reverse"].as<bool>();
      if (servo2["minAngle"].is<int>()) settings.servo2.minAngle = servo2["minAngle"].as<int>();
      if (servo2["maxAngle"].is<int>()) settings.servo2.maxAngle = servo2["maxAngle"].as<int>();
      if (servo2["homeAngle"].is<int>()) settings.servo2.homeAngle = servo2["homeAngle"].as<int>();
      if (servo2["stepDegrees"].is<int>()) settings.servo2.stepDegrees = servo2["stepDegrees"].as<int>();
    }
  }

  normalizeSettings(false);
  if (servoSettingsChanged) {
    settings.servo1.servo.write(settings.servo1.currentAngle);
    settings.servo2.servo.write(settings.servo2.currentAngle);
  }
}

bool applyPinPayload(JsonObject motors, JsonObject servos, String& error) {
  int flA = settings.frontLeft.pinA;
  int flB = settings.frontLeft.pinB;
  int frA = settings.frontRight.pinA;
  int frB = settings.frontRight.pinB;
  int rlA = settings.rearLeft.pinA;
  int rlB = settings.rearLeft.pinB;
  int rrA = settings.rearRight.pinA;
  int rrB = settings.rearRight.pinB;
  int s1Pin = settings.servo1.pin;
  int s2Pin = settings.servo2.pin;

  if (!motors.isNull()) {
    if (motors["frontLeft"]["pinA"].is<int>()) flA = motors["frontLeft"]["pinA"].as<int>();
    if (motors["frontLeft"]["pinB"].is<int>()) flB = motors["frontLeft"]["pinB"].as<int>();
    if (motors["frontRight"]["pinA"].is<int>()) frA = motors["frontRight"]["pinA"].as<int>();
    if (motors["frontRight"]["pinB"].is<int>()) frB = motors["frontRight"]["pinB"].as<int>();
    if (motors["rearLeft"]["pinA"].is<int>()) rlA = motors["rearLeft"]["pinA"].as<int>();
    if (motors["rearLeft"]["pinB"].is<int>()) rlB = motors["rearLeft"]["pinB"].as<int>();
    if (motors["rearRight"]["pinA"].is<int>()) rrA = motors["rearRight"]["pinA"].as<int>();
    if (motors["rearRight"]["pinB"].is<int>()) rrB = motors["rearRight"]["pinB"].as<int>();
  }
  if (!servos.isNull()) {
    if (servos["servo1"]["pin"].is<int>()) s1Pin = servos["servo1"]["pin"].as<int>();
    if (servos["servo2"]["pin"].is<int>()) s2Pin = servos["servo2"]["pin"].as<int>();
  }

  error = validateAllPins(flA, flB, frA, frB, rlA, rlB, rrA, rrB, s1Pin, s2Pin);
  if (error.length() > 0) return false;

  settings.frontLeft.pinA = flA;
  settings.frontLeft.pinB = flB;
  settings.frontRight.pinA = frA;
  settings.frontRight.pinB = frB;
  settings.rearLeft.pinA = rlA;
  settings.rearLeft.pinB = rlB;
  settings.rearRight.pinA = rrA;
  settings.rearRight.pinB = rrB;
  settings.servo1.pin = s1Pin;
  settings.servo2.pin = s2Pin;
  return applyHardwarePins(error);
}

bool resetDefaultsToHardware(String& error) {
  settings = defaults();
  normalizeSettings(true);
  Serial.println("Restoring default hardware mapping.");
  const bool ok = applyHardwarePins(error);
  if (ok) saveSettings();
  return ok;
}

bool handleProtocolMessage(uint8_t clientId, const String& packet) {
  if (packet.startsWith("AZDECK_PING:")) {
    String response = "AZDECK_PONG:" + packet.substring(String("AZDECK_PING:").length());
    sendText(clientId, response);
    return true;
  }

  DynamicJsonDocument document(2048);
  if (deserializeJson(document, packet) != DeserializationError::Ok) {
    return false;
  }
  if (!document["type"].is<const char*>()) {
    parseJsonDrive(document.as<JsonObject>());
    return true;
  }

  const char* type = document["type"];
  if (strcmp(type, "settings_get") == 0) {
    String response = buildSettingsStateJson();
    sendText(clientId, response);
    return true;
  }
  if (strcmp(type, "settings_patch") == 0) {
    applySettingsPatch(document["settings"].as<JsonObject>());
    saveSettings();
    String response = buildSettingsStateJson();
    sendText(clientId, response);
    return true;
  }
  if (strcmp(type, "pins_apply") == 0) {
    if (diagnosticState.active) {
      const char* error = "A motor diagnostic action is already running.";
      Serial.printf("pins_apply rejected: %s\n", error);
      String result = buildActionResultJson("pins_apply", false, error);
      sendText(clientId, result);
      return true;
    }

    String error;
    const bool ok = applyPinPayload(
      document["motors"].as<JsonObject>(),
      document["servos"].as<JsonObject>(),
      error);
    if (!ok) Serial.printf("pins_apply failed: %s\n", error.c_str());
    String result = buildActionResultJson("pins_apply", ok, ok ? nullptr : error.c_str());
    sendText(clientId, result);
    if (ok) {
      saveSettings();
      String response = buildSettingsStateJson();
      sendText(clientId, response);
    }
    return true;
  }
  if (strcmp(type, "action") == 0) {
    const char* name = document["name"] | "action";
    const char* target = document["target"] | "";
    if (strcmp(name, "reset_defaults") == 0) {
      if (diagnosticState.active) {
        const char* error = "A motor diagnostic action is already running.";
        String result = buildActionResultJson(name, false, error);
        sendText(clientId, result);
        return true;
      }
      String error;
      const bool ok = resetDefaultsToHardware(error);
      if (!ok) Serial.printf("reset_defaults failed: %s\n", error.c_str());
      String result = buildActionResultJson(name, ok, ok ? nullptr : error.c_str());
      sendText(clientId, result);
      String response = buildSettingsStateJson();
      sendText(clientId, response);
      return true;
    }
    if (strcmp(name, "test_all_motors") == 0) {
      String error;
      const bool ok = startMotorDiagnostic(clientId, true, 0, error);
      if (!ok) {
        Serial.printf("Motor diagnostic rejected: %s\n", error.c_str());
        String result = buildActionResultJson(name, false, error.c_str());
        sendText(clientId, result);
      }
      return true;
    }
    if (strcmp(name, "test_motor") == 0) {
      const int motorIndex = motorIndexForTarget(target);
      if (motorIndex < 0) {
        String error = "Unknown motor target: " + String(target);
        Serial.println(error);
        String result = buildActionResultJson(name, false, error.c_str(), target);
        sendText(clientId, result);
        return true;
      }
      String error;
      const bool ok = startMotorDiagnostic(clientId, false, motorIndex, error);
      if (!ok) {
        Serial.printf("Motor diagnostic rejected: %s\n", error.c_str());
        String result = buildActionResultJson(name, false, error.c_str(), target);
        sendText(clientId, result);
      }
      return true;
    }
  }
  return false;
}

String payloadToString(const uint8_t* payload, size_t length) {
  String text;
  text.reserve(length);
  for (size_t index = 0; index < length; index++) text += static_cast<char>(payload[index]);
  return text;
}

void handlePacket(uint8_t clientId, const String& packet) {
  driveState.lastPacket = packet;
  driveState.lastCommandMs = millis();
  if (handleProtocolMessage(clientId, packet)) return;
  parsePlainTextDrive(packet);
}

void handleWebSocketEvent(uint8_t clientId, WStype_t type, uint8_t* payload, size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      String hello = "status:ready ip:" + WiFi.softAPIP().toString() + " port:" + String(kWebSocketPort);
      sendText(clientId, hello);
      String telemetry = buildTelemetryJson();
      sendText(clientId, telemetry);
      break;
    }
    case WStype_TEXT:
    case WStype_BIN: {
      handlePacket(clientId, payloadToString(payload, length));
      String telemetry = buildTelemetryJson();
      sendText(clientId, telemetry);
      break;
    }
    default:
      break;
  }
}

void addSettingsHttpHeaders() {
  httpServer.sendHeader("X-AzDeck-Settings", "1");
  httpServer.sendHeader("Cache-Control", "no-store");
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
}

void handleSettingsHead() {
  addSettingsHttpHeaders();
  httpServer.send(200, "text/html; charset=utf-8", "");
}

// Compact settings page for Custom Tabs. Loads/saves via /api/*.
static const char kSettingsHtml[] PROGMEM = R"HTML(<!doctype html>
<html><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>AzDeck Settings</title>
<style>
body{font:14px/1.35 system-ui,sans-serif;margin:12px;background:#111;color:#eee}
h1{font-size:1.2rem;margin:0 0 12px}
h2{font-size:1rem;margin:18px 0 8px;color:#9cf}
label{display:flex;justify-content:space-between;gap:8px;align-items:center;margin:6px 0}
input,select,button{font:inherit}
input[type=number]{width:5.5rem}
.row{display:flex;flex-wrap:wrap;gap:8px;margin:8px 0}
button{padding:8px 12px;border-radius:8px;border:0;background:#2a6;color:#fff}
button.secondary{background:#345}
button.danger{background:#a33}
#status{min-height:1.2em;color:#9c9;margin-top:8px}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:6px 12px}
@media(max-width:520px){.grid{grid-template-columns:1fr}}
</style></head><body>
<h1>AzDeck Mecanum</h1>
<p id="status">Loading…</p>
<form id="drive">
<h2>Drive</h2>
<label>Motors enabled <input type="checkbox" id="motorsEnabled"></label>
<label>Max speed <input type="number" id="maxSpeed" min="0" max="100"></label>
<label>Max yaw <input type="number" id="maxYaw" min="0" max="100"></label>
<label>Deadzone <input type="number" id="deadzone" min="0" max="40"></label>
<label>Expo <input type="number" id="expo" min="0" max="100"></label>
<label>Min PWM <input type="number" id="minPwm" min="0" max="100"></label>
<label>Mix mode
<select id="mixMode"><option value="standard">standard</option><option value="alt_4_axis">alt_4_axis</option></select>
</label>
<label>Invert X <input type="checkbox" id="invertX"></label>
<label>Invert Y <input type="checkbox" id="invertY"></label>
<label>Invert R <input type="checkbox" id="invertR"></label>
<div class="row"><button type="submit">Save drive</button></div>
</form>
<form id="pins">
<h2>Pins</h2>
<div class="grid">
<label>FL A <input type="number" id="flA"></label><label>FL B <input type="number" id="flB"></label>
<label>FR A <input type="number" id="frA"></label><label>FR B <input type="number" id="frB"></label>
<label>RL A <input type="number" id="rlA"></label><label>RL B <input type="number" id="rlB"></label>
<label>RR A <input type="number" id="rrA"></label><label>RR B <input type="number" id="rrB"></label>
<label>Servo1 <input type="number" id="s1Pin"></label><label>Servo2 <input type="number" id="s2Pin"></label>
</div>
<label>FL reverse <input type="checkbox" id="flRev"></label>
<label>FR reverse <input type="checkbox" id="frRev"></label>
<label>RL reverse <input type="checkbox" id="rlRev"></label>
<label>RR reverse <input type="checkbox" id="rrRev"></label>
<div class="row"><button type="submit">Apply pins</button></div>
</form>
<form id="servos">
<h2>Servos</h2>
<div class="grid">
<label>S1 reverse <input type="checkbox" id="s1Rev"></label><label>S2 reverse <input type="checkbox" id="s2Rev"></label>
<label>S1 min <input type="number" id="s1Min" min="0" max="180"></label><label>S1 max <input type="number" id="s1Max" min="0" max="180"></label>
<label>S1 home <input type="number" id="s1Home" min="0" max="180"></label><label>S1 step <input type="number" id="s1Step" min="1" max="30"></label>
<label>S2 min <input type="number" id="s2Min" min="0" max="180"></label><label>S2 max <input type="number" id="s2Max" min="0" max="180"></label>
<label>S2 home <input type="number" id="s2Home" min="0" max="180"></label><label>S2 step <input type="number" id="s2Step" min="1" max="30"></label>
</div>
<div class="row"><button type="submit">Save servos</button></div>
</form>
<h2>Actions</h2>
<div class="row">
<button type="button" class="secondary" id="testAll">Test all motors</button>
<button type="button" class="secondary" id="testFl">Test FL</button>
<button type="button" class="danger" id="reset">Reset defaults</button>
</div>
<script>
const $=id=>document.getElementById(id);
const status=m=>{ $('status').textContent=m; };
async function load(){
  const r=await fetch('/api/settings');
  const j=await r.json();
  const s=j.settings||j;
  $('motorsEnabled').checked=!!s.motorsEnabled;
  ['maxSpeed','maxYaw','deadzone','expo','minPwm'].forEach(k=>$(k).value=s[k]);
  $('mixMode').value=s.mixMode||'standard';
  $('invertX').checked=!!s.invertX; $('invertY').checked=!!s.invertY; $('invertR').checked=!!s.invertR;
  const m=s.motors||{};
  const setM=(id,mot,key)=>{ $(id).value=mot[key]; };
  setM('flA',m.frontLeft||{},'pinA'); setM('flB',m.frontLeft||{},'pinB'); $('flRev').checked=!!(m.frontLeft&&m.frontLeft.reversed);
  setM('frA',m.frontRight||{},'pinA'); setM('frB',m.frontRight||{},'pinB'); $('frRev').checked=!!(m.frontRight&&m.frontRight.reversed);
  setM('rlA',m.rearLeft||{},'pinA'); setM('rlB',m.rearLeft||{},'pinB'); $('rlRev').checked=!!(m.rearLeft&&m.rearLeft.reversed);
  setM('rrA',m.rearRight||{},'pinA'); setM('rrB',m.rearRight||{},'pinB'); $('rrRev').checked=!!(m.rearRight&&m.rearRight.reversed);
  const sv=s.servos||{};
  $('s1Pin').value=(sv.servo1||{}).pin; $('s2Pin').value=(sv.servo2||{}).pin;
  $('s1Rev').checked=!!(sv.servo1&&sv.servo1.reverse); $('s2Rev').checked=!!(sv.servo2&&sv.servo2.reverse);
  $('s1Min').value=(sv.servo1||{}).minAngle; $('s1Max').value=(sv.servo1||{}).maxAngle;
  $('s1Home').value=(sv.servo1||{}).homeAngle; $('s1Step').value=(sv.servo1||{}).stepDegrees;
  $('s2Min').value=(sv.servo2||{}).minAngle; $('s2Max').value=(sv.servo2||{}).maxAngle;
  $('s2Home').value=(sv.servo2||{}).homeAngle; $('s2Step').value=(sv.servo2||{}).stepDegrees;
  status('Ready');
}
async function post(url,body){
  status('Saving…');
  const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
  const t=await r.text();
  if(!r.ok){ status(t||('HTTP '+r.status)); return; }
  status('Saved');
  await load();
}
$('drive').onsubmit=e=>{
  e.preventDefault();
  post('/api/settings',{
    motorsEnabled:$('motorsEnabled').checked,
    maxSpeed:+$('maxSpeed').value, maxYaw:+$('maxYaw').value,
    deadzone:+$('deadzone').value, expo:+$('expo').value, minPwm:+$('minPwm').value,
    mixMode:$('mixMode').value,
    invertX:$('invertX').checked, invertY:$('invertY').checked, invertR:$('invertR').checked,
    motors:{
      frontLeft:{reversed:$('flRev').checked},
      frontRight:{reversed:$('frRev').checked},
      rearLeft:{reversed:$('rlRev').checked},
      rearRight:{reversed:$('rrRev').checked}
    }
  });
};
$('pins').onsubmit=e=>{
  e.preventDefault();
  post('/api/pins',{motors:{
    frontLeft:{pinA:+$('flA').value,pinB:+$('flB').value},
    frontRight:{pinA:+$('frA').value,pinB:+$('frB').value},
    rearLeft:{pinA:+$('rlA').value,pinB:+$('rlB').value},
    rearRight:{pinA:+$('rrA').value,pinB:+$('rrB').value}
  },servos:{servo1:{pin:+$('s1Pin').value},servo2:{pin:+$('s2Pin').value}}});
};
$('servos').onsubmit=e=>{
  e.preventDefault();
  post('/api/settings',{servos:{
    servo1:{reverse:$('s1Rev').checked,minAngle:+$('s1Min').value,maxAngle:+$('s1Max').value,homeAngle:+$('s1Home').value,stepDegrees:+$('s1Step').value},
    servo2:{reverse:$('s2Rev').checked,minAngle:+$('s2Min').value,maxAngle:+$('s2Max').value,homeAngle:+$('s2Home').value,stepDegrees:+$('s2Step').value}
  }});
};
const act=(name,target)=>post('/api/action',target?{name,target}:{name});
$('testAll').onclick=()=>act('test_all_motors');
$('testFl').onclick=()=>act('test_motor','front_left');
$('reset').onclick=()=>{ if(confirm('Restore defaults?')) act('reset_defaults'); };
load().catch(err=>status(String(err)));
</script>
</body></html>)HTML";

void handleSettingsGet() {
  addSettingsHttpHeaders();
  httpServer.send_P(200, "text/html; charset=utf-8", kSettingsHtml);
}

void handleApiSettingsGet() {
  addSettingsHttpHeaders();
  httpServer.send(200, "application/json", buildSettingsStateJson());
}

void handleApiSettingsPost() {
  DynamicJsonDocument document(2048);
  const DeserializationError err = deserializeJson(document, httpServer.arg("plain"));
  if (err) {
    httpServer.send(400, "text/plain", "Invalid JSON");
    return;
  }
  JsonObject patch = document.as<JsonObject>();
  if (document["settings"].is<JsonObject>()) {
    patch = document["settings"].as<JsonObject>();
  }
  applySettingsPatch(patch);
  saveSettings();
  addSettingsHttpHeaders();
  httpServer.send(200, "application/json", buildSettingsStateJson());
}

void handleApiPinsPost() {
  if (diagnosticState.active) {
    httpServer.send(409, "text/plain", "A motor diagnostic action is already running.");
    return;
  }
  DynamicJsonDocument document(2048);
  const DeserializationError err = deserializeJson(document, httpServer.arg("plain"));
  if (err) {
    httpServer.send(400, "text/plain", "Invalid JSON");
    return;
  }
  String error;
  const bool ok = applyPinPayload(
    document["motors"].as<JsonObject>(),
    document["servos"].as<JsonObject>(),
    error);
  if (!ok) {
    httpServer.send(400, "text/plain", error);
    return;
  }
  saveSettings();
  addSettingsHttpHeaders();
  httpServer.send(200, "application/json", buildSettingsStateJson());
}

void handleApiActionPost() {
  DynamicJsonDocument document(512);
  const DeserializationError err = deserializeJson(document, httpServer.arg("plain"));
  if (err) {
    httpServer.send(400, "text/plain", "Invalid JSON");
    return;
  }
  const char* name = document["name"] | "";
  const char* target = document["target"] | "";
  if (strcmp(name, "reset_defaults") == 0) {
    if (diagnosticState.active) {
      httpServer.send(409, "text/plain", "A motor diagnostic action is already running.");
      return;
    }
    String error;
    const bool ok = resetDefaultsToHardware(error);
    if (!ok) {
      httpServer.send(400, "text/plain", error);
      return;
    }
    addSettingsHttpHeaders();
    httpServer.send(200, "application/json", buildSettingsStateJson());
    return;
  }
  if (strcmp(name, "test_all_motors") == 0) {
    String error;
    if (!startMotorDiagnostic(kHttpDiagnosticClientId, true, 0, error)) {
      httpServer.send(409, "text/plain", error);
      return;
    }
    httpServer.send(200, "application/json", "{\"ok\":true,\"name\":\"test_all_motors\"}");
    return;
  }
  if (strcmp(name, "test_motor") == 0) {
    const int motorIndex = motorIndexForTarget(target);
    if (motorIndex < 0) {
      httpServer.send(400, "text/plain", "Unknown motor target");
      return;
    }
    String error;
    if (!startMotorDiagnostic(kHttpDiagnosticClientId, false, motorIndex, error)) {
      httpServer.send(409, "text/plain", error);
      return;
    }
    httpServer.send(200, "application/json", "{\"ok\":true,\"name\":\"test_motor\"}");
    return;
  }
  httpServer.send(400, "text/plain", "Unknown action");
}

void setupHttpServer() {
  httpServer.on("/settings", HTTP_HEAD, handleSettingsHead);
  httpServer.on("/settings", HTTP_GET, handleSettingsGet);
  httpServer.on("/api/settings", HTTP_GET, handleApiSettingsGet);
  httpServer.on("/api/settings", HTTP_POST, handleApiSettingsPost);
  httpServer.on("/api/pins", HTTP_POST, handleApiPinsPost);
  httpServer.on("/api/action", HTTP_POST, handleApiActionPost);
  httpServer.begin();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  preferences.begin("azdeck", false);
  loadSettings();
  String error;
  if (!applyHardwarePins(error)) {
    Serial.printf("Saved hardware mapping rejected: %s\n", error.c_str());
    if (resetDefaultsToHardware(error)) {
      Serial.println("Restored default hardware mapping after validation failure.");
    } else {
      Serial.printf("Default hardware mapping failed: %s\n", error.c_str());
    }
  } else {
    Serial.println("Loaded saved hardware mapping.");
  }

  WiFi.mode(WIFI_AP);
  WiFi.persistent(false);
  WiFi.softAPConfig(kApIp, kApGateway, kApSubnet);
  WiFi.softAP(kApSsid, kApPassword);

  webSocket.begin();
  webSocket.onEvent(handleWebSocketEvent);
  setupHttpServer();

  Serial.println();
  Serial.println("AzDeck Mecanum ESP32 WebSocket node");
  Serial.printf("SSID: %s\n", kApSsid);
  Serial.printf("Password: %s\n", kApPassword);
  Serial.printf("WebSocket URL: ws://%s:%u\n", WiFi.softAPIP().toString().c_str(), kWebSocketPort);
  Serial.printf("Settings URL: http://%s/settings\n", WiFi.softAPIP().toString().c_str());
}

void loop() {
  webSocket.loop();
  httpServer.handleClient();
  updateDrive();
  if (millis() - lastTelemetryMs >= kTelemetryIntervalMs) {
    lastTelemetryMs = millis();
    broadcastTelemetry();
  }
}
