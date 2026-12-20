package dev.routerbox.s3;

import android.app.PendingIntent;
import android.appwidget.*;
import android.content.*;
import android.widget.RemoteViews;
import java.text.DateFormat;
import java.util.*;

/** Widgets may pin a saved origin or follow the dashboard. Never access the admin vault. */
public final class StatusWidget extends AppWidgetProvider {
    static PendingIntent dashboard(Context ctx) {
        Intent intent = new Intent(ctx,Dashboard.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        return PendingIntent.getActivity(ctx,0,intent,PendingIntent.FLAG_IMMUTABLE);
    }

    static boolean owns(Context ctx, int id) {
        if (id <= 0) return false;
        AppWidgetManager manager = AppWidgetManager.getInstance(ctx);
        AppWidgetProviderInfo info = manager == null ? null : manager.getAppWidgetInfo(id);
        return info != null && new ComponentName(ctx,StatusWidget.class).equals(info.provider);
    }

    static SharedPreferences bindings(Context ctx) {
        return ctx.getSharedPreferences("status-widgets",Context.MODE_PRIVATE);
    }

    static Map<String,List<Integer>> groups(Context ctx) {
        AppWidgetManager manager = AppWidgetManager.getInstance(ctx);
        if (manager == null) return Collections.emptyMap();
        SharedPreferences prefs = bindings(ctx);
        Map<Integer,String> widgets = new LinkedHashMap<>();
        for (int id : manager.getAppWidgetIds(new ComponentName(ctx,StatusWidget.class)))
            widgets.put(id,prefs.getString(String.valueOf(id),null));
        return WidgetTargets.group(widgets,Net.saved(ctx),Net.selected(ctx));
    }

    static void configure(Context ctx, int id, String target) {
        bindings(ctx).edit().putString(String.valueOf(id),target).apply();
        render(ctx,id,target == null ? Net.selected(ctx) : target,null,true);
        WidgetRefresh.schedule(ctx);
    }

    static void forget(Context ctx, String forgotten) {
        SharedPreferences.Editor edit = bindings(ctx).edit();
        for (Map.Entry<String,?> entry : bindings(ctx).getAll().entrySet())
            if (forgotten.equals(entry.getValue())) edit.remove(entry.getKey());
        edit.apply();
        reset(ctx);
    }

    static void reset(Context ctx) {
        Map<String,List<Integer>> groups = groups(ctx);
        for (Map.Entry<String,List<Integer>> entry : groups.entrySet())
            for (int id : entry.getValue()) render(ctx,id,entry.getKey(),null,true);
        if (!groups.isEmpty()) WidgetRefresh.schedule(ctx);
    }

    @Override public void onUpdate(Context ctx, AppWidgetManager manager, int[] ids) {
        WidgetRefresh.schedule(ctx);
    }

    @Override public void onDeleted(Context ctx, int[] ids) {
        SharedPreferences.Editor edit = bindings(ctx).edit();
        for (int id : ids) edit.remove(String.valueOf(id));
        edit.apply();
    }

    @Override public void onRestored(Context ctx, int[] oldIds, int[] newIds) {
        SharedPreferences prefs = bindings(ctx);
        SharedPreferences.Editor edit = prefs.edit();
        for (int id : oldIds) edit.remove(String.valueOf(id));
        for (int i=0; i<Math.min(oldIds.length,newIds.length); i++)
            edit.putString(String.valueOf(newIds[i]),prefs.getString(String.valueOf(oldIds[i]),null));
        edit.apply();
    }

    static void display(Context ctx, String origin, Snapshot data) {
        // Re-read bindings after network I/O. Ignore late responses after reconfiguration or deletion.
        List<Integer> ids = groups(ctx).get(origin);
        if (ids != null) for (int id : ids) render(ctx,id,origin,data,false);
    }

    private static void render(Context ctx, int id, String origin, Snapshot data, boolean checking) {
        boolean ru = Locale.getDefault().getLanguage().equals("ru");
        Display state = checking ? Display.CHECKING : Display.state(data != null,data == null ? null : data.internet);
        Snapshot last = data == null ? Net.cached(ctx,origin) : data;
        String detail = DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.SHORT)
            .format(last == null ? new Date() : new Date(last.at));
        if (last != null) {
            detail = (data == null ? (ru ? "Снимок · " : "Saved · ") : "") + Display.mode(last.mode,ru) +
                (ru ? " · Устройств " : " · Devices ") + last.clients + " · " + detail;
        }
        RemoteViews views = new RemoteViews(ctx.getPackageName(),R.layout.status);
        views.setTextViewText(R.id.header,origin);
        views.setTextViewText(R.id.state,state == Display.UNREACHABLE ?
            (ru ? "Нет связи" : "Unavailable") : state.title(ru));
        views.setTextColor(R.id.state,state.accent);
        views.setTextViewText(R.id.detail,detail);
        Intent open = new Intent(ctx,WidgetOpen.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            .putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id);
        views.setOnClickPendingIntent(R.id.card,PendingIntent.getActivity(ctx,id,open,PendingIntent.FLAG_IMMUTABLE));
        AppWidgetManager.getInstance(ctx).updateAppWidget(id,views);
    }
}
