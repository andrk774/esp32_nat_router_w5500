# RouterBox OS и RouterBox Cloud

Два независимых варианта установки на Linux. [RouterBox OS](../../linux/routerbox_os.py) превращает выделенные Ethernet-порты в маршрутизатор. [RouterBox Cloud](../../linux/cloud/) запускает на своём сервере панель Companion для устройств RouterBox S3. Оба варианта отключены до явного запуска. В прошивке ESP32 эти службы не выполняются.

## RouterBox OS для Raspberry Pi и Orange Pi

Нужен образ Debian 13 с systemd и Python 3.12+ для вашей платы, например Raspberry Pi OS Lite или Armbian на базе Trixie. Сначала установите ОС производителя и проверьте поддержку сетевых адаптеров ядром. В комплекте есть установщик программного маршрутизатора поверх Debian. Загрузчик, драйверы платы и готовый образ SD-карты в него не входят.

Используйте отдельную консоль или интерфейс управления. Порты маршрутизатора должны быть физическими Ethernet, выведенными из управления NetworkManager, systemd-networkd и прочих служб, без адресов, мостов, дочерних VLAN и с административным состоянием DOWN. Инсталлятор не останавливает другие службы и не выключает порты. Не используйте рабочий порт SSH. Для одного Ethernet на плате подойдут дополнительные USB Ethernet либо управляемый коммутатор с разными VLAN. Доверяйте конфигурацию транка только администратору. Не подключайте его напрямую к абоненту.

### Что поддерживается

| № | Возможность | Условия и ограничения |
| --- | --- | --- |
| 51 | PPPoE с повторным подключением через pppd | Логин и пароль для каждого WAN, MTU/MRU 1492, IPv4. Нужна поддержка PPPoE ядром и `pppoe.so` в пакете ppp |
| 52 | 802.1Q для LAN и каждого WAN | Одна метка 1–4094. Повторять пару порт/VLAN нельзя. Допустим один нетегированный интерфейс на порт |
| 53 | DHCPv6 Prefix Delegation и объявления RA | Один Ethernet WAN в режиме DHCP с `ipv6_pd = true`. dhcpcd запрашивает IA_PD и назначает первую /64 в LAN, dnsmasq объявляет её через SLAAC. Нужны RA и делегирование от провайдера. Поддержка PD поверх PPP отсутствует |
| 54 | Взвешенное распределение новых соединений IPv4 | 1–4 WAN, веса 1–16. Один поток сохраняет маршрут через conntrack. Активность определяется по несущей, адресу и шлюзу DHCP или появлению PPP. Проверка каждые три секунды. Если связь оборвалась дальше шлюза, работающий линк останется в списке |
| 55 | Маршрут IPv4 для домена и поддоменов | До 128 непересекающихся суффиксов. По ответам LAN DNS dnsmasq заносит IPv4 в nftables на час. Маршрут выбирается до балансировки. При отсутствии выбранного WAN соединение к известному IP блокируется |

Это маршрутизация по IP из ответов DNS. При совпадении адресов CDN срабатывает первая запись. Запросы из внешнего DNS, DoH/DoT, кэш клиента и соединения напрямую по IP могут обходить правило. Запись может пережить смену адреса у провайдера или истечь до следующего DNS-запроса. IPv6 целиком идёт через WAN с PD. Не используйте маршруты доменов для разграничения доступа. Действующие соединения при отказе канала могут оборваться. Отношение весов относится к числу новых соединений, объём трафика зависит от клиентов.

### Подготовка

Команды ниже запускаются из корня проекта на целевом хосте. Пример использует `eth1` для LAN, `eth0` с VLAN 35 для PPPoE и `eth2` для резервного DHCP. Уточните имена по `ip -br address`. Укажите уникальную подсеть LAN, отличную от обеих внешних сетей. Адрес роутера должен быть первым в частной сети от /16 до /29. Остальные адреса выдаются по DHCPv4. Замените публичные DNS в примере, если нужна другая политика разрешения имён.

```bash
python3 -B linux/routerbox_os.py check linux/router.example.toml
python3 -B linux/routerbox_os.py preview linux/router.example.toml
sudo apt-get install python3 iproute2 util-linux procps ppp dnsmasq-base dhcpcd-base nftables
sudo sh linux/install.sh
sudoedit /etc/routerbox-os/router.toml
sudo python3 -I -B /opt/routerbox-os/routerbox_os.py preview /etc/routerbox-os/router.toml
```

`check` проверяет структуру и диапазоны. `preview` дополнительно показывает план VLAN, адресацию, таблицы маршрутов, правила nftables и конфигурацию демонов. Оба режима работают без сетевых вызовов и без чтения паролей. Для первой проверки можно оставить один WAN с `mode = "dhcp"`, удалить его `vlan` и `ipv6_pd`, второй блок `[[wan]]` и все `[[route]]`.

При PPPoE создайте **новый** файл `/etc/routerbox-os/ppp.toml` владельца root с правами 0600, например через `sudo touch`, `sudo chmod 0600` и `sudoedit`. Имена секций совпадают со всеми именами PPPoE WAN. Допустимы 1–127 печатных символов ASCII в каждом поле. Подставьте значения провайдера в редакторе. Не добавляйте этот файл в архив или журнал диагностики.

```toml
[fiber]
user = "CHANGE_ME"
password = "CHANGE_ME"
```

### Пробный запуск и возврат

```bash
sudo systemctl daemon-reload
sudo systemctl start routerbox-os
sudo systemctl status routerbox-os
sudo journalctl -u routerbox-os -n 30
```

Служба root создаёт отдельное сетевое пространство имён. Она проверяет правила nftables и параметры dnsmasq внутри него, затем переносит туда только перечисленные свободные порты. Правила, DHCP-клиент, NAT, IP forwarding, маршруты, RA и подключения PPP живут внутри этого пространства. Вход со стороны WAN и транзит по умолчанию закрыты, разрешены служебный обмен, ответы и выход из LAN. DHCP и DNS доступны со стороны LAN. Пароли PPP записываются в закрытые временные файлы во внутреннем `/run`. Состояние DNS, аренды DHCP и делегированный префикс могут измениться после перезапуска.

Проверьте из отдельной консоли работу каждого канала. Не держите интерактивную оболочку внутри сетевого пространства, она задержит возврат портов. Для просмотра используйте короткие команды.

```bash
pid=$(systemctl show -p MainPID --value routerbox-os)
sudo nsenter -t "$pid" -n ip -br address
sudo nsenter -t "$pid" -n ip -4 rule
sudo nsenter -t "$pid" -n ip -4 route show table 101
sudo nsenter -t "$pid" -n ip -6 route
sudo nsenter -t "$pid" -n nft list table inet routerbox
```

На тестовом клиенте проверьте получение DHCP, выход через каждый WAN отдельно, доступность DNS и появление A-записи выбранного домена в наборе `d0`. Сравните новые потоки на двух WAN. Отключите один кабель и проверьте исключение канала из балансировки. При PD дождитесь глобального IPv6 в LAN и проверьте IPv6-доступ наружу. Только после проверки включите автозапуск через `sudo systemctl enable routerbox-os`. На платах с медленным USB проверьте, что при холодном старте все порты уже появились. При отсутствии порта служба остановится и потребует повторного старта.

Для отката выполните `sudo systemctl disable --now routerbox-os`. После остановки последнего процесса ядро возвращает физические порты в начальное пространство. Проверьте имена и состояние через `ip -br address`. При необходимости верните прежнее управление портами. Настройки и ключи в `/etc/routerbox-os` остаются у владельца. Для обновления остановите службу, повторите установку, проверку, `daemon-reload` и пробный запуск. Установщик сохраняет существующий TOML.

## RouterBox Cloud на собственном сервере

[Docker Compose](../../linux/cloud/compose.yaml) упаковывает [Companion](../28/companion.md) с центральной панелью, хранением SQLite, опциональными интеграциями и групповыми операциями. Один экземпляр обслуживает до 32 роутеров. Сервер должен видеть HTTPS-адреса по LAN или VPN и проверять сертификаты. Прямой доступ к роутерам из интернета не требуется. Изолированная сеть RouterBox OS сама по себе не даёт хосту доступ к LAN. Предусмотрите отдельно маршрутизируемую сеть управления.

Нужны Linux, Docker с BuildKit и Compose 2.30+ для режима `env_file.format: raw`. Используйте отдельного непривилегированного пользователя. Каталог с ключами и данными храните вне исходников. Файлы состояния и сертификаты будут видны контейнеру под `/var/lib/routerbox`. Пример для Bash из корня проекта подходит для первого запуска.

```bash
umask 077
export RB_CLOUD_DIR="$HOME/.local/share/routerbox-cloud"
export RB_UID="$(id -u)" RB_GID="$(id -g)"
mkdir -p "$RB_CLOUD_DIR/state"
cp -n companion/config.example.toml "$RB_CLOUD_DIR/state/config.toml"
touch "$RB_CLOUD_DIR/tokens.env"
chmod 600 "$RB_CLOUD_DIR/tokens.env"
```

1. В `state/config.toml` задайте HTTPS URL каждого роутера, часовой пояс и имена переменных токенов. Перенесите PEM центра доверия в `state` и укажите `ca_file = "/var/lib/routerbox/home-ca.pem"`. Для публичного CA с системным доверием строку можно удалить.
2. В редакторе запишите в `tokens.env` по одной строке `ИМЯ=значение` без кавычек. Создайте уникальный случайный `RB_PANEL` из 64 шестнадцатеричных символов. В `RB_HOME` поместите отдельный ключ API первого устройства. Для остальных роутеров используйте другие имена и ключи. Администраторы Docker имеют доступ к окружению. Не публикуйте вывод `docker inspect` или полного `docker compose config`.
3. Для интеграций настройте нужные секции по [инструкции Companion](../28/companion.md) и [руководству IoT](iot.md). Групповые установки и отчёты описаны в [руководстве по эксплуатации](ops.md). Учитывайте пути внутри контейнера. Сетевой режим хоста означает, что дополнительные слушатели IoT могут быть доступны на интерфейсах сервера. Контейнер работает без привилегий и сетевых capabilities. Для NTP на порту 123 может потребоваться отдельный сервер.
4. Соберите образ и выполните локальную проверку конфигурации. Загрузка базового образа и пакетов Python при сборке требует доступа к репозиториям. Ключ `--check` не опрашивает устройства.

```bash
docker compose -f linux/cloud/compose.yaml build
docker compose -f linux/cloud/compose.yaml run --rm cloud --check
docker compose -f linux/cloud/compose.yaml up -d
```

Панель слушает `http://127.0.0.1:8787/`. На рабочем компьютере можно открыть туннель `ssh -N -L 8787:127.0.0.1:8787 user@server` и затем перейти по этому URL. Храните токен панели у доверенных операторов. Разделяйте разные группы администраторов отдельными экземплярами, портами и секретами. Не публикуйте HTTP-панель на внешнем адресе.

Для остановки выполните `docker compose -f linux/cloud/compose.yaml down` с теми же переменными каталога и UID/GID. Файлы сохранятся. Перед обновлением остановите экземпляр и сделайте защищённую копию всего каталога состояния и ключей. Повторите сборку, проверку и запуск. При компрометации отзовите ключи на каждом устройстве и смените секреты. Не запускайте два экземпляра на одной базе.

## Проверки и границы

В полном дереве исходников `python3 -B -m unittest discover -s linux` проверяет конфигурацию, защиту портов, параметры PPPoE и DHCPv6, выбор маршрута, смену доступных каналов, остановку демонов, повторную установку во временный каталог и структуру упаковки. Для проверки Cloud нужны зависимости Companion из `companion/requirements.txt`. Производственные интерфейсы и системные службы в тестах не используются. Проверка Compose с тестовыми переменными и локальный `--check` не подтверждают сборку и запуск контейнера. Проверки на обеих платах, с ядром и версиями утилит целевого образа, реальным провайдером, делегированием префикса и физическим откатом ещё нужны.

## English summary

RouterBox OS is an experimental software router for Debian 13 on Raspberry Pi and Orange Pi. Install the board vendor's OS first. Use separate management access and dedicated unmanaged physical Ethernet ports that are down and addressless. The package supports PPPoE (#51), VLANs (#52), one Ethernet DHCPv6-PD upstream with a /64 on LAN (#53), weighted per-connection IPv4 routing (#54) and IPv4 domain routing using LAN DNS answers (#55). Link detection cannot see outages beyond the gateway. DNS bypass, shared IPs and IPv6 limit domain matching.

Review `linux/router.example.toml` with `python3 -B linux/routerbox_os.py preview linux/router.example.toml`. Follow the package installation commands above. Edit `/etc/routerbox-os/router.toml` and supply PPP credentials in a root-owned mode 0600 `ppp.toml` alongside it. Test with `systemctl start routerbox-os` from a local console before enabling at boot. Stop with `systemctl disable --now routerbox-os`. Physical interfaces return after the last namespace reference closes. Recheck their names and restore any previous host management.

RouterBox Cloud runs Companion on a Linux host with Docker Compose 2.30+, persistent SQLite and HTTPS access to up to 32 routers over LAN/VPN. Use the shell blocks above, set the CA path relative to the container, keep tokens outside the checkout and run the configuration check before starting. Reach the loopback panel over SSH. Optional IoT listeners share the host network. Stop with `docker compose -f linux/cloud/compose.yaml down`. Run `python3 -B -m unittest discover -s linux` from the full source tree for offline tests, with Companion dependencies installed. Physical board, ISP and live container validation remain outstanding.
