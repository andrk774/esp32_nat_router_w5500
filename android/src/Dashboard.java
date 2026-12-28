package dev.routerbox.s3;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.speech.RecognizerIntent;
import android.net.*;
import android.os.Bundle;
import android.os.Handler;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import java.text.DateFormat;
import java.util.*;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/** Only the public summary is polled. Admin sessions live in a separate activity. */
public final class Dashboard extends Page {
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private final Handler main=new Handler(android.os.Looper.getMainLooper());
    private TextView status, stamp, devices, uptime, channel, gateway, dns, internet;
    private Button choose;
    private ImageButton refresh;
    private String displayed;
    private int epoch;
    private Future<?> task;
    private boolean visible;
    private Discovery discovery;
    private NfcPanel nfc;
    private final WifiMatch wifi = new WifiMatch();
    private ConnectivityManager.NetworkCallback networks;
    private boolean manual;
    private Button discard;
    private String origin;
    static final String PINNED = "dev.routerbox.s3.PINNED_WIDGET";
    private static final int SCAN = 131, MAP = 134, VOICE = 144, CAMERA = 183;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        origin=Net.selected(this);
        manual = PINNED.equals(getIntent().getAction());
        LinearLayout bar = row(0);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.drawable.router);
        bar.addView(logo,dp(40),dp(40));
        TextView brand = label("RouterBox S3",21,INK,true);
        brand.setPadding(dp(10),0,dp(8),0);
        bar.addView(brand,new LinearLayout.LayoutParams(0,-2,1));
        refresh = tool(bar,R.drawable.refresh,tr("Обновить","Refresh"),v -> load());

        panel(12);
        layout.setBackgroundResource(R.drawable.tile);
        choose = button(origin,false,v -> profiles());
        ((LinearLayout.LayoutParams)choose.getLayoutParams()).topMargin = 0;
        choose.setTextColor(WHITE);
        choose.setBackground(touch(0x20ffffff,14));
        choose.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        choose.setCompoundDrawables(null,null,icon(R.drawable.down,20,0xff8deaff),null);
        choose.setCompoundDrawablePadding(dp(6));
        status = add(label("",25,WHITE,true),18);
        status.setGravity(Gravity.CENTER_VERTICAL);
        status.setCompoundDrawablePadding(dp(10));
        stamp = add(label("",13,0xffc5d6fa,false),6);
        View divider = add(new View(this),18);
        divider.setBackgroundColor(0x39ffffff);
        divider.getLayoutParams().height = dp(1);
        LinearLayout metrics = row(14);
        devices = metric(metrics,R.drawable.devices,tr("Устройств","Devices"));
        uptime = metric(metrics,R.drawable.clock,tr("Время работы","Uptime"));

        panel(14);
        title(tr("Состояние сети","Network status"),R.drawable.pulse);
        channel = reading(tr("Канал","Uplink"));
        gateway = reading(tr("Шлюз","Gateway"));
        dns = reading("DNS");
        internet = reading(tr("Интернет","Internet"));
        endPanel();
        Button settings = button(tr("Настройки и перенос","Settings and transfer"),true,v -> settings(false));
        settings.setCompoundDrawables(icon(R.drawable.sliders,22,WHITE),null,
            icon(R.drawable.forward,18,WHITE),null);
        settings.setCompoundDrawablePadding(dp(6));
        discard=button("",false,v->{ Transfer.erase(); transferState(); });
        discard.setTextColor(RED);
        panel(14);
        layout.setPadding(dp(8),dp(6),dp(8),dp(6));
        action(R.drawable.qr,tr("Добавить по QR-коду","Add by QR code"),v -> scan());
        action(R.drawable.nfc,tr("Метка NFC","NFC tag"),v -> {
            nfc = new NfcPanel(this,origin);
            nfc.choose();
        });
        action(R.drawable.wifi,tr("Выбор по сети Wi-Fi","Select by Wi-Fi network"),
            v -> startActivity(new Intent(this,WifiSettings.class)));
        action(R.drawable.map,tr("Карта роутеров","Router map"),v -> map());
        action(R.drawable.pulse,tr("Журнал USB · только чтение","USB log · receive only"),v -> startActivity(new Intent(this,UsbMonitor.class)));
        action(R.drawable.mic,tr("Голосовая команда","Voice command"),v -> listen());
        action(R.drawable.tile_add,tr("Плитка быстрых настроек","Quick Settings tile"),v -> StatusTile.add(this));
        action(R.drawable.wifi,tr("Поиск в сети · mDNS","Discover on Wi-Fi · mDNS"),v->{
            discovery=new Discovery(this,this::select);
            discovery.start();
        });
        action(R.drawable.bell,tr("Уведомления · ntfy","Push notifications · ntfy"),v->Alerts.configure(this));
        action(R.drawable.clock,tr("История уведомлений","Notification history"),
            v -> startActivity(new Intent(this,AlertHistory.class)));
        action(R.drawable.globe,tr("Панель в браузере","Open web panel"),v->{
            String target = origin;
            if (target.startsWith("https://")) browser(target);
            else new AlertDialog.Builder(this).setTitle("HTTP")
                .setMessage(tr("Соединение открыто. Не вводите пароли через HTTP.",
                    "This connection is unencrypted. Never enter passwords over HTTP."))
                .setPositiveButton(tr("Открыть","Open"),(d,i)->browser(target))
                .setNegativeButton(android.R.string.cancel,null).show();
        });
        endPanel();
        CheckBox offline = add(new CheckBox(this),12);
        offline.setText(tr("Сохранять последнюю сводку для просмотра без связи",
            "Save the last summary for offline viewing"));
        offline.setTextSize(15);
        offline.setTextColor(INK);
        offline.setMinHeight(dp(48));
        offline.setChecked(Net.offline(this));
        offline.setOnCheckedChangeListener((box,enabled) -> {
            Net.offline(this,enabled);
            if (!enabled) StatusWidget.reset(this);
            displayed = null;
            load();
        });
        add(label(tr("Подключитесь к Wi-Fi роутера. Обновление каждые 15 секунд. Вход администратора только по HTTPS.",
            "Join the router Wi-Fi. Updates every 15 seconds. Admin login requires HTTPS."),14,GRAY,false),16);
    }

    private TextView metric(LinearLayout parent, int resource, String title) {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        parent.addView(column,new LinearLayout.LayoutParams(0,-2,1));
        TextView name = label(title,13,0xffdae7ff,false);
        name.setCompoundDrawables(icon(resource,17,0xff8deaff),null,null,null);
        name.setCompoundDrawablePadding(dp(6));
        name.setGravity(Gravity.CENTER_VERTICAL);
        column.addView(name);
        TextView value = label("—",19,WHITE,true);
        value.setPadding(0,dp(6),0,0);
        column.addView(value);
        return value;
    }

    private TextView reading(String title) {
        LinearLayout line = row(12);
        line.addView(label(title,15,GRAY,false),new LinearLayout.LayoutParams(0,-2,4));
        TextView value = label("—",15,INK,true);
        value.setGravity(Gravity.END);
        line.addView(value,new LinearLayout.LayoutParams(0,-2,5));
        return value;
    }

    private void action(int resource, String text, View.OnClickListener handler) {
        Button item = button(text,false,handler);
        ((LinearLayout.LayoutParams)item.getLayoutParams()).topMargin = 0;
        item.setTextColor(INK);
        item.setBackground(touch(WHITE,12));
        item.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        item.setCompoundDrawables(icon(resource,21,INDIGO),null,icon(R.drawable.forward,18,GRAY),null);
        item.setCompoundDrawablePadding(dp(12));
    }

    private void browser(String target) {
        try { startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse(Address.panel(target)))); }
        catch(android.content.ActivityNotFoundException e) {
            toast(tr("Нет браузера","Browser unavailable"));
        }
    }
    private void settings(boolean diagnose) {
        if (!origin.startsWith("https://")) {
            toast(tr("Добавьте адрес HTTPS для входа","Add an HTTPS address to sign in"));
            return;
        }
        startActivity(new Intent(this,Admin.class).putExtra(Admin.DIAGNOSE,diagnose));
    }

    private void map() { startActivityForResult(new Intent(this,RouterMap.class),MAP); }

    private void scan() {
        String[] choices = {tr("Сканировать на телефоне","Scan on this phone"),
            tr("Ввести адрес","Enter address"),tr("Внешний сканер ZXing","External ZXing scanner")};
        new AlertDialog.Builder(this).setTitle(tr("Добавить по QR-коду","Add by QR code"))
            .setItems(choices,(d,i) -> {
                if (i == 0) camera();
                else if (i == 1) editor();
                else externalScan();
            }).setNegativeButton(android.R.string.cancel,null).show();
    }

    private void camera() {
        if (checkSelfPermission(android.Manifest.permission.CAMERA) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[]{android.Manifest.permission.CAMERA},CAMERA);
        else startActivityForResult(new Intent(this,Scanner.class),SCAN);
    }

    private void externalScan() {
        new AlertDialog.Builder(this).setTitle(tr("Внешний сканер ZXing","External ZXing scanner"))
            .setMessage(tr("Выберите доверенный сканер. Он получит доступ к изображению и коду.",
                "Choose a trusted scanner. It will have access to the image and code."))
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(tr("Открыть","Open"),(d,i) -> {
                try {
                    startActivityForResult(new Intent("com.google.zxing.client.android.SCAN")
                        .putExtra("SCAN_MODE","QR_CODE_MODE"),SCAN);
                } catch (ActivityNotFoundException | SecurityException unavailable) {
                    toast(tr("Нет внешнего сканера ZXing","No external ZXing scanner found"));
                    editor();
                }
            }).show();
    }

    private void listen() {
        StringBuilder message = new StringBuilder(tr(
            "Системное распознавание может использовать интернет. Не произносите пароли. Скажите одну команду.",
            "System recognition may use the internet. Never dictate passwords. Say one command."));
        for (Voice command : Voice.values()) message.append("\n• ").append(command.title(russian));
        new AlertDialog.Builder(this).setTitle(tr("Голосовая команда","Voice command"))
            .setMessage(message).setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(tr("Говорить","Speak"),(d,i) -> {
                Intent intent = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
                    .putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL,RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                    .putExtra(RecognizerIntent.EXTRA_LANGUAGE,russian ? "ru-RU" : "en-US")
                    .putExtra(RecognizerIntent.EXTRA_PREFER_OFFLINE,true)
                    .putExtra(RecognizerIntent.EXTRA_MAX_RESULTS,1);
                try { startActivityForResult(intent,VOICE); }
                catch (ActivityNotFoundException | SecurityException unavailable) {
                    toast(tr("Распознавание речи недоступно","Speech recognition unavailable"));
                }
            }).show();
    }

    private void confirmCommand(Voice command) {
        if (command == null) {
            toast(tr("Команда не распознана","Command not recognized"));
            return;
        }
        String target = origin;
        if (command == Voice.NEXT) {
            List<String> addresses = new ArrayList<>(Net.saved(this));
            if (addresses.size() == 1) {
                toast(tr("Добавьте второй роутер","Add another router first"));
                return;
            }
            Collections.sort(addresses);
            target = addresses.get((addresses.indexOf(origin) + 1) % addresses.size());
        }
        String address = target;
        String message = command == Voice.MAP ? tr("Проверить адреса на плане?","Check routers on the map?") : address;
        if (command == Voice.DIAGNOSE)
            message += tr("\nВойдите и подтвердите запуск.","\nSign in and confirm the check.");
        new AlertDialog.Builder(this).setTitle(command.title(russian)).setMessage(message)
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(tr("Продолжить","Continue"),(d,i) -> {
                if ((command == Voice.SETTINGS || command == Voice.DIAGNOSE) && !address.equals(origin)) {
                    toast(tr("Выбран другой роутер. Повторите команду.","Router changed. Repeat the command."));
                    return;
                }
                switch (command) {
                    case STATUS: load(); break;
                    case NEXT: select(address); break;
                    case MAP: map(); break;
                    case SETTINGS: settings(false); break;
                    case DIAGNOSE: settings(true); break;
                }
            }).show();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (result != RESULT_OK || data == null) return;
        try {
            if (request == MAP) {
                String address = data.getStringExtra("origin");
                if (Net.saved(this).contains(address)) select(address);
            } else if (request == SCAN) {
                String format = data.getStringExtra("SCAN_RESULT_FORMAT");
                if (format != null && !format.equals("QR_CODE")) throw new IllegalArgumentException();
                confirmAddress(Address.qr(data.getStringExtra("SCAN_RESULT")));
            } else if (request == VOICE) {
                List<String> words = data.getStringArrayListExtra(RecognizerIntent.EXTRA_RESULTS);
                confirmCommand(words == null || words.isEmpty() ? null : Voice.parse(words.get(0)));
            }
        } catch (IllegalArgumentException | ClassCastException | android.os.BadParcelableException invalid) {
            toast(request == SCAN ? tr("Нужен QR с локальным адресом HTTP или HTTPS",
                "Expected a local HTTP or HTTPS address QR") : tr("Не удалось прочесть ответ","Invalid response"));
        }
    }

    void confirmAddress(String address) {
        String note = address.startsWith("https://") ? "" :
            tr("\nHTTP не защищён. Только сводка.","\nUnencrypted HTTP. Summary only.");
        new AlertDialog.Builder(this).setTitle(tr("Добавить роутер?","Add router?"))
            .setMessage(address + note)
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(tr("Добавить","Add"),(d,i) -> select(address)).show();
    }

    private void select(String target) { select(target,null); }
    private void select(String target, String forget) {
        manual = true;
        Net.select(this,target,forget);
        if (forget != null) {
            StatusWidget.forget(this,forget);
            SpeedWidget.forget(this,forget);
        }
        origin = target;
        choose.setText(target);
        if (visible) load();
    }

    private void profiles() {
        String current = origin;
        LinkedHashSet<String> hosts=Net.saved(this);
        String[] list=hosts.toArray(new String[0]);
        AlertDialog.Builder b=new AlertDialog.Builder(this).setTitle(tr("Мои роутеры","My routers"))
            .setItems(list,(dialog,i)->select(list[i]))
            .setPositiveButton(tr("Добавить","Add"),(dialog,i)->editor());
        if (hosts.size()>1) b.setNeutralButton(tr("Забыть текущий","Forget current"),(dialog,i)->{
            if (!current.equals(origin)) { profiles(); return; }
            Vault.forget(this,origin);
            hosts.remove(origin); select(hosts.iterator().next(),origin);
        });
        b.show();
    }
    private void editor() {
        LinearLayout form = new LinearLayout(this);
        form.setPadding(dp(20),dp(8),dp(20),0);
        EditText field = field(form,"https://192.168.4.1",false);
        field.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_URI);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle(tr("Локальный IPv4","Local IPv4"))
            .setView(form).setPositiveButton("OK",null).setNegativeButton(android.R.string.cancel,null).show();
        dialog.getButton(-1).setOnClickListener(v->{
            try { select(Address.origin(field.getText().toString())); dialog.dismiss(); }
            catch(IllegalArgumentException e) { field.setError(tr("Проверьте адрес и порт","Check address and port")); }
        });
    }
    private void check(TextView view, Object result) {
        boolean tested = result instanceof Boolean;
        boolean online = Boolean.TRUE.equals(result);
        view.setText(!tested ? "—" : online ? tr("Доступен","Online") : tr("Недоступен","Offline"));
        view.setTextColor(!tested ? GRAY : online ? GREEN : RED);
    }

    private void headline(Display state) {
        status.setText(state.title(russian));
        status.setCompoundDrawables(icon(R.drawable.wifi,25,state.accent),null,null,null);
    }

    private void watchWifi() {
        if (!WifiSettings.enabled(this)) return;
        ConnectivityManager cm = getSystemService(ConnectivityManager.class);
        if (cm == null) return;
        networks = new ConnectivityManager.NetworkCallback() {
            @Override public void onAvailable(Network network) { changed(); }
            @Override public void onLost(Network network) { changed(); }
            private void changed() {
                main.postDelayed(() -> {
                    if (networks == this && visible && hasWindowFocus() && matchWifi()) load();
                },500);
            }
        };
        try {
            cm.registerNetworkCallback(new NetworkRequest.Builder()
                .addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
                .addCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VPN).build(),networks,main);
        } catch (RuntimeException unavailable) { networks = null; }
    }

    private boolean matchWifi() {
        String target = WifiSettings.match(this,wifi);
        if (manual || target == null || target.equals(origin)) return false;
        Net.select(this,target,null);
        origin = target;
        choose.setText(target);
        toast(tr("Выбран по Wi-Fi · ","Selected by Wi-Fi · ") + target);
        return true;
    }

    private void load() {
        if (visible && (manual || displayed == null || hasWindowFocus())) matchWifi();
        manual = false;
        main.removeCallbacksAndMessages(null);
        int request = ++epoch;
        String address = origin;
        refresh.setEnabled(false);
        refresh.setAlpha(0.5f);
        if (!address.equals(displayed)) {
            Snapshot saved = Net.cached(this,address);
            headline(Display.CHECKING);
            readings(saved,true);
            stamp.setText(saved == null ? tr("Обновление…","Refreshing…") : savedAt(saved));
            displayed = address;
        }
        if (task != null) task.cancel(true);
        task = worker.submit(() -> {
            try { Snapshot data = Net.refresh(this,address); main.post(() -> show(request,data)); }
            catch(Exception e) { main.post(() -> show(request,null)); }
        });
    }

    private void readings(Snapshot data, boolean stale) {
        check(gateway,data == null ? null : data.gateway);
        check(dns,data == null ? null : data.dns);
        check(internet,data == null ? null : data.internet);
        if (stale) {
            gateway.setTextColor(GRAY);
            dns.setTextColor(GRAY);
            internet.setTextColor(GRAY);
        }
        devices.setText(data == null ? "—" : String.valueOf(data.clients));
        uptime.setText(data == null ? "—" : Display.uptime(data.uptime,russian));
        channel.setText(data == null ? "—" : Display.mode(data.mode,russian));
    }

    private String savedAt(Snapshot snapshot) {
        return tr("Архив · ","Saved · ") + DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.MEDIUM)
            .format(new Date(snapshot.at));
    }

    private void show(int request, Snapshot data) {
        if (!visible || epoch != request) return;
        refresh.setEnabled(true);
        refresh.setAlpha(1f);
        transferState();
        StatusWidget.display(this,origin,data);
        headline(Display.state(data != null,data == null ? null : data.internet));
        Snapshot last = data == null ? Net.cached(this,origin) : data;
        readings(last,data == null);
        if (data != null) stamp.setText(tr("Обновлено в ","Updated at ") +
            DateFormat.getTimeInstance().format(new Date(data.at)));
        else stamp.setText((last == null ? "" : savedAt(last) + "\n") +
            tr("Проверьте Wi-Fi, адрес и сертификат","Check Wi-Fi, address and certificate"));
        main.postDelayed(this::load,15000);
    }
    private void transferState() {
        RouterApi.Copy copy=Transfer.current();
        discard.setVisibility(copy==null?View.GONE:View.VISIBLE);
        if (copy!=null) discard.setText(tr("Удалить копию из памяти","Discard copy from")+" "+copy.source);
    }
    @Override public void onRequestPermissionsResult(int request,String[] permissions,int[] grants) {
        super.onRequestPermissionsResult(request,permissions,grants);
        if (request == CAMERA) {
            if (grants.length > 0 && grants[0] == android.content.pm.PackageManager.PERMISSION_GRANTED) camera();
            else toast(tr("Нет доступа к камере. Введите адрес вручную.",
                "Camera access denied. Enter the address manually."));
        }
        if (request==Alerts.PERMISSION && grants.length>0) {
            if (grants[0]==android.content.pm.PackageManager.PERMISSION_GRANTED) Alerts.configure(this);
            else toast(tr("Уведомления отключены","Notifications disabled"));
        }
    }
    @Override protected void onResume(){
        super.onResume();
        visible = true;
        watchWifi();
        origin = Net.selected(this);
        choose.setText(origin);
        displayed = null;
        transferState();
        load();
    }
    @Override protected void onStop(){ if(discovery!=null) discovery.cancel(); super.onStop(); }
    @Override protected void onPause(){
        visible = false;
        if (nfc != null) nfc.stop();
        if (networks != null) {
            try { getSystemService(ConnectivityManager.class).unregisterNetworkCallback(networks); }
            catch (RuntimeException ignored) { }
            networks = null;
        }
        epoch++;
        if (task != null) task.cancel(true);
        main.removeCallbacksAndMessages(null);
        super.onPause();
    }
    @Override protected void onDestroy(){ worker.shutdownNow(); super.onDestroy(); }
}
