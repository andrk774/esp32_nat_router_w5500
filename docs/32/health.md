# RouterBox S3 3.2 · Память, восстановление модема и отчёты о сбоях

Войдите по HTTPS как администратор и откройте **Ещё → Память и связь**. Переключение питания по зависанию и отправка отчётов изначально выключены. Настройки сохраняются отдельно от экспортируемой конфигурации и вступают в силу после перезапуска. При замене платы задайте их заново. В режимах Mini и безопасной загрузки эти действия отключены.

## 201 · Автоматическое восстановление USB

1. Нужны [PPP с отдельным интерфейсом AT](../27/modem.md) и [внешний ключ 5 В](../27/hardware.md) с активным высоким EN и защитой от обратного тока. GPIO16 управляет только входом EN. Исключите второе питание VBUS. До подключения модема проверьте ключ без нагрузки. Сохраните доступ к роутеру по локальной сети.
2. Включите ключ в настройках оборудования и дождитесь определения AT-порта. Отметьте **Перезапускать питание зависшего модема**, сохраните и проверьте после перезапуска. Режим заменяет обычный автоматический перезапуск PPP по длительной потере связи. Ручная команда остаётся доступной. Повторный выбор APN использует только повторное подключение порта USB.
3. Сначала PPP должен работать с готовой SIM в домашней сети. В той же USB-сессии при отключённом PPP нужны минимум три разных опроса без ответа за 90 секунд или дольше. В каждом должны истечь сроки ответов на CEREG, CPIN и CSQ без входящих данных. Ошибка команды с ответом, сбой DNS или плохой сигнал сами по себе переключения не вызывают. После замены модема проверка начинается заново.
4. Перед попыткой прошивка проверяет ограничения мобильного трафика, занятость AT, пробную загрузку, обновление и настроенную проверку питания. Ключ отключает VBUS примерно на две секунды. Перезапуск корневого порта затрагивает все подключённые USB-устройства. Допускаются две попытки за загрузку с интервалом от десяти минут. Счётчик включает неудачные попытки. После ошибки проверьте ключ и фактическое напряжение, затем связь и состояние SIM.

Однопортовые PPP, RNDIS и ECM не дают выделенного канала для такой проверки. Если драйвер перестал возвращать результаты опроса или PPP продолжает показывать активный интерфейс, автоматика не отключит питание. При выключенной новой функции сохраняется прежняя логика отдельно включённого сторожевого таймера модема.

## 202 и 203 · Как читать прогноз и искать источник роста

- Прошивка раз в минуту измеряет свободную внутреннюю память. Окно содержит до 16 точек. Для прогноза до резерва **12 КиБ** нужны не менее 10 минут и устойчивое снижение минимум на 1 КиБ в обеих частях окна суммарно. Пропуск более двух минут начинает новое окно. Прочерк означает недостаточно данных, ноль секунд означает достижение порога. Сравните прогноз с размером крупнейшего блока. Фрагментация может помешать выделению памяти раньше.
- Для поиска по задачам соберите на стенде `pio run -e esp32-s3-router-diag`. Вариант включает `CONFIG_HEAP_TASK_TRACKING`. Учёт каждой операции с памятью требует дополнительных ресурсов и влияет на время выполнения. Используйте запасную плату. В штатной сборке прогноз работает самостоятельно.
- Диагностическая сборка отслеживает до 48 активных задач и показывает три наибольших устойчивых прироста текущих выделений по всем кучам, включая PSRAM. При недоступности буфера в PSRAM учёт в панели выключен. Исчезнувшие задачи удаляются из истории. Из-за переиспользования идентификатора и имени короткоживущие задачи могут быть неразличимы.
- Повторите одинаковую нагрузку, дайте системе остыть и сравните несколько окон. Прогрев кэшей и выделение буферов для других задач тоже дают рост. Это основание проверить владельца выделений. Прогноз и список подозреваемых сами по себе не останавливают задачи и не перезапускают роутер.

## 204 · Автоматическая доставка диагностики

Настройте [приёмник Companion](companion.md) и задайте **имя сервера** без схемы, порта и пути, например `logs.example.org`. Максимум 96 символов. Используйте отдельный секрет устройства из 24–96 латинских букв, цифр, знаков `-` или `_`. Пустое поле токена сохраняет ключ для прежнего имени сервера. При изменении имени введите новый ключ. Чтобы отключить отправку и удалить сохранённый секрет, очистите оба поля, сохраните и перезапустите. Физический сброс настроек также удаляет секрет. Защищайте доступ к flash.

- Независимый таймер ставит в очередь снимок при [задержке службы](../31/health.md), переходе к облегчённой панели или прогнозе до резерва не более часа. При устойчивой убыли до 64 КиБ отправка может начаться раньше, чтобы осталось место для TLS. Предупреждения ограничены одним событием за 15 минут. Для всей очереди используется один снимок.
- При отказе восстановления точки доступа или срабатывании сторожевого таймера связи аварийный снимок получает приоритет до перезапуска. Задача HTTPS просыпается сразу. Перезапуск проходит по исходному расписанию. При отсутствии связи, долгой операции HTTPS или нехватке времени сохранённый в RTC снимок можно доставить после перезапуска.
- При панике, аппаратном watchdog или просадке питания следующая загрузка использует последний корректный пятисекундный снимок RTC, если он сохранился. Обработчик паники не выполняет сетевых операций. При полном обесточивании, повреждении RTC, сбое до первой выборки или повторном сбросе данные могут пропасть.
- Для отправки требуются корректное время, доступный интернет и DNS, разрешённый маршрут и достаточная память. При ограничении трафика, пробной загрузке или облегчённой панели передача откладывается. Перед открытием TLS требуется хотя бы 48 КиБ свободной внутренней памяти и непрерывный блок 20 КиБ. Три попытки на загрузку с паузами 60 и 120 секунд. Тайм-аут сетевой операции — 3 секунды. Состояние `sent` означает получение HTTP 200.
- Прошивка отправляет `POST /v1/diagnostics` по HTTPS с проверкой имени и цепочки сертификатов без перенаправлений. В JSON передаются причина, время работы, объём памяти, размер блока, прогноз, маска задержек, счётчики ошибок Ethernet и попыток USB, код сброса. Сервер видит адрес выхода и ключ авторизации. Имена задач, MAC, данные SIM, сообщения и настройки в JSON не входят. На мобильном канале возможны расходы.

## English

Open **Tools → Memory and connection** as administrator over HTTPS. Supply cycling and remote reports require separate opt-ins. Save and restart. The guard settings and token stay on the device outside configuration exports.

**201.** Use a [dedicated PPP AT port](../27/modem.md) and [external high-side switch](../27/hardware.md) with reverse-current protection. GPIO16 drives EN only. Eliminate other VBUS feeds and verify the unloaded switch first. After successful home-network PPP, at least three silent polls spanning 90 seconds with PPP down can trigger a two-second supply cut. The driver rechecks the USB session and link. Every device on the root port disconnects. The guard supersedes generic PPP watchdog restarts, allows at most two attempts per boot and enforces ten minutes between attempts. Single-port PPP, RNDIS, ECM, a frozen polling task and an interface that still reports up cannot trigger this recovery.

**202–203.** The one-minute rolling estimate needs at least ten minutes of sustained decline. It predicts time to 12 KiB of free internal RAM. Fragmentation can cause allocation failures sooner. On a spare board build `pio run -e esp32-s3-router-diag` for allocation tracking. This adds CPU and memory overhead. The three largest sustained increases across up to 48 live tasks include PSRAM. Reproduce the pattern under comparable loads before attributing a leak. Neither metric triggers a reboot.

**204.** Configure [Companion](companion.md), a DNS host name up to 96 characters and a separate 24–96 character token using letters, digits, hyphens and underscores. Clear both fields to disable. The HTTPS worker sends a fixed numeric snapshot and reason to `/v1/diagnostics` using a verified certificate and bearer token. No redirects are followed. A worker stall, reduced dashboard or forecast of an hour or less triggers an early warning. A confirmed decline to 64 KiB can trigger one sooner. TLS waits for at least 48 KiB free internal memory including a contiguous 20 KiB block. AP recovery failure or WAN reconnect watchdog expiry stages a priority report before restart. Delivery never delays restart. Offline reports can survive one software restart in RTC memory. Panic, watchdog and brownout recovery can use the last valid RTC sample after boot. Power loss, a blocked worker or another early reset can prevent delivery. An HTTP 200 confirms receipt. The worker retries twice after 60 and 120 seconds when connectivity and memory allow.

### Проверка на компьютере · Host checks

```sh
cc -std=c11 -Wall -Wextra -Werror tests/health32.c -o /tmp/health32
/tmp/health32
sh tests/guard32_mock.sh "$IDF_PATH/components/json/cJSON"
```

Проверки используют имитацию оборудования и HTTPS. На стенде проверьте переключение питания, повторное определение модема, расход памяти и приём отчётов при потере связи и после перезапуска.

Host simulations cover policy and delivery. Physical USB recovery, allocation overhead and delivery over the intended network still require bench testing.
