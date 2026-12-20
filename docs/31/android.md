# RouterBox S3 для Android · 3.1.0-rc1

[Исходный код](../../android/) · [Вход и уведомления ntfy](../29/android.md) · [Архив, карта, плитка и подпись APK](../30/android.md)

Для Android 8 и новее сверяйте SHA-256 файла `routerbox-3.1.0-rc1-test.apk` с `SHA256SUMS` того же выпуска. Установите **RouterBox S3 Test**. Каждая тестовая сборка получает временную подпись. Если Android потребует удалить старую сборку, её локальные данные будут потеряны. Для обновления с сохранением данных нужна прежняя подпись.

Подключитесь к Wi-Fi роутера. Коснитесь адреса на главном экране, чтобы добавить или выбрать роутер. Приложение проверяет публичную сводку по Wi-Fi. Для входа администратора нужен HTTPS с доверенным сертификатом для IP роутера. HTTP допускает чтение и подмену данных. Камера, NFC, автовыбор и история доступны по отдельности.

## 181 · Адрес панели на метке NFC

1. Убедитесь, что выбран верный роутер. На телефоне с включённым NFC нажмите **Метка NFC**. Проверьте адрес, например `https://192.168.4.1:8443/router`.
2. Для записи нажмите **Записать** и поднесите пустую доступную для записи метку NDEF. Держите её у телефона до подтверждения проверки. Приложение пишет одну URI-запись, не форматирует метки и не заменяет существующие данные. После ошибки повторно прочитайте метку, запись могла завершиться до потери связи.
3. Для чтения нажмите **Прочитать** и поднесите метку. Подойдёт единственная URI-запись NDEF с базовым адресом или с путём `/router`. Сверьте адрес и нажмите **Добавить**. Отмена оставляет список без изменений. Вне этого режима реакцией на метку управляет Android.

Адрес доступен любому читателю NFC. На метку записывается только ссылка без пароля и сессии. Метку можно подменить. Проверяйте адрес и сертификат.

## 182 · Выбор роутера по знакомой сети

1. Выберите сохранённый адрес и подключитесь к нужной сети. Откройте **Выбор по сети Wi-Fi → Привязать текущую сеть**. Для чтения имени сети Android требует включённой геолокации и разрешения на точное местоположение при использовании приложения. Приложение не запрашивает координаты или фоновый доступ.
2. Сверьте имя сети и адрес. Нажмите **Привязать**. Для каждого имени и адреса действует одна привязка. Новая привязка заменяет прежние совпадения. На телефоне сохраняется SHA-256 имени сети. Популярные имена можно угадать по хешу.
3. На главном экране приложение проверяет сеть при возврате, изменении подключения и периодическом обновлении. При распознанной смене сети оно выбирает адрес и запрашивает публичную сводку. Ручной выбор сохраняется на том же подключении до смены сети или пересоздания экрана. В фоне приложение не запускает панель. Переход не переключает Wi-Fi и не выполняет вход.
4. Для удаления привязки коснитесь адреса в разделе **Выбор по сети Wi-Fi**. Удаление всех привязок выключает функцию. При необходимости отзовите разрешение в настройках Android. Команда **Забыть текущий** также удаляет привязку этого адреса.

При отказе в разрешении, скрытом Android имени или неподдерживаемой кодировке выберите адрес вручную. Совпадающие имена сетей неразличимы. Имя можно скопировать, поэтому оно не подтверждает подлинность роутера.

## 183 · Сканирование QR камерой телефона

Нажмите **Добавить по QR-коду → Сканировать на телефоне**. Разрешите доступ к камере и поместите код в центр кадра. Встроенный ZXing обрабатывает кадры локально. Приложение не записывает и не отправляет изображения. Для сканирования интернет не нужен.

Используйте только базовый адрес с явным `http://` или `https://`, например `https://192.168.4.1:8443`. Допустимы частные IPv4 из `10/8`, `172.16/12`, `192.168/16`, порт 1–65535 и завершающий `/`. Код подключения Wi-Fi, пути, параметры, фрагменты и учётные данные отклоняются. Проверьте адрес до нажатия **Добавить**.

Если камера недоступна, выберите **Ввести адрес**. Пункт **Внешний сканер ZXing** отдельно запускает совместимое приложение, которому будет доступен код.

## 184 · История уведомлений

Включите **История уведомлений → Хранить историю**. Запустите подписку в **Уведомления · ntfy**. Нажмите **Обновить** в истории для просмотра новых сообщений. История по умолчанию выключена и не включает подписку.

В закрытых данных приложения хранятся время получения по часам телефона и текст 30 последних сообщений ntfy, до 1000 единиц UTF-16 каждое. Тема, токен, состояние подписки и уведомления других приложений отдельно не записываются. Сам текст может содержать личные данные. История общая для подписок и остаётся после их остановки. **Очистить историю** удаляет записи и оставляет сбор включённым. Отключение хранения удаляет записи и прекращает сбор. Это не очищает системные уведомления Android.

## 185 · Отдельные виджеты для разных роутеров

1. Добавьте адреса в приложение. Через меню виджетов на домашнем экране Android добавьте RouterBox S3. Выберите адрес или **Как в приложении**. Повторите для другого адреса. Старые виджеты следуют за выбором в приложении.
2. Нажатие открывает сводку выбранного виджета. В поддерживаемых оболочках привязку можно изменить через меню виджета. В остальных удалите его и добавьте снова. Забытая привязка роутера возвращает виджет к выбору приложения.
3. Адрес и сводка видны на домашнем экране. Android получает запрос на обновление примерно каждые 30 минут и может отложить его для экономии энергии. Открытие главного экрана приложения также обновляет виджеты соответствующего адреса. Проверки используют текущий Wi-Fi и публичную сводку. При совпадении IP в разных сетях ответить может другое устройство. Архив при потере связи доступен только при включённом сохранении снимков.

## Сборка и проверка

На Linux нужны JDK 17 или новее, `sha256sum`, Android SDK Platform 35 и Build Tools 35.0.0. Задайте `ANDROID_HOME` и добавьте инструменты JDK в `PATH`. Для тестов и сборки `curl` загружает [ZXing Core 3.5.4](https://repo.maven.apache.org/maven2/com/google/zxing/core/3.5.4/core-3.5.4.jar) с Maven Central. Для автономной сборки задайте `ZXING_JAR` с абсолютным путём к этому файлу. В обоих случаях [скрипт](../../android/zxing.sh) проверяет SHA-256 до использования. [Лицензия Apache 2.0](../../android/assets/zxing.txt) входит в APK.

- `sh android/test.sh` проверяет адреса NFC, распознавание повёрнутого QR в искусственном кадре NV21, привязки сетей, ограничения и очистку текста истории, группировку виджетов и прежние сценарии с имитацией ответов и локальным HTTPS.
- `sh android/build.sh` собирает и проверяет `android/out/routerbox-3.1.0-rc1-test.apk` с временной подписью. Значение `versionCode` равно `30101`. Для отдельного пакета владельца действуют [правила постоянной подписи](../30/android.md#135--постоянная-подпись-владельца) с новым именем файла `routerbox-3.1.0-rc1-release.apk`.
- `sh android/test/signing.sh` проверяет отказ при неверном хеше JAR, при отсутствии ключа или неверном отпечатке сертификата, а также повторную подпись временным тестовым ключом в отдельном каталоге.

На телефоне ещё предстоит проверить чтение и запись пустой метки, отказ на занятой метке, смену двух сетей и отказ в геолокации, фокус камеры и отмену сканирования, получение ntfy и очистку после перезапуска, нажатия и обновление двух виджетов после смены сети и удаления адреса.

## English

Install the verified `routerbox-3.1.0-rc1-test.apk` on Android 8+. Check its digest against the same release’s `SHA256SUMS`. The test certificate changes between builds. Uninstalling the previous app deletes local data. Connect to the router’s Wi-Fi. Admin login requires trusted HTTPS for the router IP. HTTP summaries can be read or modified on the network.

- **181 · NFC tag** shows the panel URI. Choose **Write** with an empty writable NDEF tag and wait for readback verification. A failed verification may still leave data on the tag. Anyone can read or replace the link. Use **Read** for a single NDEF URI containing a private base URL or the exact `/router` path. Check the address before choosing **Add**. Android handles tags outside this mode.
- **182 · Select by Wi-Fi network** lets you **Link current network** to the selected router. Enable Location and grant precise location access while using the app so Android can reveal the SSID. The app stores a hash of the name locally. Common names may be guessed. Each network name and address has one link. Linking replaces existing matches. With the dashboard visible, a recognized network change selects the router and refreshes public status. The app also checks on resume and regular refresh. It never joins Wi-Fi, starts the panel in the background or signs in automatically. Hidden or unsupported names require manual selection. Names can be duplicated or spoofed. Tap a linked address to remove it. Removing all links disables matching.
- **183 · Add by QR code → Scan on this phone** uses the camera and bundled ZXing locally without storing frames. Confirm a private HTTP(S) IPv4 base URL such as `https://192.168.4.1:8443`. Credentials, paths, queries and fragments are rejected. Manual entry and an optional external scanner remain available. The external app can see the code.
- **184 · Notification history → Save history** opts into local storage of up to 30 ntfy messages, each with its receipt time and up to 1000 UTF-16 units of text. Start **Push notifications · ntfy** separately. Tap **Refresh** to see new messages. Private message content can persist across subscriptions. **Clear history** keeps logging enabled. Turning storage off clears history and stops logging.
- **185 · Widgets** let you choose an address or **Follow dashboard** for each instance. Tap a widget to open its router. Reconfigure it in the launcher or remove it and add it again. Existing widgets and those whose router was forgotten follow the dashboard. The address and status are visible on the home screen. Android may defer the requested 30-minute updates. The current Wi-Fi may reach a different device at a reused IP. Offline snapshots are opt-in.

Use JDK 17+, Android SDK Platform 35, Build Tools 35.0.0 and `ANDROID_HOME`. Tests and builds use `curl` and `sha256sum` for pinned ZXing Core 3.5.4. Set `ZXING_JAR` to an absolute local path for offline builds. The APK includes its Apache 2.0 license. Run `sh android/test.sh`, `sh android/build.sh` and `sh android/test/signing.sh`. These cover host fixtures, the test APK and disposable signing checks. Physical NFC tags, camera focus, network changes and permission denial, live ntfy delivery, widget timing and launcher behavior still require phone testing.
