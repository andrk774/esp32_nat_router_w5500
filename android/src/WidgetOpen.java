package dev.routerbox.s3;

import android.app.Activity;
import android.appwidget.AppWidgetManager;
import android.content.Intent;
import android.os.Bundle;

/** Only immutable per-widget pending intents can enter this private activity. */
public final class WidgetOpen extends Activity {
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        int id = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
        if (StatusWidget.owns(this,id)) {
            String target = StatusWidget.bindings(this).getString(String.valueOf(id),null);
            boolean pinned = target != null && Net.saved(this).contains(target);
            if (pinned) Net.select(this,target,null);
            startActivity(new Intent(this,Dashboard.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP)
                .setAction(pinned ? Dashboard.PINNED : Intent.ACTION_MAIN));
        }
        finish();
    }
}
