package dev.routerbox.s3;

import java.net.URI;

/** A single local origin. No credentials, paths, untrusted redirects or public hosts. */
final class Address {
    /** A QR must explicitly specify the transport. Reject hidden text before URI normalization. */
    static String qr(String payload) {
        if (payload == null || payload.length() > 40 ||
            !payload.matches("https?://[0-9.]+(:[0-9]{1,5})?/?"))
            throw new IllegalArgumentException();
        return origin(payload);
    }

    static String panel(String address) { return qr(address) + "/router"; }

    static String tag(String payload) {
        if (payload != null && payload.endsWith("/router")) {
            String base = payload.substring(0,payload.length() - "/router".length());
            if (!panel(base).equals(payload)) throw new IllegalArgumentException();
            return base;
        }
        return qr(payload);
    }

    static String discovered(boolean tls, String ipv4, int port) {
        if (port < 1 || port > 65535 || !ipv4.matches("[0-9.]+")) throw new IllegalArgumentException();
        String suffix = port == (tls ? 443 : 80) ? "" : ":" + port;
        return origin((tls ? "https://" : "http://") + ipv4 + suffix);
    }
    static String origin(String input) {
        String text = input.trim();
        URI uri = URI.create(text.contains("://") ? text : "http://" + text);
        String host = uri.getHost(), scheme = uri.getScheme();
        int port = uri.getPort();
        if (host == null || uri.getRawAuthority().endsWith(":") || uri.getRawUserInfo() != null || uri.getRawQuery() != null ||
            uri.getRawFragment() != null || (!uri.getPath().isEmpty() && !uri.getPath().equals("/")) ||
            !("http".equals(scheme) || "https".equals(scheme)) || port == 0 || port > 65535)
            throw new IllegalArgumentException();
        String[] parts = host.split("\\.", -1);
        if (parts.length != 4) throw new IllegalArgumentException();
        for (String part : parts) {
            if (!part.matches("0|[1-9][0-9]{0,2}") || Integer.parseInt(part) > 255)
                throw new IllegalArgumentException();
        }
        int second = Integer.parseInt(parts[1]);
        if (!(parts[0].equals("10") || parts[0].equals("172") && second >= 16 && second <= 31 ||
              parts[0].equals("192") && second == 168)) throw new IllegalArgumentException();
        return scheme + "://" + host + (port == -1 ? "" : ":" + port);
    }
}
