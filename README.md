# MASSA

MASSA — VST3-инструмент для Bitwig Studio на Windows x64 с нумерацией Roland J‑6 и собственным звуковым движком.

## Установка в Bitwig

1. Распакуйте `MASSA-Windows-x64.zip` в удобную папку. Нужна вся папка `MASSA.vst3` со своим содержимым.
2. Откройте **Dashboard → Settings → Locations → Plug-in Locations** и добавьте папку, внутри которой лежит `MASSA.vst3`. При сборке из исходников это папка `dist`.
3. Найдите **MASSA** в браузере Bitwig и добавьте его на инструментальную дорожку.

[Руководство Bitwig по расположению плагинов](https://www.bitwig.com/userguide/latest/the_dashboard/)

## Выбор по номеру

- **Sound**. Для звука `4-7` нажмите **Bank 4** и **Number 7**. Можно щёлкнуть по дисплею, ввести `4-7` или его сквозной номер `31` и нажать Enter. Всего 64 тембра.
- **Genre**. Щёлкните по номеру, введите значение от `001` до `100` и нажмите Enter. Соседнее меню показывает названия жанров. **Chord** включает аккорд с одной клавиши, **Key** транспонирует на ±12 полутонов, **Hold** оставляет ноты звучать после отпускания.
- **Style On** включает фразу. Выберите **Style** от 1 до 9 и **Variation** от 01 до 12. Например, **Style 2 / Variation 01** запускает восходящее арпеджио шестнадцатыми. Фразы берут темп из Bitwig. Можно играть пэдами, с MIDI-клавиатуры или из клипа Bitwig.

Аккордовые раскладки взяты из таблицы Roland. Тембры синтезированы по публичным замерам J‑6. Для стилей 6–9, где руководство указывает только тип фразы, записаны собственные ритмические рисунки. [Звуки Roland J‑6](https://static.roland.com/manuals/J-6_manual_v102/eng/26654306.html) · [Наборы аккордов](https://static.roland.com/manuals/J-6_manual_v102/eng/28645807.html) · [Стили и вариации](https://static.roland.com/manuals/J-6_manual_v102/eng/28645808.html) · [Замеры пресетов](https://github.com/liotier/RolandStuff/blob/main/J-6_presets_measurement/README.md)

При обновлении с MASSA 1.0 сохранённые номера звука и набора аккордов открываются в новых банках. Их звучание может измениться. Встроенный секвенсор удалён.

## Сборка

В PowerShell запустите `powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1`. При первой сборке скрипт загрузит Zig 0.15.2 и заголовки Steinberg VST3 SDK 3.8.0, проверит контрольные суммы и поместит плагин и ZIP в `dist`.

[Roland J‑6](https://www.roland.com/global/products/j-6/) · [Steinberg VST 3 Developer Portal](https://steinbergmedia.github.io/vst3_dev_portal/)
