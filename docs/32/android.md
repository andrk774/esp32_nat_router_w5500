# RouterBox S3 для Android · 3.2.0-rc1

[Исходный код](../../android/) · [Вход по HTTPS и биометрия](../29/android.md) · [Обычные виджеты и добавление адресов](../31/android.md)

## 222 · Виджет с графиком скорости интернета

1. Для Android 8 и новее сверьте SHA-256 файла `routerbox-3.2.0-rc1-test.apk` с `SHA256SUMS` выпуска. Установите **RouterBox S3 Test**. Тестовая подпись меняется при каждой сборке. Если потребуется удалить прежнее приложение, его локальные данные будут потеряны.
2. Подключитесь к Wi-Fi роутера. В приложении нажмите на адрес и добавьте локальный адрес HTTPS с доверенным сертификатом для IP роутера. Для графика нужен вход администратора.
3. Через меню виджетов Android добавьте **RouterBox S3 · Скорость WAN**. Выберите сохранённый адрес HTTPS. Адрес и график будут видны на домашнем экране. Можно разместить несколько графиков для разных роутеров.
4. Коснитесь виджета, проверьте адрес и войдите. Вход через **Настройки и перенос** для того же адреса тоже обновляет график. Пока настройки открыты, нажмите **Обновить график в виджете** для нового замера. После загрузки роутера дайте ему несколько секунд на сбор первых данных.

Сплошная зелёная линия ↓ показывает приём, жёлтый пунктир ↑ показывает передачу. У линий общая шкала. Справа последняя точка, над графиком её скорость. Прошивка измеряет фактический поток данных WAN примерно каждые пять секунд. Виджет показывает до 60 последних точек, около пяти минут при полной истории. В облегчённом режиме прошивка может вернуть три точки. Приложение умножает байты в секунду на восемь и использует десятичные кбит/с и Мбит/с. Ноль при простое нормален. Для проверки предельной скорости канала нужен отдельный тест.

**Снимок** указывает время получения по часам телефона. Публичная сводка `/router/public` не содержит скоростей. Виджет получает `history[].rx` и `history[].tx` из `/router/status` при входе или ручном обновлении. Виджет не выполняет фоновый вход. Если связь пропала, сверяйте время сохранённого снимка. При следующей перерисовке после 30 минут появляется пометка **Устарело**, после суток снимок удаляется. Android может задерживать плановую перерисовку.

Привязка к HTTPS-адресу, время и один набор скоростей на виджет хранятся в закрытых данных приложения отдельно от архива публичных сводок. Пароль, сеанс и полный ответ роутера в виджет не передаются. Чтобы очистить снимок, удалите или перенастройте виджет. **Забыть текущий** очищает привязанные к адресу графики и предлагает повторный выбор адреса. Обычные виджеты состояния продолжают работать с публичной сводкой.

## Проверка

Нужны JDK 17 или новее, Android SDK Platform 35, Build Tools 35.0.0, `ANDROID_HOME`, `curl` и `sha256sum`. Для автономной сборки задайте `ZXING_JAR` с абсолютным путём к [ZXing Core 3.5.4](https://repo.maven.apache.org/maven2/com/google/zxing/core/3.5.4/core-3.5.4.jar). Скрипт сверяет SHA-256.

- `sh android/test.sh` проверяет обе линии, шкалу, перевод единиц, нулевые и повреждённые данные, срок хранения, выбор HTTPS и прежние сценарии.
- `sh android/build.sh` создаёт `android/out/routerbox-3.2.0-rc1-test.apk` с временной подписью и `versionCode` 30201. Проверяются ресурсы обоих виджетов, манифест и подпись APK.
- `sh android/test/signing.sh` проверяет оба пакета с временными ключами. Для постоянной подписи см. [инструкцию владельца](../30/android.md#135--постоянная-подпись-владельца). Имя файла владельца теперь `routerbox-3.2.0-rc1-release.apk`.

На телефоне проверьте два разных адреса, отмену входа, смену выбранного роутера в приложении, сравнение графика с веб-панелью при передаче данных, удаление и перенастройку виджета, поведение без Wi-Fi и при задержке фоновых обновлений.

## English · 222 · WAN speed widget

1. On Android 8+, verify `routerbox-3.2.0-rc1-test.apk` against the release’s `SHA256SUMS` and install **RouterBox S3 Test**. Each test build has a temporary signer. Uninstalling an older build deletes its local data.
2. Join the router’s Wi-Fi and save its local HTTPS address in the app. The router needs a trusted certificate for its IP. Add **RouterBox S3 · WAN speed** from the launcher and choose that address. Each chart stays pinned to its router. The address and traffic chart will be visible on your home screen.
3. Tap the widget and sign in as administrator. Signing in through **Settings and transfer** for the same address also updates the chart. Use **Refresh widget chart** in Settings for another reading. Allow a few seconds for the router to collect samples after startup.

The solid green line ↓ shows download and the dashed amber line ↑ shows upload. Both share a scale. The rightmost point gives the rates printed above the chart. The router measures actual WAN traffic about every five seconds. A full window of 60 samples covers roughly five minutes. Lightweight mode may return only three samples. Rates use eight bits per byte and decimal kbit/s and Mbit/s. Idle connections may read zero. Measuring maximum capacity requires a separate speed test.

**Saved** shows the phone’s receipt time. The widget reads `history[].rx` and `history[].tx` from authenticated `/router/status`. Public summaries contain no rates. Only the foreground sign-in screen can authenticate. Check the timestamp when offline. At the next redraw, samples at least 30 minutes old are marked **Stale** and samples a day old are cleared. Android may defer redraws.

The app stores the address, receipt time and one window of rates per widget in private storage, separately from offline summaries. The widget receives no password, session or full status response. Removing or reconfiguring it clears its window. **Forget current** clears matching chart bindings and prompts you to choose a new address. Existing status widgets continue to use public summaries.

Use JDK 17+, Android SDK Platform 35, Build Tools 35.0.0, `ANDROID_HOME`, `curl` and `sha256sum`. Set `ZXING_JAR` to a local absolute path to ZXing Core 3.5.4 for offline builds. Run `sh android/test.sh`, `sh android/build.sh` and `sh android/test/signing.sh` for host fixtures, APK checks and disposable signing tests. Check launcher behavior, multiple routers, sign-in cancellation, rates against the web dashboard, reconfiguration, removal and delayed redraws on a phone.
