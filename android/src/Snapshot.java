package dev.routerbox.s3;

/** Only the six displayed values and their timestamp can enter the offline cache. */
final class Snapshot {
    final long at, uptime;
    final String mode;
    final int clients;
    final Boolean internet, gateway, dns;

    private Snapshot(long at, String mode, int clients, long uptime, Boolean internet, Boolean gateway, Boolean dns) {
        this.at = at;
        this.mode = mode;
        this.clients = clients;
        this.uptime = uptime;
        this.internet = internet;
        this.gateway = gateway;
        this.dns = dns;
    }

    static Snapshot capture(long at, String mode, Object clients, Object uptime,
                            Object internet, Object gateway, Object dns) {
        long count = number(clients), seconds = number(uptime);
        if (at <= 0 || mode == null || !mode.matches("wifi|eth|rndis|ppp|ecm|off") ||
            count < 0 || count > Integer.MAX_VALUE || seconds < 0)
            throw new IllegalArgumentException();
        return new Snapshot(at,mode,(int)count,seconds,check(internet),check(gateway),check(dns));
    }

    private static long number(Object n) {
        if (!(n instanceof Integer || n instanceof Long)) throw new IllegalArgumentException();
        return ((Number)n).longValue();
    }

    private static Boolean check(Object value) {
        if (value != null && !(value instanceof Boolean)) throw new IllegalArgumentException();
        return (Boolean)value;
    }

    private static String flag(Boolean value) { return value == null ? "-" : value ? "1" : "0"; }
    private static Boolean parse(String value) {
        switch (value) {
            case "-": return null;
            case "1": return true;
            case "0": return false;
            default: throw new IllegalArgumentException();
        }
    }

    String encode() {
        return at + "|" + mode + "|" + clients + "|" + uptime + "|" +
            flag(internet) + "|" + flag(gateway) + "|" + flag(dns);
    }

    static Snapshot restore(String text) {
        if (text == null || text.length() > 80) return null;
        String[] p = text.split("\\|",-1);
        if (p.length != 7) return null;
        try {
            return capture(Long.parseLong(p[0]),p[1],Integer.parseInt(p[2]),Long.parseLong(p[3]),
                parse(p[4]),parse(p[5]),parse(p[6]));
        } catch (IllegalArgumentException corrupt) { return null; }
    }
}
