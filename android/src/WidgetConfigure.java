package dev.routerbox.s3;

import android.appwidget.AppWidgetManager;
import android.content.Intent;
import android.os.Bundle;

public final class WidgetConfigure extends Page {
    private int id;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        id = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
        setResult(RESULT_CANCELED,new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id));
        if (!StatusWidget.owns(this,id)) { finish(); return; }
        title(tr("Роутер для виджета","Widget router"),R.drawable.router);
        add(label(tr("На главном экране телефона будут видны адрес и сводка. " +
                "Виджет периодически проверяет выбранный адрес в сети Wi-Fi.",
            "The address and summary will appear on your home screen. " +
                "This widget periodically checks the chosen address over Wi-Fi."),15,GRAY,false),14);
        button(tr("Как в приложении","Follow dashboard"),true,v -> choose(null));
        for (String router : Net.saved(this)) button(router,false,v -> choose(router));
        button(tr("Отмена","Cancel"),false,v -> finish());
    }

    private void choose(String target) {
        if (StatusWidget.owns(this,id) && (target == null || Net.saved(this).contains(target))) {
            StatusWidget.configure(this,id,target);
            setResult(RESULT_OK,new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id));
        }
        finish();
    }
}
