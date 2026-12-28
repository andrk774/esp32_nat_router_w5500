# <img src="docs/logo.svg" width="42" alt=""> RouterBox S3
## 3.2.0-rc1 · Кандидат для испытаний

**[Руководство 3.2](ROUTER_3_2_RU.md)** · [English guide](ROUTER_3_2_EN.md) · [Пункты 201–230](ROUTER_3_2_RU.md#tools) · [Проверка готовности](docs/32/acceptance.md)

Для испытаний откройте [сборки ветки `master`](https://github.com/andrk774/esp32_nat_router_w5500/actions/workflows/routerbox.yml?query=branch%3Amaster). В успешной сборке 3.2 RC1 скачайте артефакт `routerbox-s3`. В него входят прошивка, локальный USB-установщик, Companion и тестовый APK. Сверьте версию и контрольные суммы из `SHA256SUMS` перед установкой.

Испытания на плате с модемами и семь суток непрерывной работы ещё предстоят. На сайте и в Releases может быть более ранняя версия.

[![Интерактивная карта 3.2 с тестовыми данными](docs/screenshots/desktop-map-32.png)](docs/32/panel.md)

[Качество сети](docs/32/quality.md) · [Режимы панели](docs/32/panel.md) · [Аналитика SIM](docs/32/radio.md) · [Память и модем](docs/32/health.md) · [Android](docs/32/android.md) · [Companion](docs/32/companion.md)

## Установка на ESP32-S3

[Открыть демо](https://andrk774.github.io/esp32_nat_router_w5500/) ·
[Прошить через USB](https://andrk774.github.io/esp32_nat_router_w5500/install/) ·
[Скачать прошивку](https://github.com/andrk774/esp32_nat_router_w5500/releases) ·
[Схема подключения](docs/wiring.svg) · [USB-модемы](ROUTER_2_9_RU.md#usb)

RouterBox S3 раздаёт интернет по Wi-Fi 2,4 ГГц. В панели можно выбрать
Ethernet через W5500, внешнюю сеть Wi-Fi или USB-модем в режиме PPP, RNDIS
или CDC-ECM. Для Ethernet можно включить резерв через модем.

Для проверки перехода с 3.1 RC2 доступны [исходники](https://github.com/andrk774/esp32_nat_router_w5500/tree/cde2d659645681c74bf3dcc322d1a1e6d691efc2), [сборка](https://github.com/andrk774/esp32_nat_router_w5500/actions/runs/50595771709) и [инструкция по испытаниям OTA](docs/32/acceptance.md).

**3.2.0-rc1** рассчитана на Waveshare ESP32-S3-ETH и ESP32-S3-POE-ETH(-M)
с ESP32-S3R8, **16 МБ flash, 8 МБ octal PSRAM и W5500**.
Это кандидат в релиз. Проверка на плате, телефоне и с реальными сервисами ещё предстоит.

1. [Откройте демо](https://andrk774.github.io/esp32_nat_router_w5500/)
   с тестовыми данными. Демо и установщик также можно
   [запустить локально](ROUTER_3_2_RU.md#site) из архива сайта.
2. Сделайте [зашифрованную копию](ROUTER_3_2_RU.md#backup), отсоедините модем и откройте
   установщик на компьютере в Chrome или Edge. Сверьте номер версии. На сайте
   может быть предыдущая сборка. Для установки из исходников выполните
   `pio run -e esp32-s3-router -t upload`.
3. На чистой плате подключитесь к `ESP32_NAT_Router`, откройте
   [локальную панель](http://192.168.4.1/router) и пройдите мастер настройки.
   После перезагрузки подключитесь к новой сети и **подтвердите настройки
   в течение 180 секунд**. Иначе роутер вернётся к предыдущим параметрам.

## Функции версии 3.1

[Пункты 151–200 и ограничения](ROUTER_3_1_RU.md#tools) · [English overview](ROUTER_3_1_EN.md#tools) · [Проверки 3.1 на стенде](ROUTER_3_1_RU.md#check)

В **Обзор → Карта сети → Покрытие** загрузите план квартиры и пройдите с телефоном по комнатам. Сохраните исходные точки, переместите роутер и повторите измерения. Разница в дБ покажет результат. Фото остаётся в этой вкладке.

| Задача | Раздел |
|---|---|
| Настроить рабочие столы, сравнить покрытие и включить режим планшета | [Панель](docs/31/interface.md) |
| Проверить локальную копию, связь W5500 и отклик задач | [Диагностика](docs/31/health.md) |
| Настроить автоматическую смену SIM и период 28 или 30 дней | [Мобильная связь](docs/31/radio.md) |
| Назначить недельное время, задания и лимиты ваучеров | [Семья](docs/31/family.md) |
| Добавить роутер камерой или через NFC | [Android](docs/31/android.md) |
| Проверить microSD, подключить тахометр и датчики | [Оборудование](docs/31/hardware.md) |
| Принять инцидент в Telegram или VK и получить диагностику | [Companion](docs/31/companion.md) |
| Подключить мониторинг, два DHCP-сервера и панель филиалов | [RouterBox OS](docs/31/linux.md) |
| Подготовить отдельное испытание 7 суток и 100 циклов | [Стенд](docs/31/bench.md) |

## Возможности 3.0

[Пункты 101–150](ROUTER_3_0_RU.md#tools)

| Задача | Раздел |
|---|---|
| Проверить сигнал, включить полноэкранный режим, изменить порядок карточек | [Обзор](docs/30/interface.md) |
| Настроить докачку, проверить питание и подготовить откат | [Обновление](docs/30/update.md) |
| Измерить отдачу, подобрать MTU и задержку возврата с резерва | [Каналы связи](docs/30/wan.md) |
| Проверить APN, оценить расходы и оставить резерв трафика | [SIM](docs/30/radio.md) |
| Настроить каникулы, запрос дополнительного времени и печать ваучеров | [Семья](docs/30/family.md) |
| Принять запрос ребёнка, получить диагностику и отчёт за неделю | [Telegram и VK](docs/30/companion.md) |
| Добавить роутер по QR, включить голосовые команды и офлайн-сводку | [Android](docs/30/android.md) |
| Подключить E-Ink, датчики протечки и CO₂, вентилятор и внешнюю нагрузку | [Оборудование](docs/30/hardware.md) |
| Настроить гостевую точку, mesh, CAKE, RADIUS и пару шлюзов | [Отдельный Linux-маршрутизатор](docs/30/linux.md) |

Перед обновлением сохраните зашифрованную копию от своей версии. Остановите Companion и сохраните его базу SQLite для возможного отката. При первом запуске служба обновляет структуру базы.

## Возможности 2.9

Войдите с паролем администратора. В полной панели нажмите лупу или
**Ctrl+K** и введите, например, «резервные коды». Звёздочка добавляет
раздел в избранное, знак вопроса открывает справку. В демо показаны
вымышленные данные, команды роутеру отключены.

[Все 100 пунктов и ограничения](ROUTER_2_9_RU.md#tools) ·
[Пять отдельных проектов](ROUTER_2_9_RU.md#projects) ·
[Проверка на плате](ROUTER_3_2_RU.md#check)

| Задача | Где настроить |
|---|---|
| Проверить заполнение NAT, падение свободной памяти или задержку под нагрузкой | [Память и связь](docs/29/health.md) |
| Сравнить операторов, посмотреть историю сот, задать дневной и ночной пакеты | [LTE и тарифы SIM](docs/29/radio.md) |
| Ограничить время для группы устройств или выдать гостевой ваучер | [Семья и гости](docs/29/family.md) |
| Получить коды восстановления TOTP, завершить сеансы или выдать права сотруднику | [Доступ и безопасность](docs/29/auth.md) |
| Сравнить периоды расхода и найти настройку | [Инструменты панели](docs/29/interface.md) |
| Сравнить копии и вернуть отдельные настройки | [Обслуживание](docs/29/settings.md) |
| Проверить конфликты GPIO, добавить GPS, измеритель питания или датчик BLE | [Датчики и питание](docs/29/sensors.md) |
| Настроить автоматические действия, записать маршрут или подключить Home Assistant | [Companion IoT](docs/29/iot.md) |
| Выгрузить отчёт, настроить Monitor или обновить группу роутеров | [Мониторинг и обновления](docs/29/ops.md) |
| Изменить настройки с телефона или перенести их на другую плату | [Тестовое приложение Android](docs/29/android.md) |

Панель [Companion](docs/28/companion.md) и Monitor работают на отдельном
компьютере. Для группового обновления по OTA нужен подписанный владельцем образ и
закреплённый ключ на каждом роутере. Обычная сборка создаёт BIN без подписи.
Для управления из тестового APK нужны Android 8+ и доверенный HTTPS.

В архив Companion входят [RouterBox OS для Debian и Cloud для своего сервера](docs/29/linux.md).
[Mini для ESP32-C3 и Pro для ESP32-P4](docs/29/variants.md) собираются из каталога
`variants/` в архиве исходников GitHub.

[О форке](README_RU.md) · [Руководство 2.8](ROUTER_2_8_RU.md) ·
[2.7](ROUTER_2_7_RU.md) · [2.6](ROUTER_2_6_RU.md) · [2.5](ROUTER_2_5_RU.md)

**English** · [Install the universal S3 firmware](ROUTER_3_2_EN.md#site),
[try the simulator](https://andrk774.github.io/esp32_nat_router_w5500/)
or [build from source](ROUTER_3_2_EN.md#build). Check the installer version first.
See [items 201–230](ROUTER_3_2_EN.md#tools), [items 151–200](ROUTER_3_1_EN.md#tools) and the [2.9 feature guide](ROUTER_2_9_EN.md#tools) for modem requirements,
Android test app limits and signed fleet updates. [Mini, Pro, OS, Cloud and Monitor](ROUTER_2_9_EN.md#projects)
have separate setup instructions. Hardware, phone and live service
[checks](ROUTER_3_2_EN.md#check) are pending for this release candidate.
The original upstream README below covers different firmware.

## Как выглядит панель

На компьютере видны активное подключение, скорость передачи данных,
загрузка процессора и расход памяти. Скриншоты сделаны в браузере
с тестовыми данными. Нажмите на изображение, чтобы увеличить его.

[![Обзор RouterBox S3 3.1](docs/screenshots/desktop-overview-31.png)](docs/screenshots/desktop-overview-31.png)

[![Карта покрытия Wi-Fi](docs/screenshots/desktop-coverage-31.png)](docs/screenshots/desktop-coverage-31.png)

[Потоки данных](docs/screenshots/desktop-flow-31.png) ·
[Обзор на телефоне](docs/screenshots/mobile-dark-31.png) ·
[Покрытие на телефоне](docs/screenshots/mobile-coverage-31.png) ·
[Инструменты](docs/screenshots/desktop-tools-31.png) ·
[Мониторинг](docs/screenshots/desktop-monitor-31.png) · [Рабочие столы](docs/screenshots/desktop-layouts-31.png)

### Скриншоты 2.9

[Обзор](docs/screenshots/desktop-overview-29.png) ·
[Клиенты](docs/screenshots/mobile-clients-29.png) ·
[Резервный канал и гостевой Wi-Fi](docs/screenshots/desktop-network-29.png) ·
[Лимиты трафика и расписание доступа](docs/screenshots/mobile-limits-29.png) ·
[Мастер настройки](docs/screenshots/mobile-wizard-29.png) ·
[Тёмная тема](docs/screenshots/mobile-dark-29.png) ·
[Тёмная тема на компьютере](docs/screenshots/desktop-dark-29.png) ·
[История трафика в версии 2.6](docs/screenshots/desktop-history.png)

## Подробный запуск ESP32-S3 с W5500 из исходников

Ниже приведены команды для отдельных сборок и распиновка Waveshare.
Для универсальной сборки см. [инструкцию 3.2](ROUTER_3_2_RU.md).
В конце страницы сохранён исходный README проекта
[martin-ger/esp32_nat_router](https://github.com/martin-ger/esp32_nat_router).
Его установщик, бинарники и команды предназначены для исходного проекта.

## 1. Что понадобится

- Указанная плата, USB-кабель с передачей данных и стабильное питание.
- Компьютер Windows или Linux, Git и PlatformIO Core (команда `pio`).
- Интернет на компьютере для загрузки исходников, ESP-IDF и компонентов.
- Для Ethernet: кабель от LAN-порта основного роутера, который выдаёт адреса DHCP.
- Для проверки: компьютер или телефон с Wi-Fi.

[![Подключение W5500, USB-модема, OLED и консоли UART0 к ESP32-S3](docs/wiring.svg)](docs/wiring.svg)

В этом примере W5500 получает интернет по Ethernet, а роутер раздаёт его
клиентам в отдельной подсети Wi-Fi через NAT. На схеме USB-модем и UART0
показаны для универсальной сборки. Для другой платы сначала проверьте
объём flash, тип PSRAM и распиновку. Настройки 16 МБ нельзя применять к плате
с меньшей flash.

Встроенный W5500 на целевой Waveshare уже соединён с ESP32-S3:

| Сигнал W5500 | GPIO ESP32-S3 |
|---|---|
| MISO | 12 |
| MOSI | 11 |
| SCLK | 13 |
| CS | 14 |
| RST | 9 |
| INT | 10 |

Настройки взяты из [sdkconfig.defaults.esp32s3_w5500](sdkconfig.defaults.esp32s3_w5500).
Для внешнего модуля необходимо отдельно сверить питание и электрические уровни
с документацией именно вашего модуля; таблица описывает сигналы целевой платы.

## 2. Установка инструментов

Установите Git и расширение **PlatformIO IDE** для Visual Studio Code.
Откройте терминал PlatformIO Core в VS Code: следующие команды должны работать:

```text
git --version
pio --version
```

Первая команда проверяет Git, вторая — PlatformIO. Если `pio` не найден в обычном
PowerShell/Bash, используйте терминал PlatformIO, где его окружение уже настроено.
Отдельно устанавливать Arduino IDE для этого проекта не нужно: используется ESP-IDF.

## 3. Получение проекта

Команды одинаковы для PowerShell и Bash:

```text
git clone --recursive https://github.com/andrk774/esp32_nat_router_w5500.git
cd esp32_nat_router_w5500
git submodule update --init --recursive
```

| Команда | Что делает |
|---|---|
| `git clone --recursive ...` | Скачивает проект с историей и объявленными подмодулями |
| `cd esp32_nat_router_w5500` | Переходит в корень проекта, где лежит `platformio.ini` |
| `git submodule update --init --recursive` | Инициализирует подмодули; полезна также после обычного clone |

Откройте эту папку в VS Code. Все команды `pio run` ниже выполняются из корня
проекта. Файлы конфигурации уже включены в репозиторий.

## 4. Выбор варианта и сборка

В `esp32-s3-router` источник выбирается в панели. Остальные пять сборок
используют один источник. В примерах ниже показана отдельная сборка W5500.
Для универсальной замените имя окружения во всех командах и учитывайте,
что консоль работает через UART0 (GPIO43/44) при любом выбранном источнике.

| Окружение `-e` | Источник интернета | Особенности |
|---|---|---|
| `esp32-s3-router` | W5500, Wi-Fi, PPP, RNDIS, ECM | Выбор в панели и резервирование Ethernet через 4G |
| `esp32-s3-eth-w5500` | Ethernet через W5500 | Отдельная сборка для Ethernet |
| `esp32-s3-usb-modem-ppp` | USB-модем с PPP/AT | Требуются совместимый модем и параметры APN |
| `esp32-s3-usb-modem-net` | USB-модем RNDIS | Модем должен предоставлять интерфейс RNDIS |
| `esp32-s3-usb-modem-ecm` | USB-модем CDC-ECM | Модем должен работать в режиме ECM |
| `esp32-s3-eth-wifi-uplink` | Другая Wi-Fi сеть | Ethernet в этой сборке не используется |

Сначала соберите, не подключая прошивку автоматически:

```text
pio run -e esp32-s3-eth-w5500
```

`run` выполняет сборку; `-e` выбирает секцию из [platformio.ini](platformio.ini).
При первом запуске PlatformIO скачает платформу, инструменты и зависимости.
Дождитесь `SUCCESS`. Файлы результата находятся в
`.pio/build/esp32-s3-eth-w5500/`, в том числе `firmware.bin`.
Если сборка завершилась ошибкой, сначала устраните её — не прошивайте случайный
бинарник из старой сборки или каталога upstream.

## 5. Порт, прошивка и журнал

Подключите плату USB-кабелем и выполните:

```text
pio device list
```

Команда перечисляет последовательные порты. Сравните список до и после
подключения платы. Далее **замените `COM5` или `/dev/ttyACM0` своим портом**.

Windows:

```powershell
pio run -e esp32-s3-eth-w5500 -t upload --upload-port COM5
pio device monitor --port COM5 --baud 115200
```

Linux:

```bash
pio run -e esp32-s3-eth-w5500 -t upload --upload-port /dev/ttyACM0
pio device monitor --port /dev/ttyACM0 --baud 115200
```

| Команда/параметр | Что делает |
|---|---|
| `-t upload` | Собирает при необходимости и записывает прошивку на выбранную плату |
| `--upload-port` | Явно задаёт порт для прошивки |
| `pio device monitor` | Открывает журнал и консоль платы |
| `--baud 115200` | Устанавливает скорость консоли 115200 бод |
| Ctrl+C в мониторе | Закрывает монитор; прошивка продолжает работать |

Перед новой прошивкой закройте монитор и другие программы, занявшие порт.
Если не удаётся войти в загрузчик: удерживайте **BOOT**, нажмите и отпустите
**RESET**, затем отпустите BOOT и повторите upload. Порт может измениться —
снова проверьте `pio device list`. После успешной записи при необходимости
нажмите RESET для обычной загрузки.

## 6. Первый запуск Ethernet → Wi-Fi

1. Подключите Ethernet к основному роутеру с DHCP и включите плату.
2. В журнале проверьте запуск W5500, Ethernet link, получение IP и обнаружение PSRAM.
3. Подключите клиент к открытой сети **ESP32_NAT_Router**.
4. Откройте **http://192.168.4.1**. Альтернатива: **http://esp32-nat-router.local**,
   если на клиенте работает mDNS. Используйте HTTP, не HTTPS.
5. Задайте имя и пароль своей Wi-Fi точки и пароль управления роутером.
6. Сохраните настройки и перезагрузите устройство через интерфейс.
7. Подключитесь к новому имени Wi-Fi с заданным паролем и проверьте сайты.

Для W5500 не требуется вводить SSID внешней Wi-Fi сети: uplink идёт через кабель.
Внешний роутер и Wi-Fi сторона ESP32 должны использовать разные подсети.
Если у основного роутера тоже `192.168.4.0/24`, измените LAN-адрес ESP32,
например командой `set_ap_ip 192.168.5.1`, затем выполните `restart`.
После переподключения открывайте уже `http://192.168.5.1`. Если изменили порт
командой `web_ui port 8080`, укажите его в адресе, например `http://192.168.5.1:8080/`.

**Перед сменой подсети /24 сохраните настройки.** При смене подсети роутер
очищает DHCP-резервации и правила перенаправления портов. Если меняется только
последнее число адреса, эти настройки сохраняются.

Имя точки доступа занимает от 1 до 32 байт, пароль от 8 до 63 байт.
Кириллические буквы в UTF-8 обычно занимают два байта. В веб-форме пустое
поле пароля сохраняет прежнее значение. Для открытой сети выберите Open network.
Чтобы вернуть DHCP для Ethernet или внешней Wi-Fi сети, очистите все три поля
статического IPv4 или выполните `set_sta_static dhcp` и `restart`.

**Известное ограничение проекта:** ранее на Android интернет работал, но
веб-интерфейс не открывался. В таком случае проверьте интерфейс с компьютера
и используйте последовательную консоль; это не доказательство отказа NAT.
Также проверьте, не переключился ли телефон с этой Wi-Fi сети на мобильный интернет.

## 7. Команды в консоли самой платы

Эти команды вводятся **в открытом serial monitor**, не в PowerShell/Bash.
Синтаксис сверяется с [cmd_router.c](components/cmd_router/cmd_router.c)
и [cmd_system.c](components/cmd_system/cmd_system.c). `help` показывает команды,
доступные именно в вашей сборке; некоторые функции зависят от конфигурации.

| Команда | Что делает |
|---|---|
| `help` | Список команд и краткая справка |
| `version` | Версия и сведения о системе |
| `show status` | Текущее состояние, включая причину последнего сброса |
| `show config` | Настройки роутера; не публикуйте вывод без проверки на секреты |
| `show routes` | Таблица маршрутов |
| `show vpn` | Состояние VPN |
| `show mappings` | Пробросы портов |
| `show ota` | Состояние OTA |
| `heap` | Информация о свободной памяти |
| `bytes` | Счётчики трафика |
| `bytes reset` | Обнуляет счётчики трафика |
| `set_ap "MyRouter" "ReplaceWithStrongPassword"` | Сохраняет имя и пароль раздаваемой Wi-Fi сети |
| `set_ap_ip 192.168.5.1` | Меняет адрес Wi-Fi стороны роутера |
| `set_sta "HomeWiFi" "ReplaceWithWiFiPassword"` | Настраивает внешнюю Wi-Fi сеть для Wi-Fi uplink сборки |
| `restart` | Перезагружает плату для применения сохранённых настроек |
| `factory_reset` | Сбрасывает настройки: используйте только если готовы настроить роутер заново |

После изменения AP/STA/IP выполните `restart` и переподключите клиента.
Удержание BOOT около 5 секунд в работающей прошивке также используется для
заводского сброса; не путайте его с короткой последовательностью BOOT/RESET
для входа в загрузчик.

## 8. USB-модем и Wi-Fi uplink

Для Wi-Fi uplink:

```text
pio run -e esp32-s3-eth-wifi-uplink
pio run -e esp32-s3-eth-wifi-uplink -t upload --upload-port COM5
```

Затем задайте внешнюю сеть через интерфейс или `set_sta`, настройте собственную
точку через `set_ap` и перезагрузите. В Linux замените `COM5` на свой путь порта.

Для USB-модема сначала выберите режим и соберите соответствующее окружение:

```text
pio run -e esp32-s3-usb-modem-ppp
pio run -e esp32-s3-usb-modem-net
pio run -e esp32-s3-usb-modem-ecm
```

Если используете отдельную прошивку, выберите сборку для режима вашего модема. Для записи добавьте к выбранной
команде `-t upload --upload-port COM5`. Настройки PPP, RNDIS и CDC-ECM хранятся
в `sdkconfig.defaults.usb_modem_ppp`, `sdkconfig.defaults.usb_modem_net` и
`sdkconfig.defaults.usb_modem_ecm` соответственно. Адрес соединения назначается
автоматически. Статический IP доступен для Ethernet и внешней сети Wi-Fi.
Настройки можно просмотреть командой:

```text
pio run -e esp32-s3-usb-modem-ppp -t menuconfig
```

`menuconfig` открывает конфигурацию ESP-IDF выбранного окружения. Не переносите
сгенерированные настройки между разными вариантами платы вслепую.

В модемных сборках нативный USB работает как **host**, а консоль переходит на
UART0: TX платы IO43 → RX USB-UART, RX платы IO44 → TX USB-UART и общая GND.
Нужен адаптер с логическими уровнями 3,3 В. GPIO19/20 — USB D−/D+.
Модему требуется отдельный достаточный бюджет питания 5 В; не рассчитывайте,
что произвольный USB-порт платы обеспечит его пиковое потребление.
Совместимость модемов на физической плате в проекте не подтверждена.

## 9. VPN

Сначала добейтесь работы интернета **без VPN**, затем откройте страницу VPN
и импортируйте конфигурацию WireGuard или AmneziaWG `.conf` вашего сервера.
Сохраните её и проверьте `show vpn` и доступ клиента к интернету.
Параметры AmneziaWG клиента должны совпадать с сервером.
Опции `header_protection_key`, `random_trailers` и `content_padding_addition`
этим форком не поддерживаются. Настройки с приватным ключом не публикуйте.
Компьютерные тесты протокола не заменяют проверку VPN на ESP32: на плате
такая проверка в статусе проекта пока не подтверждена.

## 10. Обновление и устранение проблем

Сохраните настройки средствами веб-интерфейса, если в вашей сборке доступен
экспорт, и отдельно сохраните необходимые параметры сети и VPN. Затем:

```text
git status --short
git pull --ff-only
git submodule update --init --recursive
pio run -e esp32-s3-eth-w5500
pio run -e esp32-s3-eth-w5500 -t upload --upload-port COM5
```

`git status` показывает локальные изменения; сохраните их перед обновлением.
`pull --ff-only` обновляет ветку без автоматического слияния расходящейся истории.
Обычная загрузка не предназначена для сброса NVS, но смена разметки flash
может нарушить сохранённые данные. Не выполняйте полное стирание для каждого обновления.
При обновлении отдельных сборок через OTA используйте `firmware.bin`
**своего окружения**. Для универсальной сборки см. [порядок OTA и требования
к подписи](ROUTER_3_2_RU.md#backup). При смене таблицы разделов нужна
полная запись по кабелю.

| Проблема | Проверка |
|---|---|
| `pio` не найден | Откройте терминал PlatformIO Core |
| Не виден порт | Кабель с данными, питание, драйвер USB-UART при его использовании |
| `Access denied` / порт занят | Закройте serial monitor; на Linux проверьте права пользователя на устройство |
| Ошибка подключения загрузчика | BOOT/RESET и повторное определение порта |
| W5500 не получает IP | Выбранное окружение, Ethernet-кабель, DHCP основного роутера и распиновка |
| Wi-Fi есть, интернета нет | Адрес uplink, разные подсети LAN/uplink, работа без VPN, `show routes` |
| Нет PSRAM или циклический сброс | Соответствие платы профилю 16 МБ/8 МБ, питание, загрузочный журнал |
| Web UI не открывается | Адрес шлюза, текущая сеть клиента, протокол и порт после включения HTTPS |
| USB-консоль пропала после модемной прошивки | Это ожидаемо: используйте UART0 или войдите в USB-загрузчик вручную |

Для очистки только промежуточных файлов сборки:

```text
pio run -e esp32-s3-eth-w5500 -t clean
```

`clean` очищает результат сборки на компьютере, не память платы. Не путайте
с `erase`: эта цель стирает flash и настройки устройства. При обращении за
помощью приложите модель платы, выбранное окружение, журнал сборки/загрузки и
вывод `show status`, исключив пароли и ключи.

### Что проверено

В более ранней сборке `esp32-s3-eth-w5500` на плате проверялись W5500,
DHCP, NAT, PSRAM и светодиод. VPN проверялся на компьютере. Аппаратная
проверка универсальной 3.2, USB-модемов и внешнего Wi-Fi ещё предстоит.

---


# ESP32 NAT Router: W5500, USB 4G modem and AmneziaWG

This repository is based on [martin-ger/esp32_nat_router](https://github.com/martin-ger/esp32_nat_router)
(commit `08da293`, v2.4.23). The upstream history is available in the original repository.
The original README follows the fork's build and status notes below.
The upstream repository has no license file: the original code belongs to its author.
No license has been chosen yet for the changes added here.

Target hardware: **Waveshare ESP32-S3-ETH / ESP32-S3-POE-ETH(-M)** (ESP32-S3R8, 8 MB octal
PSRAM, 16 MB flash, WIZnet W5500). Russian documentation: [README_RU.md](README_RU.md).

[View desktop and mobile dashboard screenshots](#как-выглядит-панель) with sample data.

## What this adds

- **Universal 3.2.0-rc1 firmware** (`pio run -e esp32-s3-router`). Open
  [the bilingual dashboard](http://192.168.4.1/router) to choose the uplink,
  configure Ethernet to 4G failover, check connectivity and manage client limits.
  Guest mode temporarily replaces the home AP for one device. This candidate
  still needs board testing. See the [installation guide](ROUTER_3_2_EN.md),
  [wiring diagram](docs/wiring.svg) and [modem profiles](ROUTER_2_9_EN.md#usb).

- In **[Tools](ROUTER_2_9_EN.md#tools)**, configure HTTPS, an observer login,
  mobile billing periods, modem controls, client access rules, sensors and
  scheduled updates. See the [2.7 manual](ROUTER_2_7_EN.md) for existing
  VPN profiles, travel networks, DNS and on-device Telegram control.
  The [2.6 guide](ROUTER_2_6_EN.md) remains available.
- **Ethernet uplink via WIZnet W5500 (SPI)** for chips without an RMII EMAC (ESP32-S3 and others).
  Uses the ESP-IDF 5.x driver API and gives the W5500 the chip's own MAC address.
- **USB 4G modem uplink** on the ESP32-S3 USB OTG port, in two modes:
  PPP/AT-command modems (`iot_usbh_modem`) and network-card modems, RNDIS or CDC-ECM
  (`iot_usbh_rndis` / `iot_usbh_ecm`). In PPP mode the uplink byte counter, uplink ACL and
  packet capture work too, and VJ header compression is off (it breaks NAPT on PPP).
- **AmneziaWG** next to WireGuard: Jc/Jmin/Jmax, S1-S4, H1-H4 (values or ranges) and
  I1-I5 signature packets. A WireGuard or AmneziaWG `.conf` can be pasted into the VPN page.
  Built on esp_wireguard v0.9.2 (with its GHSA security fixes), kept in `components/esp_wireguard`.
- **Board defaults** for the Waveshare board: 16 MB partition table (two 4 MB app slots, a larger
  NVS, a core dump partition), PSRAM for Wi-Fi/lwIP buffers, a NAT table of 1024 entries,
  10 Wi-Fi clients, the WS2812 status LED on GPIO21, and the BOOT button factory reset.
- **Diagnostics:** the reason for the last reset is logged at boot and shown by `show status`,
  and a core dump is kept in flash after a crash.

## Build (PlatformIO)

| Environment | Internet source |
|---|---|
| `esp32-s3-router` | W5500, Wi-Fi, PPP, RNDIS or CDC-ECM, selectable at runtime |
| `esp32-s3-eth-w5500` | Ethernet through the W5500 |
| `esp32-s3-usb-modem-ppp` | USB 4G modem, PPP / AT commands |
| `esp32-s3-usb-modem-net` | USB 4G modem, RNDIS network card |
| `esp32-s3-usb-modem-ecm` | USB 4G modem, CDC-ECM network card |
| `esp32-s3-eth-wifi-uplink` | another Wi-Fi network, including WPA2-Enterprise |

```bash
pio run -e esp32-s3-eth-w5500 -t upload
```

The five single-uplink builds use a fixed source. The **Tools** tab requires
the universal build. The universal and modem builds use UART0 (IO43/IO44)
for the console so that native USB can host a modem.

Run `./tests/run.sh` on a host with a C11 compiler to check captive DNS, IPv4
settings, Wi-Fi credential handling, simulated NVS writes, uplink selection
and traffic accounting.

## Status

- **Earlier hardware tests** covered the `esp32-s3-eth-w5500` build. The W5500 gets an address over DHCP,
  NAT to Wi-Fi clients works, PSRAM is detected and the status LED shows the right colours.
- An Android phone previously had internet access but could not open the dashboard.
  Verify web access and the separate test app on a phone running on the home Wi-Fi.
- **AmneziaWG:** the firmware's WireGuard code was tested on a PC against the reference
  `amneziawg-go` server (handshake and traffic for plain WireGuard, AmneziaWG 1.0 and a full
  S1-S4/H-range/I1-I5 profile; mismatched parameters are rejected). It has not been tested on
  the board or against a deployed server.
- **Hardware verification pending** for the USB modem and Wi-Fi uplink builds.
- **Not supported:** the newer `amneziawg-go` options `header_protection_key`,
  `random_trailers` and `content_padding_addition`.

---

# ESP32 NAT Router

This is a firmware to use the ESP32 as WiFi NAT router. It routes between the network of the AP interface and the STA or ETH interface as uplink network. It can also work as a VPN router using WireGuard as uplink.

## Other WiFi Router/Repeater Projects
Starting from this code base I started several spin-off projects with slightly differrent scope. These are all (ab)using the ESP as a minimal network device. 

- **Layer 2 WiFi Repeater**: Finally we have it - the **WiFi Repeater**, a layer 2 network bridge between STA and AP (no NAT, no DHCP, just plain frame forwarding in one broadcast domain, i.e. one IP network segment). You currently find it's sources in the [esp32_wifi_repeater](https://github.com/martin-ger/esp32_nat_router/tree/esp32_wifi_repeater) branch of this repo, that is still under development, but it works generally with good performance and makes it a >2$ WiFi extender.
- **WiFi Access Point**: If you have a **W32-ET01 board** and you are looking for a plain ESP32 **Ethernet AP**, or correctly for an **Ethernet to WiFi Layer 2 Bridge**, check out [esp32_eth_wifi_bridge](https://github.com/martin-ger/esp32_eth_wifi_bridge). 
- **Ethernet Router**: If you are looking for an ESP32 NAT router with reverse direction, i.e. **WiFi STA as uplink** (Internet) and **Ethernet as downlink** (LAN), check out [esp32_ethernet_router](https://github.com/martin-ger/esp32_ethernet_router). Here I also experiment with support for the common WIZnet W5500 SPI Ethernet NIC.
- **PPPoE Router**: If you ever consider using the ESP32 as an open-source ISP router, have a look at the [esp32_PPPoE_router](https://github.com/martin-ger/esp32_PPPoE_router). It adds PPPoE as additional Ethernet uplink option. So it could be used directly on an ISP modem.
- **ESP8266 NAT Router/Repeater**: The *grandfather* of all these projects, a feature monster once build on the NONOS-SDK for the [ESP8266](https://github.com/martin-ger/esp_wifi_repeater).

## Use cases for the NAT Router:
- Simple range extender for an existing WiFi network
- An additional WiFi network with different SSID/password and restricted access for guests or IoT devices
- VPN-Router using WireGuard
- Converter from a corporate (WPA2-Enterprise) network to a regular (WPA-PSK) network for simple devices
- Classic WiFi router with Ethernet uplink
- MCP-server to control your network using agentic AI
- Presence detection and network monitoring in a Home Assistant IoT network
- Debugging and monitoring of WiFi devices

## Key Features

- **NAT Routing**: Full WiFi NAT router with IP forwarding (15+ Mbps throughput)
- **WireGuard VPN**: Optional VPN tunnel for upstream traffic with automatic MSS clamping and Path MTU
- **DHCP Reservations**: Assign fixed IPs to specific MAC addresses
- **Port Forwarding**: Map external ports to internal devices
- **Firewall**: Define ACL to restrict or monitor traffic
- **PCAP Capture**: Live packet capture can be streamed to Wireshark or other network tools
- **WPA2-Enterprise Support**: Connect to corporate networks (PEAP, TTLS, TLS) and convert them to WPA2-PSK
- **5 GHz WiFi**: Dual-band support on ESP32-C5 with configurable band preference (auto/2.4 GHz/5 GHz)
- **Ethernet Support**: Use a W32-ET01 board with LAN8720 PHY to get Ethernet uplink
- **Web Interface**: Web UI with password protection for easy configuration
- **Serial Console**: Full CLI for advanced configuration
- **Remote Console**: Network-accessible CLI via TCP (password protected, per-interface binding)
- **LED Status Indicator**: Visual feedback via plain GPIO LED or addressable LED strip (WS2812/SK6812) with color-coded status
- **OLED Display**: Status display on 72x40 I2C SSD1306 OLEDs (as found on some ESP32-C3 mini boards)
- **MQTT Home Assistant**: Publish telemetry and per-client stats to MQTT with HA auto-discovery
- **MCP Bridge (AI-Ready)**: BETA - Control the router from AI assistants via the Model Context Protocol
- **mDNS**: The router is reachable as `esp32-nat-router.local` via mDNS/Bonjour — no need to look up the IP address.
- **OTA Updates**: Flash new firmware directly from the Web UI

The maximum number of simultaniously connected WiFi clients is 8 (5 on the ESP32c3) due to RAM limitations (uses about 5KB per client). Each of the features: Web Interface, PCAP Capture, Wireguard VPN, Remote Console, WPA Enterprise and MQTT Home Assistant require several KB of additional RAM. So using all of them at once will probably burst the ESP32's ressources. Unused/disabled features are optimized for minimal to no RAM usage. Have a look at remaining heap size if in doubt.

## First Boot

After first boot the ESP32 NAT Router will offer a WiFi network with an open AP and the ssid "ESP32_NAT_Router". Configuration can either be done via a web interface or via the serial console.

1. Connect to the **ESP32_NAT_Router** WiFi network
2. Open **http://esp32-nat-router.local** (or http://192.168.4.1) in your browser
3. Configure your upstream WiFi and AP settings on the Getting Started page
4. Click **Save & Reboot**

<img src="https://raw.githubusercontent.com/martin-ger/esp32_nat_router/master/UI_Index.png">

## Flashing Pre-built Binaries

### Web Installer (Easiest)

Flash directly from your browser — no tools or command line required:

**[Open Web Installer](https://martin-ger.github.io/esp32_nat_router/)**

Requires a browser with Web Serial API. Select your firmware variant (WiFi or Ethernet) and click "Connect & Install".

### esptool (Command Line)

Install [esptool](https://github.com/espressif/esptool) and flash using the pre-built binaries from the `firmware_*` directories. Example for ESP32:

```bash
esptool.py --chip esp32 \
--before default_reset --after hard_reset write_flash \
-z --flash_mode dio --flash_freq 40m --flash_size detect \
0x1000 firmware_esp32/bootloader.bin \
0x8000 firmware_esp32/partition-table.bin \
0xf000 firmware_esp32/ota_data_initial.bin \
0x20000 firmware_esp32/esp32_nat_router.bin
```

Pre-built binaries are available for: **ESP32**, **ESP32-C3**, **ESP32-C5**, **ESP32-C6**, **ESP32-S3**, and **WT32-ETH01** (Ethernet).

See the [Installation](https://github.com/martin-ger/esp32_nat_router/wiki/Installation) wiki page for all chip-specific commands.

## Documentation

Full documentation is available in the [Wiki](https://github.com/martin-ger/esp32_nat_router/wiki):

| Page | Description |
|------|-------------|
| [Web Interface](https://github.com/martin-ger/esp32_nat_router/wiki/Web-Interface) | Web UI pages, security, backup/restore |
| [WiFi and Network](https://github.com/martin-ger/esp32_nat_router/wiki/WiFi-and-Network) | DHCP reservations, port forwarding, WPA2-Enterprise, TTL, DNS |
| [Firewall](https://github.com/martin-ger/esp32_nat_router/wiki/Firewall) | ACL packet filtering rules and configuration |
| [Packet Capture](https://github.com/martin-ger/esp32_nat_router/wiki/Packet-Capture) | PCAP streaming to Wireshark |
| [WireGuard VPN](https://github.com/martin-ger/esp32_nat_router/wiki/WireGuard-VPN) | VPN tunnel configuration and server setup |
| [Remote Console](https://github.com/martin-ger/esp32_nat_router/wiki/Remote-Console) | Network-accessible CLI via TCP |
| [Security](https://github.com/martin-ger/esp32_nat_router/wiki/Security) | Hardening guide: interface binding, VPN, ACL, credential handling |
| [MQTT Home Assistant](https://github.com/martin-ger/esp32_nat_router/wiki/MQTT-Home-Assistant) | MQTT telemetry with HA auto-discovery |
| [MCP Bridge](https://github.com/martin-ger/esp32_nat_router/wiki/MCP-Bridge) | AI assistant integration via Model Context Protocol |
| [CLI Reference](https://github.com/martin-ger/esp32_nat_router/wiki/CLI-Reference) | Full command listing for the serial/remote console |
| [NVS Storage](https://github.com/martin-ger/esp32_nat_router/wiki/NVS-Storage) | Reference of all persisted configuration keys |
| [Hardware](https://github.com/martin-ger/esp32_nat_router/wiki/Hardware) | LED status, OLED display, antenna switch, factory reset |
| [WT32-ETH01](https://github.com/martin-ger/esp32_nat_router/wiki/WT32-ETH01) | Ethernet uplink variant (LAN8720 PHY) |
| [Installation](https://github.com/martin-ger/esp32_nat_router/wiki/Installation) | Flashing pre-built binaries |
| [Building](https://github.com/martin-ger/esp32_nat_router/wiki/Building) | Compiling from source with ESP-IDF or PlatformIO |

## Building from Source

```bash
idf.py menuconfig    # Enable LWIP IP forwarding, NAT, and L2-to-L3 copy
idf.py build
idf.py flash monitor
```

See the [Building](https://github.com/martin-ger/esp32_nat_router/wiki/Building) wiki page for PlatformIO, WT32-ETH01, and multi-target build instructions.

## Performance

The performance of the Router depends on several factors, of course including WiFi signal strength and congestion of the used frequencies. Expect something in the range from 5 - 15 mbps under reasonable conditions. Single video streams should be possible, but it is not intended as a 2$ full replacement for a professional home router.

Internally the speed depends on the processing power of the used ESP32 chip (single core vs. dual core, clock speed) and available RAM for buffering. All "hot pathes", i.e. the direct routing of packets are optimized, any additional features, especially VPN, ACL processing, per client statistics, and packet capturing, introduce some delays. If you need maximum speed, dynamically disable all unused features in the configuration. However in default config everything is already disabled, the only major feature, that is running, is the web interface. Especially on the C3 and C5 with small RAM (and combined DRAM and IRAM) disabling it can result in an additional performance boost, due to the additional buffer space. If required, you can re-enable it via the remote console at any time (with a reboot).

## Licence

The WireGuard submodul has the following licence_
```
Copyright (c) 2021 Kenta Ida (fuga@fugafuga.org)

The original license is below:
Copyright (c) 2021 Daniel Hope (www.floorsense.nz)
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:
* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.
* Neither the name of "Floorsense Ltd", "Agile Workspace Ltd" nor the names of
  its contributors may be used to endorse or promote products derived from this
  software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Author: Daniel Hope <daniel.hope@smartalock.com>
```


Локальные изменения и границы проверки: [APK insights](docs/APK-INSIGHTS.md).
