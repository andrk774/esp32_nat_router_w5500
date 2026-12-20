# Выпуск RouterBox S3

[Workflow](../../.github/workflows/routerbox.yml) собирает только профиль
`esp32-s3-router`. Запросы на слияние, отправка изменений в `master` или `routerbox-3.2` и ручной
запуск на ветке дают артефакт `routerbox-s3`. Сборка сверяет разметку и адреса,
проверяет образы через esptool и сравнивает панель и файлы PWA с прошивкой.

Для проверки 3.2 RC1 используйте [протокол испытаний](../../docs/32/acceptance.md). [Сравнение локальной сборки и артефакта CI](../../docs/32/build.md) охватывает четыре образа.

Для повторной проверки 3.1 RC2 используйте [сборку `cde2d65`](https://github.com/andrk774/esp32_nat_router_w5500/actions/runs/50595771709) и [протокол 3.1](../../docs/31/acceptance.md). Публикация тега и обновление публичного установщика выполняются отдельно. Ссылки в архиве кандидата ведут на коммит сборки, если каталог содержит метаданные Git.

В **Settings → Pages → Source** выберите **GitHub Actions**. Оставьте
развёртывание в окружении `github-pages` за веткой `master`. Отправьте тег,
соответствующий `PROJECT_VER`, например `v3.2.0-rc1`. Сборка создаст релиз.
Метка `-rcN` означает предварительный релиз.

После успешной сборки тега [RouterBox Pages](../../.github/workflows/pages.yml)
запускается из `master`. Он проверяет, что коммит версии есть в этой ветке,
сверяет контрольные суммы архива сайта, OTA и образов для USB, затем публикует
демо и установщик. Для повторной публикации откройте **Actions → RouterBox
Pages → Run workflow**, выберите ветку `master` и введите тег опубликованного
релиза. Прошивка и файлы релиза сохранятся без изменений.

В CI проверка подписи использует открытый тестовый пример mbedTLS и имитатор
флеш-памяти. Для подписи релиза используйте собственный ключ P-256 вне
репозитория согласно [описанию OTA](../../docs/27/update.md).
Устройства с закреплённым ключом требуют отдельный файл `.signed.bin`.

## Локальная проверка

Запускайте команды из корня проекта в окружении Python 3.12 с PlatformIO
6.2.0, Espressif 32 6.13.0 и ESP-IDF 5.5.3. Для сайта нужны Node.js 24
и npm. Chromium используется только для теста, его путь можно задать
через `CHROMIUM_PATH`. Для тестов Companion и QR-кодов установите
`python3 -m pip install -r companion/requirements.txt cairosvg zxing-cpp PyNaCl==1.6.2`.

```sh
out=$(mktemp -d)
pio run -e esp32-s3-router
npm ci --prefix web/installer --ignore-scripts
node tools/demo.cjs "$out/site"
python3 tools/distribution/package.py --output "$out/release" --site "$out/site"
python3 tests/candidate31.py "$out/release"
(cd "$out/release" && sha256sum -c SHA256SUMS)
export NODE_PATH="$PWD/web/installer/node_modules"
export QR_PYTHON=python3
node tests/dashboard.cjs
node tests/overview30.cjs
node tests/studio31.cjs
node tests/panel32.cjs
node tests/quality32.cjs
node tests/radio32.cjs
python3 -B tests/reproducibility32.py
python3 -B -m unittest discover -s tools/bench
python3 -B tools/bench/bench.py all
node tests/wan30.cjs
node tests/tools27.cjs
for name in access hardware insight maintenance modem rules; do node "tests/${name}28.cjs"; done
for name in family radio sensors settings interface; do node "tests/${name}29.cjs"; done
python3 -B -m unittest discover -s linux
python3 -B -m unittest discover -s companion
node companion/iot_test.cjs
node companion/ops_test.cjs
node companion/panel_test.cjs
node tests/demo.cjs "$out/site"
node tools/distribution/test-installer.cjs "$out/site"
python3 -m http.server --bind 127.0.0.1 --directory "$out/site" 8000
```

Для каждой сборки используйте новый каталог. Без `--site` скрипт создаст
ZIP прошивки, файл OTA, архив Companion и контрольные суммы. Для включения
[тестового APK](../../docs/31/android.md) сначала выполните `sh android/build.sh`,
затем добавьте флаг `--android` к команде упаковки. CI собирает APK автоматически.
Команда `sh android/test/signing.sh` отдельно проверяет повторную подпись
временным ключом. Производственный ключ для проверки не нужен.
В архивах прошивки и Companion есть свои файлы `SHA256SUMS`.
Тест установщика подменяет последовательный порт,
проверяет запрос на сохранение данных, диалог стирания и загрузку файлов.
Проверку записи на плату выполняйте отдельно.

Если Actions недоступны, распакуйте `routerbox-site-3.2.0-rc1.zip` в корне
отдельной ветки сайта, например `gh-pages`. Сохраните `.nojekyll`.
Выберите **Settings → Pages → Deploy from a branch** и корень этой ветки.
Также можно разместить каталог на HTTPS-сервере или запустить его локально.
[Демо](http://127.0.0.1:8000/) и [установщик](http://127.0.0.1:8000/install/)
используют относительные пути. ESP Web Tools загружается с того же сайта.

## Release notes for maintainers

Pull requests, pushes to `master` and manual runs on branches produce a
`routerbox-s3` artifact. A tag matching `v` plus `PROJECT_VER` publishes the
release. Tags ending in `-rcN` create prereleases. Enable GitHub Actions as
the Pages source and allow `master` to deploy to `github-pages`. RouterBox
Pages runs on `master` after a successful tag build. It requires the tagged
commit to be part of `master` and checks the published site and firmware
against their SHA-256 sums. To deploy again, select **Actions → RouterBox Pages
→ Run workflow**, choose `master` and enter the published release tag.

Local packaging always includes Companion. To include the Android test APK
as CI does, run `sh android/build.sh` and pass `--android` to the packager.
The commands above run locally with PlatformIO, Python 3.12, Node and Chromium.
Use a fresh site directory each time. The browser test simulates a serial
port and stops before writing. For branch hosting, extract the site ZIP,
including `.nojekyll`, at the root of the Pages branch. Serve that directory
over HTTPS or localhost. The demo is at `./` and the installer at `./install/`.
