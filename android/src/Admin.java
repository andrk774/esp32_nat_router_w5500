package dev.routerbox.s3;

import android.app.AlertDialog;
import android.appwidget.AppWidgetManager;
import android.os.*;
import android.text.InputType;
import android.view.View;
import android.view.WindowManager;
import android.widget.*;
import java.io.IOException;
import java.util.*;
import java.util.concurrent.*;
import java.util.function.Consumer;
import org.json.*;

/** Explicit HTTPS admin login. Credentials and sessions never travel in intents. */
public final class Admin extends Page {
    static final String DIAGNOSE = "diagnose";
    private boolean diagnose, chartOnly;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private String origin;
    private RouterApi api;
    private CancellationSignal prompt;
    private AlertDialog progress;
    private final Map<String,String> captions = new HashMap<>();
    private final Map<String,EditText> fields = new LinkedHashMap<>();
    private final Map<String,CheckBox> flags = new LinkedHashMap<>();
    private Spinner mode, backup;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        chartOnly = getIntent().hasExtra(AppWidgetManager.EXTRA_APPWIDGET_ID);
        if (chartOnly) {
            int id = getIntent().getIntExtra(AppWidgetManager.EXTRA_APPWIDGET_ID,AppWidgetManager.INVALID_APPWIDGET_ID);
            if (!SpeedWidget.owns(this,id)) { finish(); return; }
            origin = SpeedWidget.target(this,id);
            if (origin == null) { finish(); return; }
        } else origin = Net.selected(this);
        diagnose = getIntent().getBooleanExtra(DIAGNOSE,false);
        if (!origin.startsWith("https://")) { finish(); return; }
        signIn();
    }
    @Override protected void onStop() {
        // Drop the screen and its local session when leaving the app or locking the phone.
        if (prompt != null) prompt.cancel();
        if (progress != null) progress.dismiss();
        finish();
        super.onStop();
    }
    @Override protected void onDestroy() {
        worker.execute(() -> { if (api != null) api.logout(); });
        worker.shutdown();
        super.onDestroy();
    }

    private void heading(String title) {
        reset();
        fields.clear();
        flags.clear();
        captions.clear();
        LinearLayout bar = row(0);
        tool(bar,R.drawable.back,tr("Назад","Back"),v -> finish());
        TextView heading = label(title,22,INK,true);
        heading.setPadding(dp(12),0,0,0);
        bar.addView(heading,new LinearLayout.LayoutParams(0,-2,1));
        panel(14);
        TextView address = add(label(origin,15,INDIGO,true),0);
        address.setCompoundDrawables(icon(R.drawable.lock,18,INDIGO),null,null,null);
        address.setCompoundDrawablePadding(dp(8));
    }
    private void hint(String text) { add(label(text,15,GRAY,false),12); }
    private void section(String text, int resource) {
        panel(14);
        title(text,resource);
    }
    private CheckBox option(String title) {
        CheckBox checkbox = add(new CheckBox(this),6);
        checkbox.setText(title);
        checkbox.setTextColor(INK);
        checkbox.setTextSize(15);
        checkbox.setMinHeight(dp(48));
        checkbox.setPadding(dp(8),dp(6),0,dp(6));
        return checkbox;
    }

    private <T> void submit(Callable<T> operation, Consumer<T> success) {
        if (progress != null || isFinishing()) return;
        progress = new AlertDialog.Builder(this).setCancelable(false)
            .setMessage(tr("Запрос к роутеру…","Contacting router…"))
            .setView(new ProgressBar(this)).show();
        worker.execute(() -> {
            try {
                T value = operation.call();
                runOnUiThread(() -> {
                    if (isDestroyed() || isFinishing()) {
                        if (value instanceof RouterApi.Copy) ((RouterApi.Copy)value).clear();
                        return;
                    }
                    ready();
                    success.accept(value);
                });
            } catch (Exception e) {
                runOnUiThread(() -> {
                    if (isDestroyed() || isFinishing()) return;
                    ready();
                    int code = e instanceof RouterApi.Failure ? ((RouterApi.Failure)e).status : -1;
                    if (code == 401 || code == 403 || code == 429) {
                        toast(tr("Нет доступа. Проверьте пароль, код, адрес и срок сеанса.",
                            "Access denied. Check the password, code, address and session expiry."));
                        finish();
                    } else if (code == 409 || code == 400 || e instanceof IllegalArgumentException) {
                        toast(tr("Проверьте поля и состояние пробного запуска.",
                            "Check the inputs and pending trial."));
                    } else {
                        toast(tr("Ответ не подтверждён. Проверьте Wi-Fi, ключ HTTPS и состояние роутера.",
                            "No confirmation. Check Wi-Fi, the HTTPS key and router state."));
                    }
                });
            }
        });
    }
    private void ready() {
        progress.dismiss();
        progress = null;
    }

    private void signIn() {
        heading(tr("Вход администратора","Administrator sign-in"));
        if (chartOnly || SpeedWidget.active(this,origin))
            hint(tr("При входе на главном экране обновится график скорости WAN для этого адреса.",
                "Signing in updates the WAN speed chart on your home screen for this address."));
        hint(tr("Если включена двухфакторная защита, укажите также одноразовый код или код восстановления.",
                "With two-factor authentication enabled, enter a one-time code or a recovery code too."));
        EditText password = input(tr("Пароль","Password"),true);
        EditText otp = input(tr("Код при необходимости","Code if required"),true);
        boolean saved = Vault.saved(this,origin);
        CheckBox keep = Build.VERSION.SDK_INT >= 28 && !saved && !diagnose && !chartOnly ?
            option(tr("Сохранить пароль для входа по биометрии","Save password for biometric sign-in")) : null;
        button(tr("Войти","Sign in"),true,v -> {
            String value = password.getText().toString(), code = otp.getText().toString().trim();
            password.setText(""); otp.setText("");
            login(value,code,null,keep != null && keep.isChecked());
        });
        if (saved) {
            button(tr("Войти по биометрии","Use biometrics"),false,v -> {
                String code = otp.getText().toString().trim();
                otp.setText(""); password.setText("");
                prompt = Vault.prompt(this,origin,null,null,(value,pin) -> login(value,code,pin,false));
            });
            button(tr("Забыть пароль","Forget saved password"),false,v -> {
                Vault.forget(this,origin);
                signIn();
            });
        }
    }

    private void login(String password, String otp, byte[] pin, boolean enroll) {
        submit(() -> {
            if (api != null) api.logout();
            api = new RouterApi(origin, Net.wifi(this));
            api.login(password,otp,pin);
            JSONObject status = new JSONObject(api.status());
            if (!Boolean.TRUE.equals(status.opt("adminSet"))) throw new IOException();
            status.getJSONObject("trial").getBoolean("pending");
            status.getJSONObject("settings");
            return status;
        }, status -> {
            boolean captured = SpeedWidget.capture(this,origin,status);
            if (chartOnly) {
                chartResult(captured);
                finish();
                return;
            }
            settings(status);
            if (enroll) prompt = Vault.prompt(this,origin,password,api.peer(),null);
        });
    }

    private void chartResult(boolean captured) {
        toast(captured ? tr("График скорости WAN обновлён","WAN speed chart updated") :
            tr("Нет замеров WAN. Повторите позже.","No WAN samples. Try again later."));
    }

    private void confirm(String title, String text, Runnable action) {
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle(title).setMessage(text)
            .setNegativeButton(android.R.string.cancel,null)
            .setPositiveButton(android.R.string.ok,(d,i) -> action.run()).create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.show();
    }

    private static JSONObject accepted(String response) throws Exception {
        JSONObject json = new JSONObject(response);
        if (!Boolean.TRUE.equals(json.opt("ok"))) throw new IOException();
        return json;
    }

    private void settings(JSONObject status) {
        JSONObject cfg = status.optJSONObject("settings"), trial = status.optJSONObject("trial");
        heading(tr("Настройки","Settings"));
        hint(status.optString("ssid","") + "  ·  " + status.optString("version",""));
        hint("HTTPS · " + RouterApi.keyId(api.peer()));
        button(tr("Выйти","Sign out"),false,v -> finish());
        if (SpeedWidget.active(this,origin))
            button(tr("Обновить график в виджете","Refresh widget chart"),false,v ->
                submit(() -> new JSONObject(api.status()),data -> chartResult(SpeedWidget.capture(this,origin,data))));
        if (trial.optBoolean("pending")) {
            section(tr("Пробный запуск","Trial settings"),R.drawable.clock);
            hint(tr("При входе оставалось ","Remaining at sign-in ") + trial.optInt("remaining") +
                tr(" с. Проверьте связь до подтверждения."," s. Test connectivity before confirming."));
            button(tr("Оставить настройки","Keep settings"),true,v ->
                confirm(tr("Сохранить настройки?","Keep settings?"),origin,() ->
                    submit(() -> accepted(api.action("{\"action\":\"confirm\"}")),result -> {
                        toast(tr("Настройки подтверждены","Settings confirmed"));
                        finish();
                    })));
            return;
        }
        if (trial.optBoolean("reverted")) hint(tr("Предыдущие настройки восстановлены.","Previous settings restored."));
        transferControls();
        section(tr("Подключение","Connectivity"),R.drawable.lan);
        captions.put("mode",tr("Основной канал","Primary uplink"));
        captions.put("backup",tr("Резерв для Ethernet","Ethernet fallback"));
        mode = choice(captions.get("mode"),cfg.optString("mode"),"eth","wifi","ppp","rndis","ecm");
        backup = choice(captions.get("backup"),cfg.optString("backup"),"off","ppp","rndis","ecm");
        entry(cfg,"apn","APN");
        entry(cfg,"wifiSsid",tr("Внешняя сеть Wi-Fi","Upstream Wi-Fi SSID"));
        entry(cfg,"wifiPassword",tr("Новый пароль Wi-Fi или пусто","New Wi-Fi password or leave blank"));
        toggle(cfg,"wifiOpen",tr("Открытая внешняя сеть","Open upstream Wi-Fi"));
        toggle(cfg,"smart",tr("Умный выбор канала","Smart uplink selection"));
        toggle(cfg,"watchdog",tr("Контроль соединения","Connection watchdog"));
        entry(cfg,"mobileLimit",tr("Лимит мобильных данных, МиБ (0 отключает)","Mobile limit, MiB (0 disables)"))
            .setInputType(InputType.TYPE_CLASS_NUMBER);
        section(tr("DNS и расписание","DNS and scheduling"),R.drawable.globe);
        toggle(cfg,"adblock",tr("Фильтрация рекламы","Ad blocking"));
        EditText domains = entry(cfg,"domains",tr("Список доменов","Domain list"));
        domains.setSingleLine(false);
        domains.setMaxLines(5);
        entry(cfg,"tz",tr("Часовой пояс POSIX","POSIX timezone"));
        entry(cfg,"rebootTime",tr("Перезапуск ЧЧ:ММ или пусто","Restart HH:MM or leave blank"));
        endPanel();
        button(tr("Проверить изменения","Review changes"),true,v -> review(cfg));
        button(tr("Проверить соединение","Run diagnostics"),false,v -> runDiagnostics());
        if (diagnose) {
            diagnose = false;
            confirm(tr("Запустить диагностику?","Run diagnostics?"),origin,this::runDiagnostics);
        }
    }

    private void runDiagnostics() {
        submit(() -> accepted(api.action("{\"action\":\"diagnose\"}")),
            result -> toast(tr("Диагностика запущена","Diagnostics started")));
    }

    private Spinner choice(String name, String current, String... values) {
        TextView caption = add(label(name,14,GRAY,true),16);
        Spinner spinner = add(new Spinner(this),6);
        spinner.setMinimumHeight(dp(48));
        spinner.setId(View.generateViewId());
        caption.setLabelFor(spinner.getId());
        // Localize the visible label and keep the original wire value for review().
        ArrayAdapter<String> adapter = new ArrayAdapter<String>(this,android.R.layout.simple_spinner_item,values) {
            private TextView display(View item, int position) {
                TextView text = (TextView)item;
                text.setText(Display.mode(getItem(position),russian));
                text.setTextColor(INK);
                text.setMinHeight(dp(48));
                return text;
            }
            @Override public View getView(int pos, View view, android.view.ViewGroup group) {
                return display(super.getView(pos,view,group),pos);
            }
            @Override public View getDropDownView(int pos, View view, android.view.ViewGroup group) {
                return display(super.getDropDownView(pos,view,group),pos);
            }
        };
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        spinner.setAdapter(adapter);
        int index = adapter.getPosition(current);
        spinner.setSelection(index);
        return spinner;
    }
    private EditText input(String title, boolean secret) {
        TextView caption = add(label(title,14,GRAY,true),16);
        EditText input = field(layout,"",secret);
        input.setId(View.generateViewId());
        caption.setLabelFor(input.getId());
        return input;
    }
    private EditText entry(JSONObject cfg, String key, String title) {
        boolean secret = key.equals("wifiPassword");
        EditText input = input(title,secret);
        if (!secret) input.setText(cfg.optString(key,""));
        fields.put(key,input);
        captions.put(key,title);
        return input;
    }
    private void toggle(JSONObject cfg, String key, String title) {
        CheckBox checkbox = option(title);
        checkbox.setChecked(cfg.optBoolean(key));
        flags.put(key,checkbox);
        captions.put(key,title);
    }

    private void review(JSONObject cfg) {
        try {
            JSONObject changes = new JSONObject();
            String primary = (String)mode.getSelectedItem(), fallback = (String)backup.getSelectedItem();
            if (primary == null || fallback == null || (!primary.equals("eth") && !fallback.equals("off")))
                throw new IllegalArgumentException();
            if (!primary.equals(cfg.getString("mode"))) changes.put("mode",primary);
            if (!fallback.equals(cfg.getString("backup"))) changes.put("backup",fallback);
            for (String key : fields.keySet()) {
                String value = fields.get(key).getText().toString();
                if (value.equals(cfg.optString(key,""))) continue;
                if (value.indexOf(0) != -1) throw new IllegalArgumentException();
                if (key.equals("mobileLimit")) {
                    int n = Integer.parseInt(value);
                    if (n < 0) throw new IllegalArgumentException();
                    changes.put(key,n);
                } else {
                    if (key.equals("wifiPassword") && flags.get("wifiOpen").isChecked())
                        throw new IllegalArgumentException();
                    changes.put(key,value);
                }
            }
            for (String key : flags.keySet()) {
                boolean value = flags.get(key).isChecked();
                if (value != cfg.getBoolean(key)) changes.put(key,value);
            }
            if (changes.length() == 0) { toast(tr("Изменений нет","No changes")); return; }
            StringBuilder keys = new StringBuilder();
            for (Iterator<String> it = changes.keys(); it.hasNext();) {
                String key = it.next();
                String value;
                if (key.equals("wifiPassword")) value = "••••••";
                else if (key.equals("mode") || key.equals("backup"))
                    value = Display.mode(changes.getString(key),russian);
                else if (flags.containsKey(key))
                    value = changes.getBoolean(key) ? tr("вкл.","on") : tr("выкл.","off");
                else value = changes.getString(key).replaceAll("[\\p{Cc}\\p{Cf}]"," ");
                if (value.length() > 48) value = value.substring(0,48) + "…";
                keys.append(captions.get(key)).append(" → ").append(value.isEmpty() ? "—" : value).append("\n");
            }
            changes.put("action","save");
            confirm(tr("Применить и перезапустить?","Apply and reboot?"),keys + "\n" + instructions(),() ->
                submit(() -> accepted(api.action(changes.toString())),result -> rebooted(origin)));
        } catch (JSONException | IllegalArgumentException e) {
            toast(tr("Проверьте поля. Резерв работает только с Ethernet.",
                "Check the form. Fallback requires Ethernet."));
        }
    }

    private String instructions() {
        return tr("После перезагрузки подключитесь заново и подтвердите настройки за 180 секунд, иначе роутер вернёт прежние.",
            "Reconnect after reboot and confirm within 180 seconds or the router will revert.");
    }
    private void rebooted(String address) {
        heading(tr("Роутер перезапускается","Router restarting"));
        hint(address);
        hint(instructions());
        button(tr("К списку роутеров","Back to routers"),true,v -> finish());
    }

    private void transferControls() {
        section(tr("Перенос настроек","Transfer settings"),R.drawable.transfer);
        RouterApi.Copy copy = Transfer.current();
        if (copy == null) {
            button(tr("Подготовить копию","Prepare copy"),false,v ->
                confirm(tr("Скопировать настройки?","Copy settings?"),
                    tr("Зашифрованная копия с паролями останется в памяти на 10 минут. Затем войдите на втором роутере.",
                       "The encrypted copy includes passwords. It stays in memory for 10 minutes. Sign in on the second router next."),
                    () -> submit(api::exportSettings, prepared -> {
                        Transfer.keep(prepared);
                        toast(tr("Подключитесь ко второму роутеру и войдите в настройки.",
                            "Connect to the second router and sign in to Settings."));
                        finish();
                    })));
        } else if (copy.sameDevice(api.peer())) {
            hint(tr("Выберите роутер с другим ключом HTTPS.","Select a router with a different HTTPS key."));
        } else {
            button(tr("Перенести с ","Import from ") + copy.source,false,v ->
                confirm(tr("Заменить настройки?","Replace settings?"),copy.source + " · " + copy.keyId() + "\n→ " +
                    origin + " · " + RouterApi.keyId(api.peer()) + "\n\n" +
                    tr("Берите копии только со своего совместимого устройства. Сетевые настройки и пароль администратора будут заменены. ",
                       "Use only a compatible device you trust. Network settings and admin password will be replaced. ") +
                    instructions(),() -> submit(() -> accepted(api.importSettings(copy)),result -> {
                        Transfer.erase();
                        Vault.forget(this,origin);
                        rebooted(result.optString("apIp","") + " · " + result.optInt("port",443));
                    })));
        }
    }
}
