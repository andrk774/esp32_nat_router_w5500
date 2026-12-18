# RouterBox Mini и Pro

Два дополнительных экспериментальных проекта ESP-IDF 5.5.3. Режим Mini в интерфейсе S3 остаётся отдельной настройкой. Образы для разных микросхем несовместимы.

| Вариант | Плата | WAN | LAN |
| --- | --- | --- | --- |
| Mini | ESP32-C3 rev. 0.3+, flash от 2 МиБ | Wi-Fi STA, 2,4 ГГц, WPA2-PSK | WPA2 SoftAP, до 4 клиентов, 128 записей NAPT |
| Pro | ESP32-P4-Function-EV-Board, P4 rev. 3.1, IP101, встроенный ESP32-C6 | Ethernet RMII, 10/100 Мбит/с | WPA2 SoftAP через ESP-Hosted по SDIO, до 8 клиентов, 512 записей NAPT |

Оба направления идут дополнительно к пунктам 1–100. В контрольной сборке ESP-IDF 5.5.3 приложения Mini и Pro заняли 702 096 и 621 488 байт соответственно при разделе 1 МиБ. Проверены заголовки загрузчика и приложения, смещение раздела профиля и наличие функций NAPT в ELF. Отдельно собрана и проверена прошивка C6 `network_adapter` версии 2.13.1, размер приложения 1 210 000 байт. При сборке компонента Espressif возможны предупреждения Kconfig о диапазонах двух параметров Bluetooth UART для классического ESP32. В этом проекте C6 использует SDIO.

В Mini одно радио обслуживает обе сети на одном канале. После потери связи повторные попытки идут с интервалом от 1 до 30 секунд. В Pro адресацией и маршрутизацией занимается P4. Радио обслуживает C6 с отдельной прошивкой ESP-Hosted 2.13.1. Для IP101 используются штатные выводы EMAC из ESP-IDF, MDC 31, MDIO 52, REF CLK 50, RESET 51, адрес PHY определяется автоматически. На стороне P4 SDIO использует D0–D3 на GPIO 14–17, CLK 18, CMD 19 и сброс C6 на 54.

Перед сборкой проверьте ревизию чипа P4 и схему платы. Для более ранних ревизий откройте `idf.py -C variants/pro menuconfig` и выберите подходящую минимальную ревизию в **Component config → Hardware Settings → Chip revision**. Для P4 до 3.0 включите `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` и пересоберите проект. ESP-IDF использует взаимоисключающие настройки для старых и новых ревизий.

## Сборка

В оболочке с активированным [ESP-IDF 5.5.3](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32c3/get-started/) и инструментами RISC-V выполните из корня репозитория следующие команды. Для Pro и C6 нужен доступ к реестру компонентов Espressif.

```sh
sh variants/test.sh
sh variants/build.sh mini
sh variants/build.sh pro
sh variants/build.sh c6
```

Последний шаг нужен при подготовке или обновлении сопроцессора. Скрипт берёт исходники `slave` и `common` из загруженного в проект Pro компонента ESP-Hosted, собирает копию в отдельном каталоге и сохраняет образ C6. Сборка не обращается к плате.

| Микросхема | Полный образ для записи с адреса 0 |
| --- | --- |
| ESP32-C3 | `variants/mini/build/routerbox_mini.factory.bin` |
| ESP32-P4 | `variants/pro/build/routerbox_pro.factory.bin` |
| ESP32-C6, отдельная flash от 4 МиБ | `variants/pro/build/routerbox_c6.factory.bin` |

Для разработки можно запустить `idf.py build` в каталоге `variants/mini` или `variants/pro`. Файл без суффикса `.factory` содержит только приложение по смещению `0x10000`.

## Профиль и запуск

Сначала сделайте резервную копию flash тестовой платы. Полный образ меняет загрузчик, таблицу разделов и приложение. Не используйте эти образы для OTA на S3. Питание и доступ к UART C6 зависят от ревизии платы. Для записи C6 используйте отдельный загрузочный порт согласно [инструкции Espressif](https://github.com/espressif/esp-hosted-mcu/tree/0e8d0e3f0c2723deaf15441200cb4d8c53fea230). На уже совместимом C6 перепрошивка не требуется.

Профиль создаётся интерактивно в закрытом каталоге. Введите имя точки доступа длиной до 32 байт UTF-8 и пароль из 12–63 печатных символов ASCII. Для Mini задайте также другое имя сети WAN и другой пароль из 8–63 символов ASCII. Пароли отсутствуют в прошивке и аргументах команды. Файл профиля и раздел NVS содержат их в открытом виде. Храните файл отдельно от сборок, ограничьте физический доступ к устройству. При отсутствии или повреждении профиля точка доступа не запускается.

Пример для Mini в POSIX-оболочке. Подставьте порт своей платы.

```sh
private=$(mktemp -d)
python variants/provision.py mini "$private/mini.bin"
python -m esptool --chip esp32c3 --port /dev/ttyACM0 write_flash \
  0x0 variants/mini/build/routerbox_mini.factory.bin 0x110000 "$private/mini.bin"
```

Если нужна замена прошивки C6, переведите в режим загрузчика именно C6. Укажите его отдельный порт.

```sh
python -m esptool --chip esp32c6 --port /dev/ttyUSB1 write_flash \
  0x0 variants/pro/build/routerbox_c6.factory.bin
```

Пример для Pro после подготовки C6. Убедитесь, что выбран порт P4.

```sh
private=$(mktemp -d)
python variants/provision.py pro "$private/pro.bin"
python -m esptool --chip esp32p4 --port /dev/ttyACM0 write_flash \
  0x0 variants/pro/build/routerbox_pro.factory.bin 0x110000 "$private/pro.bin"
```

Для замены профиля запишите только новый файл в раздел `profile` с адреса `0x110000` на C3 или P4. Размер раздела 16 КиБ. Заводской образ заканчивается до начала этого раздела. При повторной записи прошивки ранее записанный профиль сохраняется.

## Проверка и ограничения

1. На компьютере `sh variants/test.sh` проверяет валидацию, выбор подсети, задержки повторного подключения и обработку IPv4. В окружении ESP-IDF тест дополнительно создаёт два настоящих образа NVS с тестовыми данными. Сценарий сборки проверяет целевой чип, размер, функции в ELF и содержимое объединённого образа.
2. На отдельном стенде убедитесь, что без профиля нет открытой точки доступа. После записи профиля подключите WAN с DHCPv4, шлюзом и DNS. Дождитесь сообщения `DHCP and IPv4 NAPT ready` в последовательном порту 115200.
3. Подключите клиент к точке доступа и проверьте адрес, шлюз, DNS и доступ к тестовому серверу в сети WAN. В норме LAN использует `192.168.4.1/24`, при пересечении подсетей переключается на `10.42.0.1/24`. Проверьте смену DNS и подсети, затем разрыв и восстановление WAN. Во время разрыва выдача адресов и передача IPv4 приостанавливаются.
4. Оба проекта поддерживают IPv4, TCP, UDP и ICMP Echo. Фрагментированные пакеты отбрасываются. Входной фильтр ограничивает прямую маршрутизацию из WAN в LAN. Нет веб-интерфейса, управления с телефона, USB-модема, OTA, IPv6, нескольких WAN и политик доступа основной S3. Платы, совместная работа P4 и C6, стабильность и пропускная способность на стенде не проверялись.

## English summary

These standalone experimental targets use ESP-IDF 5.5.3. Mini runs on an ESP32-C3 with at least 2 MiB of flash. It shares one 2.4 GHz radio between a WPA2 station uplink and a four-client WPA2 AP. Pro targets the ESP32-P4 Function EV Board with an IP101 Ethernet uplink and an onboard ESP32-C6 serving up to eight Wi-Fi clients over ESP-Hosted SDIO. The default P4 build requires silicon revision 3.1. Select the correct revision in menuconfig before building for older hardware.

Both router applications were cross-compiled and verified against a 1 MiB application partition. The matching C6 network adapter was also built and its image hash verified. Run the build and host test commands above from an activated ESP-IDF shell. Build Pro before the optional C6 image. Flash each factory image at zero on its own chip after backing up the device. Use the board-specific C6 programming procedure. Generate a private profile with `python variants/provision.py mini PATH` or `python variants/provision.py pro PATH` and write it at `0x110000` on the router chip only. NVS and profile files store plaintext passphrases. Keep them private. The router requires a valid profile and a DHCPv4 uplink with gateway and DNS. Check the serial log, client lease, DNS, outbound connections and WAN recovery on an isolated bench.

The firmware handles unfragmented IPv4 TCP, UDP and echo traffic. It omits the S3 management services, OTA, USB modem and multi-WAN features. Hardware behavior, P4/C6 interoperability, speed and stability remain unverified.
