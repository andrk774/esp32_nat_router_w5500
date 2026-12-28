# Проверка изменений по APK-наблюдениям

Dashboard открывает дополнительный USB-монитор. Пользователь выбирает порт/скорость и разрешает USB; приложение только читает журнал, ограниченный 16 КБ, и отключает порт при уходе/отсоединении. Команды/прошивки не отправляются. MIT-библиотека mik3y usb-serial-for-android 3.12.0, commit 4cb9e82cdcfa095eb2fe0b0bea9605f50bd8e2f2, включена из официального исходника, лицензия упакована в APK. Shell build.sh собирает библиотеку; compile-time annotation имеет SHA-256 pin. Виджет считает timestamp из будущего недостоверным.

## Проверено локально

- Official library and all Android Java sources compiled against API 35
- aapt2 resources and D8 passed
- Seven host suites passed including SerialLog and multi-router/widget state tests

## Границы проверки

- Full Linux shell build/signing was not run; equivalent Windows resource/Java/DEX stages were checked
- USB permission/attach/detach and serial electrical compatibility require a physical Android and board
- Opening a USB serial port can reset a board; stop loads before connection

Декомпилированный проприетарный код, графика и звук не копировались. Изменения пока находятся в локальной feature-ветке; публикация и установка не выполнялись.
