# DNS и локальная сеть / DNS and local network

## Русский

Задайте пароль администратора и откройте «DNS и локальная сеть». По умолчанию DoH, категории и DuckDNS выключены. Сохранение перезапускает роутер. Откройте панель по IP-адресу точки доступа и подтвердите новые настройки.

- **DNS-over-HTTPS** шифрует запросы от роутера к выбранному серверу из таблицы ниже. Роутер отправляет DNS-сообщения методом POST на `/dns-query`, проверяет имя сервера и сертификат по встроенному набору доверенных центров. До синхронизации SNTP, при сбое HTTPS или в безопасном режиме настроенный DoH возвращает ошибку без перехода на обычный DNS. В Mini ранее выбранный DoH продолжает работать. Лимиты составляют восемь запросов в очереди и 1232 байта на сообщение. К роутеру клиенты обращаются по UDP/53. Устройства, использующие свой DNS, могут обойти фильтр. Системные запросы роутера и проверки WAN по-прежнему могут использовать обычный DNS. Все клиенты используют общий сервер, в том числе при выборе VPN по MAC.
- **Родительский контроль** блокирует известные домены и поддомены до отправки запроса, независимо от блокировки рекламы. Профиль 13–17 лет включает контент 18+ и азартные игры, 7–12 лет добавляет соцсети, до 7 лет также блокирует онлайн-игры и видео. Категории можно изменить вручную. Списки в `main/dns_filter_core.h` ограничены, отдельные страницы сайта не различаются. В панели есть счётчик блокировок с последнего запуска.
- **DuckDNS** требует существующее имя без `.duckdns.org` и токен в формате UUID. Введите их через панель HTTP только в доверенной сети. Для того же имени пустое поле сохраняет токен. Выключение удаляет его из действующих настроек. Токен хранится в NVS и входит в полную резервную копию. После подтверждения и синхронизации часов роутер при наличии интернета раз в пять минут обращается к `https://www.duckdns.org/update`. Сервис определяет внешний IPv4 по адресу соединения. Обновления приостановлены в гостевом и безопасном режимах и в Mini. При CGNAT имя само по себе не обеспечивает входящий доступ.
- **Wake-on-LAN** работает сразу, без сохранения. Введите MAC собственного устройства в формате `02:12:34:56:78:9A`. Роутер отправляет один широковещательный пакет UDP/9 только в сеть своей точки доступа, максимум раз в две секунды. Успешная отправка не гарантирует пробуждение. Для Wi-Fi требуется поддержка Wake-on-WLAN.

| Сервис / Provider | IPv4 | Имя TLS / TLS hostname |
| --- | --- | --- |
| Cloudflare | 1.1.1.1 | cloudflare-dns.com |
| Google | 8.8.8.8 | dns.google |
| Quad9 | 9.9.9.9 | dns.quad9.net |
| Cloudflare Family | 1.1.1.3 | family.cloudflare-dns.com |

## English

Set an administrator password and open **DNS and local network**. DoH, category filtering and DuckDNS default to off. Saving restarts the router. Reconnect to the dashboard by the access point's IP address and confirm the settings.

- **DNS-over-HTTPS** encrypts queries between the router and the selected provider above. The router posts DNS messages to `/dns-query`, verifies the hostname and uses the built-in trusted certificate bundle. Configured DoH returns a DNS error before SNTP sync, on HTTPS failure or in safe mode. It never retries over plaintext DNS. Mini keeps a previously configured DoH provider active. The relay handles up to eight outstanding requests with a 1232-byte message limit. Clients still use UDP/53 to reach the router. Devices using a separate resolver can bypass filtering. Router system lookups and WAN checks may still use standard DNS. Clients share the router resolver, including those selected for per-MAC VPN routing.
- **Parental controls** check domains and subdomains locally before forwarding, independently of ad blocking. Ages 13–17 block adult content and gambling. Ages 7–12 add social networks. Under 7 also blocks games and video. Adjust the categories individually as needed. Lists in `main/dns_filter_core.h` have limited coverage and cannot distinguish individual pages on a site. The dashboard counts blocked queries since boot.
- **DuckDNS** needs an existing label without `.duckdns.org` and a UUID token. Use the HTTP dashboard only on a trusted network. A blank token keeps the saved one for an unchanged label. Disabling DuckDNS removes it from active settings. NVS and full backups contain the token. After confirmation and clock sync, the router contacts `https://www.duckdns.org/update` every five minutes while online. DuckDNS detects the public IPv4 from the connection. Updates pause in guest mode, safe mode and Mini. A DNS name alone cannot provide inbound access behind CGNAT.
- **Wake-on-LAN** works immediately without saving. Enter your own device's MAC, such as `02:12:34:56:78:9A`. The router sends one UDP/9 broadcast through its Wi-Fi access point only, limited to one packet every two seconds. Sending a packet does not guarantee the device wakes. Wireless devices need Wake-on-WLAN support.
