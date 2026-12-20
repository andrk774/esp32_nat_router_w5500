package dev.routerbox.s3;

import android.app.PendingIntent;
import android.appwidget.*;
import android.content.*;
import android.graphics.*;
import android.view.View;
import android.widget.RemoteViews;
import java.text.DateFormat;
import java.util.*;
import org.json.*;

/** A chart is explicitly pinned to one saved HTTPS router. Only Admin can supply new samples. */
public final class SpeedWidget extends AppWidgetProvider {
    private static SharedPreferences prefs(Context ctx) {
        return ctx.getSharedPreferences("speed-widgets",Context.MODE_PRIVATE);
    }

    static boolean owns(Context ctx, int id) {
        if (id <= 0) return false;
        AppWidgetManager manager = AppWidgetManager.getInstance(ctx);
        AppWidgetProviderInfo info = manager == null ? null : manager.getAppWidgetInfo(id);
        return info != null && new ComponentName(ctx,SpeedWidget.class).equals(info.provider);
    }

    static String target(Context ctx, int id) {
        return WidgetTargets.speed(prefs(ctx).getString(String.valueOf(id),null),Net.saved(ctx));
    }

    static void configure(Context ctx, int id, String origin) {
        prefs(ctx).edit().putString(String.valueOf(id),origin).remove("chart:"+id).apply();
        render(ctx,id);
    }

    private static List<Integer> matching(Context ctx, String origin) {
        List<Integer> ids = new ArrayList<>();
        AppWidgetManager manager = AppWidgetManager.getInstance(ctx);
        if (manager != null) {
            SharedPreferences prefs = prefs(ctx);
            for (int id : manager.getAppWidgetIds(new ComponentName(ctx,SpeedWidget.class)))
                if (origin.equals(prefs.getString(String.valueOf(id),null))) ids.add(id);
        }
        return ids;
    }

    static void forget(Context ctx, String origin) {
        for (int id : matching(ctx,origin)) configure(ctx,id,null);
    }

    static boolean active(Context ctx, String origin) {
        return !matching(ctx,origin).isEmpty();
    }

    /** Recheck the target after the request. Never serialize the status response or session. */
    static boolean capture(Context ctx, String origin, JSONObject status) {
        List<Integer> ids = matching(ctx,origin);
        if (ids.isEmpty() || WidgetTargets.speed(origin,Net.saved(ctx)) == null) return false;
        JSONArray history = status.optJSONArray("history");
        SpeedChart chart = history == null ? null : SpeedChart.capture(System.currentTimeMillis(),history.length(),
            (i,key) -> {
                JSONObject row = history.optJSONObject(i);
                return row == null ? null : row.opt(key);
            });
        String encoded = chart == null ? null : chart.encode();
        SharedPreferences.Editor edit = prefs(ctx).edit();
        for (int id : ids) edit.putString("chart:"+id,encoded);
        edit.apply();
        for (int id : ids) render(ctx,id);
        return chart != null;
    }

    @Override public void onDeleted(Context ctx, int[] ids) {
        SharedPreferences.Editor edit = prefs(ctx).edit();
        for (int id : ids) edit.remove(String.valueOf(id)).remove("chart:"+id);
        edit.apply();
    }

    @Override public void onDisabled(Context ctx) {
        prefs(ctx).edit().clear().apply();
    }

    @Override public void onRestored(Context ctx, int[] oldIds, int[] newIds) {
        onDeleted(ctx,oldIds);
        onDeleted(ctx,newIds);
    }

    @Override public void onUpdate(Context ctx, AppWidgetManager manager, int[] ids) {
        // Periodic updates age and expire local snapshots. They never contact a router.
        for (int id : ids) render(ctx,id);
    }

    private static void render(Context ctx, int id) {
        String origin = target(ctx,id);
        String key = "chart:"+id;
        String saved = prefs(ctx).getString(key,null);
        long now = System.currentTimeMillis();
        SpeedChart chart = origin == null ? null : SpeedChart.restore(saved,now);
        if (saved != null && chart == null) prefs(ctx).edit().remove(key).apply();
        boolean ru = "ru".equals(Locale.getDefault().getLanguage());
        RemoteViews views = new RemoteViews(ctx.getPackageName(),R.layout.speed);
        views.setTextViewText(R.id.header,origin == null ? ctx.getString(R.string.speed_widget) : origin);
        views.setViewVisibility(R.id.rates,chart == null ? View.GONE : View.VISIBLE);
        views.setViewVisibility(R.id.chart,chart == null ? View.GONE : View.VISIBLE);
        views.setViewVisibility(R.id.prompt,chart == null ? View.VISIBLE : View.GONE);
        if (chart == null) {
            views.setTextViewText(R.id.prompt,origin == null ? (ru ? "Выберите роутер" : "Choose a router") :
                (ru ? "Войдите для обновления" : "Sign in to refresh"));
            views.setTextViewText(R.id.detail,origin == null ? (ru ? "Коснитесь для настройки" : "Tap to set up") :
                (ru ? "Нет данных WAN · Коснитесь" : "No WAN data · Tap here"));
        } else {
            String down = chart.latest(true,ru), up = chart.latest(false,ru);
            views.setTextViewText(R.id.download,"↓ " + down);
            views.setTextViewText(R.id.upload,"↑ " + up);
            views.setContentDescription(R.id.download,(ru ? "Приём " : "Download ") + down);
            views.setContentDescription(R.id.upload,(ru ? "Передача " : "Upload ") + up);
            views.setImageViewBitmap(R.id.chart,plot(ctx,chart));
            views.setContentDescription(R.id.chart,(ru ? "График WAN · точек " : "WAN chart · samples ") + chart.size());
            String stamp = DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.SHORT).format(new Date(chart.at));
            boolean old = chart.stale(now);
            String prefix = old ? (ru ? "Устарело" : "Stale") : (ru ? "Снимок" : "Saved");
            views.setTextViewText(R.id.detail,prefix + " · " + stamp);
            views.setTextColor(R.id.detail,old ? 0xffffcf83 : 0xffdae7ff);
        }
        Intent open = new Intent(ctx,origin == null ? WidgetConfigure.class : Admin.class)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK).putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id);
        views.setOnClickPendingIntent(R.id.card,PendingIntent.getActivity(ctx,id,open,PendingIntent.FLAG_IMMUTABLE));
        AppWidgetManager.getInstance(ctx).updateAppWidget(id,views);
    }

    private static Bitmap plot(Context ctx, SpeedChart chart) {
        // Fixed-size RemoteViews payload regardless of launcher dimensions or incoming sample count.
        Bitmap image = Bitmap.createBitmap(480,88,Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(image);
        Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
        pen.setColor(0x36ffffff);
        pen.setStrokeWidth(1.5f);
        for (int y = 6; y <= 82; y += 38) canvas.drawLine(0,y,480,y,pen);
        pen.setStyle(Paint.Style.STROKE);
        pen.setStrokeCap(Paint.Cap.ROUND);
        pen.setStrokeJoin(Paint.Join.ROUND);
        for (int series = 0; series < 2; series++) {
            boolean down = series == 0;
            pen.setColor(ctx.getColor(down ? R.color.download : R.color.upload));
            pen.setStrokeWidth(down ? 5 : 3);
            pen.setPathEffect(down ? null : new DashPathEffect(new float[]{9,7},0));
            Path line = new Path();
            float x = 0, y = 0;
            for (int i = 0; i < chart.size(); i++) {
                x = 6 + 468 * chart.x(i);
                y = 6 + 76 * chart.y(i,down);
                if (i == 0) line.moveTo(x,y);
                else line.lineTo(x,y);
            }
            canvas.drawPath(line,pen);
            pen.setPathEffect(null);
            pen.setStrokeWidth(down ? 11 : 7);
            canvas.drawPoint(x,y,pen);
        }
        return image;
    }
}
