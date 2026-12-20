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

## Запуск на оборудовании

Примеры предполагают два отдельных канала реле BCM 17 и 27 на компьютере стенда. Сверьте распиновку стенда и подставьте свой адрес и CA. Сначала прогоните по одному циклу. Для 100 циклов уберите `--cycles 1`. Команды с `--live` действительно управляют реле или инициируют установку при наличии разрешений.

```sh
python3 -B tools/bench/bench.py soak --live --confirm soak --ip 192.168.4.1 --ca ./lab-ca.pem
python3 -B tools/bench/bench.py failover --live --confirm failover --ip 192.168.4.1 --ca ./lab-ca.pem --pin 17 --cycles 1
python3 -B tools/bench/bench.py power --live --confirm power --ip 192.168.4.1 --ca ./lab-ca.pem --pin 27 --cycles 1
```

- **soak** опрашивает в течение семи суток. Проверяются доступность, время работы, отсутствие новых аварий, минимум RAM от 12 КиБ и падение медианы между первыми и последними 60 пробами не более чем на 16 КиБ. Это пороги испытания, а не гарантии отсутствия утечек. Простой наблюдателя требует нового прогона.
- **power** проверяет потерю связи при размыкании, восстановление Ethernet, статус OTA и возврат счётчика времени к началу. Отсутствие ответа по сети не заменяет измерение напряжения. Сверьте его на стенде. Для отключений на этапах OTA используйте [отдельный протокол](../30/update.md).
- **failover** ждёт рабочий резерв до четырёх минут и после подключения основного канала ждёт его восстановления до 65 минут. Проверяет отсутствие перезагрузки. Таймеры включают интервал опроса и время сетевых запросов.
- **upgrade29** и **upgrade30** начинаются на двух отдельных установках с версиями `2.9.0-rc1` и `3.0.0-rc1`. Для них нужен опубликованный `v3.1.0-rc1` с совместимым подписанным образом, закреплённым ключом владельца и выдачей разрешения на групповое обновление. Обычный тестовый BIN не подходит. Запустите один вариант с аргументами как у `soak`, заменив оба вхождения имени сценария. После единственного запроса установки стенд ждёт два успешных ответа новой версии с подтверждённым OTA. При неопределённом результате команды повторно установка не запрашивается. Отдельно сравните свои данные и работу устройств до и после обновления.

Сохраняйте стандартный вывод в отдельный файл для каждого запуска. Подтверждением служат код выхода 0 и последняя запись с `"simulation": false` и `"passed": true`. Исключите из отчётов адреса, журналы с идентификаторами клиентов и секреты.

## Локальная пара Kea

В отдельной тестовой среде Linux с Kea 2.6.3, библиотеками HA и lease_cmds, программами `kea-dhcp4`, `kea-lfc` и `openssl` в PATH выполните от обычного пользователя

```sh
python3 -I -B tools/bench/kea_pair.py
```

[Сценарий](../../tools/bench/kea_pair.py) запускает два процесса без клиентских DHCP-интерфейсов. Для обмена по HTTPS он использует адреса 127.0.0.1 и 127.0.0.2, временные сертификаты и вымышленные данные. Оба узла должны перейти в HOT-STANDBY, а аренда с резервного узла должна появиться на основном. Тест ждёт до 75 секунд и останавливает оба процесса. Если профиль AppArmor запрещает временные каталоги, используйте отдельную тестовую среду со своим профилем.

В Kea 2.6.3 расширенная проверка `kea-dhcp4 -T` с выделенным HTTP-обработчиком может завершиться сообщением `CmdHttpListener cannot be started when multi-threading is disabled`. При обычном запуске многопоточность включена. Проверьте журналы обоих процессов и [отказ физического узла](linux.md) отдельно.

## English

Run `python3 -B tools/bench/bench.py all` for simulated results only. Real tests require one named case with `--live --confirm CASE`, an isolated spare board, a private IP covered by a trusted TLS certificate, its CA file and the Companion service token provided as `ROUTERBOX_BENCH_TOKEN`. Install the Companion dependencies. Do not use production gateways.

For `soak` provide a continuously connected, independently powered host for seven days. For `power` and `failover`, use a dedicated Raspberry Pi GPIO with gpiozero and an isolated active-high, normally closed low-voltage test relay. Disconnect auxiliary power sources. Switch only the low-voltage supply of the test board or of a dedicated upstream switch respectively. Never wire mains, PoE or data lines to GPIO. Verify the relay fail-safe and start with one cycle. The default is 100 cycles. Signed upgrade tests require the matching initial firmware, a published owner-signed target and an explicitly authorized fleet. Verify the final JSON with simulation false and passed true, then check actual settings and physical devices.

On a separate Linux host with Kea 2.6.3, its HA and lease_cmds hooks, kea-lfc and OpenSSL, run `python3 -I -B tools/bench/kea_pair.py` as an unprivileged user. This starts two real processes for up to 75 seconds, with no DHCP interfaces. It verifies HOT-STANDBY and a synthetic lease transfer over mutual TLS on loopback. Kea 2.6.3 in extended check mode (`-T`) may report disabled multithreading for the dedicated HTTP listener. Verify both daemons in normal operation and run a separate physical failover test.
