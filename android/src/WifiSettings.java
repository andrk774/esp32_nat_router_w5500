package dev.routerbox.s3;

import android.Manifest;
import android.app.AlertDialog;
import android.content.*;
import android.content.pm.PackageManager;
import android.location.LocationManager;
import android.net.wifi.*;
import android.os.Bundle;
import android.widget.*;
import java.util.*;

/** A foreground-only SSID lookup. Never request a scan, change networks or launch the app in the background. */
public final class WifiSettings extends Page {
    private static final int LOCATION = 182;
    private static final String PREFIX = "wifi:";

    private static Map<String,String> links(Context ctx) {
        Map<String,String> saved = new LinkedHashMap<>();
        SharedPreferences profiles = Net.profiles(ctx);
        for (String router : Net.saved(ctx)) {
            String key = profiles.getString(PREFIX + router,null);
            if (key != null) saved.put(router,key);
        }
        return saved;
    }

    @SuppressWarnings("deprecation")
    private static String current(Context ctx) {
        if (ctx.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED)
            return null;
        try {
            if (android.os.Build.VERSION.SDK_INT >= 28 &&
                    !ctx.getSystemService(LocationManager.class).isLocationEnabled()) return null;
            // This API returns the primary Wi-Fi even when mobile data is the default route.
            WifiManager wifi = ctx.getApplicationContext().getSystemService(WifiManager.class);
            WifiInfo info = wifi == null ? null : wifi.getConnectionInfo();
            if (info == null || info.getSupplicantState() != SupplicantState.COMPLETED) return null;
            return WifiMatch.name(info.getSSID());
        } catch (RuntimeException unavailable) { return null; }
    }

    static boolean enabled(Context ctx) {
        return !links(ctx).isEmpty() &&
            ctx.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED;
    }

    static String match(Context ctx, WifiMatch matcher) {
        Map<String,String> saved = links(ctx);
        return matcher.transition(saved.isEmpty() ? null : current(ctx),saved);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        render();
    }

    private void render() {
        reset();
        String router = Net.selected(this);
        title(tr("Выбор по сети Wi-Fi","Select by Wi-Fi network"),R.drawable.wifi);
        add(label(tr("На главном экране приложение выберет роутер при подключении к знакомой сети. " +
            "Android требует точную геолокацию для чтения имени сети. На телефоне хранится хеш имени. " +
            "Имя можно подделать. Перед входом проверяйте адрес и сертификат.",
            "When the dashboard is open, joining a linked network selects its router. " +
            "Android requires precise location access to read the network name. Its hash stays on this phone. " +
            "Names can be spoofed. Check the address and certificate before signing in."),15,GRAY,false),12);
        panel(16);
        add(label(router,16,INK,true),0);
        button(tr("Привязать текущую сеть","Link current network"),true,v -> {
            if (checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED)
                requestPermissions(new String[]{Manifest.permission.ACCESS_COARSE_LOCATION,
                    Manifest.permission.ACCESS_FINE_LOCATION},LOCATION);
            else confirm();
        });
        endPanel();
        Map<String,String> saved = links(this);
        add(label(saved.isEmpty() ? tr("Автовыбор выключен","Automatic selection is off") :
            tr("Нажмите адрес, чтобы удалить привязку","Tap an address to remove its link"),15,GRAY,false),18);
        for (String target : saved.keySet()) {
            button(target,false,v -> {
                Net.profiles(this).edit().remove(PREFIX + target).apply();
                render();
            });
        }
        button(tr("Назад","Back"),false,v -> finish());
    }

    @Override public void onRequestPermissionsResult(int id, String[] permissions, int[] grants) {
        super.onRequestPermissionsResult(id,permissions,grants);
        if (id == LOCATION) confirm();
    }

    private void confirm() {
        String name = current(this);
        if (name == null) {
            toast(tr("Подключитесь к Wi-Fi, включите геолокацию и разрешите точное местоположение.",
                "Connect to Wi-Fi, enable Location and grant precise location access."));
            return;
        }
        String router = Net.selected(this);
        new AlertDialog.Builder(this).setTitle(tr("Привязать сеть?","Link network?"))
            .setMessage("«" + name + "»\n" + router + "\n\n" +
                tr("Старые привязки этой сети и адреса будут заменены.",
                    "Existing links for this network and address will be replaced."))
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(tr("Привязать","Link"),(d,i) -> {
                if (!name.equals(current(this)) || !Net.saved(this).contains(router)) {
                    toast(tr("Сеть или адрес изменились","Network or address changed"));
                    return;
                }
                String key = WifiMatch.key(name);
                SharedPreferences.Editor edit = Net.profiles(this).edit();
                for (Map.Entry<String,String> entry : links(this).entrySet()) {
                    if (entry.getValue().equals(key)) edit.remove(PREFIX + entry.getKey());
                }
                edit.putString(PREFIX + router,key).apply();
                render();
            }).show();
    }
}
