package dev.routerbox.s3;

import android.content.Context;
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

    static String selected(Context ctx) {
        return Address.origin(ctx.getSharedPreferences("Dashboard",0).getString("origin","http://192.168.4.1"));
    }

    static JSONObject summary(Context ctx, String address) throws Exception {
        JSONObject data = new JSONObject(new RouterApi(address, wifi(ctx)).summary());
        if (!data.has("internet") || !data.has("clients") || !data.has("uptime") ||
            !data.optString("mode").matches("wifi|eth|rndis|ppp|ecm|off") ||
            data.getInt("clients") < 0 || data.getLong("uptime") < 0) throw new IOException();
        return data;
    }
}
