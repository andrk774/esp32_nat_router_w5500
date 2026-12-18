# Обслуживание RouterBox S3 2.8

Откройте **Ещё → Обслуживание** в универсальной прошивке. Перед изменениями сделайте отдельный экспорт с паролем через `/config`. Для первой установки и смены разметки используйте [USB-установщик](https://andrk774.github.io/esp32_nat_router_w5500/install/).

## Проверка платы

При запуске и по кнопке проверки роутер читает ревизию ESP32-S3, размеры flash и PSRAM, проверяет целостность кучи и наличие следующего раздела OTA размером 4 МиБ. Два шаблона с учётом адреса проверяются на свободных участках внутренней RAM размером 4 КиБ и PSRAM размером 64 КиБ. Ошибка выделения блока тоже даёт отрицательный результат. Проверьте показания на свежей загрузке. Такой тест охватывает часть памяти. Отдельно проверьте питание, Ethernet, радио и модем под нагрузкой.

Сверьте надпись на плате с выбранной моделью. ESP32-S3-ETH, ESP32-S3-POE-ETH и ESP32-S3-POE-ETH-M используют одну схему W5500. Для SPI2 предусмотрены MISO 12, MOSI 11, SCLK 13, CS 14, INT 10 и RST 9. Нужны flash 16 МиБ и восьмилинейная PSRAM 8 МиБ. Маркировка печатной платы определяется владельцем. Сборка проверяет конфигурацию выводов, а OTA сверяет семейство чипа, диапазон ревизий в заголовке, память, раздел и маркер схемы в образе. Маркер не удостоверяет издателя. После установки 2.8 старые образы без маркера, включая 2.7, потребуют USB.

При проблемах с интернетом, Wi-Fi, модемом или обновлением выберите симптом в мастере. Первый шаг учитывает доступные показания, второй предлагает следующую проверку. Мастер сам не меняет настройки.

## Пакет 4G и канал обновлений

Укажите день обновления пакета от 1 до 31. В коротком месяце берётся последний день. Расчёт идёт по локальной дате роутера после синхронизации времени и охватывает мобильный трафик текущего расчётного периода. Сравните статистику с данными оператора. Она не учитывает трафик SIM в других устройствах. Календарные графики остаются отдельными.

По умолчанию проверка обновлений ищет стабильные версии. Включите **Включая тестовые**, чтобы видеть и кандидатов. Сохранение дня, модели и канала запускает перезагрузку. Войдите снова и подтвердите изменения за 180 секунд. Проверка ищет подходящий образ среди пяти последних выпусков GitHub. Если ключ уже закреплён, потребуется подписанный образ. Явно заданный тег ручной установки позволяет выбрать выпуск отдельно от канала проверки.

## Три локальные копии

1. Выберите один из трёх номеров и нажмите **Сохранить**. Повторное сохранение заменит эту версию. Сначала записывается второй файл и проверяется чтение. Только после этого меняется указатель в NVS.
2. Нажмите **Вернуть**, подключитесь с восстановленными настройками, войдите с соответствующим паролем и подтвердите за 180 секунд. Если панель недоступна, дождитесь отката. Данные HTTPS, TOTP, наблюдателя, ключи сервиса и доверия OTA хранятся отдельно.
3. Копия перед OTA хранится отдельно и доступна в **Обновление прошивки**. При переходе с 2.7 она может быть открытой. После успешной загрузки 2.8 через задачу веб-сервера выполняется перенос с проверкой CRC, повторным чтением и сменой указателя. При сбое до переключения сохраняется исходная копия. Проверьте журнал и свободное место.

Новые локальные версии, копия перед OTA и копия для пробного изменения используют XChaCha20-Poly1305. Ключ создаётся на устройстве и хранится в отдельном пространстве NVS. Файлы привязаны к пути и ключу устройства. Это не шифрование всей flash. Физический доступ к содержимому flash может раскрыть и ключ, и следы прежних файлов. Заводской сброс удаляет локальные копии и их ключ. Для переноса или восстановления после сброса нужен экспорт с отдельным паролем.

## Ночное обновление

Введите точный тег более новой версии и выберите начало часа от 00 до 05 по времени роутера. Задание назначается на следующее наступление этого часа. Если час уже начался, выбран следующий день. Браузер показывает дату запуска в своём часовом поясе. Проверьте его и часовой пояс роутера. Для изменения расписания сначала отмените задание.

Требуются рабочий откат OTA, синхронизированные часы, пароль администратора, работающая панель и выход в интернет. Во время пробной настройки, перезагрузки, гостевого или аварийного режима установка откладывается. Задание хранится в NVS. В течение часа роутер ждёт подходящих условий. По окончании окна задание пропускается. Перед первой попыткой загрузки задание удаляется. Ошибка потребует нового назначения. Оставьте питание включённым. Состояние смотрите в **Обновление прошивки**.

В этом выпуске нет производственной подписи OTA. Без закреплённого ключа загрузка с GitHub требует отдельного согласия на неподписанную версию. SHA-256 проверяет целостность по данным GitHub. При закреплённом ключе требуется соответствующая подпись P-256. [Формат подписи и проверка](../27/update.md).

## English

Open **Tools → Maintenance**. Startup checks verify heap integrity, the inactive OTA slot and two patterns in allocated 4 KiB internal RAM and 64 KiB PSRAM blocks. Allocation failure also fails the test. The test covers allocated blocks only. Check the peripherals under load separately. The troubleshooting wizard suggests two steps for each symptom.

Select the actual Waveshare model and verify the wiring manually. Supported boards share SPI2 pins MISO 12, MOSI 11, SCLK 13, CS 14, INT 10 and RST 9. The universal build requires ESP32-S3, 16 MiB flash and 8 MiB octal PSRAM. OTA checks chip revision limits, memory, slot and board layout markers. Use USB to return to unmarked 2.7 images.

Set a billing day from 1 to 31 in router local time. Shorter months use their final day. Discovery searches the five most recent GitHub releases. Stable is the default. Enable prereleases for candidates. Confirm changed settings within 180 seconds after restarting.

Three numbered settings versions are independent of the pre-OTA copy. Restore with the saved network and password and confirm within 180 seconds. Access credentials for HTTPS, TOTP, observer, service and OTA trust are separate. New snapshots use XChaCha20-Poly1305 with a device key in NVS. After a successful upgrade the web task attempts to migrate the previous plaintext 2.7 OTA copy. An interrupted migration may leave plaintext on flash. Protect physical access. Export a separate password-encrypted backup before any reset or USB flash.

Select a newer exact tag and the next local hour from 00 through 05. The persisted job waits for valid time, connectivity, an active password-protected panel and OTA readiness within that hour. It expires when missed and is consumed before a single attempt. Check the result under Firmware update. A pinned P-256 key requires matching signed images. This candidate has no production OTA signature. Without a key, unsigned GitHub installation requires explicit consent.
