
# Конфигурируемый парсер текстовых данных

Утилита на C++ для извлечения значений сенсоров из множества текстовых файлов
по настраиваемым правилам из JSON-конфига.

Результат работы: для каждого сенсора и правила выводится, в каком файле найдено
максимальное и минимальное значение, плюс сами значения в исходном виде.

## Что умеет

- Читает конфигурацию из JSON-файла (`sensors`, `rules`, `extractors`).
- Поддерживает типы правил: `bool`, `int`, `float` (также алиас `value`), `speed`.
- Для `speed` нормализует сравнение по базовой единице `bit/s`.
- Поддерживаемые единицы скорости: `bit`, `Kbit`, `Mbit`, `Gbit`, `Tbit` (регистр не важен).
- Выводит предупреждения по неуспешным извлечениям, но продолжает анализ остальных данных.
- Обрабатывает входные файлы параллельно (по числу доступных потоков CPU).
- Принимает как отдельные файлы, так и glob-паттерны (`*`, `?`, `**`).

## Структура кода

- `src/config_parser.cpp`: загрузка и валидация конфигурации.
- `src/file_analyzer.cpp`: поиск файлов, извлечение значений, агрегация `min/max`.
- `src/parser_app.cpp`: CLI, вывод предупреждений/ошибок, запуск полного пайплайна.
- `src/main.cpp`: точка входа.

## Сборка

```bash
cmake -S . -B build
cmake --build build --config Release
```

## Запуск

Windows (Git Bash / MINGW):

```bash
./build/Release/parser.exe --config ./config.json "./examples/*.txt"
```

Linux/macOS:

```bash
./build/parser --config ./config.json "./examples/*.txt"
```

Альтернативные формы CLI (Windows):

```bash
./build/Release/parser.exe ./config.json "./examples/*.txt"
./build/Release/parser.exe "./examples/*.txt"
```

В последнем варианте используется `./config.json` по умолчанию.

## Рекомендуемые прогоны

1. Базовый набор:

```bash
./build/Release/parser.exe --config ./config.json "./examples/*.txt"
```

Ожидаемо: корректный отчет по `sensor1` и `sensor2`, код выхода `0`.

2. Большой набор (`examples2`, 200 файлов):

```bash
./build/Release/parser.exe --config ./config.json "./examples2/*.txt"
```

Ожидаемо: отчет строится без падений, код выхода `0`.

3. Corner cases:

```bash
./build/Release/parser.exe --config ./config.json "./examples_corner/*.txt"
```

Ожидаемо: часть записей может быть пропущена из-за намеренно проблемных данных,
в консоль выводятся warning-сообщения, общий запуск завершается успешно.

4. Отсутствующий файл конфигурации:

```bash
./build/Release/parser.exe --config ./missing.json "./examples/*.txt"
```

Ожидаемо: `[error] Cannot open file...`, код выхода `1`.

5. Пустой или несуществующий входной паттерн:

```bash
./build/Release/parser.exe --config ./config.json "./no_such_dir/*.txt"
```

Ожидаемо: warning про пустой паттерн, затем `No input files to process`, код выхода `1`.

## Пример вывода

```text
sensor1:
    temp: max=42(file2.txt), min=36.6(file1.txt)
    speed: max=1.4 Gbit/s(file2.txt), min=765 Mbit/s(file1.txt)

sensor2:
    state: max=включен(file2.txt), min=выключен(file1.txt)
    speed: max=1.5 Kbit/s(file1.txt), min=0 bit/s(file2.txt)
```
