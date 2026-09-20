# Протокол обмена AzDeck

[English version](./PROTOCOL.md)

Этот документ описывает протокол, реализованный в AzDeck **1.5.x**. Это фиксация
текущего wire-поведения, а не отдельный номер версии протокола.

Приложение отправляет снимки каналов в **JSON**. Примеры прошивок могут понимать
простые строки `KEY:value` для отладки через Serial — это не опция профиля AzDeck.

Поддерживаемые транспорты приложения: **WebSocket**, **BLE**, **Classic Bluetooth
SPP** и **Pybricks** (BLE к программе на хабе). TCP и UDP текущий AzDeck не использует.

## 1. Уровни протокола

1. Транспорт передаёт один UTF-8 пакет между приложением и контроллером.
2. Приложение сериализует текущие каналы управления как плоский JSON-объект.
3. Контроллер может отправлять телеметрию обратно в приложение.
4. Устройства WebSocket могут отдавать страницу настроек по HTTP (раздел 7).
   Старые mecanum-скетчи также понимают legacy JSON API по WebSocket (раздел 8);
   текущий AzDeck открывает Custom Tabs.

Названия каналов задаёт пользователь и они чувствительны к регистру. Прошивка
получает ключ, указанный у элемента управления. Имена служебных полей фиксированы.

Короткие имена по умолчанию в новых макетах AzDeck: кнопки `b1`…, D-Pad
`u1`/`r1`/`d1`/`l1`, стики `x1`/`y1`, слайдер `sp1`, серво `s1-`/`s1+`, подписи `v1`.

## 2. Кодировка и границы сообщений

Все описанные пакеты используют UTF-8. Нельзя рассчитывать на завершающий
нулевой байт.

| Транспорт | Приложение -> контроллер | Контроллер -> приложение | Граница сообщения |
|---|---|---|---|
| WebSocket | Один **binary frame** на пакет | Принимаются text и binary frames | Один frame = одно сообщение. Прошивка обязана принимать `WStype_TEXT` и `WStype_BIN`. |
| BLE | Одна запись в Write characteristic | Одна notification из необязательной Notify characteristic | Одна write/notification = одно сообщение. Пакет должен помещаться в согласованный размер GATT. |
| Bluetooth SPP | UTF-8 пакет с LF (`0x0A`) в конце | Байты накапливаются до LF; CR перед ним удаляется | Одна строка = одно сообщение. |
| Pybricks | Чанки stdin через BLE Command/Event Pybricks | строки stdout программы на хабе | См. [`azdeck-pybricks`](https://github.com/aztechell/azdeck-pybricks). |

### Callback WebSocket

AzDeck записывает `Uint8List`, поэтому библиотека Markus Sattler WebSockets
передаёт обычные команды как `WStype_BIN`. Текстовые кадры тоже стоит принимать:

```cpp
if (type == WStype_TEXT || type == WStype_BIN) {
  handlePacket(payload, length);
}
```

Строку нужно создавать с явным `length`: WebSocket payload не обязан
заканчиваться нулём.

## 3. Управление: приложение -> контроллер

AzDeck отправляет снимок всех текущих значений каналов. Пакет не является
одиночным событием кнопки. Контроллер должен обновить все известные ключи и
проигнорировать неизвестные.

Приложение отправляет:

- один снимок сразу после установления соединения;
- снимок через 45 мс после последнего изменения управления;
- снимок каждые 120 мс, пока джойстик, D-pad или слайдер отличается от
  начального положения.

Обычные control-пакеты не подтверждаются. Прошивка с движущимися механизмами
должна остановить их, если команды не приходят примерно 300-500 мс. Mecanum
прошивка использует тайм-аут 350 мс.

### JSON

JSON-команда — плоский объект без поля `type`:

```json
{"x1":0.5,"y1":-0.2,"b1":1}
```

Ключи задаются в профиле. Текущие controls формируют числовые значения;
прошивка может трактовать `0`/`1` как false/true. Вложенные объекты не следует
использовать для обычного управления.

Пример разбора:

```cpp
JsonObject values = document.as<JsonObject>();
if (values["x1"].is<float>()) {
  x1 = constrain(values["x1"].as<float>(), -1.0f, 1.0f);
}
```

Объекты с полем `"type"` — не обычные снимки управления; в drive-парсере их
нужно игнорировать или обрабатывать как service messages.

### Удобство прошивки (не опция приложения)

Некоторые ESP-примеры также принимают токены `KEY:value` для Serial-тестов.
Текущий AzDeck такой формат не отправляет.

## 4. Телеметрия: контроллер -> приложение

```json
{"type":"telemetry","battery":87,"speed":42,"ready":true}
```

Если `type` равен `telemetry`, AzDeck удаляет это поле и показывает оставшиеся
значения в runtime/debug UI. JSON-объект без `type` тоже принимается.

На одну транспортную границу из раздела 2 — ровно один telemetry-объект.
Телеметрия асинхронна и не является подтверждением control-снимка. Обычно
хватает интервала 250-1000 мс. Не засыпайте BLE и serial.

## 5. Проверка задержки WebSocket

Для WebSocket-профилей AzDeck примерно раз в две секунды шлёт:

```text
AZDECK_PING:1723456789012
```

Ответьте тем же токеном:

```text
AZDECK_PONG:1723456789012
```

Зонд необязателен. Игнорирование не разрывает соединение; приложение просто не
покажет latency. Ping/pong — не JSON и не должны попадать в drive-парсер.

## 6. Pybricks

Хабы Pybricks используют транспорт **Pybricks** (только BLE GATT). На хабе
работает сохранённая MicroPython-программа со stdin/stdout JSON через
[`azdeck.py`](https://github.com/aztechell/azdeck-pybricks). AzDeck запускает
программу при «Подключить». Имена каналов должны совпадать с Python.

## 7. Настройки устройства (WebSocket)

Текущий AzDeck открывает настройки робота в Android Custom Tabs. Кнопка Settings
неактивна для BLE, SPP и Pybricks. Для WebSocket она включается только после
подтверждения страницы настроек.

### Фиксированный адрес

Эндпоинт всегда `/settings` на стандартном HTTP(S)-порту хоста WebSocket:

| Эндпоинт управления | Эндпоинт настроек |
|---|---|
| `ws://192.168.4.1:81` | `http://192.168.4.1/settings` |
| `ws://robot.local:8080/control` | `http://robot.local/settings` |
| `wss://robot.example:8443/ws` | `https://robot.example/settings` |

Порты, пути и credentials WebSocket не копируются. HTTP — порт 80, HTTPS — 443.

### Обнаружение

После успешного WebSocket-подключения AzDeck шлёт **один** HTTP
`HEAD /settings` (тайм-аут около 2 с). Прошивка с веб-настройками должна ответить:

```http
HTTP/1.1 200 OK
X-AzDeck-Settings: 1
Content-Type: text/html; charset=utf-8
Cache-Control: no-store
```

У HEAD нет тела. Только статус 200 и маркер `1` включают кнопку.
`GET /settings` должен отдавать HTML с тем же маркером. Без функции можно
вернуть 404.

Страница сама отвечает за поля, валидацию, сохранение и действия. Ресурсы
храните на устройстве. При открытии Settings AzDeck шлёт начальные значения
каналов профиля и ставит управление на паузу; при возврате возобновляет с них.
Watchdog команд в прошивке сохраняйте.

Эталон:
[`firmware/esp32_mecanum_websocket`](./firmware/esp32_mecanum_websocket)
(`WebServer` на порту 80 рядом с WebSockets на 81). Компактный образец —
[`azdeck-lib` Settings_Minimal](https://github.com/aztechell/azdeck-lib).

## 8. Legacy JSON-настройки Mecanum по WebSocket

**Устарело для UI приложения.** Текущий AzDeck не открывает внутриприложенный
лист настроек; используется раздел 7. Пример mecanum по-прежнему принимает эти
сообщения для старых клиентов и инструментов.

Каждый ответ — отдельный WebSocket frame.

### Чтение / правка

```json
{"type":"settings_get"}
{"type":"settings_patch","settings":{"maxSpeed":70,"invertX":false}}
```

Ответ — полный `settings_state` за 2 секунды.

### Пины / действия

```json
{"type":"pins_apply","motors":{"frontLeft":{"pinA":19,"pinB":21}},"servos":{"servo1":{"pin":4}}}
{"type":"action","name":"test_all_motors"}
{"type":"action","name":"test_motor","target":"front_left"}
{"type":"action","name":"reset_defaults"}
```

Ответ — `action_result`, при успехе обычно полный `settings_state`.
Допустимые GPIO в эталонной прошивке: `4, 13, 14, 16, 17, 18, 19, 21, 22, 23,
25, 26, 27, 32, 33`. Пины должны быть уникальны.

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
| `motors.<motor>.pinA`, `pinB` | допустимый GPIO | см. таблицу |
| `motors.<motor>.reversed` | boolean | `false` |
| `servos.<servo>.pin` | допустимый GPIO | см. таблицу |
| `servos.<servo>.reverse` | boolean | `false` |
| `servos.<servo>.minAngle`, `maxAngle` | integer, 0-180 | `0`, `180` |
| `servos.<servo>.homeAngle` | integer между min/max | `90` |
| `servos.<servo>.stepDegrees` | integer, 1-30 | `5` |

Распиновка по умолчанию:

| Объект | Пины |
|---|---|
| `frontLeft` | `pinA: 19`, `pinB: 21` |
| `frontRight` | `pinA: 26`, `pinB: 27` |
| `rearLeft` | `pinA: 33`, `pinB: 32` |
| `rearRight` | `pinA: 14`, `pinB: 13` |
| `servo1` | `pin: 4` |
| `servo2` | `pin: 22` |

## 9. Чеклист контроллера

- Разбирать пакеты по явной длине и проверять UTF-8/JSON.
- Принимать binary и text WebSocket frames.
- Ограничивать значения актуаторов и отклонять небезопасные пины.
- Игнорировать неизвестные ключи и service `type`.
- Не блокировать network callback; актуаторы и telemetry — из `loop()`.
- Останавливать моторы по тайм-ауту, disconnect, ошибке разбора и при boot.
- Для WebSocket-настроек реализовать `HEAD`/`GET /settings` с
  `X-AzDeck-Settings: 1`.
- Сначала тестировать без силовой части и добавить физический аварийный стоп.

Компактная реализация:
[`firmware/esp32_websocket_minimal`](./firmware/esp32_websocket_minimal) или
[`azdeck-lib`](https://github.com/aztechell/azdeck-lib).
