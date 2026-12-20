package dev.routerbox.s3;

import android.Manifest;
import android.app.*;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.*;
import android.view.WindowManager;
import android.widget.*;
import java.io.*;
import java.net.*;
import java.util.Locale;
import org.json.JSONObject;

/** User-started, receive-only subscription to a private LAN ntfy topic. */
public final class Alerts extends Service {
    private static final String LISTENER = "ntfy-listener", MESSAGES = "ntfy-events", STOP = "stop";
    private static final int STATUS = 41, MESSAGE = 42;
    static final int PERMISSION = 81;
    // Dashboard and Service run in the same process. Never parcel the token into an intent.
    private static Subscription pending;
    private static boolean running;
    private volatile HttpURLConnection connection;
    private volatile boolean stopped;
    private Thread listener;
    private NotificationManager manager;
    private final boolean ru = Locale.getDefault().getLanguage().equals("ru");

    private static final class Subscription {
        final URL url;
        final String authorization;
        Subscription(String topic, String token) throws Exception {
            url = Events.stream(topic);
            authorization = Events.bearer(token);
        }
    }

    static void configure(Dashboard page) {
        Intent service = new Intent(page,Alerts.class);
        if (running || pending != null) {
            new AlertDialog.Builder(page).setTitle(page.tr("Отключить уведомления?","Stop notifications?"))
                .setPositiveButton(android.R.string.ok,(d,i) -> { pending = null; page.stopService(service); })
                .setNegativeButton(android.R.string.cancel,null).show();
            return;
        }
        if (Build.VERSION.SDK_INT >= 33 &&
                page.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            page.requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},PERMISSION);
            return;
        }
        LinearLayout form = new LinearLayout(page);
        form.setOrientation(LinearLayout.VERTICAL);
        form.setPadding(page.dp(20),page.dp(8),page.dp(20),0);
        EditText topic = page.field(form,"https://192.168.4.2/routerbox",false);
        EditText token = page.field(form,page.tr("Токен чтения ntfy","ntfy read token"),true);
        AlertDialog dialog = new AlertDialog.Builder(page).setTitle(page.tr("Уведомления ntfy","ntfy alerts"))
            .setMessage(page.tr("Укажите закрытую тему Companion в своей сети. Токен хранится в памяти до отключения.",
                "Use a private Companion topic on your LAN. The token stays in memory until stopped."))
            .setView(form).setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(page.tr("Включить","Start"),null).create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.show();
        dialog.getButton(-1).setOnClickListener(v -> {
            try {
                pending = new Subscription(topic.getText().toString(),token.getText().toString());
                page.startForegroundService(service);
                token.setText("");
                dialog.dismiss();
            } catch (Exception e) {
                pending = null;
                page.toast(page.tr("Проверьте адрес HTTPS, тему, токен и разрешения.",
                    "Check HTTPS address, topic, token and permissions."));
            }
        });
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        Subscription sub = pending;
        pending = null;
        if (sub == null || intent == null || STOP.equals(intent.getAction()) || running) {
            stopSelf();
            return START_NOT_STICKY;
        }
        manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel(LISTENER,ru ? "Подключение ntfy" : "ntfy connection",
            NotificationManager.IMPORTANCE_LOW));
        manager.createNotificationChannel(new NotificationChannel(MESSAGES,ru ? "События роутера" : "Router events",
            NotificationManager.IMPORTANCE_DEFAULT));
        try {
            startForeground(STATUS,status(ru ? "Подключение…" : "Connecting…"));
        } catch (RuntimeException unavailable) {
            stopSelf();
            return START_NOT_STICKY;
        }
        running = true;
        listener = new Thread(() -> {
            try { listen(sub); }
            finally { if (!stopped) stopSelf(); }
        },"routerbox-ntfy");
        listener.start();
        return START_NOT_STICKY;
    }

    private Notification.Builder notification(String channel, String text) {
        return new Notification.Builder(this,channel).setContentTitle("RouterBox S3 · ntfy")
            .setSmallIcon(R.drawable.notification).setContentText(text)
            .setContentIntent(StatusWidget.dashboard(this)).setVisibility(Notification.VISIBILITY_SECRET);
    }
    private Notification status(String text) {
        PendingIntent stop = PendingIntent.getService(this,0,new Intent(this,Alerts.class).setAction(STOP),
            PendingIntent.FLAG_IMMUTABLE);
        return notification(LISTENER,text).setOngoing(true).setOnlyAlertOnce(true)
            .addAction(new Notification.Action.Builder(null,ru ? "Отключить" : "Stop",stop).build()).build();
    }
    private void message(String text) {
        if (!text.isEmpty()) manager.notify(MESSAGE,notification(MESSAGES,text).setAutoCancel(true)
            .setStyle(new Notification.BigTextStyle().bigText(text)).build());
    }

    private void listen(Subscription sub) {
        Thread thread = Thread.currentThread();
        while (!stopped && !thread.isInterrupted()) {
            try {
                HttpURLConnection c = RouterApi.connect(Net.wifi(this),sub.url,90000);
                connection = c;
                if (stopped) return;
                c.setRequestProperty("Authorization",sub.authorization);
                c.setRequestProperty("Accept","application/x-ndjson, application/json");
                int code = c.getResponseCode();
                if (stopped) return;
                if (code != 200) {
                    if (code >= 300 && code < 500) {
                        message(ru ? "Подписка отклонена. Проверьте тему и токен." :
                            "Subscription rejected. Check topic and token.");
                        return;
                    }
                    throw new IOException();
                }
                manager.notify(STATUS,status(ru ? "Ожидание событий" : "Listening for events"));
                try (InputStream in = new BufferedInputStream(c.getInputStream())) {
                    String line;
                    while (!stopped && !thread.isInterrupted()) {
                        line = Events.line(in);
                        if (stopped || line == null) break;
                        JSONObject event = new JSONObject(line);
                        String text = Events.message(sub.url,event.optString("event"),
                            event.optString("topic"),event.optString("message",""));
                        if (!text.isEmpty() && !stopped) {
                            message(text);
                            AlertHistory.append(this,text);
                        }
                    }
                }
            } catch (Exception ignored) {
                // Connection errors must never include URLs, tokens or messages in logs.
            } finally {
                if (connection != null) connection.disconnect();
                connection = null;
            }
            if (stopped || thread.isInterrupted()) return;
            manager.notify(STATUS,status(ru ? "Повтор через 30 секунд" : "Retrying in 30 seconds"));
            try { Thread.sleep(30000); } catch (InterruptedException stop) { return; }
        }
    }

    @Override public void onTimeout(int startId, int fgsType) { stopSelf(); }
    @Override public void onDestroy() {
        stopped = true;
        running = false;
        if (listener != null) listener.interrupt();
        HttpURLConnection open = connection;
        if (open != null) new Thread(open::disconnect).start();
        stopForeground(STOP_FOREGROUND_REMOVE);
        super.onDestroy();
    }
}
