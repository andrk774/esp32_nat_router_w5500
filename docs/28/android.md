# RouterBox S3 для Android

[Исходный код](../../android/) · [Тестовый APK для 2.8.0-rc1](https://github.com/andrk774/esp32_nat_router_w5500/releases/download/v2.8.0-rc1/routerbox-2.8.0-rc1-test.apk)

## Установка

1. На Android 8.0 или новее загрузите APK и `SHA256SUMS` из одного выпуска. Сверьте SHA-256 с соответствующей строкой. На компьютере это можно сделать командой `sha256sum routerbox-2.8.0-rc1-test.apk`.
2. Откройте APK. Если потребуется, разрешите этому браузеру или файловому менеджеру установку приложений. После установки можно отозвать разрешение.
3. Подключитесь к Wi-Fi роутера и откройте **RouterBox S3**. Если Android предупреждает об отсутствии интернета в локальной сети, сохраните подключение к Wi-Fi.
4. По умолчанию выбран `http://192.168.4.1`. Нажмите строку с адресом, чтобы добавить или переключить роутер. Допустим частный IPv4 в сети 10/8, 172.16/12 или 192.168/16 и необязательный порт. Пример — `https://192.168.4.1:8443`. Сохранённые адреса остаются на телефоне.

Каждая тестовая сборка получает **новый временный сертификат**. Если Android отклонил замену, удалите предыдущую тестовую сборку и установите новую. Список адресов при удалении пропадёт. Это сборка для проверки на телефоне. Публикации в Google Play и постоянного ключа подписи пока нет.

## Что показывает приложение

Нативный экран запрашивает `GET /router/public` по Wi-Fi каждые 15 секунд, пока он открыт. На экране видны тип подключения, шлюз, DNS, интернет, количество клиентов и время работы. Приложение не запрашивает пароль администратора, не собирает имена клиентов и не отправляет команды. Для изменения настроек кнопка управления открывает `/router` в браузере, где действует обычная авторизация.

Протокол HTTP раскрывает сводку локальной сети участникам сети и не подтверждает источник. Для HTTPS укажите IP из поля IP SAN сертификата сервера. Приложение проверяет цепочку и адрес с использованием системных и установленных пользователем центров сертификации. Используйте только свой доверенный центр. При ошибке проверьте IP, порт, дату на телефоне, сертификат и доступность публичной сводки в браузере. Приложение не следует перенаправлениям и не переключается на мобильную сеть.

## Сборка и проверка

В Linux нужны JDK 17 или новее, Android SDK Platform 35, Build Tools 35.0.0 и переменная `ANDROID_HOME`. Из корня проекта выполните `sh android/build.sh`. Скрипт проверит обработку адресов, создаст APK в `android/out/`, затем проверит подпись и манифест. Сборка не заменяет проверку на устройстве. Проверьте смену Wi-Fi, HTTPS с собственным центром, обновление после возврата на экран, недоступный роутер и открытие панели.

## English

Install the [test APK](https://github.com/andrk774/esp32_nat_router_w5500/releases/download/v2.8.0-rc1/routerbox-2.8.0-rc1-test.apk) on Android 8.0 or later after comparing its SHA-256 with the release. Each build has a temporary signing certificate. Uninstall an earlier build if Android rejects the update. Uninstalling removes the saved router addresses.

Join the router Wi-Fi. Tap the address to select another private IPv4 HTTP or HTTPS origin. The native screen reads `/router/public` every 15 seconds in the foreground. It shows WAN, gateway, DNS, internet, client count and uptime. Administration opens in the browser. There is no password storage or mobile data fallback. HTTP provides no authenticity. For HTTPS the server certificate needs the IP SAN and a chain trusted by the phone through the system or user CA store.

Set `ANDROID_HOME` and run `sh android/build.sh` with JDK 17+, Android platform 35 and Build Tools 35.0.0. This runs address tests, builds and signs a test APK in `android/out/`, and checks its signature and manifest. Device testing is pending.
