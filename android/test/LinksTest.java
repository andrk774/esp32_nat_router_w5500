package dev.routerbox.s3;

import com.google.zxing.BarcodeFormat;
import com.google.zxing.common.BitMatrix;
import com.google.zxing.qrcode.QRCodeWriter;
import java.util.*;

public class LinksTest {
    private static void reject(Runnable action) {
        try { action.run(); throw new AssertionError("accepted invalid data"); }
        catch (IllegalArgumentException expected) { }
    }

    public static void main(String[] args) throws Exception {
        String first = "https://192.168.4.1:8443", second = "http://10.0.0.1";
        assert Address.panel(first).equals(first + "/router");
        assert Address.tag(Address.panel(first)).equals(first);
        assert Address.tag(second + "/").equals(second);
        assert Address.tag(second).equals(second);
        for (String bad : new String[]{null, "10.0.0.1", first + "/router?token=1", first + "/router#x",
                first + "/%72outer", second + "/router/", second + "//router", "http://8.8.8.8/router",
                "https://user@10.0.0.1/router", second + "\u0000", second + "/router\n"}) {
            reject(() -> Address.tag(bad));
        }

        // An actual QR rendered into the Y plane of a camera preview, rotated by 90 degrees.
        int w = 640, h = 480;
        byte[] nv21 = new byte[w*h*3/2];
        Arrays.fill(nv21,(byte)255);
        assert QrFrame.decode(nv21,w,h) == null;
        assert QrFrame.decode(null,w,h) == null;
        assert QrFrame.decode(new byte[16],w,h) == null;
        assert QrFrame.decode(nv21,Integer.MAX_VALUE,h) == null;
        BitMatrix pixels = new QRCodeWriter().encode(first,BarcodeFormat.QR_CODE,300,300);
        for (int x = 0; x < 300; x++)
            for (int y = 0; y < 300; y++)
                if (pixels.get(x,y)) nv21[(x + 90) * w + 469 - y] = 0;
        assert first.equals(QrFrame.decode(nv21,w,h));

        String home = WifiMatch.name("\"Дом\"");
        assert home.equals("Дом");
        assert WifiMatch.name("\" A \"").equals(" A ");
        for (String bad : new String[]{null, "", "<unknown ssid>", "0xff01", "\"  \"", "\"A\ud800\"", "\"\"", "\"<unknown ssid>\"",
                "\"mal\nu\"", "\"ab\u202ecd\"", "\"123456789012345678901234567890123\""}) {
            assert WifiMatch.name(bad) == null;
        }
        String work = "Office";
        Map<String,String> links = new HashMap<>();
        links.put(first,WifiMatch.key(home));
        links.put(second,WifiMatch.key(work));
        assert !links.get(first).contains(home);
        WifiMatch wifi = new WifiMatch();
        assert first.equals(wifi.transition(home,links));
        assert wifi.transition(home,links) == null; // preserve manual selection on the same network
        assert wifi.transition("office",links) == null;
        assert second.equals(wifi.transition(work,links));
        assert wifi.transition(null,links) == null;
        assert second.equals(wifi.transition(work,links));
        links.put(second,WifiMatch.key(home));
        assert wifi.transition(home,links) == null; // ambiguous
        links.clear();
        assert wifi.transition(work,links) == null;

        String saved = "";
        for (int i=1; i<=40; i++) saved = AlertLog.append(saved,i,"Событие\n" + i);
        List<AlertLog> records = AlertLog.read(saved);
        assert records.size() == 30;
        assert records.get(0).time == 40 && records.get(0).text.equals("Событие 40");
        assert records.get(29).time == 11;
        assert AlertLog.append(saved,41,"\t").equals(saved);
        assert AlertLog.read("corrupt\n0 invalid\n-1 none\n4 ok\n").size() == 1;
        assert AlertLog.read(AlertLog.append("",1,String.join("",Collections.nCopies(1200,"a"))))
            .get(0).text.length() == 1000;
        assert AlertLog.read("").isEmpty();
        assert AlertLog.read(AlertLog.append("",2,"Hello\u202e\u2028world\uFFFF")).get(0).text.equals("Hello  world");
        assert AlertLog.read(AlertLog.append("",3,"one\ud800")).get(0).text.equals("one");
        assert AlertLog.read(AlertLog.append("",4,"ok 🚀")).get(0).text.equals("ok 🚀");

        Set<String> routers = new HashSet<>(Arrays.asList(first,second));
        Map<Integer,String> widgets = new LinkedHashMap<>();
        widgets.put(1,first);
        widgets.put(2,second);
        widgets.put(3,null); // upgraded widget follows selection
        Map<String,List<Integer>> groups = WidgetTargets.group(widgets,routers,second);
        assert groups.get(first).equals(Collections.singletonList(1));
        assert groups.get(second).equals(Arrays.asList(2,3));
        assert WidgetTargets.group(widgets,routers,first).get(first).equals(Arrays.asList(1,3));
        routers.remove(first);
        assert WidgetTargets.group(widgets,routers,second).get(second).equals(Arrays.asList(1,2,3));
        widgets.remove(2);
        assert WidgetTargets.group(widgets,routers,second).get(second).equals(Arrays.asList(1,3));
        System.out.println("Android NFC, local camera QR, Wi-Fi, notification log and widget tests passed");
    }
}
