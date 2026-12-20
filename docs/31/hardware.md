# RouterBox S3 3.1 · microSD, охлаждение и датчики

## Перед подключением

Функции 152 и 186–190 доступны в универсальной сборке Waveshare ESP32-S3-ETH и POE-ETH(-M) без камеры и внешнего JTAG. По умолчанию и при переносе настроек 2.7–3.0 новые опции выключены. В Mini и безопасном режиме дополнительные устройства не запускаются.

1. Сохраните резервную копию настроек. Сверьте [схему платы](https://files.waveshare.com/wiki/ESP32-S3-ETH/ESP32-S3-ETH-Schematic.pdf) и карту GPIO в «Оборудовании». Отключите несовместимые функции, сохраните и подтвердите изменения после перезапуска.
2. Обесточьте плату и периферию, включая ИБП. Отсоедините несовместимые устройства физически. Соедините земли. GPIO и подтяжки допускают только 3,3 В. Питание мотора и датчика пыли подавайте отдельно от GPIO.
3. Включите нужные модули и подтвердите настройки каждого раздела после перезапуска. Конфликт с Ethernet, OLED, светодиодами, антенной или другими назначениями блокирует сохранение. Для оповещений настройте доставку уведомлений. Проверьте работу на стенде.

| Пункт | Раздел и устройство | Подключение | Несовместимые функции |
|---|---|---|---|
| 152 | Оборудование · microSD | Встроенный слот, SPI3, GPIO4–7 | Другие устройства на этих выводах и SPI3 |
| 186 | Внешние датчики · DS18B20 | DQ всех датчиков на GPIO16, одна подтяжка 4,7 кОм к 3,3 В, отдельные VDD 3,3 В и GND | Внешний ключ модема, E-Ink |
| 187–188 | Оборудование · тахометр | Выход с открытым коллектором на GPIO42, внешняя подтяжка к 3,3 В. Драйвер вентилятора на GPIO40 | Контакт корпуса, кнопки, E-Ink |
| 189 | Внешние датчики · PMS5003 | TX модуля на GPIO15, UART1, логика 3,3 В. Питание модуля 5 В | GPS, TFT, E-Ink |
| 190 | Оборудование · аккумулятор | ИБП на GPIO1/2, MAX17048 и INA219 или INA226 на SDA 17 и SCL 18 | Повторные адреса I²C, другие функции входов ИБП |

## Проверка microSD · 152

Включите журнал на microSD и «Проверять microSD при записи». Нужен один том FAT32 с секторами 512 байт без таблицы разделов или в первом и единственном основном разделе MBR типа 0x0B или 0x0C. Сначала сделайте копию карты на компьютере. Для первой проверки установите срок хранения 0, чтобы исключить автоматическую очистку журналов.

Перед добавлением строки прошивка читает загрузочный сектор, проверяет границы тома, параметры FAT32, доступную FSInfo, признаки некорректного завершения и ошибок ввода-вывода, первый сектор каждой копии FAT, ссылку корневого каталога и свободное место. После закрытия журнала она открывает его заново и сравнивает последнюю строку с отправленной. Дождитесь сообщения о проверенной строке и сверьте число записей. Для ежедневных файлов нужны часы UTC. В пробном режиме запись с проверкой ждёт подтверждения.

Ошибка останавливает запись до перезапуска. Снимите питание, сохраните доступные данные и проверьте карту на ПК. Ошибка монтирования также возможна при отсутствии карты или плохом контакте. Проверка не создаёт временные файлы, не форматирует и не исправляет том. Она не проверяет все цепочки кластеров и содержимое всех файлов. Если в журнале включено хранение 1–31 день, [прежние правила удаления](../28/hardware.md) продолжают действовать.

## Проверка датчиков и вентилятора · 186–189

- **DS18B20.** Подключите от одного до четырёх датчиков на короткой трёхпроводной шине без паразитного питания. Сверьте 16-значные адреса ROM, по очереди согревая каждый датчик рукой. Повторное обнаружение и общее преобразование занимают около 5 секунд на цикл. Проверяется CRC адреса и данных. Ровно 85 °C отбрасывается как значение при включении. При пятом устройстве группа не опрашивается. Датчики служат для наблюдения. Охлаждением по-прежнему управляет BME280.
- **Тахометр.** Включите BME280, охлаждение и тахометр. Задайте 1–4 импульса на оборот по паспорту вентилятора, обычно 2. При подаче 60 Гц и двух импульсах ожидается около 1800 об/мин. Сравните с отдельным тахометром. Убедитесь, что встроенная подтяжка вентилятора не подаёт на GPIO 5 или 12 В. При необходимости используйте согласующий каскад.
- **Остановка.** В режиме охлаждения два полных интервала по 2 секунды ниже 120 об/мин вызывают предупреждение. ШИМ запрашивает 100 % при тревоге или недостоверном счётчике, пока нужно охлаждение. Два нормальных интервала снимают тревогу. Штатное выключение вентилятора не вызывает предупреждения. Для проверки используйте генератор импульсов или отдельный сигнальный провод тахометра, не блокируйте ротор. Обрыв сигнала выглядит как остановка. Нужна независимая защита от перегрева. См. [драйвер и ШИМ](../30/hardware.md).
- **PMS5003.** Выберите активный режим передачи 9600 8N1. RX модуля оставьте свободным. Не перекрывайте поток воздуха. Дождитесь 30 секунд корректной передачи. В панели появятся массовые концентрации PM1, PM2.5 и PM10 для окружающего воздуха в мкг/м³. Проверяются длина, контрольная сумма и признак ошибки модуля. Через 10 секунд без свежих значений показания PMS5003 и DS18B20 скрываются.

## Оценка износа · 190

Включите сигналы ИБП, MAX17048, INA и оценку износа. Задайте правильный шунт и исходную полезную ёмкость новой батареи в Вт·ч на стороне измерения. INA должен учитывать всю нагрузку с положительным током при разряде. Проверяйте на защищённой батарее 1S в обычном режиме эксплуатации, без принудительного глубокого разряда.

Для оценки нужен непрерывный разряд от ИБП минимум на 20 процентных пунктов за 10 минут или дольше при нагрузке от 0,1 Вт. Пропуск измерений, рост заряда или скачок вниз более чем на два пункта начинают отсчёт заново. Например, 3,6 Вт·ч за 20 пунктов дают оценку 18 Вт·ч. При исходных 20 Вт·ч это 10 % износа. Учитываются оценки в пределах 10–130 % исходной ёмкости. Износ рассчитывается по среднему последних четырёх принятых измерений и ограничивается снизу нулём.

Каждые 100 учтённых пунктов разряда дают один эквивалентный цикл. Короткие и прерванные разряды пропускаются, поэтому счётчик может быть занижен. История последних четырёх оценок и счётчик сохраняются в NVS после каждого принятого измерения. При замене батареи смените номер 1–255. Изменение номера, шунта, типа INA или исходной ёмкости начинает новую историю. Первая принятая оценка заменит прежнюю запись. Температура, преобразователь питания и точность датчиков влияют на оценку. Она не управляет зарядкой или защитой.

## English

Use the universal Waveshare S3-ETH firmware without a camera or external JTAG. All additions are opt-in, including after migration. Mini and safe mode leave accessories inactive. Check the schematic and GPIO map, disable conflicting features, confirm each restart, then disconnect all power including the UPS before rewiring. Use 3.3 V logic and a common ground. Configure notification delivery for alerts.

- **152 · Hardware.** Back up the card. Enable microSD logging and checking on the built-in SPI3 socket, GPIO4–7. Use a single 512-byte-sector FAT32 volume without a partition table or in the first and only primary MBR partition of type 0x0B or 0x0C. Set retention to zero to disable existing automatic log deletion. Each append checks geometry, optional FSInfo, error flags, the first FAT sector and its mirror when present, root allocation and free space. It closes and reopens the log to verify the row. Wait for a verified row. Errors suspend logging until restart. Power down, copy recoverable data and check the card on a computer. There is no automatic format, repair or exhaustive cluster scan.
- **186 · External sensors.** Connect up to four externally powered DS18B20 probes to GPIO16 with a single 4.7 kΩ pull-up to 3.3 V. Disconnect modem power control and E-Ink. Identify each ROM by warming its probe. Allow roughly five seconds per cycle. CRC errors and the 85 °C startup value suppress readings. BME280 remains the fan controller.
- **187–188 · Hardware.** Enable BME280 fan control on GPIO40 and tachometer feedback. Wire a 3.3 V open-collector tach signal to GPIO42 with an external pull-up. Disconnect case contact, buttons and E-Ink. Use the rated 1–4 pulses per revolution. At two pulses, 60 Hz gives 1800 RPM. While cooling is requested, two complete two-second intervals below 120 RPM raise an alert. PWM requests full speed during a stall or invalid feedback. Two healthy intervals clear the alert. Test with a signal generator. A broken tach wire resembles a stopped fan. Use independent thermal protection.
- **189 · External sensors.** Connect PMS5003 TX to UART1 RX on GPIO15, with 5 V module power and 3.3 V logic. Disconnect GPS, TFT and E-Ink. Use active 9600 8N1 mode. After 30 seconds of valid frames, verify ambient PM1, PM2.5 and PM10 in µg/m³. PM and temperature data expire after ten seconds.
- **190 · Hardware.** Enable UPS inputs on GPIO1/2, MAX17048 and INA219 or INA226 on I²C 17/18. Measure all load current, positive during discharge. Enter the original usable capacity in Wh at the measurement point. A continuous 20-point discharge on battery over at least ten minutes at 0.1 W or more yields one extrapolated capacity estimate. Gaps, charging and abrupt gauge jumps restart sampling. Readings outside 10–130% of original capacity are discarded. Estimated loss uses the latest four accepted samples. Each 100 accepted percentage points counts as one equivalent cycle. Partial windows are lost. NVS retains the count and four capacity estimates with cycle readings. Change the battery number when replacing the pack. Changing that number, shunt, meter type or capacity starts a new history. This estimate has no charge or protection function.

## API и тесты / Tests

Administrator `GET /router/extra` exposes `hardware.sdHealth`, `sdFreeMiB`, `fanRpm`, `fanStall`, `cycles`, `batteryHistory`, `healthPct`, `lossPct`, `historyFault` and `sensors.probes`, `pm1`, `pm25`, `pm10` when applicable. Missing measurements have no numeric value.

```sh
sh tests/hardware30.sh "$CJSON_DIR"
sh tests/sensors29_mock.sh "$CJSON_DIR"
NODE_PATH="$PWD/web/installer/node_modules" node tests/hardware28.cjs
NODE_PATH="$PWD/web/installer/node_modules" node tests/sensors29.cjs
```

Тесты используют имитацию на хосте и браузер. Электрические уровни, работа с реальной картой и точность измерений требуют проверки на плате.

Host simulations and browser tests leave electrical timing, real media and measurement accuracy for validation on the board.
