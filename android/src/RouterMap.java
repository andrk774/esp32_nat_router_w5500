package dev.routerbox.s3;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.view.*;
import android.widget.*;
import java.text.DateFormat;
import java.util.*;
import java.util.concurrent.*;

/** A private offline site plan. Only placed routers are contacted, via the public Wi-Fi API. */
public final class RouterMap extends Page {
    private static final int PICK = 1;
    private final SitePlan plan = new SitePlan();
    private final TextView[] cells = new TextView[SitePlan.SIDE * SitePlan.SIDE];
    private final Map<String,Snapshot> results = new HashMap<>();
    private final Set<String> pending = new HashSet<>();
    private ExecutorService checks;
    private final ExecutorService images = Executors.newSingleThreadExecutor();
    private PlanImage image;
    private ImageView background;
    private Button clear;
    private ImageButton refresh;
    private LinearLayout legend;
    private int epoch;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout bar = row(0);
        tool(bar,R.drawable.back,tr("Назад","Back"),v -> finish());
        TextView title = label(tr("Карта роутеров","Router map"),21,INK,true);
        title.setPadding(dp(10),0,0,0);
        bar.addView(title,new LinearLayout.LayoutParams(0,-2,1));
        refresh = tool(bar,R.drawable.refresh,tr("Обновить","Refresh"),v -> refresh());
        add(label(tr("Для добавления или переноса метки нажмите свободную ячейку и выберите адрес. "
                + "Коснитесь метки, чтобы открыть роутер или убрать его с карты.",
            "To add or move a pin, tap an empty cell and choose an address. "
                + "Tap a pin to open the router or remove it from the map."),15,GRAY,false),12);
        for (String host : Net.saved(this))
            plan.put(host,Net.profiles(this).getInt("pin:" + host,-1));
        grid();
        legend = add(new LinearLayout(this),12);
        legend.setOrientation(LinearLayout.VERTICAL);
        add(label(tr("При открытии карты приложение проверяет отмеченные адреса по Wi-Fi.",
            "Opening the map checks pinned addresses over Wi-Fi."),14,GRAY,false),8);
        button(tr("Загрузить план или карту","Load plan or map"),false,v -> pick());
        clear = button(tr("Убрать фон","Remove background"),false,v -> updateImage(null,true));
        clear.setVisibility(View.GONE);
        add(label(tr("Квадратный PNG или JPEG до 8 МиБ. Копия останется на телефоне. "
                + "Метки сохраняются при замене фона.",
            "Use a square PNG or JPEG up to 8 MiB. A copy stays on this phone. "
                + "Changing the background keeps your pins."),14,GRAY,false),8);
        image = new PlanImage(this);
        updateImage(null,false);
    }

    private void grid() {
        FrameLayout canvas = add(new FrameLayout(this) {
            @Override protected void onMeasure(int width, int height) {
                super.onMeasure(width,MeasureSpec.makeMeasureSpec(MeasureSpec.getSize(width),MeasureSpec.EXACTLY));
            }
        },16);
        canvas.setBackgroundColor(TINT);
        background = new ImageView(this);
        background.setScaleType(ImageView.ScaleType.FIT_XY);
        canvas.addView(background,-1,-1);
        LinearLayout grid = new LinearLayout(this);
        grid.setOrientation(LinearLayout.VERTICAL);
        canvas.addView(grid,-1,-1);
        for (int y = 0; y < SitePlan.SIDE; y++) {
            LinearLayout line = new LinearLayout(this);
            grid.addView(line,new LinearLayout.LayoutParams(-1,0,1));
            for (int x = 0; x < SitePlan.SIDE; x++) {
                int id = y * SitePlan.SIDE + x;
                TextView cell = cells[id] = label("",16,WHITE,true);
                cell.setGravity(Gravity.CENTER);
                cell.setFocusable(true);
                cell.setOnClickListener(v -> edit(id));
                line.addView(cell,new LinearLayout.LayoutParams(0,-1,1));
            }
        }
    }

    private void edit(int cell) {
        String address = plan.at(cell);
        if (address == null) {
            String[] hosts = Net.saved(this).toArray(new String[0]);
            new AlertDialog.Builder(this).setTitle(tr("Поместить сюда","Place here"))
                .setItems(hosts,(d,i) -> {
                    if (!plan.put(hosts[i],cell)) return;
                    Net.profiles(this).edit().putInt("pin:" + hosts[i],cell).apply();
                    check(hosts[i]);
                    render();
                }).setNegativeButton(android.R.string.cancel,null).show();
        } else {
            new AlertDialog.Builder(this).setTitle(address).setMessage(detail(address))
                .setNegativeButton(android.R.string.cancel,null)
                .setNeutralButton(tr("Убрать метку","Unpin"),(d,i) -> {
                    plan.remove(address);
                    Net.profiles(this).edit().remove("pin:" + address).apply();
                    render();
                })
                .setPositiveButton(tr("Открыть","Open"),(d,i) -> {
                    setResult(RESULT_OK,new Intent().putExtra("origin",address));
                    finish();
                }).show();
        }
    }

    private void refresh() {
        for (int i = 0; i < cells.length; i++)
            if (plan.at(i) != null) check(plan.at(i));
        render();
    }

    private void check(String host) {
        if (checks == null || !pending.add(host)) return;
        int request = epoch;
        checks.execute(() -> {
            Snapshot current;
            try { current = Net.refresh(this,host); }
            catch (Exception unavailable) { current = null; }
            Snapshot result = current;
            runOnUiThread(() -> {
                if (request != epoch) return;
                pending.remove(host);
                results.put(host,result);
                render();
            });
        });
    }

    private Display status(String host) {
        if (pending.contains(host)) return Display.CHECKING;
        Snapshot data = results.get(host);
        return Display.state(data != null,data == null ? null : data.internet);
    }

    private String detail(String host) {
        String text = status(host).title(russian);
        Snapshot data = pending.contains(host) ? null : results.get(host);
        if (data == null) {
            data = Net.cached(this,host);
            if (data == null) return text;
            text += tr(" · Архив "," · Saved ") + Display.state(true,data.internet).title(russian);
        }
        return text + " · " + DateFormat.getDateTimeInstance(DateFormat.SHORT,DateFormat.SHORT)
            .format(new Date(data.at));
    }

    private void render() {
        refresh.setEnabled(pending.isEmpty());
        refresh.setAlpha(pending.isEmpty() ? 1f : 0.4f);
        legend.removeAllViews();
        for (int i = 0; i < cells.length; i++) {
            int id = i;
            TextView cell = cells[i];
            String host = plan.at(i);
            if (host == null) {
                cell.setText("");
                cell.setContentDescription(tr("Свободная ячейка ","Empty cell ") + (i+1));
                GradientDrawable empty = fill(0x08ffffff,0);
                empty.setStroke(dp(1),0x40365bf5);
                cell.setBackground(empty);
                continue;
            }
            Display state = status(host);
            int color = state == Display.ONLINE ? GREEN : state == Display.OFFLINE ? 0xff9c5600 :
                state == Display.CHECKING ? INDIGO : RED;
            String number = Integer.toString(i+1);
            String text = number + " · " + host + "\n" + detail(host);
            GradientDrawable pin = fill(color,32);
            pin.setStroke(dp(2),WHITE);
            cell.setBackground(new android.graphics.drawable.InsetDrawable(pin,dp(5)));
            cell.setContentDescription(text);
            cell.setText(number);
            TextView entry = label(text,15,color,true);
            entry.setFocusable(true);
            entry.setPadding(dp(12),dp(10),dp(12),dp(10));
            entry.setBackground(touch(WHITE,12));
            entry.setOnClickListener(v -> edit(id));
            legend.addView(entry);
        }
        if (legend.getChildCount() == 0)
            legend.addView(label(tr("На карте пока нет меток.","No pins yet."),14,GRAY,false));
    }

    private void pick() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
            .setType("image/*").putExtra(Intent.EXTRA_LOCAL_ONLY,true)
            .putExtra(Intent.EXTRA_MIME_TYPES,new String[]{"image/png","image/jpeg"});
        try { startActivityForResult(intent,PICK); }
        catch (ActivityNotFoundException | SecurityException e) {
            toast(tr("Нет доступа к файлам","Document picker unavailable"));
        }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request,result,data);
        if (request == PICK && result == RESULT_OK && data != null && data.getData() != null)
            updateImage(data.getData(),false);
    }

    private void updateImage(Uri uri, boolean remove) {
        images.execute(() -> {
            try {
                if (remove) image.clear();
                Bitmap bitmap = uri == null ? image.load() : image.replace(this,uri);
                runOnUiThread(() -> {
                    if (isDestroyed()) return;
                    background.setImageBitmap(bitmap);
                    clear.setVisibility(bitmap == null ? View.GONE : View.VISIBLE);
                });
            } catch (Exception e) {
                runOnUiThread(() -> {
                    if (!isDestroyed()) toast(tr("Не удалось прочесть план. Проверьте формат и размер.",
                        "Unable to read the map. Check file type and size."));
                });
            }
        });
    }

    @Override protected void onStart() {
        super.onStart();
        checks = Executors.newFixedThreadPool(2);
        refresh();
    }

    @Override protected void onStop() {
        epoch++;
        checks.shutdownNow();
        checks = null;
        pending.clear();
        results.clear();
        super.onStop();
    }

    @Override protected void onDestroy() {
        images.shutdownNow();
        super.onDestroy();
    }
}
