package dev.routerbox.s3;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.*;
import android.os.Bundle;
import android.os.Handler;
import android.view.View;
import android.widget.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.text.DateFormat;
import java.util.*;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONObject;

/** Native read-only dashboard. The user's browser handles admin authentication. */
public final class Dashboard extends Activity {
    private static final int INK=0xff122f35, GRAY=0xff526a70, GREEN=0xff007760, WHITE=0xffffffff;
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private final Handler main=new Handler(android.os.Looper.getMainLooper());
    private final ArrayList<TextView> values=new ArrayList<>();
    private LinearLayout layout;
    private TextView status, stamp;
    private Button refresh, choose;
    private int epoch;
    private boolean visible, russian;
    private String origin;

    private String tr(String ru,String en){ return russian?ru:en; }
    private int dp(int size){ return Math.round(size*getResources().getDisplayMetrics().density); }
    private GradientDrawable fill(int color) {
        GradientDrawable d=new GradientDrawable(); d.setColor(color); d.setCornerRadius(dp(18)); return d;
    }
    private <T extends View> T add(T v,int margin) {
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);
        p.topMargin=dp(margin); layout.addView(v,p); return v;
    }
    private TextView label(String text,int size,int color,boolean bold){
        TextView t=new TextView(this); t.setText(text); t.setTextSize(size); t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        return t;
    }
    private Button button(String text,boolean primary,View.OnClickListener onClick) {
        Button b=new Button(this); b.setAllCaps(false); b.setText(text);
        b.setTextColor(primary?WHITE:GREEN); b.setBackground(fill(primary?GREEN:0xffdbeee9));
        b.setPadding(dp(12),dp(12),dp(12),dp(12)); b.setOnClickListener(onClick); return add(b,12);
    }
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        russian=Locale.getDefault().getLanguage().equals("ru");
        origin=getPreferences(0).getString("origin","http://192.168.4.1");
        ScrollView scroll=new ScrollView(this);
        layout=new LinearLayout(this); layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(20),dp(16),dp(20),dp(30)); scroll.addView(layout); setContentView(scroll);
        add(label("RouterBox S3",18,GREEN,true),4);
        status=add(label("",30,INK,true),20);
        stamp=add(label("",14,GRAY,false),6);
        choose=button(origin+"   ▾",false,v->profiles());
        for (String key:new String[]{tr("Канал","Uplink"),tr("Шлюз","Gateway"),"DNS",
                tr("Интернет","Internet"),tr("Устройств","Devices"),tr("Время работы","Uptime")}) {
            LinearLayout row=add(new LinearLayout(this),8);
            row.setPadding(dp(16),dp(14),dp(16),dp(14)); row.setBackground(fill(WHITE));
            row.addView(label(key,16,GRAY,false),new LinearLayout.LayoutParams(0,-2,1));
            TextView value=label("—",16,INK,true); row.addView(value); values.add(value);
        }
        refresh=button(tr("Обновить","Refresh"),true,v->load());
        button(tr("Открыть панель управления","Open admin panel"),false,v->{
            try { startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse(origin+"/router"))); }
            catch(android.content.ActivityNotFoundException e) {
                Toast.makeText(this,tr("Нет браузера","Browser unavailable"),Toast.LENGTH_LONG).show();
            }
        });
        add(label(tr("Подключитесь к Wi-Fi роутера. Обновление каждые 15 секунд. Для управления откроется браузер.",
            "Join the router Wi-Fi. Updates every 15 seconds. Administration opens in your browser."),14,GRAY,false),16);
    }
    private LinkedHashSet<String> saved() {
        LinkedHashSet<String> hosts=new LinkedHashSet<>(); hosts.add(origin);
        hosts.addAll(getPreferences(0).getStringSet("hosts",Collections.emptySet())); return hosts;
    }
    private void select(String target,Set<String> hosts){
        origin=target; hosts.add(target);
        getPreferences(0).edit().putString("origin",origin).putStringSet("hosts",hosts).apply();
        choose.setText(origin+"   ▾"); load();
    }
    private void profiles() {
        LinkedHashSet<String> hosts=saved();
        String[] list=hosts.toArray(new String[0]);
        AlertDialog.Builder b=new AlertDialog.Builder(this).setTitle(tr("Мои роутеры","My routers"))
            .setItems(list,(dialog,i)->select(list[i],hosts))
            .setPositiveButton(tr("Добавить","Add"),(dialog,i)->editor(hosts));
        if (hosts.size()>1) b.setNeutralButton(tr("Забыть текущий","Forget current"),(dialog,i)->{
            hosts.remove(origin); select(hosts.iterator().next(),hosts);
        });
        b.show();
    }
    private void editor(Set<String> hosts) {
        EditText field=new EditText(this); field.setHint("https://192.168.4.1"); field.setSingleLine();
        AlertDialog dialog=new AlertDialog.Builder(this).setTitle(tr("Локальный IPv4","Local IPv4"))
            .setView(field).setPositiveButton("OK",null).setNegativeButton(android.R.string.cancel,null).show();
        dialog.getButton(-1).setOnClickListener(v->{
            try { select(Address.origin(field.getText().toString()),hosts); dialog.dismiss(); }
            catch(IllegalArgumentException e) { field.setError(tr("Проверьте адрес и порт","Check address and port")); }
        });
    }
    private JSONObject read(String address) throws Exception {
        ConnectivityManager cm=getSystemService(ConnectivityManager.class);
        Network wifi=null;
        for(Network n:cm.getAllNetworks()) {
            NetworkCapabilities c=cm.getNetworkCapabilities(n);
            if(c!=null && c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) { wifi=n; break; }
        }
        if(wifi==null) throw new IOException();
        HttpURLConnection connection=(HttpURLConnection)wifi.openConnection(new URL(Address.origin(address)+"/router/public"));
        try {
            connection.setInstanceFollowRedirects(false); connection.setUseCaches(false);
            connection.setConnectTimeout(3500); connection.setReadTimeout(3500);
            if(connection.getResponseCode()!=200) throw new IOException();
            try(InputStream in=connection.getInputStream()) {
                byte[] buf=new byte[2048]; int pos=0;
                while(pos<buf.length){
                    int n=in.read(buf,pos,buf.length-pos); if(n<0) break; pos+=n;
                }
                if(pos==buf.length) throw new IOException();
                JSONObject data=new JSONObject(new String(buf,0,pos,StandardCharsets.UTF_8));
                if(!data.has("internet") || !data.has("clients") || !data.has("uptime")) throw new IOException();
                return data;
            }
        } finally { connection.disconnect(); }
    }
    private String check(JSONObject data,String key) {
        return data.isNull(key)?"—":data.optBoolean(key)?tr("Доступен","Online"):tr("Недоступен","Offline");
    }
    private void load() {
        main.removeCallbacksAndMessages(null);
        int request=++epoch; String address=origin;
        refresh.setEnabled(false); stamp.setText(tr("Обновление…","Refreshing…"));
        for (TextView value:values) value.setText("—");
        status.setText(tr("Проверка сети","Checking network"));
        worker.execute(()->{
            try { JSONObject data=read(address); main.post(()->show(request,data)); }
            catch(Exception e) { main.post(()->show(request,null)); }
        });
    }
    private void show(int request,JSONObject data) {
        if(!visible || epoch!=request) return;
        refresh.setEnabled(true);
        if (data==null) {
            status.setText(tr("Нет связи с роутером","Router unavailable"));
            stamp.setText(tr("Проверьте Wi-Fi, адрес и сертификат","Check Wi-Fi, address and certificate"));
        } else {
            String internet=check(data,"internet");
            status.setText(data.isNull("internet")?tr("Ожидание проверки","Awaiting checks"):
                data.optBoolean("internet")?tr("Есть интернет","Online"):tr("Нет интернета","Offline"));
            stamp.setText(DateFormat.getTimeInstance().format(new Date()));
            String mode=data.optString("mode","").toUpperCase(Locale.ROOT);
            values.get(0).setText(mode.matches("ETH|WIFI|PPP|RNDIS|ECM")?mode:"—");
            values.get(1).setText(check(data,"gatewayOk")); values.get(2).setText(check(data,"dnsOk"));
            values.get(3).setText(internet); values.get(4).setText(String.valueOf(data.optInt("clients")));
            long minutes=data.optLong("uptime")/60;
            values.get(5).setText(String.format(Locale.getDefault(),"%d:%02d",minutes/60,minutes%60));
        }
        main.postDelayed(this::load,15000);
    }
    @Override protected void onResume(){ super.onResume(); visible=true; load(); }
    @Override protected void onPause(){ visible=false; epoch++; main.removeCallbacksAndMessages(null); super.onPause(); }
    @Override protected void onDestroy(){ worker.shutdownNow(); super.onDestroy(); }
}
