# Веб-панель RouterBox S3 · 3.2.0-rc1

Откройте `/router` на роутере. В режиме **Эксперт** доступны все страницы, разрешённые вашей учётной записи и прошивкой. Панель работает без внешних скриптов.

## 216 · Интерактивная схема

В разделе **Обзор → Карта сети → Потоки** выберите объект мышью, касанием или клавишами Tab и Enter.

| Объект | Данные под схемой | Действие на текущей карте |
|---|---|---|
| Основной или резервный канал | Роль, задержка, потери и стабильность | Перейти к настройкам подключения |
| RouterBox S3 | Локальный IP, число клиентов, процессор, RAM и время работы | Открыть диагностику |
| Клиент | MAC, трафик по направлениям и тип ограничения по MAC | Открыть правило доступа |

Сплошная линия указывает активный канал. Готовый резерв может быть подключён без передачи трафика. Фактическую доступность интернета сверяйте со статусом над схемой. Стрелки у клиентов показывают загрузку и отдачу. Для расчёта скорости нужны два замера с интервалом до 20 секунд и без сброса счётчиков. Прочерк означает отсутствие данных. Скрытый виджет можно вернуть через настройку обзора, включив **Моя сеть**.

## 217 · Избранное

Откройте **Избранное → Все разделы** или нажмите Ctrl+K, на Mac ⌘K. Найдите функцию по названию или ключевому слову и нажмите звезду. На вкладке **Избранное** стрелки меняют порядок кнопок. Повторное нажатие на звезду удаляет кнопку. Избранное открывает раздел без выполнения команды. Браузер запоминает только идентификаторы разделов и их порядок. Для поиска дополнительных инструментов может потребоваться пароль администратора.

## 218 · Новичок и Эксперт

Переключатель находится под заголовком. В режиме **Новичок** видны обзор, карта текущей сети и клиенты. Вы можете выбрать устройство для просмотра, но кнопки настройки, редактирование правил и история карты скрыты. Выберите **Эксперт**, чтобы вернуть полный интерфейс, инструменты и избранное. Выбор запоминается в этом браузере. Сохраняется и прежний выбор простого режима. На общем устройстве выйдите из панели после работы. Переключатель меняет вид интерфейса и не ограничивает права учётной записи.

## 219 · Проверка перед сохранением

На странице **Сеть** измените основной канал, резерв, фильтр или время перезапуска. Перед кнопкой сохранения появится блок **Что изменится**. Он учитывает связанные параметры, например отключение резерва при переходе с Ethernet на Wi-Fi. Указаны возможный расход мобильного трафика и перерывы связи. Гостевой режим заменит домашнюю сеть и временно закроет панель. Сохраните другие изменения отдельно.

Прогноз строится в браузере из введённых настроек и последних показаний. Показатель расхода в процентах использует уже потраченный трафик и новый лимит. Прогноз не проверяет пароль или доступность провайдера. Пароли, токены и идентификаторы чатов в сводку не выводятся. Кнопка **Отменить** возвращает значения с роутера. При сохранении действуют обычные проверки, перезапуск и подтверждение настроек. У мастера первого запуска и редактора клиентского правила есть свои пояснения. Дополнительные инструменты используют собственные окна подтверждения.

## 220 · Воспроизведение

1. Оставьте панель открытой и дождитесь хотя бы двух успешных обновлений. В разделе **Карта сети → Потоки** выберите время из списка или передвиньте ползунок.
2. Проверьте строку **Снимок**, канал и список устройств. Данные под схемой относятся к выбранному времени. Карта в этом режиме доступна для чтения. Остальные карточки продолжают показывать последние полученные данные.
3. **Воспроизвести** показывает по одному сохранённому снимку в секунду. Кнопка **Пауза** останавливает просмотр. **Сейчас** возвращает текущее состояние, а **Очистить историю** оставляет один последний снимок.

Используется местное время браузера при получении данных. История содержит до 120 снимков с момента открытия вкладки, обычно около 10 минут при интервале 5 секунд. При нехватке памяти, ручном обновлении или перерывах связи интервал меняется. В фоновой вкладке опрос приостанавливается. Пропущенные моменты не восстанавливаются. Если выбранный снимок вытеснен, карта возвращается к текущему состоянию с уведомлением.

История содержит имена, адреса и счётчики устройств, показатели каналов и роутера. Она хранится в памяти вкладки, без записи в браузерное хранилище или флеш-память роутера. Перезагрузка страницы, обнаруженный перезапуск роутера или отказ в доступе очищают снимки.

## 201–203 · Наблюдение и восстановление

В разделе **Ещё → Память и связь** при наличии данных доступны прогноз снижения свободной внутренней RAM до 12 КиБ, состояние USB-модема и доставка отчётов. Убывание оценивается по минутным замерам минимум за 10 минут. Учёт по задачам требует диагностической сборки `esp32-s3-router-diag` и включает PSRAM. Рост объёма выделений нуждается в проверке под сопоставимой нагрузкой.

Автоматическое управление питанием модема требует настроенного MODEM_EN и отдельного порта AT в режиме PPP. Оно заменяет обычный автоперезапуск модема. После успешного подключения в домашней сети оператора нужны потеря связи и полное отсутствие ответов AT не менее 90 секунд. Допускается до двух попыток за запуск роутера с интервалом от 10 минут.

Для отчётов задайте имя доверенного HTTPS-сервера без схемы, пути и порта и отдельный токен длиной 24–96 символов. Допустимы латинские буквы, цифры, дефис и подчёркивание. При том же имени сервера пустое поле сохраняет токен. При изменении имени понадобится новый токен. Для отключения очистите оба поля. Перед применением проверьте получателя. При сохранении роутер перезапустится.

## English · Dashboard

- **216 · Interactive map.** Open **Overview → Network map → Flow**. Select the primary link or backup for latency, loss and stability. Select RouterBox S3 for LAN address, load and uptime, or a client for usage and MAC rule details. The solid line marks the active link. Check the Internet status separately. Rates require two samples up to 20 seconds apart and monotonic counters. Dashes indicate unavailable readings.
- **217 · Favourites.** Open **Favourites → All sections** or press Ctrl+K or ⌘K. Star sections and reorder them with the arrows in Favourites. Selecting a shortcut opens the section. Only section keys and order are stored locally.
- **218 · Beginner / Expert.** Choose Beginner to inspect the overview, live map and clients. Choose Expert for settings, playback, favourites and tools. The browser remembers this preference, including earlier simple mode. This is a presentation setting. Sign out on shared devices.
- **219 · Preview.** Edit the Network form and read **What will change** above Save. The preview uses the same effective values as Save, including automatic disabling of backup for a Wi-Fi primary. It never echoes credentials or validates the upstream connection. Guest mode temporarily replaces home Wi-Fi. Save other changes separately. Setup and client rules have their own previews.
- **220 · Replay.** Select a snapshot by browser receipt time or move the slider. Play advances one snapshot per second. Pause freezes the view. Live returns to the current state. Only the map changes during replay and historical actions are hidden. Clear history retains the latest sample. Up to 120 snapshots of link health, router load and client names, addresses and counters stay in tab memory. Five-second polling usually covers about ten minutes. Polling pauses on hidden tabs and gaps are left empty. Expired selections revert to live. Reload, detected reboot or rejected access clears history.
- **201–203 · Health.** Under **Tools → Memory and connection**, check the internal RAM forecast, USB recovery and fault delivery where supported. Per-task growth includes PSRAM in diagnostic builds. USB power cycling needs MODEM_EN and a dedicated PPP AT port. It replaces the generic modem watchdog. After a working home-carrier connection, link loss and at least 90 seconds of AT silence are required. Up to two attempts per boot are allowed at least ten minutes apart. Use a trusted LAN and HTTPS receiver. Enter only the DNS host and a 24–96 character token using ASCII letters, digits, underscores or hyphens. An empty token preserves the saved token for the same host. Clear both fields to disable reporting. Saving restarts the router.

## Проверка / Verification

Из корня проекта запустите `node tests/panel32.cjs` с Playwright и Chromium. Необязательный аргумент — каталог для снимков экрана. Тесты перехватывают запросы и работают на примерах данных без оборудования.

Run `node tests/panel32.cjs` from the repository root with Playwright and Chromium. An optional directory argument saves screenshots. All requests use local fixtures. USB power switching, RAM trends and report transport need separate hardware checks.
