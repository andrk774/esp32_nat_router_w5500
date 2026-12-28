package dev.routerbox.s3;

import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.*;
import android.hardware.usb.*;
import android.os.*;
import android.widget.*;
import com.hoho.android.usbserial.driver.*;
import java.io.IOException;
import java.nio.*;
import java.nio.charset.*;
import java.util.*;

/** Explicit opt-in receiver. Never writes serial commands or persists logs. */
public final class UsbMonitor extends Page {
    private UsbManager usb;
    private TextView status, output;
    private Spinner baud;
    private final SerialLog log=new SerialLog();
    private UsbSerialPort waiting;
    private volatile Reader reader;
    private String permission;
    private final BroadcastReceiver receiver=new BroadcastReceiver(){
        @Override public void onReceive(Context context,Intent intent){
            UsbDevice device=intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);
            if(permission.equals(intent.getAction())){
                UsbSerialPort selected=waiting;waiting=null;
                if(selected==null||device==null||selected.getDriver().getDevice().getDeviceId()!=device.getDeviceId())return;
                if(intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED,false))connect(selected);
                else status.setText(tr("Доступ к USB не разрешён","USB permission denied"));
            }else if(UsbManager.ACTION_USB_DEVICE_DETACHED.equals(intent.getAction())){
                Reader active=reader;
                if(active!=null&&device!=null&&active.port.getDriver().getDevice().getDeviceId()==device.getDeviceId())disconnect(tr("USB отключён","USB detached"));
            }
        }
    };
    @Override protected void onCreate(Bundle saved){
        super.onCreate(saved);usb=(UsbManager)getSystemService(USB_SERVICE);
        permission=getPackageName()+".USB_LOG_PERMISSION";
        title(tr("Журнал USB · только чтение","USB log · receive only"),R.drawable.pulse);
        add(label(tr("Остановите нагрузку перед подключением: открытие USB-порта может перезапустить плату. Команды и прошивки не отправляются. Журнал хранится только на этом экране.",
            "Stop the load before connecting: opening USB may reset a board. No commands or firmware are sent. The log exists only on this screen."),14,GRAY,false),12);
        baud=add(new Spinner(this),12);
        baud.setAdapter(new ArrayAdapter<>(this,android.R.layout.simple_spinner_dropdown_item,new String[]{"115200","9600","57600","38400","19200"}));
        button(tr("Выбрать USB-порт","Choose USB port"),true,v->choose());
        button(tr("Отключить","Disconnect"),false,v->disconnect(tr("Отключено","Disconnected")));
        button(tr("Очистить журнал","Clear log"),false,v->{log.clear();output.setText("");});
        button(tr("Назад","Back"),false,v->finish());
        status=add(label(tr("Не подключено","Not connected"),14,GRAY,true),12);
        output=add(label("",13,INK,false),12);output.setTextIsSelectable(true);
        IntentFilter filter=new IntentFilter(permission);filter.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED);
        if(Build.VERSION.SDK_INT>=33)registerReceiver(receiver,filter,Context.RECEIVER_NOT_EXPORTED);else registerReceiver(receiver,filter);
    }
    private void choose(){
        disconnect(tr("Выберите устройство","Choose a device"));
        List<UsbSerialPort> ports=new ArrayList<>();List<String> labels=new ArrayList<>();
        for(UsbSerialDriver driver:UsbSerialProber.getDefaultProber().findAllDrivers(usb))for(UsbSerialPort port:driver.getPorts()){
            ports.add(port);UsbDevice d=driver.getDevice();
            labels.add(String.format(Locale.ROOT,"%s · %04X:%04X · %d",driver.getClass().getSimpleName(),d.getVendorId(),d.getProductId(),port.getPortNumber()));
        }
        if(ports.isEmpty()){status.setText(tr("Поддерживаемые USB-устройства не найдены","No supported USB devices found"));return;}
        new AlertDialog.Builder(this).setTitle(tr("Приём журнала","Receive log"))
            .setItems(labels.toArray(new String[0]),(dialog,index)->{
                UsbSerialPort port=ports.get(index);UsbDevice d=port.getDriver().getDevice();
                if(usb.hasPermission(d)){connect(port);return;}
                waiting=port;
                Intent target=new Intent(permission).setPackage(getPackageName());
                usb.requestPermission(d,PendingIntent.getBroadcast(this,0,target,PendingIntent.FLAG_UPDATE_CURRENT|(Build.VERSION.SDK_INT>=31?PendingIntent.FLAG_MUTABLE:0)));
            }).setNegativeButton(android.R.string.cancel,null).show();
    }
    private void connect(UsbSerialPort port){
        disconnect("");Reader next=new Reader(port,Integer.parseInt((String)baud.getSelectedItem()));reader=next;
        status.setText(tr("Подключение…","Connecting…"));new Thread(next,"routerbox-usb-log").start();
    }
    private void disconnect(String message){
        waiting=null;Reader active=reader;reader=null;
        if(active!=null){active.stopped=true;try{active.port.close();}catch(IOException ignored){}}
        if(status!=null)status.setText(message);
    }
    private final class Reader implements Runnable {
        final UsbSerialPort port;final int rate;volatile boolean stopped;
        Reader(UsbSerialPort port,int rate){this.port=port;this.rate=rate;}
        void show(String text){runOnUiThread(()->{if(reader==this)status.setText(text);});}
        public void run(){
            UsbDeviceConnection connection=null;
            try{
                if(stopped)return;connection=usb.openDevice(port.getDriver().getDevice());
                if(connection==null)throw new IOException("USB open failed");
                port.open(connection);if(stopped)return;
                port.setParameters(rate,8,UsbSerialPort.STOPBITS_1,UsbSerialPort.PARITY_NONE);
                show(tr("Приём журнала · ","Receiving log · ")+rate);
                byte[] bytes=new byte[4096];ByteBuffer pending=ByteBuffer.allocate(8192);CharBuffer chars=CharBuffer.allocate(8192);
                CharsetDecoder decoder=StandardCharsets.UTF_8.newDecoder().onMalformedInput(CodingErrorAction.REPLACE).onUnmappableCharacter(CodingErrorAction.REPLACE);
                while(!stopped){
                    int count=port.read(bytes,250);if(count<=0)continue;
                    pending.put(bytes,0,count);pending.flip();decoder.decode(pending,chars,false);pending.compact();chars.flip();
                    String chunk=chars.toString();chars.clear();
                    runOnUiThread(()->{if(reader==this)output.setText(log.append(chunk));});
                }
            }catch(Exception failure){if(!stopped)show(tr("Приём прерван · проверьте USB и скорость","Read interrupted · check USB and baud rate"));}
            finally{try{port.close();}catch(IOException ignored){}if(connection!=null)connection.close();}
        }
    }
    @Override protected void onStop(){disconnect(tr("Приём остановлен","Receiving stopped"));super.onStop();}
    @Override protected void onDestroy(){unregisterReceiver(receiver);log.clear();super.onDestroy();}
}
