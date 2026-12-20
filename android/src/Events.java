package dev.routerbox.s3;

import java.io.*;
import java.net.*;
import java.util.regex.Pattern;

/** Narrow ntfy subscription syntax. No URLs from message payloads are opened. */
final class Events {
    private static final Pattern UNSAFE = Pattern.compile("[\\p{Cc}\\p{Cf}\\p{Cs}\\p{Zl}\\p{Zp}\\uFFFE\\uFFFF]");
    static URL stream(String input) throws MalformedURLException {
        URI uri = URI.create(input);
        if (uri.isOpaque() || uri.getHost() == null || !"https".equals(uri.getScheme()) || uri.getRawQuery() != null || uri.getRawFragment() != null ||
            !uri.getRawPath().matches("/[A-Za-z0-9_-]{1,64}")) throw new IllegalArgumentException();
        return new URL(Address.origin("https://" + uri.getRawAuthority()) + uri.getRawPath() + "/json");
    }
    static String bearer(String token) {
        if (!token.matches("[A-Za-z0-9_=-]{12,256}")) throw new IllegalArgumentException();
        return "Bearer " + token;
    }
    static String message(URL stream, String event, String topic, String body) {
        if (!"message".equals(event) || !("/" + topic + "/json").equals(stream.getPath())) return "";
        return clean(body);
    }
    static String clean(String body) {
        return UNSAFE.matcher(body.substring(0,Math.min(body.length(),1000))).replaceAll(" ").trim();
    }
    static String line(InputStream input) throws IOException {
        ByteArrayOutputStream data = new ByteArrayOutputStream();
        for (int b; (b = input.read()) != -1;) {
            if (b == '\n') return data.toString("UTF-8").trim();
            if (data.size() == 32768) throw new IOException();
            data.write(b);
        }
        return null;
    }
}
