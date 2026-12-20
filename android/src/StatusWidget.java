package dev.routerbox.s3;

import android.app.PendingIntent;
import android.appwidget.*;
import android.content.*;
import android.widget.RemoteViews;
import java.text.DateFormat;
import java.util.*;

/** All instances follow the current router. Never access the admin vault. */
public final class StatusWidget extends AppWidgetProvider {
    static PendingIntent dashboard(Context ctx) {
        Intent intent = new Intent(ctx,Dashboard.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        return PendingIntent.getActivity(ctx,0,intent,PendingIntent.FLAG_IMMUTABLE);
    }

    @Override public void onUpdate(Context ctx, AppWidgetManager manager, int[] ids) {
        PendingResult result = goAsync();
        new Thread(() -> {
            try {
                String origin = Net.selected(ctx);
                Snapshot data = null;
                try { data = Net.refresh(ctx,origin); } catch (Exception ignored) { }
                display(ctx,origin,data);
            } finally { result.finish(); }
        }).start();
    }

    static void display(Context ctx, String origin, Snapshot data) {
        AppWidgetManager manager = AppWidgetManager.getInstance(ctx);
        ComponentName component = new ComponentName(ctx,StatusWidget.class);
        if (manager == null || manager.getAppWidgetIds(component).length == 0 || !origin.equals(Net.selected(ctx))) return;
        boolean ru = Locale.getDefault().getLanguage().equals("ru");
        Display state = Display.state(data != null,data == null ? null : data.internet);
        Snapshot last = data == null ? Net.cached(ctx,origin) : data;
        String detail = DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.SHORT)
            .format(last == null ? new Date() : new Date(last.at));
        if (last != null) {
            detail = (data == null ? (ru ? "Снимок · " : "Saved · ") : "") + Display.mode(last.mode,ru) +
                (ru ? " · Устройств " : " · Devices ") + last.clients + " · " + detail;
        }
        RemoteViews views = new RemoteViews(ctx.getPackageName(),R.layout.status);
        views.setTextViewText(R.id.header,origin.substring(origin.indexOf("//")+2));
        views.setTextViewText(R.id.state,state == Display.UNREACHABLE ?
            (ru ? "Нет связи" : "Unavailable") : state.title(ru));
        views.setTextColor(R.id.state,state.accent);
        views.setTextViewText(R.id.detail,detail);
        views.setOnClickPendingIntent(R.id.card,dashboard(ctx));
        manager.updateAppWidget(component,views);
    }
}
