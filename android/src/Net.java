package dev.routerbox.s3;

import android.content.Context;
import android.content.SharedPreferences;
import java.util.*;
import android.net.*;
import java.io.IOException;
import java.net.*;
import org.json.JSONObject;

/** Never fall back to mobile data or route local credentials through a proxy. */
final class Net {
    static RouterApi.Link wifi(Context ctx) throws IOException {
        ConnectivityManager cm = ctx.getSystemService(ConnectivityManager.class);
        for (Network network : cm.getAllNetworks()) {
            NetworkCapabilities caps = cm.getNetworkCapabilities(network);
            if (caps != null && caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) &&
                caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_NOT_VPN)) {
                return url -> (HttpURLConnection)network.openConnection(url, java.net.Proxy.NO_PROXY);
            }
        }
        throw new IOException();
    }

    // Use the same file in both package IDs. Activity.getPreferences() uses the class name
    // relative to the package, which changes when aapt2 renames the release package.
    static SharedPreferences profiles(Context ctx) {
        return ctx.getSharedPreferences("Dashboard",0);
    }

    static String selected(Context ctx) {
        return Address.origin(profiles(ctx).getString("origin","http://192.168.4.1"));
    }

    static LinkedHashSet<String> saved(Context ctx) {
        LinkedHashSet<String> hosts = new LinkedHashSet<>();
        hosts.add(selected(ctx));
        hosts.addAll(new TreeSet<>(profiles(ctx).getStringSet("hosts",Collections.emptySet())));
        return hosts;
    }

    static synchronized void select(Context ctx, String target, String forget) {
        LinkedHashSet<String> hosts = saved(ctx);
        hosts.add(Address.origin(target));
        SharedPreferences.Editor edit = profiles(ctx).edit();
        if (forget != null) {
            hosts.remove(forget);
            edit.remove("pin:" + forget).remove("wifi:" + forget);
            cache(ctx).edit().remove(forget).apply();
        }
        edit.putString("origin",target).putStringSet("hosts",hosts).apply();
    }

    private static SharedPreferences cache(Context ctx) {
        return ctx.getSharedPreferences("public-snapshots",0);
    }

    static boolean offline(Context ctx) { return cache(ctx).getBoolean("enabled",false); }

    static synchronized void offline(Context ctx, boolean enabled) {
        cache(ctx).edit().clear().putBoolean("enabled",enabled).apply();
    }

    static Snapshot cached(Context ctx, String origin) {
        return offline(ctx) ? Snapshot.restore(cache(ctx).getString(origin,null)) : null;
    }

    /** Saving is opt-in. Ignore late responses for routers that have been forgotten. */
    static Snapshot refresh(Context ctx, String origin) throws Exception {
        Snapshot data = summary(ctx,origin);
        synchronized (Net.class) {
            if (offline(ctx) && saved(ctx).contains(origin))
                cache(ctx).edit().putString(origin,data.encode()).apply();
        }
        return data;
    }

    static Snapshot summary(Context ctx, String address) throws Exception {
        JSONObject data = new JSONObject(new RouterApi(address, wifi(ctx)).summary());
        if (!data.has("internet")) throw new IOException();
        return Snapshot.capture(System.currentTimeMillis(),data.optString("mode"),
            data.opt("clients"),data.opt("uptime"),value(data,"internet"),value(data,"gatewayOk"),value(data,"dnsOk"));
    }

    private static Object value(JSONObject data, String key) {
        return data.isNull(key) ? null : data.opt(key);
    }
}
