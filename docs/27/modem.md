# USB-модем и SIM · USB modem and SIM

## Настройка

В универсальной прошивке откройте **Ещё → USB-модем и SIM** под паролем администратора. Выберите APN для МТС, МегаФона, билайна, t2, Yota, Ростелекома или Т-Мобайла. Кнопка переносит значение в настройки сети. Сверьте его с тарифом, выберите PPP как основной или резервный канал, сохраните и подтвердите настройки после перезагрузки. Пустой APN оставляет профиль модема.

| Возможность | Условия и ограничения |
| --- | --- |
| Сигнал | Опрос примерно раз в минуту. `+CESQ` даёт оценку RSRP и RSRQ, Quectel EC25 с `+QCSQ` также сообщает SINR. Прочерк означает отсутствие данных. |
| SMS | Модем принимает сообщения в своё активное хранилище. Панель показывает занятое и общее число ячеек по `+CPMS?`. Введите номер ячейки от 1 до указанного максимума и нажмите «Прочитать SMS». Кнопка поиска проверяет до восьми ячеек с указанного номера и останавливается на первом входящем SMS. Повторите поиск для следующего сообщения. Чтение может снять отметку о новом сообщении. Поддержаны входящие SMS-DELIVER в PDU, GSM 7-bit и UCS-2. Части длинных SMS читаются отдельно. Отправки и удаления нет. |
| Баланс | Выберите подтверждённый оператором код `*100#`, `*102#` или `*105#`. Ответ ожидается до 25 секунд. Поддержаны текст и UCS-2 в шестнадцатеричном виде. Интерактивные меню и ответы через SMS требуют отдельного чтения. Чтобы разрешить запрос администратору Telegram, сохраните код и подтвердите настройки. Боту передаётся только распознанная сумма в рублях, доступная до минуты. По умолчанию запрос через бота выключен. |
| Диапазон LTE | Только USB `2c7c:0125` с моделью EC25 и читаемой маской `+QCFG="band"`. Сверьте диапазоны своей версии модуля и оператора. Выберите один диапазон или все доступные. Модем сохраняет выбор до изменения. Новая маска действует со следующего включения модема. При потере связи выберите все диапазоны по локальной сети и снова выключите и включите модем. Откат настроек роутера не восстанавливает конфигурацию самого модема. |

Команды доступны только через выделенный интерфейс AT. В профиле Quectel EC20/EC25 с фирменным интерфейсом 3 используются PPP 3 и AT 2. В профиле Fibocom LE270-CN используются PPP 2 и AT 6. Для других модулей укажите проверенные VID, PID и разные номера интерфейсов через `USB_MODEM_CUSTOM_*` при сборке. Однопортовые PPP, RNDIS и ECM не предоставляют эти команды. При отключении устройства текущий запрос отменяется.

Читайте SMS и USSD только в доверенной локальной сети. Ответ выдаётся один раз по запросу, удаляется из памяти роутера после получения или через минуту и скрывается в панели через минуту. Он не попадает в обычную статистику или резервную копию.

В настройках сети включите автоматический перезапуск. При устойчивом сбое модемного канала в течение 120 секунд роутер перезапускает корневой порт USB. Интервал повторов возрастает от 3 до 30 минут и сбрасывается после 5 минут стабильной связи. При исчерпании лимита с блокировкой, проверке настроек или прошивки и в безопасном режиме перезапуски подавляются. Перезапуск затрагивает все устройства USB. С управляемым внешним ключом питания, включённым в разделе оборудования, при перезапуске питание отключается на 2 секунды. Без ключа модем с внешним питанием может остаться включённым.

## Setup

In the universal firmware sign in with the administrator password and open **Tools → USB modem and SIM**. Choose an APN for MTS, MegaFon, Beeline, t2, Yota, Rostelecom or T-Mobile RU. Copy it to Network settings, check the APN against your plan, select PPP as the primary or backup uplink, save and confirm after reboot. Leave the APN blank to keep the modem’s own profile.

| Feature | Requirements and limits |
| --- | --- |
| Signal | The router samples roughly once a minute. `+CESQ` estimates RSRP and RSRQ. Quectel EC25 with `+QCSQ` also reports SINR. A dash means unavailable. |
| SMS | The modem receives messages in its active store. The panel reports occupied and total slots via `+CPMS?`. Enter a slot from 1 to the displayed maximum and select **Read SMS**. The search button checks up to eight slots starting at that index and stops at the first incoming message. Repeat to continue. Reading can mark a message as read. Incoming SMS-DELIVER PDUs support GSM 7-bit and UCS-2. Read multipart messages separately. Sending and deleting are unavailable. |
| Balance | Verify `*100#`, `*102#` or `*105#` with your carrier. The router waits up to 25 seconds and accepts text and hexadecimal UCS-2. Interactive menus are unsupported. Read SMS responses separately. Save the code and confirm settings to enable Telegram administrator queries. Only a recognized RUB amount is available to the bot, cached for up to one minute. The default is off. |
| LTE band | Requires USB `2c7c:0125`, model EC25 and a readable `+QCFG="band"` mask. Check your hardware variant and carrier first. Choose one band or all supported bands. The setting persists on the modem and takes effect on its next boot. To restore connectivity, select all bands from the LAN and power-cycle the modem again. Router settings rollback does not restore modem configuration. |

Commands require a dedicated AT port. Quectel EC20/EC25 with vendor-specific interface 3 uses PPP 3 and AT 2. Fibocom LE270-CN uses PPP 2 and AT 6. For other modules configure verified VID, PID and distinct interface numbers via `USB_MODEM_CUSTOM_*` at build time. Single-port PPP, RNDIS and ECM lack these controls. Unplugging cancels pending commands.

Read SMS and USSD only on a trusted LAN. A response is collected once and cleared from router memory after collection or one minute. The panel hides it after one minute. Ordinary status and backups exclude message bodies.

Enable automatic restart in Network settings. A continuous 120-second modem link fault triggers USB root port restart. Retries back off from 3 to 30 minutes and reset after 5 stable minutes. Restarts are suppressed during quota blocking, settings and firmware trials, and safe mode. A restart affects all USB devices. Enabling a supported external power switch in Hardware also cuts power for 2 seconds during restart. An independently powered modem may otherwise stay on.

## Проверка · Verification

`cc -std=c11 -Wall -Wextra -Werror tests/modem27_test.c -o /tmp/modem27 && /tmp/modem27`

Проверки используют имитацию CDC. Совместимость конкретной прошивки модема, сети и схемы питания проверяется на оборудовании.

Tests use mocked CDC transfers. Verify modem firmware, carrier behavior and power wiring on the target hardware.
