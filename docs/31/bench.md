# Испытательный стенд 3.1

Сценарии выполняет [bench.py](../../tools/bench/bench.py) из каталога исходников или из распакованного архива Companion. Для имитатора достаточно стандартной библиотеки Python 3.11+. Испытания с реальными устройствами запускаются только отдельно и явно.

## Прогон без оборудования

Из корневого каталога выполните команды

```sh
python3 -B -m unittest discover -s tools/bench
python3 -B tools/bench/bench.py all
```

В каждой строке JSON имитатора присутствует `"simulation": true`. В нём виртуальные часы и модель ответов, без Wi-Fi, записи во flash или доступа к внешним серверам. Цель прогона состоит в проверке последовательности действий, условий успеха, обработки тайм-аутов и отказов. Численные значения памяти и задержек в этом отчёте синтетические.

## Как подготовить выделенную площадку

- Используйте отдельную запасную плату, стабильное низковольтное питание, шнур USB для восстановления и изолированную домашнюю точку доступа. Сохраните рабочую прошивку и зашифрованную копию. Обеспечьте независимое питание компьютера. Согласуйте расход мобильного трафика. Исключите плановые перезагрузки и обновления во время испытаний.
- Нужен компьютер с Python 3.11+, зависимостями из `companion/requirements.txt` и постоянным подключением к роутеру по Wi-Fi с автоматическим восстановлением. Настройте [HTTPS и отдельный ключ Companion](../29/auth.md). Сертификат должен включать частный IPv4 в SAN. Сохраните доверенный CA на компьютере. Передайте ключ только через окружение `ROUTERBOX_BENCH_TOKEN`. Не записывайте его в отчёт.
- Для переключений нужен Raspberry Pi с установленным `gpiozero` и **отдельным** рассчитанным на 3,3 В изолированным модулем реле. Вход активен высоким уровнем, с аппаратной подтяжкой вниз. Используйте нормально замкнутую пару только в низковольтной цепи постоянного тока. Запрещено коммутировать сетевое напряжение, PoE, линии Ethernet и USB непосредственно через GPIO. До подключения проверьте ручное восстановление и время максимального удержания внешним таймером.
- Для `failover` реле отключает только питание отдельного маломощного коммутатора на пути WAN. Сам роутер, модем и компьютер остаются включёнными. Выберите Ethernet и заведомо работающий резерв PPP, ECM или RNDIS. Отключите принудительную смену WAN.
- Для `power` подключите отдельное реле в низковольтную цепь питания тестовой платы. Исключите подпитку по USB и PoE. Не тестируйте питание одновременно с установкой прошивки. Исполнительные нагрузки отсоедините.
- Полностью проверяйте серийные настройки, GPIO и соответствие аппарата выбранному адресу перед каждым запуском. Один процесс управляет только одним реле. Если процесс аварийно завершился, проверьте его состояние вручную.

## Проверка связи без реле

Распакуйте архив Companion. Выполняйте команды из каталога, содержащего `companion/` и `tools/`. Для Python используйте отдельное окружение. На Raspberry Pi установите также `gpiozero` и подходящий для платы драйвер GPIO. Для проверки связи и недельного наблюдения GPIO не требуется.

```bash
python3 -m venv .venv
source .venv/bin/activate
python3 -m pip install -r companion/requirements.txt
mkdir -p results
read -r -s -p 'Ключ Companion для стенда ' ROUTERBOX_BENCH_TOKEN
export ROUTERBOX_BENCH_TOKEN
lab=(--live --ip 192.168.4.1 --ca ./lab-ca.pem)
python3 -B tools/bench/bench.py preflight "${lab[@]}" --confirm preflight --report results/preflight.jsonl
```

Укажите адрес своей платы и путь к сертификату CA. Команда `preflight` только читает состояние. Дождитесь проверки TCP и DNS после загрузки или смены WAN. Для 3.1.0-rc2 нужен признак `wanVerified=true`, полученный на текущем активном канале с действующими параметрами сети не более 90 секунд назад. Проверьте поля `mode`, `backup` и `policy`. Если основным каналом служит Ethernet, ожидается `eth`. Для резерва нужны `ppp`, `rndis` или `ecm`.

## Переключения и питание

В примерах BCM 17 отключает отдельный коммутатор WAN, BCM 27 отключает питание запасной платы. Это выводы Raspberry Pi. Сверьте номиналы, полярность и схему до подключения нагрузки. Выберите подходящий номер для каждого реле. Выполняйте одну команду за раз. Сначала проверьте по одному циклу и осмотрите стенд.

```bash
python3 -B tools/bench/bench.py failover "${lab[@]}" --confirm failover --pin 17 --cycles 1 --report results/wan-1.jsonl
python3 -B tools/bench/bench.py power "${lab[@]}" --confirm power --pin 27 --cycles 1 --report results/power-1.jsonl
```

После успешной пробы выполните серии. Для другого модема заведите новый каталог результатов.

```bash
python3 -B tools/bench/bench.py failover "${lab[@]}" --confirm failover --pin 17 --cycles 100 --report results/wan-100.jsonl
python3 -B tools/bench/bench.py power "${lab[@]}" --confirm power --pin 27 --cycles 100 --report results/power-100.jsonl
```

- **failover** ожидает подтверждения связи на резерве до 240 секунд, затем возвращения на Ethernet до 65 минут с учётом задержки возврата. На время теста отключите ручной и интеллектуальный выбор канала. Счётчики загрузок и аварий должны оставаться неизменными. Для проверки пересылки клиентского трафика параллельно запустите загрузку тестового файла с собственного сервера. Проверки самого роутера не измеряют качество NAT у клиента.
- **power** проверяет недоступность через пять секунд после размыкания, восстановление Ethernet в течение четырёх минут, одну загрузку за цикл и отсутствие новых аварий. Ожидание сетевого тайм-аута увеличивает реальное время отключения. Факт снятия питания сверьте по индикатору или измерителю. После восстановления оба сценария ждут 30 секунд и повторно проверяют устройство.

## Недельный прогон

```bash
python3 -B tools/bench/bench.py soak "${lab[@]}" --confirm soak --report results/soak.jsonl
```

Обеспечьте независимое питание и отключите сон наблюдателя. За 604 800 секунд снимается 10 081 показание с интервалом около минуты. Пропуск свыше 90 секунд, падение доступности, перезапуск платы или рост числа аварий прекращают тест. Минимум свободной внутренней RAM составляет 12 КиБ, допустимое падение медианы последних 60 показаний относительно первых 60 составляет 16 КиБ. Это пороги стенда. Замеры не исключают кратковременных сбоев между опросами. Сохраняется почасовое резюме. После прерывания начните полный прогон заново в новом файле.

## Локальная проверка OTA до публикации

Подготовьте отдельную установку 2.9.0-rc1, 3.0.0-rc1 или 3.1.0-rc1. Сохраните предыдущий рабочий комплект и зашифрованную копию. Настройте HTTPS и ключ Companion. Требуется [подписанный OTA](../27/update.md) с доверенным открытым ключом владельца на плате. Файл для USB и обычный BIN из комплекта не содержат такой подписи.

На доверенном компьютере владельца с OpenSSL и его существующим ключом P-256 подпишите проверенный образ. Секретный ключ храните отдельно от проекта и стенда. Пример предполагает, что BIN лежит рядом с распакованными каталогами `tools/` и `companion/`.

```bash
python3 tools/distribution/sign.py /path/to/owner.pem esp32-s3-router-3.1.0-rc2.bin esp32-s3-router-3.1.0-rc2.signed.bin
```

На стенде выберите команду для текущей версии. Для 2.9 используйте `upgrade29`, для 3.0 используйте `upgrade30`, для 3.1 RC1 используйте `upgrade31`. Замените имя сценария во всех трёх местах.

```bash
python3 -B tools/bench/bench.py upgrade31 "${lab[@]}" --confirm upgrade31 --observe-ota --report results/upgrade31.jsonl
```

После записи `manual_signed_upload` загрузите подписанный файл через панель администратора. Наблюдатель сам ничего не устанавливает. За 20 минут он должен получить два последовательных ответа 3.1.0-rc2 с подтверждённым OTA, подписью в политике обновлений и проверенным WAN. Сверьте настройки и работу клиентов после перезапуска. [Протокол обрыва OTA](../30/update.md) выполняйте отдельно на запасной плате. Без `--observe-ota` стенд запрашивает автоматическую установку через GitHub. Она требует опубликованного подписанного релиза и разрешения на групповое обновление. При неопределённом результате запрос не повторяется.

## Результаты

Указывайте для каждого запуска новый путь `--report`. Существующие файлы не перезаписываются. После завершения работ выполните `unset ROUTERBOX_BENCH_TOKEN`. Сохраните журнал вместе с [протоколом испытаний](acceptance.md). Успех подтверждают одновременно код выхода 0 и последняя строка с `"simulation": false` и `"passed": true`. Если строки нет, прогон не завершён. Имитатор отмечает все строки `"simulation": true`.

## Локальная пара Kea

В отдельной тестовой среде Linux с Kea 2.6.3, библиотеками HA и lease_cmds, программами `kea-dhcp4`, `kea-lfc` и `openssl` в PATH выполните от обычного пользователя

```sh
python3 -I -B tools/bench/kea_pair.py
```

[Сценарий](../../tools/bench/kea_pair.py) запускает два процесса без клиентских DHCP-интерфейсов. Для обмена по HTTPS он использует адреса 127.0.0.1 и 127.0.0.2, временные сертификаты и вымышленные данные. Оба узла должны перейти в HOT-STANDBY, а аренда с резервного узла должна появиться на основном. Тест ждёт до 75 секунд и останавливает оба процесса. Если профиль AppArmor запрещает временные каталоги, используйте отдельную тестовую среду со своим профилем.

В Kea 2.6.3 расширенная проверка `kea-dhcp4 -T` с выделенным HTTP-обработчиком может завершиться сообщением `CmdHttpListener cannot be started when multi-threading is disabled`. При обычном запуске многопоточность включена. Проверьте журналы обоих процессов и [отказ физического узла](linux.md) отдельно.

## English

Run `python3 -B tools/bench/bench.py all` for simulated results only. Real tests require one named case with `--live --confirm CASE`, an isolated spare board, a private IP covered by a trusted TLS certificate, its CA file and the Companion service token provided as `ROUTERBOX_BENCH_TOKEN`. Install the Companion dependencies. Do not use production gateways.

For `soak` provide a continuously connected, independently powered host for seven days. For `power` and `failover`, use a dedicated Raspberry Pi GPIO with gpiozero and an isolated active-high, normally closed low-voltage test relay. Disconnect auxiliary power sources. Switch only the low-voltage supply of the test board or of a dedicated upstream switch respectively. Never wire mains, PoE or data lines to GPIO. Verify the relay fail-safe and start with one cycle. The default is 100 cycles. Use upgrade29, upgrade30 or upgrade31 with --observe-ota to watch a manual owner-signed update from 2.9 RC1, 3.0 RC1 or 3.1 RC1 before publication. Without that switch the runner submits one installation request and requires a published signed asset and explicit fleet permission. Use preflight for a read-only check on 3.1 RC2. Use a new --report path per run. Require 10,081 samples, no gaps over 90 seconds and at least 604,800 seconds for soak. Verify the final JSON with simulation false and passed true, then check actual settings and physical devices.

On a separate Linux host with Kea 2.6.3, its HA and lease_cmds hooks, kea-lfc and OpenSSL, run `python3 -I -B tools/bench/kea_pair.py` as an unprivileged user. This starts two real processes for up to 75 seconds, with no DHCP interfaces. It verifies HOT-STANDBY and a synthetic lease transfer over mutual TLS on loopback. Kea 2.6.3 in extended check mode (`-T`) may report disabled multithreading for the dedicated HTTP listener. Verify both daemons in normal operation and run a separate physical failover test.
