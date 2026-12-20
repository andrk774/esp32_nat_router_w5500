package dev.routerbox.s3;

import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.*;

/** Match only ordinary, unredacted quoted SSIDs. An SSID never authenticates a device. */
final class WifiMatch {
    private String previous;

    static String name(String raw) {
        if (raw == null || raw.length() < 3 || !raw.startsWith("\"") || !raw.endsWith("\"")) return null;
        String name = raw.substring(1,raw.length()-1);
        if (name.trim().isEmpty() || name.equals("<unknown ssid>") || name.getBytes(StandardCharsets.UTF_8).length > 32 ||
                name.matches("(?s).*[\\p{Cc}\\p{Cf}\\p{Cs}\\p{Zl}\\p{Zp}\\uFFFD].*")) return null;
        return name;
    }

    static String key(String name) {
        try {
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(name.getBytes(StandardCharsets.UTF_8));
            return Base64.getEncoder().encodeToString(digest);
        } catch (NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
    }

    String transition(String name, Map<String,String> links) {
        String next = name == null ? null : key(name);
        if (Objects.equals(next,previous)) return null;
        previous = next;
        if (next == null) return null;
        String match = null;
        for (Map.Entry<String,String> e : links.entrySet()) {
            if (!next.equals(e.getValue())) continue;
            if (match != null) return null;
            match = e.getKey();
        }
        return match;
    }
}
