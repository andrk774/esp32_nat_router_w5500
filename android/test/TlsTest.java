package dev.routerbox.s3;

import com.sun.net.httpserver.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import javax.net.ssl.*;

/** Only a disposable HTTPS fixture on the loopback interface. */
public class TlsTest {
    public static void main(String[] args) throws Exception {
        KeyStore store = KeyStore.getInstance("PKCS12");
        char[] password = args[1].toCharArray();
        try (InputStream input = new FileInputStream(args[0])) { store.load(input,password); }
        KeyManagerFactory keys = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
        TrustManagerFactory trust = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        keys.init(store,password);
        trust.init(store);
        SSLContext tls = SSLContext.getInstance("TLS");
        tls.init(keys.getKeyManagers(),trust.getTrustManagers(),null);
        HttpsServer server = HttpsServer.create(new InetSocketAddress("127.0.0.1",0),0);
        server.setHttpsConfigurator(new HttpsConfigurator(tls));
        String cookie = "session=" + String.join("",Collections.nCopies(32,"b"));
        List<String> calls = Collections.synchronizedList(new ArrayList<>());
        server.createContext("/", exchange -> {
            String path = exchange.getRequestURI().toString();
            calls.add(path);
            try {
                if (path.equals("/")) {
                    ByteArrayOutputStream body = new ByteArrayOutputStream();
                    try (InputStream input = exchange.getRequestBody()) {
                        for (int b; (b = input.read()) != -1;) body.write(b);
                    }
                    assert body.toString("UTF-8").equals("username=admin&login_password=mock&code=123456");
                    exchange.getResponseHeaders().set("Location","/");
                    exchange.getResponseHeaders().set("Set-Cookie",cookie + "; Path=/; Secure; HttpOnly");
                    exchange.sendResponseHeaders(303,-1);
                } else {
                    assert cookie.equals(exchange.getRequestHeaders().getFirst("Cookie"));
                    byte[] data = "{}".getBytes(StandardCharsets.UTF_8);
                    exchange.sendResponseHeaders(200,data.length);
                    exchange.getResponseBody().write(data);
                }
            } finally { exchange.close(); }
        });
        server.start();
        try {
            RouterApi.Link loopback = target -> {
                URL url = new URL("https","127.0.0.1",server.getAddress().getPort(),target.getFile());
                HttpsURLConnection c = (HttpsURLConnection)url.openConnection(Proxy.NO_PROXY);
                c.setSSLSocketFactory(tls.getSocketFactory());
                return c;
            };
            RouterApi router = new RouterApi("https://10.0.0.1",loopback);
            router.login("mock","123456",null);
            assert router.status().equals("{}");
            router.logout();
            assert calls.toString().equals("[/, /router/status, /?logout=1]") : calls;
            System.out.println("Android HTTPS loopback mock passed");
        } finally { server.stop(0); }
    }
}
