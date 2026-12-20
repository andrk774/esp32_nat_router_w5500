# SIM и расчётный период

В универсальной сборке войдите как администратор и откройте **Инструменты → LTE и тарифы SIM → Показать тарифы и историю**. Автосмена по качеству и распознавание замены карты изначально выключены. Действует прежний ежемесячный период. Установите часовой пояс, дождитесь синхронизации часов и проверьте [профили и ограничения](../30/radio.md). После сохранения тарифов подтвердите настройки при перезагрузке.

## 161. Автосмена SIM по качеству

1. Нужен модем Quectel с PPP, отдельным портом AT, двумя подключёнными слотами и поддержкой QDSIM с нумерацией 0 и 1. Проверьте PIN, APN, роуминг и стоимость трафика для обеих карт. Смена SIM прерывает PPP и может перезапустить USB. Сохраните локальный доступ к панели.
2. Задайте дневные пакеты обеих SIM. Если ночной пакет не нужен, укажите одинаковые часы начала и окончания ночи. Включите **Менять SIM при ухудшении связи**. Для замеров поочерёдно подключитесь к каждой карте, дождитесь трёх замеров на слот и обновите показатели. После перезапуска роутера нужны новые замеры. Роутер сам не переключает слот для пробы.
3. Роутер проверяет домашнюю регистрацию, RSRP и результаты проверок интернета и DNS. Нужны три разных опроса на слот с промежутками от 30 до 120 секунд. У второй карты все три проверки должны быть успешными, RSRP от −105 дБм, последний замер не старше шести часов. У активной карты нужны три сбоя подряд либо три замера не выше −115 дБм с преимуществом второй карты минимум 12 дБ. Сравниваются худший замер второй и лучший замер активной карты.
4. Для перехода нужны доступный мобильный канал по правилам роутера, определённый слот, синхронизированные часы и остатки активных пакетов на обеих картах. Автосмена по качеству приостанавливается при действующем резерве и не выбирает карту с остатком в пределах резерва. На целевом слоте текущая связь и домашняя регистрация заранее неизвестны.

При включённой смене по качеству после ручной или автоматической попытки действует пауза 30 минут для обеих автоматических политик. Перед автоматической попыткой роутер сохраняет время в памяти, в том числе на случай потери ответа или перезапуска. Ошибка записи отменяет попытку. Отдельный режим смены по исчерпанию пакета сохраняет ограничение в одну попытку за период.

## 162 и 164. Период и рекомендация на сутки

Выберите **Обновление пакетов и лимитов**. Ежемесячный режим использует заданный в обслуживании день с переносом на конец короткого месяца. Для периода 28 или 30 дней укажите любую дату обновления пакета у оператора с 2024 по 2099 год. Дата может быть будущей. Периоды считаются по местным календарным дням роутера, смена часового пояса влияет на границы.

Период общий для обеих SIM, переноса остатков, предела расходов и лимита мобильного трафика роутера. При смене режима или даты роутер пересчитывает общий трафик по истории дней. Счётчики SIM и ранее учтённая стоимость сохраняются до новой границы. Перенос ограничен одним пакетом и соседним периодом. Пример для 28 дней с 31 января 2025 года даёт следующее обновление 28 февраля.

Обновите показатели. Для каждого настроенного пакета роутер делит остаток с переносом на число оставшихся дней, включая сегодня. При остатке 960 МиБ и 30 днях получится 32 МиБ в сутки. При неопределённом расходе или несинхронизированных часах рекомендация недоступна. Это ориентир по пакету. Резерв, общий лимит трафика и предел расходов могут сократить доступный объём.

## 163. Сверка остатка с оператором

В **USB-модем и SIM** выберите проверенный у оператора код разового запроса и нажмите **Проверить пакет**. Подтвердите возможную плату. Если ответ содержит один распознанный объём в МБ или ГБ, рядом с ним появятся локальный остаток активного дневного либо ночного пакета и разница в МиБ. Отрицательная разница означает, что оператор указал меньше. Проверьте смысл ответа, единицы и границы периода у оператора. Например, в ответе может быть указан общий пакет или объём уже потраченного трафика.

Сверка требует определённого слота или профиля, исправных счётчиков, заданного пакета и синхронизированных часов. При переходе через границу пакета сравнение пропускается. Ответ остаётся в приватном окне до минуты. Сверка не меняет лимиты или счётчики и не запускает переключение.

## 165. Замена карты

Включите **Предлагать выбор тарифа при замене SIM**. Требуется PPP с отдельным портом AT и поддержкой чтения ICCID через QCCID либо CCID. При первом успешном чтении для каждого слота сохраняется локальный отпечаток. В статистике хранятся случайная соль и 64 бита SHA-256. Сам ICCID и отпечаток не передаются в панель или журнал. Сброс статистики удаляет отпечатки и счётчики.

При замене безопасно переподключите модем. Опрос может занять минуту. Откройте **Выбрать тариф** и проверьте пакеты, цену, резерв и APN этого слота. Для карты из другого слота можно подставить его пакеты и цену в форму. Проверьте значения, сохраните их и подтвердите настройки после перезагрузки. Нажмите **Оставить сохранённый тариф** для подтверждения новой карты с текущими сохранёнными значениями. Эта кнопка не сохраняет черновик формы. Учёт остаётся привязан к слоту.

Пока текущая карта не опознана или замена не подтверждена, автоматические переключения и аварийные SMS приостановлены. Настройки APN, счётчики, ручные действия и текущий доступ в интернет сохраняются. Для RNDIS, ECM и модемов без читаемого ICCID распознавание недоступно.

## English guide

Sign in as administrator and open **Tools → LTE and SIM plans → Show plans and history** on the universal build. Set the router timezone and wait for time sync. Save plans and confirm settings after restart. Quality switching and card detection default to off. Monthly billing remains the default.

- **161.** For dual-slot Quectel PPP with a separate AT port and zero-based QDSIM, configure both day allowances and enable **Switch SIM when quality drops**. Check each slot manually after boot. Each needs three readings 30–120 seconds apart. The alternative must have three successful checks at −105 dBm or stronger, the latest within six hours. Three failed checks on the active slot or persistent RSRP of −115 dBm or weaker with a 12 dB disadvantage can trigger a switch. Home registration, limits, reserves and both current allowances are checked. The 30-minute hold also covers the separate once-per-cycle exhaustion policy. Automatic reservations survive restarts. Switching interrupts PPP and may incur charges.
- **162 and 164.** Select monthly billing or a 28/30-day cycle with a known carrier renewal date from 2024 through 2099. This applies to both SIMs and the router’s mobile limit. Changing the schedule recomputes router traffic from local days and keeps SIM charges until the next renewal. Refresh readings for daily guidance per allowance. Remaining bytes including carry are divided by days left including today. Spending and reserve limits still apply.
- **163.** In **USB modem and SIM**, verify the USSD code with the carrier and confirm **Check allowance**. A single recognized value can be compared with the active day or night pack in MiB. A negative difference means the carrier value is lower. Verify units and meaning against the original message. Results are private for up to one minute and never change counters.
- **165.** Enable **Suggest a plan when the SIM changes** on PPP with QCCID or CCID support. The router stores a local salted 64-bit SHA-256 prefix per slot. Reconnect after changing cards. Edit the affected slot, or fill in allowances and rate from the other slot if recognized. Save, confirm after reboot, then choose **Keep the saved plan** to accept the new card. Counters stay with their slot. While the current card is unverified, automatic SIM changes and outage SMS pause. Clearing statistics removes fingerprints and usage.

## Проверка без оборудования / Offline verification

Укажите каталог cJSON из ESP-IDF в `CJSON_DIR`. Тесты используют подмену часов, USB CDC, NVS, очереди AT и ответов панели. Физическую проводку, тарифы, восстановление PPP и поддержку команд нужно проверить на конкретном модеме.

Set `CJSON_DIR` to the ESP-IDF cJSON directory. Tests use mocked clocks, CDC, NVS, AT jobs and panel replies. Verify wiring, charges, command support and PPP recovery on the actual modem.

```sh
CJSON_DIR="$CJSON_DIR" sh tests/run.sh
export NODE_PATH="$PWD/web/installer/node_modules" CHROMIUM_PATH=/usr/bin/chromium
node tests/radio29.cjs
node tests/modem28.cjs
```
