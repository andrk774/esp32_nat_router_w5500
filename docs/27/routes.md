# Профили VPN и Wi-Fi · VPN and Wi-Fi profiles

## Русский

Войдите с паролем администратора и откройте **Инструменты → Профили VPN и Wi-Fi**. После каждого сохранения подключитесь к точке доступа роутера и подтвердите изменения. Выполняйте настройку в доверенной локальной сети. Устройство хранит пароли и ключи в NVS. Панель показывает названия профилей и SSID без секретов.

### VPN

1. В разделе «Сохранить или удалить туннель» выберите одну из четырёх ячеек, дайте ей имя и загрузите файл WireGuard или AmneziaWG.
2. Выберите сохранённый VPN. Пустой список MAC направляет интернет-трафик всех клиентов через этот профиль с защитой при обрыве. Для выборочной маршрутизации добавьте подключённые устройства из списка или введите до десяти уникальных MAC через запятую. Примените VPN.
3. Проверьте состояние туннеля и внешний IPv4 на двух устройствах. Для возврата к прежней конфигурации выберите «Основной VPN» и очистите список. Для замены или удаления активного профиля сначала переключитесь на другой.

Файл до 3072 байт содержит одну секцию `[Interface]` с `PrivateKey` и `Address`, затем одну `[Peer]` с `PublicKey`, `Endpoint` (имя хоста или IPv4 и порт) и `AllowedIPs = 0.0.0.0/0`. Допустимы `DNS`, `MTU` 1280–1420, `PresharedKey`, `PersistentKeepalive` и параметры AmneziaWG Jc, Jmin, Jmax, S1–S4, H1–H4, I1–I5. После вычета S4 должно остаться хотя бы 1280 байт. Укажите IPv4 первым в Address и DNS. Дополнительный `::/0` игнорируется. Неизвестные и повторные параметры отклоняются.

Правило действует на пересылаемый IPv4 вне локальной сети точки доступа. При обрыве туннеля выбранные клиенты не переходят на WAN. Остальные выходят через WAN. Учитывайте случайные MAC на телефонах. DNS роутера и службы самого роутера общие и в выборочном режиме используют обычную маршрутизацию WAN. Для DNS внутри туннеля задайте на клиенте отдельный защищённый DNS. Кнопка паузы VPN действует на одну загрузку, сохраняя правила блокировки. Следующая перезагрузка возобновляет VPN.

### Wi-Fi в поездке

Выберите **Wi-Fi STA** как основной WAN в настройках сети. В инструментах сохраните до шести сетей 2,4 ГГц. Для защищённой сети укажите пароль WPA2 или WPA3 длиной 8–63 байта. Открытую сеть отметьте явно. SSID занимает до 32 байт. Выберите предпочтительную сеть и при необходимости включите перебор остальных.

Профиль **Travel** включает DHCP и автоматический перебор. Если предпочтительная сеть не указана, первой будет заполненная ячейка с наименьшим номером. Без заполненных ячеек используется обычная сеть WAN. При отсутствии связи роутер пробует следующую сеть примерно каждые 10 секунд. Подключение без адреса DHCP повторяется примерно через 40 секунд. После получения адреса роутер удерживает сеть даже при недоступном интернете. В отеле откройте обычную HTTP-страницу с клиента вне VPN и войдите на портале вручную. Удалите открытые сети после поездки, поскольку их легко имитировать. Для возврата к обычному WAN выберите **Home** и «Из настроек WAN».

## English

Sign in with the administrator password and open **Tools → VPN and Wi-Fi profiles**. Reconnect to the router AP and confirm each change after restart. Use a trusted local network for setup. Credentials are stored in NVS. The panel lists names and SSIDs without keys or passwords.

### VPN

1. Open **Save or delete a tunnel**, choose one of four slots, name it and upload a WireGuard or AmneziaWG configuration.
2. Select the saved VPN. Leave the MAC list empty to route all clients through this profile with the kill switch enabled. For selective routing, choose connected devices or enter up to ten unique MAC addresses separated by commas. Apply VPN.
3. Check the tunnel status and public IPv4 from two devices. Select **Original VPN** with an empty list to restore the previous behavior. Switch away before replacing or deleting an active profile.

Use a file up to 3072 bytes with one `[Interface]` containing `PrivateKey` and `Address`, then one `[Peer]` containing `PublicKey`, `Endpoint` (hostname or IPv4 and port) and `AllowedIPs = 0.0.0.0/0`. Optional fields include `DNS`, `MTU` 1280–1420, `PresharedKey`, `PersistentKeepalive` and AmneziaWG Jc, Jmin, Jmax, S1–S4, H1–H4 and I1–I5. Subtracting S4 must leave at least 1280 bytes. List IPv4 first in Address and DNS. An additional `::/0` is ignored. Unknown or duplicate fields are rejected.

Selection applies to forwarded IPv4 outside the AP subnet. Selected devices lose Internet access when the tunnel drops. Other devices use WAN. Check for randomized MAC addresses on phones. Router services and the shared DNS relay use ordinary WAN routing in selective mode. Configure encrypted DNS on selected devices to keep their queries inside the tunnel. The VPN pause button suspends the tunnel for one boot and retains the kill switch policy. Restart again to resume.

### Travel Wi-Fi

Choose **Wi-Fi STA** as the main WAN under Network settings. In Tools, save up to six 2.4 GHz networks. Enter an 8–63 byte WPA2 or WPA3 password or explicitly mark a network open. SSIDs can use up to 32 bytes. Select a preferred network and optionally let the router try others.

The **Travel** preset uses DHCP and tries saved networks automatically, starting with the preferred slot or the first occupied slot. If all slots are empty it uses the original WAN network. The router tries another network roughly every 10 seconds while disconnected and retries after roughly 40 seconds without a DHCP lease. It keeps a working association even when Internet checks fail. To sign in at a hotel, open an HTTP page from a device outside the VPN and complete portal login manually. Forget open networks after your trip because another AP could imitate them. To restore the original WAN configuration, select **Home** and **Use WAN settings**.
