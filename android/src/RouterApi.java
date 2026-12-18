package dev.routerbox.s3;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.*;
import java.util.concurrent.TimeUnit;
import java.util.regex.*;
import javax.net.ssl.HostnameVerifier;
import javax.net.ssl.HttpsURLConnection;

/** One origin and Wi-Fi network per session. All methods run on a worker. */
final class RouterApi {
    interface Link {
        HttpURLConnection open(URL url) throws IOException;
        default byte[] fingerprint(HttpURLConnection c) throws Exception {
            byte[] key = ((HttpsURLConnection)c).getServerCertificates()[0].getPublicKey().getEncoded();
            return MessageDigest.getInstance("SHA-256").digest(key);
        }
    }

    static final class Failure extends IOException {
        final int status;
        Failure(int status) { this.status = status; }
    }

    private static final int MAX_COPY = 8 * 65536 + 256;
    // Accept only the exact encrypted envelope sent by config_encrypt_json.
    private static final Pattern SEALED = Pattern.compile(
        "\\{\"enc\":1,\"s\":\"[a-f0-9]{32}\",\"n\":\"[a-f0-9]{48}\",\"c\":\"([A-Za-z0-9+/]+={0,2})\"\\}");
    private final String origin;
    private final Link link;
    private String session;
    private byte[] peer;

    RouterApi(String address, Link link) {
        this.origin = Address.origin(address);
        this.link = link;
    }

    private static void restrict(HttpsURLConnection tls, byte[] expected) {
        // Android may write request headers during connect(). Enforce the
        // additional key binding during TLS, keeping the platform host check.
        HostnameVerifier platform = tls.getHostnameVerifier();
        tls.setHostnameVerifier((host, session) -> {
            if (!platform.verify(host,session)) return false;
            try {
                byte[] key = session.getPeerCertificates()[0].getPublicKey().getEncoded();
                return MessageDigest.isEqual(expected,MessageDigest.getInstance("SHA-256").digest(key));
            } catch (Exception unavailable) { return false; }
        });
    }

    static HttpURLConnection connect(Link link, URL url, int timeout) throws IOException {
        HttpURLConnection c = link.open(url);
        c.setInstanceFollowRedirects(false);
        c.setUseCaches(false);
        c.setConnectTimeout(Math.min(timeout, 6000));
        c.setReadTimeout(timeout);
        return c;
    }

    private String request(String path, String body, int max, String pass) throws Exception {
        boolean login = path.equals("/");
        boolean summary = path.equals("/router/public");
        if (!summary && (!origin.startsWith("https://") || (!login && session == null)))
            throw new IOException();
        HttpURLConnection c = connect(link, new URL(origin + path), summary ? 3500 : 20000);
        long started = System.nanoTime();
        byte[] bytes = null;
        try {
            if (!summary && peer != null && c instanceof HttpsURLConnection)
                restrict((HttpsURLConnection)c,peer);
            if (!summary && !login) {
                c.setRequestProperty("Cookie",session);
                c.setRequestProperty("X-Router-Activity","1");
            }
            if (pass != null) c.setRequestProperty("X-Config-Pass", pass);
            if (body != null) {
                bytes = body.getBytes(StandardCharsets.UTF_8);
                c.setRequestMethod("POST");
                c.setRequestProperty("Content-Type", login ? "application/x-www-form-urlencoded" : "application/json");
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(bytes.length);
            }
            c.connect();
            if (!summary) {
                // Normal system TLS validation still applies. Bind saved credentials
                // to the original device key even across identical private IPs.
                byte[] key = link.fingerprint(c);
                if (peer != null && !MessageDigest.isEqual(peer, key)) throw new IOException();
                peer = key;
            }
            if (bytes != null) {
                try (OutputStream out = c.getOutputStream()) { out.write(bytes); }
            }
            int code = c.getResponseCode();
            if (login) {
                String cookie = c.getHeaderField("Set-Cookie");
                if (code != 303 || !"/".equals(c.getHeaderField("Location")) || cookie == null ||
                    !cookie.matches("session=[a-f0-9]{32};.*"))
                    throw new Failure(code == 200 ? 401 : code);
                session = cookie.substring(0, cookie.indexOf(';'));
                return "";
            }
            if (code != 200) throw new Failure(code);
            if (max == 0) return "";
            try (InputStream in = c.getInputStream()) {
                ByteArrayOutputStream data = new ByteArrayOutputStream();
                byte[] buf = new byte[4096];
                for (int n; (n = in.read(buf)) != -1;) {
                    if (data.size() + n > max || Thread.currentThread().isInterrupted() ||
                        System.nanoTime() - started > TimeUnit.SECONDS.toNanos(summary ? 5 : 30))
                        throw new IOException();
                    data.write(buf,0,n);
                }
                return data.toString("UTF-8");
            }
        } finally {
            if (bytes != null) Arrays.fill(bytes, (byte)0);
            c.disconnect();
        }
    }

    String summary() throws Exception { return request("/router/public", null, 2048, null); }

    void login(String password, String code, byte[] expectedPeer) throws Exception {
        if (password.isEmpty() || password.indexOf(0) >= 0 || password.getBytes(StandardCharsets.UTF_8).length > 63 ||
            !code.matches("([0-9]{6}|[a-fA-F0-9]{20})?")) throw new IllegalArgumentException();
        session = null;
        peer = expectedPeer;
        request("/", "username=admin&login_password=" + URLEncoder.encode(password,"UTF-8") +
            "&code=" + code, 0, null);
    }

    byte[] peer() { return peer.clone(); }

    static String keyId(byte[] digest) {
        StringBuilder id = new StringBuilder();
        for (int i = 0; i < 6; i++) id.append(String.format(Locale.ROOT,"%02X",digest[i]));
        return id.toString();
    }

    String status() throws Exception { return request("/router/status", null, 512 * 1024, null); }

    String action(String json) throws Exception {
        if (json.getBytes(StandardCharsets.UTF_8).length > 6144) throw new IllegalArgumentException();
        return request("/router/action", json, 4096, null);
    }

    void logout() {
        try {
            if (session != null) request("/?logout=1", null, 0, null);
        } catch (Exception ignored) {
            // A reboot or lost Wi-Fi may have already closed the session.
        } finally {
            session = null;
            peer = null;
        }
    }

    /** The only transfer state retained across Wi-Fi changes. Never serialized. */
    static final class Copy {
        final String source;
        private final long created = System.nanoTime();
        private final long wall = System.currentTimeMillis();
        private final byte[] key;
        private final byte[] password;
        private String envelope;

        private Copy(String source, byte[] key, byte[] password, String envelope) {
            this.source = source;
            this.key = key;
            this.password = password;
            this.envelope = envelope;
        }
        synchronized boolean available() {
            long age = System.currentTimeMillis() - wall;
            if (age < 0 || age >= TimeUnit.MINUTES.toMillis(10) ||
                System.nanoTime() - created >= TimeUnit.MINUTES.toNanos(10)) clear();
            return envelope != null;
        }
        synchronized void clear() {
            Arrays.fill(password, (byte)0);
            envelope = null;
        }
        String keyId() { return RouterApi.keyId(key); }
        boolean sameDevice(byte[] peer) { return MessageDigest.isEqual(key, peer); }
    }

    Copy exportSettings() throws Exception {
        byte[] secret = new byte[32];
        new SecureRandom().nextBytes(secret);
        String pass = Base64.getUrlEncoder().withoutPadding().encodeToString(secret);
        String envelope = request("/api/config-export", "{\"pass\":\"" + pass + "\"}", MAX_COPY, null);
        Matcher m = SEALED.matcher(envelope);
        if (!m.matches() || m.group(1).length() % 4 != 0 || Base64.getDecoder().decode(m.group(1)).length <= 16)
            throw new IOException();
        return new Copy(origin,peer(),secret,envelope);
    }

    String importSettings(Copy copy) throws Exception {
        String pass, envelope;
        synchronized (copy) {
            if (!copy.available() || peer == null || copy.sameDevice(peer)) throw new IOException();
            pass = Base64.getUrlEncoder().withoutPadding().encodeToString(copy.password);
            envelope = copy.envelope;
        }
        return request("/api/config-import", envelope, 4096, pass);
    }
}
