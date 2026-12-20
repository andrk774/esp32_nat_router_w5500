package dev.routerbox.s3;

import android.app.AlertDialog;
import android.net.Uri;
import android.nfc.*;
import android.nfc.tech.Ndef;
import java.io.IOException;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;

/** One explicit reader-mode operation. Never format tags, overwrite data or dispatch external URLs. */
final class NfcPanel {
    private final Dashboard page;
    private final NfcAdapter adapter;
    private final String panel;
    private final AtomicBoolean claimed = new AtomicBoolean();
    private volatile boolean active;
    private AlertDialog dialog;

    NfcPanel(Dashboard page, String origin) {
        this.page = page;
        adapter = NfcAdapter.getDefaultAdapter(page);
        panel = Address.panel(origin);
    }

    void choose() {
        if (adapter == null || !adapter.isEnabled()) {
            page.toast(page.tr("Для меток нужен включённый NFC","Enable NFC on a compatible phone"));
            return;
        }
        new AlertDialog.Builder(page).setTitle(page.tr("Метка NFC","NFC tag"))
            .setMessage(page.tr("При записи любой сможет прочитать адрес панели. Нужна пустая метка NDEF.\n",
                "Anyone can read the panel address on the tag. Use an empty NDEF tag.\n") + panel)
            .setNegativeButton(android.R.string.cancel,null)
            .setNeutralButton(page.tr("Прочитать","Read"),(d,i) -> start(false))
            .setPositiveButton(page.tr("Записать","Write"),(d,i) -> start(true)).show();
    }

    private void start(boolean write) {
        dialog = new AlertDialog.Builder(page)
            .setTitle(write ? page.tr("Запись адреса","Writing address") : page.tr("Чтение адреса","Reading address"))
            .setMessage(page.tr("Поднесите метку к телефону.","Hold the tag near the phone.") + (write ? "\n" + panel : ""))
            .setNegativeButton(android.R.string.cancel,null).show();
        dialog.setOnDismissListener(d -> stop());
        active = true;
        try {
            adapter.enableReaderMode(page,tag -> handle(tag,write),NfcAdapter.FLAG_READER_NFC_A |
                NfcAdapter.FLAG_READER_NFC_B | NfcAdapter.FLAG_READER_NFC_F | NfcAdapter.FLAG_READER_NFC_V,null);
        } catch (RuntimeException unavailable) {
            stop();
            page.toast(page.tr("NFC недоступен","NFC unavailable"));
        }
    }

    void stop() {
        if (!active) return;
        active = false;
        try { adapter.disableReaderMode(page); } catch (RuntimeException ignored) { }
        dialog.dismiss();
    }

    private static boolean empty(NdefMessage data) {
        return data == null || (data.getRecords().length == 1 &&
            data.getRecords()[0].getTnf() == NdefRecord.TNF_EMPTY);
    }

    private void handle(Tag tag, boolean write) {
        if (!active || !claimed.compareAndSet(false,true)) return;
        String address = null;
        try (Ndef ndef = Ndef.get(tag)) {
            if (ndef == null) throw new IOException();
            ndef.connect();
            NdefMessage current = ndef.getNdefMessage();
            if (write) {
                if (!empty(ndef.getCachedNdefMessage()) || !empty(current)) throw new IOException();
                NdefMessage data = new NdefMessage(NdefRecord.createUri(panel));
                if (!active || !ndef.isWritable() || data.getByteArrayLength() > ndef.getMaxSize())
                    throw new IOException();
                ndef.writeNdefMessage(data);
                current = ndef.getNdefMessage();
                if (!data.equals(current)) throw new IOException();
            }
            if (current == null || current.getRecords().length != 1) throw new IOException();
            NdefRecord record = current.getRecords()[0];
            if (record.getTnf() != NdefRecord.TNF_WELL_KNOWN ||
                    !Arrays.equals(record.getType(),NdefRecord.RTD_URI)) throw new IOException();
            Uri uri = record.toUri();
            if (uri != null) address = Address.tag(uri.toString());
        } catch (IOException | FormatException | RuntimeException invalid) { address = null; }
        String result = address;
        page.runOnUiThread(() -> {
            if (!active) return;
            stop();
            if (result == null) page.toast(write ?
                page.tr("Не удалось записать и проверить метку. Нужна пустая метка NDEF.",
                    "Could not write and verify. Use an empty writable NDEF tag.") :
                page.tr("Нужна одна ссылка NDEF на локальный роутер.","Expected a single NDEF URI for a local router."));
            else if (write) page.toast(page.tr("Адрес записан и проверен","Address written and verified"));
            else page.confirmAddress(result);
        });
    }
}
