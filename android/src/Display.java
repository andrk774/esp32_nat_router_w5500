package dev.routerbox.s3;

import java.util.Locale;

/** Shared by the activity and home widget. A failed request is distinct from a failed WAN test. */
enum Display {
    UNREACHABLE("Нет связи с роутером","Router unavailable",0xffffacaf),
    CHECKING("Проверка сети","Checking network",0xff7ee7ff),
    OFFLINE("Нет интернета","Offline",0xffffcf83),
    ONLINE("Есть интернет","Online",0xff68efc2);

    final int accent;
    private final String ru, en;
    Display(String ru, String en, int accent) {
        this.ru = ru;
        this.en = en;
        this.accent = accent;
    }
    String title(boolean russian) { return russian ? ru : en; }

    static Display state(boolean reachable, Object internet) {
        if (!reachable) return UNREACHABLE;
        if (!(internet instanceof Boolean)) return CHECKING;
        return Boolean.TRUE.equals(internet) ? ONLINE : OFFLINE;
    }

    static String uptime(long seconds, boolean ru) {
        long minutes = seconds / 60, hours = minutes / 60;
        if (hours >= 24) return hours / 24 + (ru ? " д " : " d ") + hours % 24 + (ru ? " ч" : " h");
        String mins = (minutes == 0 ? "<1" : Long.toString(minutes % 60)) + (ru ? " мин" : " min");
        return hours == 0 ? mins : hours + (ru ? " ч " : " h ") + mins;
    }

    static String mode(String value, boolean ru) {
        switch (value) {
            case "eth": return "Ethernet";
            case "wifi": return "Wi-Fi";
            case "off": return ru ? "Выкл." : "Off";
            default: return value.toUpperCase(Locale.ROOT);
        }
    }
}
