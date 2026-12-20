package dev.routerbox.s3;

import android.appwidget.AppWidgetManager;
import android.content.Intent;
import android.os.Bundle;

public final class WidgetConfigure extends Page {
    private int id;
    private boolean speed;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        id = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
        setResult(RESULT_CANCELED,new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id));
        speed = SpeedWidget.owns(this,id);
        if (speed) {
            title(getString(R.string.speed_widget),R.drawable.pulse);
            add(label(tr("Выберите сохранённый адрес HTTPS. При входе администратора виджет сохранит до 60 замеров " +
                    "скорости WAN. Адрес и график будут видны на главном экране. Для обновления коснитесь виджета и войдите.",
                "Choose a saved HTTPS address. At admin sign-in this widget saves up to 60 WAN speed samples. " +
                    "Your home screen will show the address and chart. Tap the widget and sign in to refresh."),15,GRAY,false),14);
            boolean available = false;
            for (String router : Net.saved(this)) {
                if (!router.startsWith("https://")) continue;
                button(router,false,v -> choose(router));
                available = true;
            }
            if (!available) add(label(tr("Сначала добавьте адрес HTTPS в приложении.",
                "First add an HTTPS address in the app."),15,RED,true),16);
            button(tr("Отмена","Cancel"),false,v -> finish());
            return;
        }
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
        if (speed && SpeedWidget.owns(this,id) && WidgetTargets.speed(target,Net.saved(this)) != null)
            SpeedWidget.configure(this,id,target);
        else if (!speed && StatusWidget.owns(this,id) && (target == null || Net.saved(this).contains(target)))
            StatusWidget.configure(this,id,target);
        else { finish(); return; }
        setResult(RESULT_OK,new Intent().putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,id));
        finish();
    }
}
