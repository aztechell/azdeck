# Протокол обмена AzDeck

[English version](./PROTOCOL.md)

Этот документ описывает протокол, фактически реализованный в AzDeck 1.1.0. Это
фиксация текущего wire-поведения, а не новая версия протокола.

Для новых прошивок рекомендуется JSON. Plain Text остаётся удобным для простых
контроллеров и ручной отладки.

## 1. Уровни протокола

AzDeck разделяет транспорт и формат полезной нагрузки:

1. Транспорт передаёт один UTF-8 пакет между приложением и контроллером.
2. Сериализатор представляет текущие каналы управления как JSON или Plain Text.
3. Контроллер может отправлять телеметрию обратно в приложение.
4. Профиль ESP32 mecanum добавляет расширение настроек, работающее через WebSocket.

Названия каналов управления задаёт пользователь. Прошивка получает ключ,
указанный в `outputKey` правила команды. Имена служебных сообщений и полей
фиксированы и чувствительны к регистру.

## 2. Кодировка и границы сообщений

Все описанные пакеты используют UTF-8. Нельзя рассчитывать на завершающий
нулевой байт.

| Транспорт | Приложение -> контроллер | Контроллер -> приложение | Граница сообщения |
|---|---|---|---|
| WebSocket | Один **binary frame** на пакет | Принимаются text и binary frames | Один frame = одно сообщение. Прошивка обязана принимать `WStype_TEXT` и `WStype_BIN`. |
| UDP | Один datagram на пакет | Один datagram на пакет | Один datagram = одно сообщение. |
| BLE | Одна запись в настроенную Write characteristic | Одна notification из необязательной Notify characteristic | Одна write/notification считается одним сообщением. Пакет должен помещаться в согласованный размер GATT. |
| Bluetooth SPP | UTF-8 пакет с LF (`0x0A`) в конце | Байты накапливаются до LF; CR перед ним удаляется | Одна строка = одно сообщение. |
| TCP | Запись сырых байтов без разделителя | Каждый полученный socket chunk сейчас разбирается как отдельное сообщение | TCP не сохраняет границы записей. В AzDeck пока нет TCP framing/reassembly; для надёжных границ лучше WebSocket, UDP, BLE или SPP. |

### Callback WebSocket

AzDeck записывает `Uint8List`, поэтому библиотека Markus Sattler WebSockets
передаёт обычные команды приложения как `WStype_BIN`. Текстовые кадры тоже стоит
принимать для браузерных и ручных тестов:

```cpp
if (type == WStype_TEXT || type == WStype_BIN) {
  handlePacket(payload, length);
}
```

Строку нужно создавать с явным `length`: WebSocket payload не обязан
заканчиваться нулём.

## 3. Управление: приложение -> контроллер

AzDeck отправляет снимок всех текущих значений каналов. Пакет не является
одиночным событием кнопки или изменением одного поля. Контроллер должен обновить
все известные ключи и проигнорировать неизвестные.

Приложение отправляет:

- один снимок сразу после установления соединения;
- снимок через 45 мс после последнего изменения управления;
- снимок каждые 120 мс, пока джойстик, D-pad или слайдер отличается от
  начального положения.

Обычные control-пакеты не подтверждаются. Прошивка с движущимися механизмами
должна остановить их, если команды не приходят примерно 300-500 мс. Mecanum
прошивка использует тайм-аут 350 мс.

### JSON (рекомендуется)

JSON-команда — плоский объект без поля `type`:

```json
{"THROTTLE":0.5,"STEER":-0.2,"GRIP":1}
```

Ключи задаются в профиле. Текущие controls формируют числовые значения;
прошивка может трактовать `0`/`1` как false/true. Вложенные объекты не следует
использовать для обычного управления: они зарезервированы для service messages.

Пример разбора:

```cpp
JsonObject values = document.as<JsonObject>();
if (values["THROTTLE"].is<float>()) {
  throttle = constrain(values["THROTTLE"].as<float>(), -1.0f, 1.0f);
}
```

### Plain Text (совместимость)

AzDeck формирует разделённые пробелом токены `KEY:value` в порядке правил профиля:

```text
THROTTLE:0.5 STEER:-0.2 GRIP:1
```

Примеры прошивок дополнительно понимают `=`, точку с запятой и запятую, но
приложение не обязано использовать эти варианты.

## 4. Телеметрия: контроллер -> приложение

Рекомендуемый формат телеметрии — JSON:

```json
{"type":"telemetry","battery":87,"speed":42,"ready":true}
```

Если `type` равен `telemetry`, AzDeck удаляет это поле и показывает оставшиеся
значения в runtime/debug UI. JSON-объект без `type` тоже принимается. Поля могут
содержать числа, строки, boolean, массивы и вложенные объекты.

Для простых устройств допускается Plain Text:

```text
battery:87 speed:42 status:ready
```

AzDeck делит Plain Text по пробелам и точкам с запятой и принимает `:` или `=`.
Повреждённые токены игнорируются. На одну транспортную границу из раздела 2
нужно отправлять ровно один telemetry-объект.

Телеметрия асинхронна и не подтверждает control-пакеты. Интервала 250-1000 мс
обычно достаточно; нельзя перегружать BLE или serial канал.

## 5. Измерение задержки WebSocket

Для WebSocket-профиля AzDeck примерно каждые две секунды отправляет Plain Text:

```text
AZDECK_PING:1723456789012
```

Нужно вернуть тот же token:

```text
AZDECK_PONG:1723456789012
```

Это необязательная функция. Если ответ не реализован, соединение продолжит
работать, но приложение не покажет latency. Ping/pong не являются JSON и не
должны попадать в control parser.

## 6. Расширение Mecanum Runtime

Расширение используется только профилем **Mecanum Car + WebSocket**. Все
сообщения — JSON-объекты с чувствительным к регистру `type`. Каждый ответ должен
отправляться отдельным WebSocket frame.

### Чтение настроек

Запрос:

```json
{"type":"settings_get"}
```

Форма обязательного ответа в течение 2 секунд (здесь сокращена):

```json
{"type":"settings_state","settings":{"motorsEnabled":true}}
```

Реальный `settings_state.settings` должен содержать полный объект настроек, а
не только показанное сокращённое поле или изменённые значения.

### Изменение настроек

Запрос:

```json
{"type":"settings_patch","settings":{"maxSpeed":70,"invertX":false}}
```

`settings` является глубоким partial-объектом. Нужно применить известные поля,
ограничить их диапазонами ниже, сохранить и вернуть полный `settings_state` в
течение 2 секунд. Отдельный `action_result` не ожидается.

### Применение GPIO

Запрос:

```json
{
  "type":"pins_apply",
  "motors":{"frontLeft":{"pinA":19,"pinB":21}},
  "servos":{"servo1":{"pin":4}}
}
```

Первый ответ:

```json
{"type":"action_result","name":"pins_apply","ok":true}
```

После успеха отдельным frame отправляется полный `settings_state`. При ошибке
отправляется только отрицательный результат:

```json
{"type":"action_result","name":"pins_apply","ok":false,"error":"Pins must be unique."}
```

Текущая прошивка разрешает только GPIO `4, 13, 14, 16, 17, 18, 19, 21, 22, 23,
25, 26, 27, 32, 33`, требует уникальности всех назначенных пинов и запрещает их
изменение во время диагностики моторов.

### Actions

```json
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Допустимые targets: `front_left`, `front_right`, `rear_left`, `rear_right`.
Итоговый ответ:

```json
{"type":"action_result","name":"test_motor","target":"front_left","ok":true}
```

При `ok:false` добавляется понятное поле `error`. `test_motor` должен завершиться
за 3 секунды, `test_all_motors` — за 6 секунд, остальные действия — за 2 секунды.
После `reset_defaults` отправляются `action_result`, затем полный `settings_state`.

### Схема и значения по умолчанию

| Путь | Тип/диапазон | По умолчанию |
|---|---|---|
| `motorsEnabled` | boolean | `true` |
| `maxSpeed` | integer, 0-100 | `100` |
| `maxYaw` | integer, 0-100 | `100` |
| `deadzone` | integer, 0-40 | `5` |
| `expo` | integer, 0-100 | `20` |
| `minPwm` | integer, 0-100 | `10` |
| `mixMode` | `standard` или `alt_4_axis` | `standard` |
| `invertX`, `invertY`, `invertR` | boolean | `true` |
| `motors.<motor>.pinA`, `pinB` | разрешённый GPIO integer | таблица ниже |
| `motors.<motor>.reversed` | boolean | `false` |
| `servos.<servo>.pin` | разрешённый GPIO integer | таблица ниже |
| `servos.<servo>.reverse` | boolean | `false` |
| `servos.<servo>.minAngle`, `maxAngle` | integer, 0-180 | `0`, `180` |
| `servos.<servo>.homeAngle` | integer между min/max | `90` |
| `servos.<servo>.stepDegrees` | integer, 1-30 | `5` |

Стандартное назначение пинов:

| Объект | Пины |
|---|---|
| `frontLeft` | `pinA: 19`, `pinB: 21` |
| `frontRight` | `pinA: 26`, `pinB: 27` |
| `rearLeft` | `pinA: 33`, `pinB: 32` |
| `rearRight` | `pinA: 14`, `pinB: 13` |
| `servo1` | `pin: 4` |
| `servo2` | `pin: 22` |

### Формы ответов Runtime

```json
{"type":"settings_state","settings":{}}
{"type":"action_result","name":"test_all_motors","ok":true}
{"type":"action_result","name":"test_motor","target":"front_left","ok":false,"error":"..."}
{"type":"telemetry","status":"ready","moveX":0.0,"uptimeMs":12345}
```

Контроллер должен игнорировать неизвестные входные service `type`. Неизвестный
объект ответа AzDeck трактует как обычную telemetry и показывает в debug UI.

## 7. Checklist контроллера

- Разбирать payload по явной длине и проверять UTF-8/JSON до применения значений.
- Принимать binary и text WebSocket frames.
- Ограничивать actuator values и отклонять опасные назначения GPIO.
- Игнорировать неизвестные control keys и service message types.
- Не блокировать network callbacks; actuators и telemetry обслуживать в `loop()`.
- Останавливать моторы по command timeout, disconnect, parser failure и при старте.
- Первые тесты проводить без питания моторов и предусмотреть физическую аварийную
  остановку для опасных механизмов.

Компактная реализация находится в
[`firmware/esp32_websocket_minimal`](./firmware/esp32_websocket_minimal).
