package dev.routerbox.s3;

import java.util.*;

/** Newest first. Each logical line contains a receipt time and the displayed message. */
final class AlertLog {
    private static final int LIMIT = 30;
    final long time;
    final String text;

    private AlertLog(long time, String text) { this.time = time; this.text = text; }

    static List<AlertLog> read(String saved) {
        List<AlertLog> records = new ArrayList<>();
        for (String line : saved.split("\n")) {
            int separator = line.indexOf(' ');
            if (separator < 1) continue;
            try {
                long time = Long.parseLong(line.substring(0,separator));
                String text = Events.clean(line.substring(separator+1));
                if (time > 0 && !text.isEmpty()) records.add(new AlertLog(time,text));
            } catch (NumberFormatException ignored) { }
            if (records.size() == LIMIT) break;
        }
        return records;
    }

    static String append(String saved, long time, String message) {
        String text = Events.clean(message);
        if (time <= 0 || text.isEmpty()) return saved;
        StringBuilder out = new StringBuilder().append(time).append(' ').append(text).append('\n');
        int count = 1;
        for (AlertLog item : read(saved)) {
            if (count++ == LIMIT) break;
            out.append(item.time).append(' ').append(item.text).append('\n');
        }
        return out.toString();
    }
}
