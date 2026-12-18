# OTA · RouterBox S3 2.7

> **Изменения в 2.8** — локальные копии шифруются. Установка требует маркера совместимой платы. Для возврата к 2.7 нужен USB. См. [Обслуживание](../28/maintenance.md).
>
> **Changes in 2.8** — local snapshots are encrypted and incoming OTA images require a matching board marker. Use USB to return to 2.7. See [Maintenance](../28/maintenance.md).

## Русский

Для универсальной прошивки нужен совместимый загрузчик с откатом, два слота по 4 МиБ, рабочая PSRAM и пароль администратора. Сохраните также зашифрованную копию настроек на компьютере. Работайте через доверенную локальную сеть. Не отключайте питание.

* В панели **Обновление прошивки** оставьте тег пустым для последнего стабильного релиза или укажите более новый тег, например `v2.7.0-rc2`. Нажмите **Установить с GitHub** и подтвердите действие. Нужны синхронизация времени и интернет. Устройство получает метаданные только из `andrk774/esp32_nat_router_w5500` по HTTPS. Оно проверяет имя, размер, SHA-256 из GitHub API, целевой чип, проект и версию. При отсутствии подходящего файла или контрольной суммы установка отменяется.
* По умолчанию ключ не задан. Для загрузки без подписи с GitHub требуется явное согласие администратора. SHA-256 подтверждает совпадение с файлом на GitHub, но не личность автора. Для ручной установки обычного файла `.bin` через `/config` проверьте его источник самостоятельно. В этом режиме возможен ручной откат версии.
* Чтобы требовать подпись, получите открытый ключ издателя по независимому доверенному каналу. Введите **только открытый ключ** P-256 в формате SPKI DER, 182 шестнадцатеричных знака. Подтвердите привязку и сверьте отпечаток SHA-256. После этого обе процедуры принимают только более новые `.signed.bin`, подписанные соответствующим закрытым ключом. Перед привязкой убедитесь, что издатель выпускает такие файлы. Отсутствующая или неверная подпись блокирует запись. Обычный импорт настроек ключ не меняет. Для удаления привязки нужен аппаратный сброс к заводским настройкам. Полное стирание NVS также удаляет ключ. Это программная защита OTA, она не включает Secure Boot.
* Перед записью во второй слот роутер сохраняет настройки, включая пароли, в локальном FAT-разделе, проверяет CRC и повторно читает копию. При сбое копирования обновление отменяется. Копия не зашифрована на устройстве и не отправляется на GitHub. Следующее обновление заменит её. После перезагрузки действует штатная проверка прошивки. При необходимости нажмите **Восстановить настройки до OTA**, войдите со старым паролем и подтвердите настройки за 180 секунд. Без подтверждения вернутся настройки, действовавшие перед восстановлением.

## English

Universal firmware requires a compatible rollback bootloader, two 4 MiB slots, working PSRAM and an administrator password. Keep a separate encrypted settings export on your computer. Use a trusted local network and keep power connected.

* In **Firmware update**, leave the tag empty for the latest stable release or enter a newer tag such as `v2.7.0-rc2`. Choose **Install from GitHub** and confirm. Internet and a synchronized clock are required. The device fetches metadata only from `andrk774/esp32_nat_router_w5500` over HTTPS. It checks the asset name, size, GitHub API SHA-256 digest, chip, project and version. A missing matching asset or digest stops installation.
* No key is enrolled by default. An unsigned GitHub download requires explicit administrator consent. SHA-256 checks consistency with GitHub’s copy and cannot authenticate the publisher independently. Verify the source of a manual plain `.bin` upload through `/config` yourself. Manual downgrades are possible in this mode.
* To require signatures, obtain the publisher’s public key through an independent trusted channel. Enter **only the public key** as P-256 SPKI DER, 182 hex digits. Confirm enrollment and check the SHA-256 fingerprint. Both paths now require a newer `.signed.bin` signed by that key. Ensure your publisher supplies these files before enrollment. A missing or invalid signature blocks writing. Ordinary settings imports preserve the key. A physical factory reset clears enrollment. Erasing all NVS also clears it. This application-level OTA policy does not enable Secure Boot.
* Before writing the inactive slot, the router saves settings including passwords to local FAT storage, reads them back and validates the CRC. A backup failure cancels installation. This local copy is unencrypted and stays on the router until replaced by another update or erased by factory reset. The existing firmware trial runs after reboot. To recover settings, choose **Restore pre-OTA settings**, sign in with the old password and confirm within 180 seconds. Otherwise the router reverts to the settings in use immediately before restoration.

## Подпись выпуска / Signing a release

Издатель использует существующий закрытый ключ P-256 вне репозитория. Публикуйте только подписанный файл и открытый ключ. Для привязки используйте вывод первой команды. Вторая команда выводит отпечаток.

The publisher uses an existing P-256 private key outside the repository. Publish only the signed image and public key. The first command outputs the public key for enrollment. The second outputs its fingerprint.

```sh
openssl pkey -in /secure/key.pem -pubout -outform DER | xxd -p -c 91
openssl pkey -in /secure/key.pem -pubout -outform DER | openssl dgst -sha256
python3 tools/distribution/sign.py /secure/key.pem firmware.bin esp32-s3-router-2.7.0-rc2.signed.bin
```

Замените номер версии и загрузите файл в соответствующий релиз. Обычный образ остаётся отдельным файлом для USB. Replace the version and attach the output to its matching release. Keep the ordinary USB image separate.

Формат файла / file format: `firmware.bin || ECDSA-P256-SHA256(firmware.bin) in DER || signature length (1 byte) || RB27SIG1`.
