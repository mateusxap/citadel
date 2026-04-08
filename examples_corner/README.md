examples_corner содержит набор corner/edge кейсов для ручного прогона парсера.

Запуск:
./build/Release/parser.exe --config ./config.json "./examples_corner/*.txt"

Что ожидать:
- Успешный общий запуск (exit code 0), если хотя бы часть значений извлечена.
- Warning-сообщения для намеренно проблемных файлов:
  02_missing_sensor2.txt
  03_unknown_bool_token.txt
  04_bad_speed_unit.txt
  05_missing_sensor1_speed.txt
  06_non_numeric_temp.txt
  10_only_sensor2.txt
- Корректную обработку валидных, но нестандартных данных:
  07_negative_values.txt
  08_comma_decimal.txt
  11_mixed_case_speed_unit.txt
  12_large_numbers.txt
