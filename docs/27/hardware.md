# Периферия RouterBox S3 / RouterBox S3 accessories

[Waveshare ESP32-S3-ETH](https://www.waveshare.com/wiki/ESP32-S3-ETH) ·
[Схема платы / Board schematic](https://files.waveshare.com/wiki/ESP32-S3-ETH/ESP32-S3-ETH-Schematic.pdf)

| Модуль / Module | GPIO ESP32-S3 | Сигналы / Signals |
|---|---|---|
| SSD1306 128×64, DS3231, INA226 | 17, 18 | SDA, SCL · 0x3C, 0x68, 0x40 |
| ИБП / UPS | 1, 2 | На батарее / on battery, низкий заряд / low battery |
| Встроенный слот / onboard TF | 4, 5, 6, 7 | CS, MISO, MOSI, SCK · SPI3 |
| ST7789 240×240 | 15, 38, 47, 48 | SCK, MOSI, DC, CS |
| Кнопки / buttons | 39, 41, 42 | WAN, VPN, модем / modem |
| Ключ питания / load switch | 16 | EN · 3.3 V · open drain |

## Русский

Для универсальной прошивки и Waveshare ESP32-S3-ETH или POE-ETH(-M) без камеры и внешнего JTAG. Сверьте ревизию платы со схемой. Номера в таблице обозначают GPIO. Отключите все источники питания перед монтажом. Используйте общий GND и логику 3,3 В, включая подтяжки. Никогда не подавайте 5 В на GPIO. Не используйте выводы W5500 (9–14), USB (19/20), RGB (21), UART0 (43/44), загрузки и памяти.

По умолчанию все модули выключены. В панели администратора откройте «Оборудование», выберите только подключённые модули, сохраните и подтвердите настройки после перезагрузки. В Mini и безопасном режиме новые модули не запускаются. Конфликт с настройками светодиода, антенны или OLED может заблокировать запуск. Освободите занятый GPIO, перезагрузитесь и повторите настройку. Физически подключённую проводку программа определить не может.

- **I²C.** Установите подтяжки SDA и SCL к 3,3 В с учётом уже установленных на модулях. OLED включается отдельно. DS3231 хранит UTC. При старте часы могут установить системное время, если оно ещё не задано. Принимаются даты 2024–2099 без флага остановки генератора. После синхронизации SNTP роутер обновит RTC в течение минуты. Проверьте тип батарейки и схему заряда модуля.
- **Питание USB.** Включите шунт INA226 последовательно в линию +5 В модема, IN+ к источнику, IN− и VBUS датчика к нагрузке. Питание логики датчика 3,3 В. Укажите номинал шунта 1–100 мОм (R010 = 10). Нужен режим непрерывного измерения напряжений шины и шунта. Учитывайте нагрев, пиковый ток и предел измерения ±81,92 мВ на шунте. Эти показания не заменяют защиту по току.
- **ИБП.** Входы активны при замыкании на GND. Подойдут сухие контакты или открытый сток. Через две секунды устойчивого сигнала роутер показывает состояние и передаёт сообщения о переходе на батарею, возврате сети и низком заряде через настроенные уведомления Telegram. Разомкнутые входы означают штатное питание даже без подключённого ИБП. Процент заряда не измеряется.
- **microSD.** Вставьте FAT32-карту при выключенном питании. При запуске и затем раз в минуту роутер добавляет строку в `RB27.CSV` и закрывает файл. Записываются время Unix (0 до установки часов), секунды работы, WAN, VPN, суммарные байты RX/TX, статус ИБП (−1 неизвестен, бит 0 батарея, бит 1 низкий заряд), мВ и мА USB. При ошибке, несовместимом файле или достижении 8 МиБ запись останавливается. Форматирования и удаления файлов нет. Отключите журнал, подтвердите перезагрузку и обесточьте плату перед извлечением карты. После замены или архивирования файла снова включите журнал.
- **Экран.** Поддерживается ST7789 RGB с нулевым смещением, инверсией IPS, линией CS и аппаратным сбросом при подаче питания. Обеспечьте корректный сброс и отдельное питание подсветки по документации модуля. Программный SPI выводит состояние сети, трафик и показания датчиков. Обратной связи с экраном нет.
- **Кнопки.** Каждая нормально разомкнутая кнопка замыкает свой GPIO на GND. Отпустите после включения, затем удерживайте одну кнопку 1,5 с. WAN меняет приоритет Ethernet и настроенного резервного USB до перезагрузки, сохраняя ограничения трафика. VPN перезагружает роутер для паузы на одну загрузку или возобновления. При активном аварийном отключении VPN доступ клиентов может пропасть. Кнопка модема запрашивает его перезапуск. Во время подтверждения настроек и прошивки кнопки недоступны.
- **Ключ модема.** Нужен отдельный ключ верхнего плеча 5 В с активным высоким EN, подтяжкой EN к 3,3 В, защитой от обратного тока и запасом по пиковому току. GPIO16 управляет только EN. При перезапуске модема низкий уровень отключает VBUS примерно на две секунды. Разорвите штатное соединение VBUS с модемом в переходнике, исключите обратное питание платы. Сохраните USB D−/D+ и GND. Проверьте переключение без модема до подключения нагрузки.

Проверены логика на хосте и сборка исходных файлов для S3. Проверка с реальной периферией ещё нужна.

## English

Use the universal firmware on a Waveshare ESP32-S3-ETH or POE-ETH(-M) without a camera or external JTAG. Check the revision against the schematic. The table uses GPIO numbers. Disconnect every power source before wiring. Use common ground and 3.3 V logic including pull-ups. Never apply 5 V to a GPIO. Leave the W5500 (9–14), USB (19/20), RGB (21), UART0 (43/44), boot straps and memory pins alone.

All accessories default to off. In the admin panel, open **Hardware**, enable only attached accessories, save and confirm after reboot. Mini and safe mode skip these new accessories. LED, antenna and custom OLED pin conflicts can prevent startup. Free the conflicting pin and reboot before retrying. Firmware cannot detect external wiring.

- **I²C.** Pull SDA and SCL up to 3.3 V, accounting for existing module pull-ups. Enable the OLED separately. The DS3231 stores UTC and seeds an unset system clock at startup. Only dates in 2024–2099 with the oscillator stop flag clear are valid. A completed SNTP sync updates the RTC within a minute. Match the backup cell to the module’s charging circuit.
- **USB power.** Wire the INA226 shunt in series with modem +5 V. Connect IN+ upstream, IN− and the sensor VBUS input downstream. Power the sensor logic at 3.3 V. Enter the actual shunt value in mΩ from 1 to 100 (R010 = 10). Use continuous bus and shunt measurement. Check dissipation, peak current and the ±81.92 mV shunt range. Provide independent overcurrent protection.
- **UPS.** Use active-low dry contacts to ground or open-drain outputs. After two stable seconds, the panel updates and configured Telegram alerts report battery operation, mains restoration and low battery. Open inputs indicate normal mains even with no UPS attached. There is no charge percentage measurement.
- **microSD.** Insert a FAT32 card with power off. On startup and once per minute the router appends a row to `RB27.CSV` and closes the file. Columns record Unix seconds (0 until set), uptime seconds, WAN, VPN, aggregate RX/TX bytes, UPS state (−1 unknown, bit 0 on battery, bit 1 low battery), USB mV and mA. Logging stops on error, incompatible files or at 8 MiB. The router never formats the card or deletes files. Disable logging, confirm after reboot and power off before removal. After replacing the card or archiving the file, enable logging again.
- **Screen.** Use an ST7789 RGB panel with zero offset, IPS inversion, CS and hardware power-on reset. Provide reset and backlight power per its datasheet. Software SPI shows network status, traffic and sensors without display readback.
- **Buttons.** Wire normally open switches to ground. Release after boot, then hold one for 1.5 s. WAN swaps preference between Ethernet and a configured USB backup until reboot, subject to quota limits. VPN reboots to pause for one boot or resume. An enabled kill switch may block clients during the pause. The modem button requests a modem restart. Buttons are inactive while settings or firmware await confirmation.
- **Modem switch.** Use a separate high-side 5 V load switch rated for peak current, with reverse-current protection and active-high EN pulled up to 3.3 V. GPIO16 drives only EN. During a modem restart a low level cuts VBUS for about two seconds. Isolate the original modem VBUS path in the adapter to prevent backfeeding the board. Keep USB D−/D+ and ground connected. Check switching without the modem before applying load.

Host logic tests and S3 source compilation have been performed. Physical peripherals still require bench testing.
