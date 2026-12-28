package dev.routerbox.s3;

import java.util.*;

public final class SpeedChartTest {
    private static final long NOW = 1700000000000L;

    private static void usesBothDirectionsAndOneScale() {
        long[] down = {0, 250000, 125000}, up = {250000, 0, 12500};
        SpeedChart chart = SpeedChart.capture(NOW,3,(i,key) -> ("rx".equals(key) ? down : up)[i]);
        assert chart.size() == 3;
        assert chart.x(0) == 0 && chart.x(1) == 0.5f && chart.x(2) == 1;
        assert chart.y(0,true) == 1 && chart.y(1,true) == 0 && chart.y(2,true) == 0.5f;
        assert chart.y(0,false) == 0 && chart.y(1,false) == 1 && chart.y(2,false) == 0.95f;
        assert "1.0 Mbit/s".equals(chart.latest(true,false));
        assert "100 kbit/s".equals(chart.latest(false,false));
        assert "1,0 Мбит/с".equals(chart.latest(true,true));
        assert "100 кбит/с".equals(chart.latest(false,true));

        SpeedChart one = SpeedChart.capture(NOW,1,(i,key) -> 0);
        assert one.x(0) == 1 && one.y(0,false) == 1 && one.y(0,true) == 1;
        assert "0 bit/s".equals(one.latest(false,false));
        assert "8 bit/s".equals(SpeedChart.capture(NOW,1,(i,key) -> 1).latest(false,false));
        assert "34.4 Gbit/s".equals(SpeedChart.capture(NOW,1,(i,key) -> 4294967295L).latest(false,false));
    }

    private static void storesOnlyNewestWindowAndExpires() {
        SpeedChart chart = SpeedChart.capture(NOW,100,(i,key) -> {
            assert i >= 40;
            assert "rx".equals(key) || "tx".equals(key);
            return i;
        });
        String encoded = chart.encode();
        assert encoded.length() < 2048;
        SpeedChart saved = SpeedChart.restore(encoded,NOW);
        assert saved.at == NOW && saved.size() == 60;
        assert "792 bit/s".equals(saved.latest(true,false));
        assert !saved.stale(NOW + 29 * 60000);
        assert saved.stale(NOW + 30 * 60000);
        assert saved.stale(NOW - 1);
        assert SpeedChart.restore(encoded,NOW - 1) == null;
        assert SpeedChart.restore(encoded,NOW + 86400000) == null;
        for (String corrupt : new String[]{null,"","x","0|1|2",NOW+"|1",NOW+"|1|2|x",
                NOW+"|1|-1",NOW+"|1|4294967296",NOW+"|1|2"+String.join("",Collections.nCopies(60,"|3|4")),
                String.join("",Collections.nCopies(2049,"1"))})
            assert SpeedChart.restore(corrupt,NOW) == null;
    }

    private static void refusesInvalidHistory() {
        assert SpeedChart.capture(NOW,0,(i,key) -> 0) == null;
        assert SpeedChart.capture(0,1,(i,key) -> 0) == null;
        for (Object invalid : new Object[]{null,-1,4294967296L,0.1,"1",true,Long.MAX_VALUE}) {
            assert SpeedChart.capture(NOW,3,(i,key) -> i == 1 && key.equals("tx") ? invalid : 0) == null;
            assert SpeedChart.capture(NOW,1,(i,key) -> key.equals("rx") ? invalid : 0) == null;
        }
    }

    private static void speedRequiresExplicitSavedHttpsBinding() {
        String plain = "http://10.0.0.1", pinned = "https://10.0.0.1:8443";
        Set<String> saved = new HashSet<>(Arrays.asList(plain,pinned));
        assert pinned.equals(WidgetTargets.speed(pinned,saved));
        assert WidgetTargets.speed(null,saved) == null;
        assert WidgetTargets.speed(plain,saved) == null;
        assert WidgetTargets.speed("https://10.0.0.1",saved) == null;
        saved.remove(pinned);
        assert WidgetTargets.speed(pinned,saved) == null;
    }

    public static void main(String[] args) {
        usesBothDirectionsAndOneScale();
        storesOnlyNewestWindowAndExpires();
        refusesInvalidHistory();
        speedRequiresExplicitSavedHttpsBinding();
        System.out.println("Android WAN widget series, rates, retention and HTTPS bindings passed");
    }
}
