# RouterBox OS 3.1 на Debian 13

Функции №196–200 предназначены для выделенных Linux-роутеров. ESP32 и контейнер Companion их не запускают. SNMP, Syslog и Zabbix используют отдельный интерфейс управления хоста. Пара Kea работает внутри сетевых пространств RouterBox OS. Для общей панели нужен отдельный компьютер администратора.

## Установка и проверка без запуска

1. Выполните [подготовку 2.9](../29/linux.md) и при необходимости [настройку пары 3.0](../30/linux.md). Сохраните резервные копии и доступ к локальной консоли. Для обновления остановите службу, повторите `sudo sh linux/install.sh` и `sudo systemctl daemon-reload`. Установщик сохраняет `/etc/routerbox-os/router.toml` и не запускает службы.
2. Сравните [пример 3.1](../../linux/monitor.example.toml) со своим файлом. Перенесите только нужные секции. Параметр `sync_leases` добавляется в существующую таблицу `[ha]`. Для обычного роутера удалите всю таблицу `[ha]`. Для узла mesh с ролью `leaf` эти секции недоступны.
3. Проверьте настройки. Команды `check` и `preview` не читают ключи и не используют сеть. Команда `export-monitor` записывает только выбранные конфигурации агентов в новый каталог с правами 0700. Повторный экспорт требует нового имени. Для рабочего экспорта подставьте свой TOML и используйте установленный скрипт через `sudo python3 -I -B /opt/routerbox-os/routerbox_os.py`.

```sh
python3 -I -B linux/routerbox_os.py check linux/monitor.example.toml
python3 -I -B linux/routerbox_os.py preview linux/monitor.example.toml
python3 -I -B linux/routerbox_os.py export-monitor linux/monitor.example.toml --output ./agent-review
python3 -I -B linux/routerbox_dashboard.py check linux/branches.example.toml
python3 -I -B linux/routerbox_dashboard.py preview linux/branches.example.toml > preview.html
```

Пакеты Debian могут запускать службы при установке. На отдельном стенде заранее отключите автозапуск выбранных демонов. Устанавливайте конфигурации после проверки и настройки ключей. Для экспортированных файлов без секретов подойдут владелец root и права 0644, чтобы агент Zabbix мог прочитать настройки. После изменения TOML повторите экспорт и обновите файлы агентов отдельно. Никогда не помещайте ключи в TOML роутера, список объектов, команды, отчёты или репозиторий.

### Данные наблюдения

При включённом SNMP или Zabbix служба раз в 1–3 секунды атомарно обновляет `/run/routerbox-status/status`. Только этот каталог из временной области доступен агентам хоста. Файл 0644 содержит шесть чисел, видимых локальным пользователям. Приватные настройки и аренды туда не попадают. Если файл отсутствует, повреждён или старше 15 секунд, агент возвращает нули.

| Поле | Смысл |
| --- | --- |
| `running` | 1 при свежем состоянии работающего маршрутизатора |
| `active`, `total` | Число активных и настроенных IPv4 WAN |
| `gateway` | 1 при работе DNS у владельца виртуального адреса, без HA при наличии активного WAN |
| `uptime` | Секунды с начала наблюдения за процессами текущего запуска |
| `mask` | Биты активных каналов в порядке TOML. Первый WAN даёт 1, второй 2, вместе 3 |

Проверка опирается на несущую, адрес и маршрут. Сбой дальше шлюза провайдера она может пропустить. Поле `gateway` не показывает состояние репликации DHCP.

## №196. SNMPv3

1. Установите `snmpd` на хосте. В `[snmp]` укажите постоянный частный IPv4 интерфейса управления вне LAN, гостевой сети и WAN. В межсетевом экране **хоста** разрешите UDP 161 только с адреса сервера наблюдения. Для каждого роутера выберите отдельного пользователя. Идентификаторы начинаются с латинской буквы и содержат до 32 латинских букв, цифр, знаков `-` или `_`.
2. Сохраните старые настройки. При остановленном демоне замените `/etc/snmp/snmpd.conf` проверенным файлом `snmpd.conf`. Уберите прежние правила доступа, включая `rocommunity`. В закрытом файле состояния `/var/lib/snmp/snmpd.conf` добавьте через редактор строку по синтаксису `createUser USER SHA-256 AUTH AES PRIV` из `snmpd.conf(5)`. Сохраните остальные данные и владельца Debian-snmp. Замените USER именем из TOML, AUTH и PRIV двумя разными длинными случайными строками. При следующем запуске Net-SNMP заменяет эту запись локализованными ключами.
3. Запустите RouterBox OS после подготовки всех выбранных функций. Затем запустите snmpd и проверьте запрос с профилем из №200. Разрешено чтение с `authPriv` единственного объекта `NET-SNMP-EXTEND-MIB::nsExtendOutput1Line."routerbox"`. Его номер равен `.1.3.6.1.4.1.8072.1.3.2.3.1.1.9.114.111.117.116.101.114.98.111.120`. Ответ содержит перечисленные выше шесть чисел по порядку. Убедитесь, что чтение без шифрования отклоняется.

## №197. Централизованный Syslog

В `[syslog]` задайте полное DNS-имя коллектора и порт TCP, обычно 6514. Используйте уникальные имена хостов. Установите `rsyslog` и `rsyslog-gnutls`. Для стандартной конфигурации Debian с `imuxsock` проверьте пересылку сообщений из journald через `ForwardToSyslog=yes`. Проверьте влияние этой настройки на остальные локальные журналы.

Поместите `routerbox-syslog.conf` в `/etc/rsyslog.d/`. Там же разместите доверенный CA, сертификат клиента и закрытый ключ в файлах `routerbox-ca.pem`, `routerbox-cert.pem`, `routerbox-key.pem`. Ограничьте доступ к ключу службой rsyslog. На коллекторе включите проверку сертификатов клиентов и приём RFC 5424 с подсчётом октетов. Сертификат сервера должен соответствовать имени коллектора. Проверьте `sudo rsyslogd -N1` перед перезапуском.

При старте наблюдения, изменении состояния WAN, смене владельца адреса и штатной остановке пересылается строка вида `routerbox running=1 active=1 total=2 gateway=1 mask=1`. Фильтр пропускает только такие цифровые события программы `routerbox-os`. Остальные сообщения остаются в локальном журнале. Проверьте появление события на коллекторе при отключении резервного WAN. Очередь на 1024 сообщения находится в памяти. При перезапуске или длительной потере связи события могут пропасть.

## №198. Zabbix

Установите `zabbix-agent2` 7.0. В `[zabbix]` задайте DNS-имя сервера и уникальное имя хоста. Сохраните прежнюю конфигурацию и замените `/etc/zabbix/zabbix_agent2.conf` одноимённым экспортированным файлом. Предусмотрены активные проверки с TLS PSK на TCP 10051. Входящие подключения и произвольные команды не требуются.

Для каждого роутера подготовьте отдельный случайный ключ из 64 шестнадцатеричных цифр в `/etc/zabbix/routerbox.psk` с владельцем root, группой zabbix и правами 0640. Создайте узел на сервере с тем же именем, разрешите от него только PSK и укажите идентификатор `routerbox-ИМЯ` и тот же ключ. Проверьте `sudo -u zabbix zabbix_agent2 -T -c /etc/zabbix/zabbix_agent2.conf`. После старта агента создайте шесть активных элементов «Числовой без знака» с интервалом 30 секунд и ключами `routerbox.running`, `routerbox.active`, `routerbox.total`, `routerbox.gateway`, `routerbox.uptime`, `routerbox.mask`. Сверьте последние данные с локальным статусом. Контролируйте также отсутствие данных, например через `nodata` за три минуты.

## №199. Общие аренды DHCPv4 для пары

**Переключайте оба узла в одно окно обслуживания.** При отсутствии `sync_leases` или значении `false` сохраняются раздельные пулы dnsmasq из 3.0. Смешивать режимы или подключать второй независимый DHCP к этой сети опасно из-за повторной выдачи адресов.

1. Подготовьте два проводных маршрутизатора [по схеме №150](../30/linux.md) с одинаковыми LAN, VRID, DNS, правилами и разными `node = 1` и `node = 2`. Используйте один доверенный сегмент, синхронизацию часов, отдельные WAN и доступ к обеим консолям. Для примера адрес шлюза и DNS равен `192.168.75.1`, адреса узлов оканчиваются на .2 и .3, весь пул .4–.254 должен быть свободен. Дождитесь истечения старых аренд или мигрируйте их отдельно. Автоматического импорта из dnsmasq нет.
2. На обоих узлах установите `keepalived` и `kea-dhcp4-server` Debian 13 с Kea 2.6.3, библиотеками `libdhcp_lease_cmds.so`, `libdhcp_ha.so` и `kea-lfc`. Штатный экземпляр kea-dhcp4-server должен оставаться остановленным и отключённым. Для пары выделите отдельный CA. Положите на каждый узел `/etc/kea/routerbox-ca.pem`, собственный `routerbox-cert.pem` с назначением TLS-клиента и сервера и IP узла в SAN, а также собственный `routerbox-key.pem` без запроса пароля. Используйте обычные файлы root без записи для группы и остальных, ключ 0600.
3. Если действует типовой AppArmor Debian, добавьте следующие локальные разрешения и перезагрузите оба профиля штатными средствами. Для kea-lfc требуется только вторая строка. Следите за отказами AppArmor в журнале ядра.

```text
# /etc/apparmor.d/local/usr.sbin.kea-dhcp4
owner /run/routerbox-os/kea-dhcp4.conf r,
owner /var/lib/routerbox-os/kea/kea-leases4.csv* rw,
```

```text
# /etc/apparmor.d/local/usr.sbin.kea-lfc
owner /var/lib/routerbox-os/kea/kea-leases4.csv* rw,
```

4. Задайте `sync_leases = true` в обеих таблицах `[ha]`. Проверьте `preview` обоих файлов. В `dnsmasq.conf` не должно остаться DHCP-диапазонов. При запуске RouterBox OS проверяет синтаксис через `kea-dhcp4 -t` после назначения адреса LAN и запускает Kea на обоих узлах. Хуки и сертификаты окончательно проверяются при запуске демона. Дополнительная проверка `-T` в Kea 2.6.3 может вернуть ошибку `CmdHttpListener` из-за отключённой многопоточности в режиме проверки. Локальные базы сохраняются при перезапуске в закрытом каталоге `/var/lib/routerbox-os/kea`. Не копируйте рабочие CSV друг поверх друга.
5. Обмен между физическими адресами узлов использует TCP 8001 с взаимной TLS-аутентификацией и ограниченными командами HA. Отдельный Control Agent не нужен. В режиме hot-standby основной Kea отвечает за весь пул на 12 часов. Резервный получает обновления и синхронизирует базу после возврата. DNS и шлюз следуют за виртуальным адресом VRRP независимо от роли Kea. Отказ одного WAN может переместить шлюз без смены DHCP-сервера.
6. Перед подключением клиентов проверьте журнал обоих узлов через `journalctl -u routerbox-os`. Дождитесь hot-standby, получите пробные аренды и убедитесь, что оба файла `kea-leases4.csv` содержат записи. Данные арендаторов конфиденциальны. Проверьте остановку ведущего узла и восстановление синхронизации после его возврата. В настройках заданы интервал обмена 10 секунд, ожидание ответа 60 секунд и порог одного клиента без ответа дольше 10 секунд. Для автоматического перехода после потери связи могут потребоваться **два разных клиента** с повторными запросами. На тихой сети переключение может задержаться. Проверяйте отсутствие двойных предложений и сохранение адреса при обновлении аренды.

Разделение сети, ошибки сертификатов или сильное расхождение часов могут нарушить репликацию. При подозрении на одновременную работу двух ведущих изолируйте один узел, сверьте базы и состояние HA до возврата в сеть. VRRP не защищён TLS. NAT-сессии не копируются. Для отката остановите обе службы, сохраните базы, учтите срок действующих аренд и только потом верните оба узла к режиму 3.0.

## №200. Панель филиалов

На отдельном компьютере Linux с Python 3.11+ и пакетом `snmp` используйте [список объектов](../../linux/branches.example.toml) и скрипты из `linux/`. Укажите от 1 до 128 роутеров с уникальными именами и частными адресами управления. Укажите одинаковую строку `facility` для роутеров одного объекта и имя пользователя из №196 для каждого узла.

1. От имени отдельного непривилегированного пользователя создайте закрытый каталог профилей. Вложенные каталоги именуйте точно по полю `name`. Например, для `north1` нужен `profiles/north1/snmp.conf`. Назначьте каталогам режим 0700, файлам 0600. В редакторе добавьте в каждый файл две строки с директивами `defAuthPassphrase` и `defPrivPassphrase` и соответствующими строками из №196. Храните профили отдельно от каталога отчётов.
2. После предварительной проверки выполните опрос. Используйте собственный путь к конфигурации и закрытый рабочий каталог. Добавьте `--lang en` для английской версии.

```sh
umask 077
python3 -I -B linux/routerbox_dashboard.py poll branches.toml --profiles "$HOME/profiles" > branches.new &&
    mv branches.new branches.html
```

3. Откройте локальный HTML. Нажмите название объекта, чтобы свернуть или развернуть список. Для обновления повторяйте команду по таймеру с интервалом от двух минут и перезагружайте страницу. Проверяйте время снимка UTC. Эта команда не открывает сервер. Панель показывает количество объектов, проблемы, WAN, шлюз и время работы. Одновременно запрашиваются до восьми роутеров. Нарушения прав на профиль, сбой SNMP или недоступность узла дают «Нет связи» только для этого роутера. Нулевая или устаревшая запись даёт «Остановлен или нет данных». Предпросмотр не делает запросов и не показывает вымышленных измерений.

## Проверки и возврат

В полном дереве выполните `python3 -B -m unittest discover -s linux` с зависимостями Companion. Тесты проверяют генерацию и установку, обработку неверных данных, разделение DNS и DHCP, смену состояния HA, права файлов и отображение неполных результатов. Сетевые вызовы и процессы маршрутизатора подменяются. Реальные агенты, доставка на серверы, правила AppArmor и аварийное переключение физической пары требуют отдельного стенда.

Для отключения мониторинга остановите опрос, уберите установленные конфигурации агентов, восстановите прежние настройки и отзовите выделенные ключи. Удалите ненужные секции из TOML и повторите проверку перед перезапуском. Удаление секции само по себе не останавливает системный агент. Порядок отката DHCP указан в №199.

## English quick start

These five features target dedicated RouterBox OS hosts on Debian 13. Keep separate management access. Follow the [2.9 preparation](../29/linux.md) and [3.0 HA prerequisites](../30/linux.md), stop the router for upgrades and reinstall the script bundle and unit. Run `systemctl daemon-reload`. Select only the desired tables from `linux/monitor.example.toml`. The first command block validates the examples offline. The export command writes reviewed agent configurations into a new directory. Repeat with your own TOML. Prevent package auto-start before provisioning. Keep secrets out of the exports and repository.

* **#196** Use the complete exported snmpd.conf on the separate management host interface. Restrict UDP 161 to the collector. While snmpd is stopped, provision the matching USM user with SHA-256 and AES in its private persistent file as described in snmpd.conf(5). The read-only authPriv view exposes only the RouterBox extend OID above. Its six integers represent service health, active and total WANs, gateway role, uptime in seconds and WAN bitmask. Missing data or samples older than 15 seconds return zeros.
* **#197** Place the rsyslog rule and three PEM files listed above under `/etc/rsyslog.d`. Use imuxsock, journald forwarding, rsyslog-gnutls and an RFC 5424 collector with octet counting and mutual TLS. Verify `rsyslogd -N1` and a WAN transition. Only numeric router state changes are forwarded. The 1024-event memory queue can lose events during an outage.
* **#198** Use the complete Agent 2 configuration with its unique PSK in `/etc/zabbix/routerbox.psk` owned by root and group zabbix, mode 0640. Match the hostname, PSK identity and key on the server. Validate with `zabbix_agent2 -T`. Create six active unsigned items using the exported UserParameter keys and check latest data and missing-data alarms.
* **#199** Enable `ha.sync_leases` on **both** wired IPv4 peers in the same maintenance window. Stop all other DHCP servers, including the distribution Kea unit. Drain old leases before migration or rollback. Use Debian Kea 2.6.3 with both hooks, synchronized clocks, an isolated pair CA, unique dual-purpose TLS certificates and private root-only keys in `/etc/kea`. Apply the two AppArmor additions above. RouterBox runs `kea-dhcp4 -t` after assigning the LAN address. Kea 2.6.3 can reject its separate `-T` check because that mode does not initialize multithreading for the HA listener. Verify the hooks and certificates at daemon startup. Kea uses direct mutual TLS on TCP 8001 and keeps persistent local databases. Both nodes run Kea. Only the VIP owner starts DNS. Check both journals for hot-standby and verify a test lease on each node. Simulate failure with multiple clients. Takeover can require two distinct unacknowledged clients after a 60-second peer timeout. Network partitions can cause conflicting allocations. Isolate one peer and reconcile state before rejoining. NAT sessions are not replicated.
* **#200** On a separate Linux management computer install Net-SNMP clients, edit the branch inventory and group routers by `facility`. Store the unique auth and privacy passphrases in private per-router Net-SNMP profiles as described above, directories 0700 and files 0600. Use the last command block with `--lang en`. Schedule periodic refreshes and check the UTC timestamp. The dashboard is a private HTML snapshot. Only `poll` contacts devices.

Run `python3 -B -m unittest discover -s linux` with the Companion requirements. Offline tests do not exercise live agents or two-router failover. For rollback, remove the external agent configurations, revoke credentials and follow the coordinated lease migration procedure before disabling Kea.
