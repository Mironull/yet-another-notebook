# Plugin SDK · API 1

Пакет — обычный каталог с расширением `.yanplugin`. В корне лежат [manifest.json](https://github.com/Mironull/yan-semantic-search/blob/main/manifest.json) и файл входа. Обязательны id, name, version, author, description, apiVersion 1, type, entrypoint и platforms с macos-arm64. Для Python укажите capabilities со значением search. Символические ссылки внутри пакета запрещены. Устанавливайте только доверенный код. Процесс имеет права пользователя.

## Нативный модуль

Соберите блокнот и выполните `cmake --install build --prefix "$PWD/build/sdk"`. В отдельном проекте передайте абсолютный путь этого каталога в CMAKE_PREFIX_PATH.

```cmake
cmake_minimum_required(VERSION 3.21)
project(Example LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 23)
find_package(YANPluginSDK CONFIG REQUIRED)
add_library(example MODULE LineCountPlugin.cpp)
target_link_libraries(example PRIVATE YAN::PluginSDK)
```

[Пример](../tests/plugins/LineCountPlugin.cpp) использует [метаданные](../tests/plugins/lines.json) и [IPlugin](../include/blocknote/PluginApi.hpp). Собирайте с совместимой версией Qt. Для пакета выберите type native и имя файла .so или .dylib в entrypoint. ID и версия API должны совпадать с метаданными Qt. Отдельные библиотеки без пакета по-прежнему можно скопировать в каталог плагинов.

## Python и JSON-RPC

Приложение запускает `venv/bin/python -u -B main.py --data <каталог>` при первом запросе. Выводите один объект UTF-8 на строку с немедленным flush. Диагностика идёт в stderr. ID ответа должен совпадать с ID запроса. Пример обмена с условными оценками

```jsonl
{"jsonrpc":"2.0","id":1,"method":"rank","params":{"query":"ночлег","blocks":{"4:8":"Поездка\nБронь отеля","6:9":"Спорт\nБег"},"ids":["4:8"]}}
{"jsonrpc":"2.0","id":1,"result":{"scores":[0.81]}}
{"jsonrpc":"2.0","id":2,"method":"status","params":{}}
{"jsonrpc":"2.0","id":2,"result":{"model":"e5","models":[{"id":"e5","name":"E5","kind":"directory","ready":true}],"count":2,"bytes":24576}}
{"jsonrpc":"2.0","id":3,"method":"selectModel","params":{"model":"unknown"}}
{"jsonrpc":"2.0","id":3,"error":{"code":-32000,"message":"Неизвестная модель"}}
```

- rank получает снимок всей библиотеки без корзины. Ключи blocks стабильны. Для ids верните по одному числу от −1 до 1 в исходном порядке. При ephemeral=true не меняйте индекс.
- status возвращает активный идентификатор или пустую строку, перечень моделей, число блоков и размер файла индекса в байтах.
- selectModel принимает model и необязательный абсолютный path для импорта. kind равен directory для каталога и file для GGUF. Без path используется ранее импортированная копия.
- rebuild сбрасывает индекс текущей модели до следующего rank. Обе команды настройки возвращают обновлённый status.

При отмене или превышении времени ожидания приложение останавливает процесс. Следующий запрос запускает новый. Лимит rank составляет 300 секунд, selectModel в интерфейсе — 180 секунд, остальных команд — 30 секунд.

## Проверка

Для теста с весами соберите пакет по инструкции плагина, подготовьте в его build/ каталоги venv, models/e5 и файл models/qwen.gguf. После установки зависимостей создайте пустой файл venv/.ready в этом тестовом окружении. Запустите из проекта блокнота

```sh
YAN_SEARCH_BUILD="$PWD/../yan-semantic-search/build" QT_QPA_PLATFORM=offscreen build/editor_checks --gtest_filter='Semantic.*'
```
