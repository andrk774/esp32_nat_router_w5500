package dev.routerbox.s3;

import java.util.Locale;
import java.util.function.BiFunction;

/** One window of WAN rates. Firmware history[].rx and .tx are bytes per second, oldest first. */
final class SpeedChart {
    private static final int LIMIT = 60;
    private static final long DAY = 24 * 60 * 60000L;
    final long at;
    private final long[] rx, tx;
    private long peak = 1;

    private SpeedChart(long at, int count) {
        this.at = at;
        rx = new long[count];
        tx = new long[count];
    }

    static SpeedChart capture(long at, int count, BiFunction<Integer,String,Object> field) {
        if (at <= 0 || count <= 0) return null;
        SpeedChart chart = new SpeedChart(at,Math.min(LIMIT,count));
        int offset = count - chart.size();
        for (int i = 0; i < chart.size(); i++) {
            long down = rate(field.apply(offset+i,"rx")), up = rate(field.apply(offset+i,"tx"));
            if (down < 0 || up < 0) return null;
            chart.rx[i] = down;
            chart.tx[i] = up;
            chart.peak = Math.max(chart.peak,Math.max(down,up));
        }
        return chart;
    }

    private static long rate(Object value) {
        if (!(value instanceof Integer || value instanceof Long)) return -1;
        long n = ((Number)value).longValue();
        return n >= 0 && n <= 0xffffffffL ? n : -1;
    }

    int size() { return rx.length; }
    float x(int i) { return size() == 1 ? 1f : (float)i / (size()-1); }
    float y(int i, boolean down) { return 1f - (float)(down ? rx : tx)[i] / peak; }
    // A clock correction must not make a future-dated sample look live.
    boolean stale(long now) { return now < at || now - at >= 30 * 60000L; }

    String latest(boolean down, boolean ru) {
        long bits = 8 * (down ? rx : tx)[size()-1];
        String suffix = ru ? "бит/с" : "bit/s";
        if (bits < 1000) return bits + " " + suffix;
        if (bits < 1000000) return Math.round(bits / 1000d) + (ru ? " к" : " k") + suffix;
        boolean giga = bits >= 1000000000;
        String unit = giga ? (ru ? " Г" : " G") : (ru ? " М" : " M");
        return String.format(ru ? new Locale("ru") : Locale.ROOT,"%.1f",bits / (giga ? 1e9 : 1e6)) + unit + suffix;
    }

    String encode() {
        StringBuilder out = new StringBuilder().append(at);
        for (int i = 0; i < size(); i++) out.append('|').append(rx[i]).append('|').append(tx[i]);
        return out.toString();
    }

    static SpeedChart restore(String encoded, long now) {
        if (encoded == null || encoded.length() > 2048) return null;
        String[] values = encoded.split("\\|",-1);
        if (values.length < 3 || values.length % 2 == 0 || values.length > 1 + 2 * LIMIT) return null;
        try {
            long at = Long.parseLong(values[0]);
            if (at <= 0 || at > now || now - at >= DAY) return null;
            return capture(at,values.length / 2,(i,key) ->
                Long.parseLong(values[2*i + ("rx".equals(key) ? 1 : 2)]));
        } catch (NumberFormatException corrupt) { return null; }
    }
}
