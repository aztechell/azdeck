# Простое общее руководство AzDeck по Arduino/ESP

[English version](./ARDUINO_ESP_GUIDE.md)

Это общий гайд.

Не про mecanum.
Не про конкретного робота.

Смысл такой:

- в приложении ты создаёшь элементы управления
- каждому элементу задаёшь имя канала
- в прошивке читаешь эти же каналы
- и делаешь нужное действие

## Главная идея

AzDeck не заставляет тебя использовать какие-то “магические” команды.

Ты сам решаешь, как назвать канал:

- `LED`
- `MOTOR`
- `SERVO_X`
- `ARM_UP`
- `LEFT`
- `RIGHT`
- `SPEED`

Главное правило:

`название в приложении == название в коде`

Если в приложении ты написал канал `LED`, то и в прошивке должен искать `LED`.

## Как это работает

Очень просто:

1. В AzDeck создаёшь кнопку, слайдер или джойстик.
2. Привязываешь к нему канал.
3. AzDeck отправляет значение этого канала.
4. ESP принимает пакет.
5. Ты в коде читаешь это значение.
6. Включаешь пин, мотор, серву или что угодно.

## Что нужно поставить

- `Arduino IDE`
- для ESP32: пакет плат `esp32` от `Espressif Systems`
- для ESP8266: пакет плат `esp8266` от `ESP8266 Community`

Библиотеки:

- `WebSockets` от `Markus Sattler`
- `ArduinoJson` от `Benoit Blanchon`
- `ESP32Servo`, если на ESP32 нужны сервы
- `Preferences`, если на ESP32 нужны сохраняемые настройки

## Стандартная связь в этом репо

Обычно здесь так:

- Wi-Fi: `AzDeck-Test`
- пароль: `azdeck123`
- WebSocket: `ws://192.168.4.1:81`

Но это тоже можно поменять.

## Самое важное правило

Сначала придумай не код.

Сначала придумай таблицу:

| Что в приложении | Канал | Что делает |
|---|---|---|
| Кнопка | `LED` | включает свет |
| Слайдер | `SPEED` | меняет скорость |
| Джойстик X | `TURN` | поворот |
| Джойстик Y | `GAS` | газ |

Вот это и есть твой договор между приложением и прошивкой.

## Пример 1. Кнопка

### В приложении

Сделал кнопку.

Канал:

```text
LED
```

### В коде

Если пришёл `LED = 1`, включаем свет.
Если `LED = 0`, выключаем.

```cpp
const int ledPin = 2;
int ledValue = 0;

void setup() {
  pinMode(ledPin, OUTPUT);
}

void applyLed() {
  digitalWrite(ledPin, ledValue ? HIGH : LOW);
}
```

Парсинг JSON:

```cpp
if (doc["LED"].is<int>()) {
  ledValue = doc["LED"].as<int>();
  applyLed();
}
```

## Пример 2. Слайдер

### В приложении

Сделал слайдер.

Канал:

```text
SPEED
```

### В коде

```cpp
int speedValue = 0;

if (doc["SPEED"].is<int>()) {
  speedValue = doc["SPEED"].as<int>();
}
```

Теперь `speedValue` можно подать на PWM.

## Пример 3. Джойстик

### В приложении

Сделал джойстик.

Дал два канала:

```text
TURN
GAS
```

### В коде

```cpp
float turnValue = 0.0f;
float gasValue = 0.0f;

if (doc["TURN"].is<float>()) {
  turnValue = doc["TURN"].as<float>();
}

if (doc["GAS"].is<float>()) {
  gasValue = doc["GAS"].as<float>();
}
```

Потом уже сам решаешь, как использовать:

- `turnValue` для поворота
- `gasValue` для движения вперёд/назад

## Пример 4. Серва

### В приложении

Можно сделать:

- кнопку `SERVO_OPEN`
- кнопку `SERVO_CLOSE`

или:

- слайдер `SERVO_ANGLE`

### В коде

Кнопками:

```cpp
if (doc["SERVO_OPEN"].is<int>() && doc["SERVO_OPEN"].as<int>() == 1) {
  myServo.write(180);
}

if (doc["SERVO_CLOSE"].is<int>() && doc["SERVO_CLOSE"].as<int>() == 1) {
  myServo.write(0);
}
```

Слайдером:

```cpp
if (doc["SERVO_ANGLE"].is<int>()) {
  int angle = doc["SERVO_ANGLE"].as<int>();
  myServo.write(angle);
}
```

## Минимальный рабочий шаблон

```cpp
#include <ArduinoJson.h>
#include <WebSocketsServer.h>
#include <WiFi.h>

const char kApSsid[] = "AzDeck-Test";
const char kApPassword[] = "azdeck123";
const uint16_t kWebSocketPort = 81;

WebSocketsServer webSocket(kWebSocketPort);

void handleJson(const String& packet) {
  DynamicJsonDocument doc(256);
  DeserializationError error = deserializeJson(doc, packet);

  if (error) {
    Serial.println("JSON error");
    return;
  }

  // Здесь читаешь свои каналы:
  // LED, SPEED, TURN, GAS, ARM, SERVO_ANGLE и так далее
}

void onWsEvent(uint8_t clientId, WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_TEXT) {
    String packet = String((char*)payload).substring(0, length);
    Serial.println(packet);
    handleJson(packet);
  }
}

void setup() {
  Serial.begin(115200);
  WiFi.softAP(kApSsid, kApPassword);
  webSocket.begin();
  webSocket.onEvent(onWsEvent);
}

void loop() {
  webSocket.loop();
}
```

## Как думать правильно

Не думай так:

- “какие команды бывают правильные?”

Думай так:

- “какие каналы мне нужны для моего робота?”

Примеры:

Для лампочки:

- `LED`

Для машинки:

- `LEFT_MOTOR`
- `RIGHT_MOTOR`

Для манипулятора:

- `BASE`
- `ELBOW`
- `GRIP`

Для танка:

- `LEFT`
- `RIGHT`

## Как отправлять телеметрию обратно

Если хочешь показать данные в AzDeck, отправляй JSON назад.

Пример:

```cpp
String telemetryJson() {
  DynamicJsonDocument doc(128);
  doc["type"] = "telemetry";
  doc["temp"] = 24;
  doc["voltage"] = 7.4;

  String out;
  serializeJson(doc, out);
  return out;
}
```

И потом:

```cpp
String msg = telemetryJson();
webSocket.broadcastTXT(msg);
```

## Если нужны настройки из приложения

Это уже не про обычные каналы.
Это отдельный служебный протокол.

Его лучше не переименовывать.

AzDeck ждёт такие сообщения:

```json
{"type":"settings_get"}
{"type":"settings_patch","settings":{...}}
{"type":"pins_apply","motors":{...},"servos":{...}}
{"type":"action","name":"test_all_motors"}
```

И ждёт такие ответы:

```json
{"type":"settings_state","settings":{...}}
{"type":"action_result","name":"pins_apply","ok":true}
{"type":"telemetry", ...}
```

Важно:

- свои каналы управления ты можешь называть сам
- служебные `type` для панели настроек лучше не менять

## Что брать за основу

Если нужен простой тест связи:

- `esp32_cam_websocket_test`
- `esp8266_websocket_test`

Если нужен большой пример с моторами, сервами и настройками:

- `esp32_mecanum_websocket`

Но гайд не про mecanum.

Этот скетч здесь просто как большой пример того, как можно организовать код.

## Порядок работы

Делай так:

1. Сначала придумай каналы.
2. Потом сделай элементы в приложении.
3. Потом в коде начни читать эти каналы.
4. Потом подключай моторы и сервы.
5. Потом добавляй телеметрию.
6. Потом настройки.

## Полезный способ проверки

Сначала вообще ничего не подключай к моторам.

Просто печатай в `Serial`:

```cpp
Serial.println(packet);
```

Потом так:

```cpp
if (doc["LED"].is<int>()) {
  Serial.println(doc["LED"].as<int>());
}
```

Если в Serial всё видно правильно, значит связь и парсинг уже работают.

Только после этого подключай настоящее железо.

## Частые ошибки

- канал в приложении называется `LED`, а в коде ты ищешь `LIGHT`
- приложение шлёт число, а ты читаешь не тот тип
- забыл `webSocket.loop()` в `loop()`
- используешь слишком длинный `delay()`
- не печатаешь входящие пакеты в `Serial`
- сразу начал крутить моторы, не проверив парсинг

## Самая короткая формула

Запомни:

```text
что назвал в приложении
=
то ищешь в прошивке
```

Вот и весь главный принцип.

## Android Bluetooth test sketches

### `esp32_ble_azdeck_test`

- Android BLE test target for the new in-app BLE picker
- Device name: `AzDeck BLE`
- Service UUID: `6E400001-B5A3-F393-E0A9-E50E24DCCA9E`
- Write UUID: `6E400002-B5A3-F393-E0A9-E50E24DCCA9E`
- Notify UUID: `6E400003-B5A3-F393-E0A9-E50E24DCCA9E`
- App setup: transport `BLE`, then pick device and matching GATT endpoints

### `esp32_classic_bt_test`

- Android Classic Bluetooth / SPP test target
- Device name: `AzDeck Classic`
- SPP UUID: `00001101-0000-1000-8000-00805F9B34FB`
- Wire format: newline-delimited UTF-8 packets
- App setup: pair in Android first, then use transport `SPP` and `Pick Bluetooth Device`
