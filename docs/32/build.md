# Проверка сборок RouterBox S3 3.2

## 205. Контроль встроенной панели

При конфигурации CMake вычисляет SHA-256 для HTML, объединённого файла инструментов, манифеста PWA, сервис-воркера и двух иконок. Проверка выполняется перед запуском веб-сервера и перед подтверждением пробной прошивки. При ошибке веб-сервер не запустится, а неподтверждённое обновление перейдёт в штатную процедуру отката. Без рабочего предыдущего образа может понадобиться восстановление через USB. Проверка целостности дополняет [подпись OTA](../27/update.md).

## 228. Сравнение локальной сборки с GitHub Actions

Сравнивайте артефакты одного коммита из двух отдельных чистых сборок. Для универсального профиля включён режим ESP-IDF `CONFIG_APP_REPRODUCIBLE_BUILD`. Он убирает время сборки и нормализует пути. Файл [routerbox-s3.lock](../../routerbox-s3.lock) фиксирует зависимости компонентов для обеих универсальных сборок, включая mDNS 1.16.1. CMake проверяет рабочую копию списка после разрешения зависимостей. При расхождении остановите сборку и сверьте версии SDK и компонентов. Профиль `esp32-s3-router-diag` предназначен только для наблюдения за памятью и не является эталоном.

1. Выберите успешный запуск [RouterBox S3](https://github.com/andrk774/esp32_nat_router_w5500/actions/workflows/routerbox.yml) с нужным SHA. Распакуйте артефакт `routerbox-s3` в отдельную папку `ci`.
2. В чистой копии исходников того же коммита выполните следующие команды с Python 3.12 и PlatformIO 6.2.0. Не используйте старый созданный вручную sdkconfig. При переходе с 3.1 сохраните его отдельно.
3. Сначала проверьте контрольные суммы из файла GitHub. Программа сравнения читает распакованные архивы прошивки. APK, имена файлов архива и метки происхождения сборок в сравнение не входят.

```sh
(cd ci && sha256sum -c SHA256SUMS)
pio run -e esp32-s3-router
python3 -B tools/distribution/package.py --output local
unzip -q local/esp32-s3-router-3.2.0-rc1.zip -d local-image
unzip -q ci/esp32-s3-router-3.2.0-rc1.zip -d ci-image
python3 -B tools/distribution/reproducibility.py local-image ci-image --output reproducibility.json
```

Успех требует одинакового SHA коммита, версии и четырёх файлов — BIN приложения, загрузчика, разметки и исходного состояния OTA. Выполняется проверка контрольных сумм в каждом каталоге. При отличиях команда возвращает 1, в JSON будут видны `changed` и `same_source`. При неверных исходных данных код равен 2. Отчёт передайте [инструменту проверки готовности](acceptance.md). Существующий отчёт нельзя перезаписать.

Метка источника считывается из среды сборки и не является криптографическим свидетельством происхождения. Для контроля сохраняйте ссылку на доверенный запуск GitHub Actions. В случае несовпадения сравните конфигурации, версии инструментов и исходники. Не смешивайте компоненты разных сборок.

## English

On startup and during an OTA trial the universal firmware checks six embedded web assets, including the combined tools script. For a reproducibility review, extract the GitHub Actions artifact into `ci`. Use the exact same clean revision for the local build and run the commands above. Exit 0 requires matching source commits and four byte-identical images. Exit 1 records a difference. Exit 2 means the evidence could not be validated. Keep the trusted workflow run URL alongside the report.
