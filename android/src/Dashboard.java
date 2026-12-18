package dev.routerbox.s3;

import android.app.AlertDialog;
import android.content.Intent;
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
import org.json.JSONObject;

/** Only the public summary is polled. Admin sessions live in a separate activity. */
public final class Dashboard extends Page {
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private final Handler main=new Handler(android.os.Looper.getMainLooper());
    private TextView status, stamp, devices, uptime, channel, gateway, dns, internet;
    private Button choose;
    private ImageButton refresh;
    private String displayed;
    private int epoch;
    private boolean visible;
    private Discovery discovery;
    private Button discard;
    private String origin;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        origin=Net.selected(this);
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
        Button settings = button(tr("Настройки и перенос","Settings and transfer"),true,v -> {
            if (!origin.startsWith("https://")) {
                toast(tr("Добавьте адрес HTTPS для входа","Add an HTTPS address to sign in"));
                return;
            }
            startActivity(new Intent(this,Admin.class));
        });
        settings.setCompoundDrawables(icon(R.drawable.sliders,22,WHITE),null,
            icon(R.drawable.forward,18,WHITE),null);
        settings.setCompoundDrawablePadding(dp(6));
        discard=button("",false,v->{ Transfer.erase(); transferState(); });
        discard.setTextColor(RED);
        panel(14);
        layout.setPadding(dp(8),dp(6),dp(8),dp(6));
        action(R.drawable.wifi,tr("Поиск в сети · mDNS","Discover on Wi-Fi · mDNS"),v->{
            discovery=new Discovery(this,address->select(address,saved()));
            discovery.start();
        });
        action(R.drawable.bell,tr("Уведомления · ntfy","Push notifications · ntfy"),v->Alerts.configure(this));
        action(R.drawable.globe,tr("Панель в браузере","Open web panel"),v->{
            if (origin.startsWith("https://")) browser();
            else new AlertDialog.Builder(this).setTitle("HTTP")
                .setMessage(tr("Соединение открыто. Не вводите пароли через HTTP.",
                    "This connection is unencrypted. Never enter passwords over HTTP."))
                .setPositiveButton(tr("Открыть","Open"),(d,i)->browser())
                .setNegativeButton(android.R.string.cancel,null).show();
        });
        endPanel();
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

    private void browser() {
        try { startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse(origin+"/router"))); }
        catch(android.content.ActivityNotFoundException e) {
            toast(tr("Нет браузера","Browser unavailable"));
        }
    }
    private LinkedHashSet<String> saved() {
        LinkedHashSet<String> hosts=new LinkedHashSet<>(); hosts.add(origin);
        hosts.addAll(getPreferences(0).getStringSet("hosts",Collections.emptySet())); return hosts;
    }
    private void select(String target,Set<String> hosts){
        origin=target; hosts.add(target);
        getPreferences(0).edit().putString("origin",origin).putStringSet("hosts",hosts).apply();
        choose.setText(origin); load();
    }
    private void profiles() {
        LinkedHashSet<String> hosts=saved();
        String[] list=hosts.toArray(new String[0]);
        AlertDialog.Builder b=new AlertDialog.Builder(this).setTitle(tr("Мои роутеры","My routers"))
            .setItems(list,(dialog,i)->select(list[i],hosts))
            .setPositiveButton(tr("Добавить","Add"),(dialog,i)->editor(hosts));
        if (hosts.size()>1) b.setNeutralButton(tr("Забыть текущий","Forget current"),(dialog,i)->{
            Vault.forget(this,origin);
            hosts.remove(origin); select(hosts.iterator().next(),hosts);
        });
        b.show();
    }
    private void editor(Set<String> hosts) {
        LinearLayout form = new LinearLayout(this);
        form.setPadding(dp(20),dp(8),dp(20),0);
        EditText field = field(form,"https://192.168.4.1",false);
        field.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_URI);
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle(tr("Локальный IPv4","Local IPv4"))
            .setView(form).setPositiveButton("OK",null).setNegativeButton(android.R.string.cancel,null).show();
        dialog.getButton(-1).setOnClickListener(v->{
            try { select(Address.origin(field.getText().toString()),hosts); dialog.dismiss(); }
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

    private void load() {
        main.removeCallbacksAndMessages(null);
        int request = ++epoch;
        String address = origin;
        refresh.setEnabled(false);
        refresh.setAlpha(0.5f);
        stamp.setText(tr("Обновление…","Refreshing…"));
        // Keep the last readings during automatic refreshes on the same router.
        if (!address.equals(displayed)) {
            headline(Display.CHECKING);
            readings(null);
            displayed = address;
        }
        worker.execute(() -> {
            try { JSONObject data = Net.summary(this,address); main.post(() -> show(request,data)); }
            catch(Exception e) { main.post(() -> show(request,null)); }
        });
    }

    private void readings(JSONObject data) {
        check(gateway,data == null ? null : data.opt("gatewayOk"));
        check(dns,data == null ? null : data.opt("dnsOk"));
        check(internet,data == null ? null : data.opt("internet"));
        devices.setText(data == null ? "—" : String.valueOf(data.optInt("clients")));
        uptime.setText(data == null ? "—" : Display.uptime(data.optLong("uptime"),russian));
        channel.setText(data == null ? "—" : Display.mode(data.optString("mode"),russian));
    }

    private void show(int request, JSONObject data) {
        if (!visible || epoch != request) return;
        refresh.setEnabled(true);
        refresh.setAlpha(1f);
        transferState();
        StatusWidget.display(this,origin,data);
        headline(Display.state(data != null,data == null ? null : data.opt("internet")));
        readings(data);
        stamp.setText(data == null ? tr("Проверьте Wi-Fi, адрес и сертификат","Check Wi-Fi, address and certificate")
            : tr("Обновлено в ","Updated at ") + DateFormat.getTimeInstance().format(new Date()));
        main.postDelayed(this::load,15000);
    }
    private void transferState() {
        RouterApi.Copy copy=Transfer.current();
        discard.setVisibility(copy==null?View.GONE:View.VISIBLE);
        if (copy!=null) discard.setText(tr("Удалить копию из памяти","Discard copy from")+" "+copy.source);
    }
    @Override public void onRequestPermissionsResult(int request,String[] permissions,int[] grants) {
        super.onRequestPermissionsResult(request,permissions,grants);
        if (request==Alerts.PERMISSION && grants.length>0) {
            if (grants[0]==android.content.pm.PackageManager.PERMISSION_GRANTED) Alerts.configure(this);
            else toast(tr("Уведомления отключены","Notifications disabled"));
        }
    }
    @Override protected void onResume(){ super.onResume(); visible=true; transferState(); load(); }
    @Override protected void onStop(){ if(discovery!=null) discovery.cancel(); super.onStop(); }
    @Override protected void onPause(){ visible=false; epoch++; main.removeCallbacksAndMessages(null); super.onPause(); }
    @Override protected void onDestroy(){ worker.shutdownNow(); super.onDestroy(); }
}
