package dev.routerbox.s3;

import android.app.AlertDialog;
import android.content.*;
import android.os.Bundle;
import android.view.WindowManager;
import android.widget.*;
import java.text.DateFormat;
import java.util.*;

/** Only the message text already displayed by the ntfy subscription enters this private store. */
public final class AlertHistory extends Page {
    private static SharedPreferences store(Context context) {
        return context.getSharedPreferences("alert-history",MODE_PRIVATE);
    }

    static synchronized void append(Context context, String message) {
        SharedPreferences prefs = store(context);
        if (!prefs.getBoolean("enabled",false)) return;
        String data = AlertLog.append(prefs.getString("data",""),System.currentTimeMillis(),message);
        prefs.edit().putString("data",data).apply();
    }

    private static synchronized void clear(Context context, boolean enabled) {
        store(context).edit().clear().putBoolean("enabled",enabled).apply();
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
    }

    @Override protected void onResume() {
        super.onResume();
        render();
    }

    private void render() {
        reset();
        SharedPreferences prefs = store(this);
        boolean enabled = prefs.getBoolean("enabled",false);
        title(tr("История уведомлений","Notification history"),R.drawable.bell);
        add(label(tr("На телефоне останутся время и текст до 30 последних сообщений ntfy. " +
                "Сообщения могут содержать личные данные. Отключение удалит историю.",
            "Keep the time and text of up to 30 recent ntfy messages on this phone. " +
                "Messages may contain personal information. Turning this off clears the history."),15,GRAY,false),12);
        CheckBox optIn = add(new CheckBox(this),12);
        optIn.setText(tr("Хранить историю","Save history"));
        optIn.setMinHeight(dp(48));
        optIn.setChecked(enabled);
        optIn.setOnCheckedChangeListener((button,checked) -> { clear(this,checked); render(); });
        button(tr("Назад","Back"),false,v -> finish());
        if (!enabled) return;
        button(tr("Обновить","Refresh"),false,v -> render());
        List<AlertLog> entries = AlertLog.read(prefs.getString("data",""));
        if (entries.isEmpty()) {
            add(label(tr("Сообщений пока нет","No messages yet"),15,GRAY,false),16);
            return;
        }
        button(tr("Очистить историю","Clear history"),false,v ->
            new AlertDialog.Builder(this).setTitle(tr("Удалить всю историю?","Delete all history?"))
                .setNegativeButton(android.R.string.cancel,null)
                .setPositiveButton(android.R.string.ok,(d,i) -> { clear(this,true); render(); }).show()).setTextColor(RED);
        DateFormat date = DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.MEDIUM);
        for (AlertLog entry : entries) {
            panel(12);
            add(label(date.format(new Date(entry.time)),13,GRAY,true),0);
            add(label(entry.text,15,INK,false),6);
        }
    }
}
