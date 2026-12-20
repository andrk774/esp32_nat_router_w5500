package dev.routerbox.s3;

import android.app.StatusBarManager;
import android.content.ComponentName;
import android.content.Intent;
import android.graphics.drawable.Icon;
import android.os.*;
import android.service.quicksettings.Tile;
import android.service.quicksettings.TileService;
import java.util.Locale;
import java.util.concurrent.*;

/** A read-only check on opening Quick Settings. Tapping opens the dashboard. */
public final class StatusTile extends TileService {
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private Future<?> task;
    private int epoch;

    static void add(Page page) {
        String help = page.tr("Откройте редактирование быстрых настроек Android и перетащите плитку RouterBox.",
            "Edit Android Quick Settings and drag the RouterBox tile into place.");
        if (Build.VERSION.SDK_INT < 33) { page.toast(help); return; }
        StatusBarManager manager = page.getSystemService(StatusBarManager.class);
        if (manager == null) { page.toast(help); return; }
        try {
            manager.requestAddTileService(new ComponentName(page,StatusTile.class),page.getTitle(),
                Icon.createWithResource(page,R.drawable.notification),page.getMainExecutor(),result -> {
                    if (page.isDestroyed()) return;
                    if (result == StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ALREADY_ADDED)
                        page.toast(page.tr("Плитка уже добавлена","Tile already added"));
                    else if (result != StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_ADDED &&
                             result != StatusBarManager.TILE_ADD_REQUEST_RESULT_TILE_NOT_ADDED) page.toast(help);
                });
        } catch (SecurityException unavailable) { page.toast(help); }
    }

    @Override public void onStartListening() {
        super.onStartListening();
        int request = ++epoch;
        render(Display.CHECKING);
        if (isLocked()) return;
        String origin = Net.selected(this);
        task = worker.submit(() -> {
            Display result;
            try { result = Display.state(true,Net.refresh(this,origin).internet); }
            catch (Exception unavailable) { result = Display.UNREACHABLE; }
            Display status = result;
            main.post(() -> {
                if (request == epoch && origin.equals(Net.selected(this))) render(status);
            });
        });
    }

    private void render(Display status) {
        Tile tile = getQsTile();
        if (tile == null) return;
        boolean ru = Locale.getDefault().getLanguage().equals("ru");
        boolean locked = isLocked();
        String text = locked ? (ru ? "Открыть" : "Open") : status.title(ru);
        tile.setState(!locked && status == Display.ONLINE ? Tile.STATE_ACTIVE : Tile.STATE_INACTIVE);
        String label = getApplicationInfo().loadLabel(getPackageManager()).toString();
        tile.setContentDescription(label + " · " + text);
        if (Build.VERSION.SDK_INT >= 29) {
            tile.setLabel(label);
            tile.setSubtitle(text);
        } else tile.setLabel(label + " · " + text);
        tile.updateTile();
    }

    @Override public void onClick() {
        super.onClick();
        if (isLocked()) unlockAndRun(this::open);
        else open();
    }

    private void open() {
        if (Build.VERSION.SDK_INT >= 34) startActivityAndCollapse(StatusWidget.dashboard(this));
        else startActivityAndCollapse(new Intent(this,Dashboard.class)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP));
    }

    @Override public void onStopListening() {
        epoch++;
        if (task != null) task.cancel(true);
        super.onStopListening();
    }

    @Override public void onDestroy() {
        epoch++;
        worker.shutdownNow();
        super.onDestroy();
    }
}
