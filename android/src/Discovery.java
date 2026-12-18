package dev.routerbox.s3;

import android.app.AlertDialog;
import android.net.nsd.*;
import android.os.*;
import android.widget.ArrayAdapter;
import java.net.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;

/** Manual DNS-SD search, serialized to support the single resolver on API 26. */
final class Discovery {
    private final Dashboard page;
    private final Consumer<String> select;
    private final NsdManager manager;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final List<NsdManager.DiscoveryListener> listeners = new ArrayList<>();
    private final Queue<NsdServiceInfo> queue = new ArrayDeque<>();
    private final Set<String> checked = new HashSet<>();
    private final ExecutorService checks = Executors.newFixedThreadPool(2);
    private final ArrayAdapter<String> found;
    private AlertDialog dialog;
    private boolean done, resolving;

    Discovery(Dashboard page, Consumer<String> select) {
        this.page = page;
        this.select = select;
        manager = page.getSystemService(NsdManager.class);
        found = new ArrayAdapter<>(page,android.R.layout.simple_list_item_1);
    }

    void start() {
        dialog = new AlertDialog.Builder(page)
            .setTitle(page.tr("Поиск роутеров…","Looking for routers…"))
            .setAdapter(found,(d,i) -> select.accept(found.getItem(i)))
            .setNegativeButton(android.R.string.cancel,null).show();
        dialog.setOnDismissListener(d -> stop());
        search("_https._tcp.");
        search("_http._tcp.");
        main.postDelayed(() -> {
            stop();
            dialog.setTitle(found.isEmpty() ? page.tr("Нет роутеров. Добавьте IP вручную.",
                "No routers found. Add the IP manually.") : page.tr("Выберите адрес","Select an address"));
        },15000);
    }

    private void search(String type) {
        if (manager == null) return;
        NsdManager.DiscoveryListener listener = new NsdManager.DiscoveryListener() {
            public void onDiscoveryStarted(String t) {}
            public void onDiscoveryStopped(String t) {}
            public void onStartDiscoveryFailed(String t,int error) {}
            public void onStopDiscoveryFailed(String t,int error) {}
            public void onServiceLost(NsdServiceInfo info) {}
            public void onServiceFound(NsdServiceInfo info) {
                main.post(() -> {
                    if (done || queue.size() >= 32) return;
                    queue.add(info);
                    resolve();
                });
            }
        };
        try {
            manager.discoverServices(type,NsdManager.PROTOCOL_DNS_SD,listener);
            listeners.add(listener);
        } catch (RuntimeException ignored) { /* Manual IPv4 remains available. */ }
    }

    private void resolve() {
        if (done || resolving || queue.isEmpty()) return;
        NsdServiceInfo service = queue.remove();
        boolean tls = service.getServiceType().startsWith("_https.");
        resolving = true;
        try {
            manager.resolveService(service,new NsdManager.ResolveListener() {
                public void onResolveFailed(NsdServiceInfo info,int error) { main.post(() -> next(null,tls)); }
                public void onServiceResolved(NsdServiceInfo info) { main.post(() -> next(info,tls)); }
            });
        } catch (RuntimeException ignored) { next(null,tls); }
    }

    private void next(NsdServiceInfo info, boolean tls) {
        if (done) return;
        resolving = false;
        if (info != null) {
            List<InetAddress> hosts = Build.VERSION.SDK_INT >= 34 ? info.getHostAddresses() :
                Collections.singletonList(info.getHost());
            for (InetAddress host : hosts) {
                if (!(host instanceof Inet4Address) || checked.size() >= 24) continue;
                try {
                    String address = Address.discovered(tls,host.getHostAddress(),info.getPort());
                    if (checked.add(address)) checks.execute(() -> {
                        try {
                            Net.summary(page,address);
                            main.post(() -> { if (!done) found.add(address); });
                        } catch (Exception ignored) { /* Unverified service. */ }
                    });
                } catch (IllegalArgumentException ignored) { /* Outside private IPv4 space. */ }
            }
        }
        resolve();
    }

    private void stop() {
        if (done) return;
        done = true;
        main.removeCallbacksAndMessages(null);
        checks.shutdownNow();
        for (NsdManager.DiscoveryListener listener : listeners) {
            try { manager.stopServiceDiscovery(listener); } catch (RuntimeException ignored) { }
        }
    }

    void cancel() { stop(); dialog.dismiss(); }
}
