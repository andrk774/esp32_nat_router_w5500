# Управление через Telegram / Telegram control

## Русский

1. Задайте пароль администратора. В настройках включите «Уведомления в Telegram», укажите токен отдельного бота и ID чата для оповещений. Сохраните и подтвердите настройки после перезагрузки. Бот должен работать без webhook и других клиентов `getUpdates`.
2. Откройте «Управление через Telegram». Введите через запятую от одного до четырёх **ID пользователей**. Принимаются уникальные положительные десятичные числа до 4503599627370495. Каждый получит одинаковые права. Сохранение заменяет весь список. Снова подтвердите настройки после перезагрузки.
3. Когда бот выйдет на связь, отправьте ему `/start` в личном чате. Для команды «Баланс» заранее сохраните USSD-профиль оператора в разделе «Модем». Если запрос ещё выполняется, нажмите «Баланс» снова через 30 секунд. Сумма хранится до минуты, полный ответ USSD остаётся на роутере.

Русское меню показывает трафик, подключённых клиентов Wi-Fi (последние два байта MAC и трафик), сигнал модема, WAN, основные настройки и журнал сбоев связи. Можно запустить диагностику. Для перезагрузки роутера, перезапуска модема и временного разрешения мобильного трафика сверх лимита нажмите одноразовую кнопку подтверждения в течение 45 секунд. «Отмена» сбрасывает запрос. Снятие блокировки может повлечь расходы и действует до перезагрузки или начала следующего расчётного периода (в 2.7 — первого числа, в 2.8 — в заданный день). Запрет роуминга действует независимо. Если заблокированный модем был единственным выходом в интернет, понадобится локальная панель.

Управление изначально выключено. Чат уведомлений сам по себе не даёт доступа. Бот отвечает только в личном чате, если ID отправителя и чата совпадают с разрешённым ID. Он игнорирует пересланные сообщения, группы, ботов и сообщения старше минуты. Пароли, токен, SMS и произвольные AT-команды через меню недоступны. «Отключить управление» очищает список и оставляет оповещения. Отключение одних уведомлений приостанавливает управление, сохраняя список.

Для опроса нужны интернет и синхронизированные часы. Опрос приостановлен в гостевом и безопасном режимах, в профиле Mini и до подтверждения настроек или прошивки. Запросы идут по HTTPS к `api.telegram.org` и расходуют трафик. Бот запрашивает по одному сообщению, при запуске берёт последнее, пропускает ответы больше 8 КиБ. После ошибки повторяет запрос через минуту. Сообщения боту обрабатывает Telegram.

## English

1. Set the administrator password. Under Telegram alerts in Settings, enable alerts and enter a dedicated bot token and the alert chat ID. Save and confirm after reboot. The bot needs exclusive polling access, with no webhook or other `getUpdates` clients.
2. In Telegram control, enter one to four comma-separated **user IDs**. Use distinct positive decimal numbers up to 4503599627370495. All users have equal access. Saving replaces the entire list. Confirm the settings after reboot.
3. When the bot comes online, send `/start` privately. For «Баланс» (balance), first save the operator USSD preset in the Modem tool. If the request is pending, tap again after 30 seconds. The amount is cached for up to a minute. The full USSD response stays on the router.

The Russian keyboard shows traffic, Wi-Fi clients (last two MAC bytes and traffic), modem signal, WAN, read-only settings and recent outages. It also offers a connection test. Rebooting the router, restarting the modem and temporarily bypassing the mobile quota require a single-use confirmation button within 45 seconds. «Отмена» cancels. Bypassing the quota may incur charges and lasts until reboot or plan renewal (day one in 2.7, configurable in 2.8). The 2.8 roaming guard stays in effect. Use the local panel if the blocked modem was the only route to the internet.

Control defaults to off. The alert chat has no implicit access. The bot only replies in private chats where both sender and chat IDs match an allowed user. It ignores bots, groups, forwards and messages older than a minute. The menu excludes credentials, SMS and arbitrary AT commands. Disable control to clear the list and retain alerts. Turning off alerts alone pauses control and preserves the list.

Polling needs internet access and a synchronized clock. It pauses in guest mode, safe mode, Mini and during unconfirmed settings or firmware trials. HTTPS polling at `api.telegram.org` consumes data. The router fetches one update per request, starts with the latest update, skips responses over 8 KiB and retries errors after one minute. Telegram processes bot messages.
