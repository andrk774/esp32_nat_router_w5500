# Выпуск RouterBox S3

[Workflow](../../.github/workflows/routerbox.yml) собирает только профиль
`esp32-s3-router`. Запросы на слияние, отправка изменений в `master` и ручной
запуск на ветке дают артефакт `routerbox-s3`. Сборка сверяет разметку и адреса,
проверяет образы через esptool и сравнивает панель и файлы PWA с прошивкой.

Для публикации выберите **Settings → Pages → Source → GitHub Actions**
и разрешите развёртывание тегов в окружении `github-pages`. Потребуются
права `contents: write` для релиза и `pages: write`, `id-token: write` для Pages.
Отправьте тег, соответствующий `PROJECT_VER`, например `v2.6.0-rc1`.
Только запуск на теге публикует релиз и сайт из одной сборки.
Метка `-rcN` означает предварительный релиз. Если развёртывание сайта
прервалось, выберите **Re-run failed jobs** в том же запуске. При повторном
запуске на том же теге сборка проверяет и использует архив сайта из релиза.
Опубликованные файлы сохраняются.

## Локальная проверка

Запускайте команды из корня проекта в окружении Python 3.12 с PlatformIO
6.2.0, Espressif 32 6.13.0 и ESP-IDF 5.5.3. Для сайта нужны Node.js 24
и npm. Chromium используется только для теста, его путь можно задать
через `CHROMIUM_PATH`.

```sh
out=$(mktemp -d)
pio run -e esp32-s3-router
npm ci --prefix web/installer --ignore-scripts
node tools/demo.cjs "$out/site"
python3 tools/distribution/package.py --output "$out/release" --site "$out/site" --tag v2.6.0-rc1
(cd "$out/release" && sha256sum -c SHA256SUMS)
NODE_PATH="$PWD/web/installer/node_modules" node tools/distribution/test-installer.cjs "$out/site"
python3 -m http.server --bind 127.0.0.1 --directory "$out/site" 8000
```

Для каждой сборки используйте новый каталог. Без `--site` скрипт создаст
только ZIP прошивки, файл OTA и контрольные суммы. В архиве прошивки есть
свой `SHA256SUMS`. Тест установщика подменяет последовательный порт,
проверяет запрос на сохранение данных, диалог стирания и загрузку файлов.
Проверку записи на плату выполняйте отдельно.

Если Actions недоступны, распакуйте `routerbox-site-2.6.0-rc1.zip` в корне
отдельной ветки сайта, например `gh-pages`. Сохраните `.nojekyll`.
Выберите **Settings → Pages → Deploy from a branch** и корень этой ветки.
Также можно разместить каталог на HTTPS-сервере или запустить его локально.
[Демо](http://127.0.0.1:8000/) и [установщик](http://127.0.0.1:8000/install/)
используют относительные пути. ESP Web Tools загружается с того же сайта.

## Release notes for maintainers

Pull requests, pushes to `master` and manual runs on branches produce a
`routerbox-s3` artifact. A tag matching `v` plus `PROJECT_VER` publishes the
release and deploys the same build to GitHub Pages. Tags ending in `-rcN`
create prereleases. Enable Actions as the Pages source and allow tags to
deploy to `github-pages`. If deployment fails, rerun the failed jobs
to reuse the release artifacts.

The commands above run locally with PlatformIO, Node and Chromium.
Use a fresh site directory each time. The browser test simulates a serial
port and stops before writing. For branch hosting, extract the site ZIP,
including `.nojekyll`, at the root of the Pages branch. Serve that directory
over HTTPS or localhost. The demo is at `./` and the installer at `./install/`.
