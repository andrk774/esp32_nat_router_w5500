package dev.routerbox.s3;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** Exercises requests and stream framing without contacting a network. */
public class ProtocolTest {
    private static final String FIRST = "https://192.168.4.1";
    private static final String OTHER = "https://10.0.0.1";
    private static final String COOKIE = "session=" + String.join("", Collections.nCopies(32,"a"));
    private static final String SALT = String.join("", Collections.nCopies(32, "1"));
    private static final String ENC = "{\"enc\":1,\"s\":\"" + SALT + "\",\"n\":\"" + SALT + SALT.substring(16)
        + "\",\"c\":\"" + Base64.getEncoder().encodeToString(new byte[64]) + "\"}";
    private static final String OK = "{\"ok\":true}";

    private static class Response extends HttpURLConnection {
        ByteArrayOutputStream body = new ByteArrayOutputStream();
        String cookie = COOKIE + "; Path=/; HttpOnly; Secure";
        String location = "/";
        String data = OK;
        boolean closed;
        Response(URL url) { super(url); responseCode = 200; }
        public void connect() {}
        public boolean usingProxy() { return false; }
        public void disconnect() { closed = true; }
        public String getHeaderField(String name) {
            return "Set-Cookie".equals(name) ? cookie : "Location".equals(name) ? location : null;
        }
        public int getResponseCode() { return responseCode; }
        public OutputStream getOutputStream() { return body; }
        public InputStream getInputStream() { return new ByteArrayInputStream(data.getBytes(StandardCharsets.UTF_8)); }
        String sent() throws Exception { return body.toString("UTF-8"); }
    }
    private static class Fake implements RouterApi.Link {
        byte[] key = new byte[32];
        Response last;
        Queue<Response> queue = new ArrayDeque<>();
        Response reply(String url, int code, String text) throws Exception {
            Response r = new Response(new URL(url)) {{ responseCode = code; }};
            r.data = text;
            queue.add(r);
            return r;
        }
        public HttpURLConnection open(URL url) {
            last = queue.remove();
            assert last.getURL().toString().equals(url.toString()) : url;
            return last;
        }
        public byte[] fingerprint(HttpURLConnection c) { return key.clone(); }
    }
    private interface Step { void run() throws Exception; }
    private static void reject(Step action) throws Exception {
        try { action.run(); throw new AssertionError("unsafe request accepted"); }
        catch(IOException | IllegalArgumentException expected) { }
    }
    public static void main(String[] args) throws Exception {
        Fake f = new Fake();
        RouterApi source = new RouterApi(FIRST, f);
        RouterApi plain = new RouterApi("192.168.4.1", f);
        reject(() -> plain.login("test", "", null));
        reject(source::status);
        reject(plain::exportSettings);
        reject(() -> plain.action("{}"));
        reject(() -> source.login("x\0y", "", null));
        reject(() -> source.login("test", "12", null));
        f.reply("http://192.168.4.1/router/public", 200, OK);
        assert plain.summary().equals(OK);
        assert f.last.getRequestProperty("Cookie") == null && !f.last.getInstanceFollowRedirects();
        f.reply("http://192.168.4.1/router/public", 200, String.join("", Collections.nCopies(2049, "x")));
        reject(plain::summary);
        f.reply(FIRST + "/",303,"").location = "https://other.invalid/";
        reject(() -> source.login("test", "", null));
        f.reply(FIRST + "/",303,"").location = "/observer";
        reject(() -> source.login("test", "", null));
        f.reply(FIRST + "/",303,"").cookie = "session=broken";
        reject(() -> source.login("test", "", null));
        f.reply(FIRST + "/",200,"bad form");
        reject(() -> source.login("test", "", null));
        f.reply(FIRST + "/",303,"");
        f.key[0] = 1;
        reject(() -> source.login("test", "", new byte[32]));
        assert f.last.body.size() == 0;
        f.reply(FIRST + "/",303,"");
        source.login("a &+ф", "123456", f.key.clone());
        assert f.last.sent().contains("login_password=a+%26%2B%D1%84");
        assert f.last.sent().contains("username=admin") && f.last.sent().contains("code=123456");
        assert f.last.getRequestMethod().equals("POST") && f.last.closed;
        assert !f.last.getInstanceFollowRedirects() && !f.last.getUseCaches();
        f.reply(FIRST + "/router/status",200,OK);
        assert source.status().equals(OK) && f.last.getRequestProperty("Cookie").equals(COOKIE);
        f.reply(FIRST + "/router/action",200,OK);
        assert source.action("{\"action\":\"confirm\"}").equals(OK);
        assert f.last.sent().contains("confirm") && f.last.getRequestMethod().equals("POST");
        reject(() -> source.action(String.join("",Collections.nCopies(6145,"x"))));
        f.reply(FIRST + "/router/action",307,"");
        reject(() -> source.action("{}"));
        for(String bad : new String[]{"[]", "{}", ENC.replace("\"enc\":1", "\"enc\":0"),
                ENC.replace("\"c\":", "\"secret\":\"plain\",\"c\":"), ENC.replace("AAAA", "====")}) {
            f.reply(FIRST + "/api/config-export",200,bad);
            reject(source::exportSettings);
        }
        f.reply(FIRST + "/api/config-export",200,String.join("",Collections.nCopies(525000,"x")));
        reject(source::exportSettings);
        f.reply(FIRST + "/api/config-export",200,ENC);
        RouterApi.Copy copy = source.exportSettings();
        String stored = f.last.sent();
        assert stored.matches("\\{\"pass\":\"[a-zA-Z0-9_-]{43}\"\\}");
        reject(() -> source.importSettings(copy));
        RouterApi target = new RouterApi(OTHER, f);
        f.key[0] = 2;
        f.reply(OTHER + "/",303,"");
        target.login("other", "0123456789abcdef0123", null);
        f.reply(OTHER + "/api/config-import",200,OK);
        assert target.importSettings(copy).equals(OK);
        assert f.last.sent().equals(ENC) && stored.contains(f.last.getRequestProperty("X-Config-Pass"));
        copy.clear();
        reject(() -> target.importSettings(copy));
        f.reply(OTHER + "/?logout=1",200,"");
        target.logout();
        reject(target::status);
        assert f.queue.isEmpty();

        String endpoint = OTHER + ":8443/router-home";
        assert Events.stream(endpoint).toString().equals(endpoint + "/json");
        for(String bad : new String[]{FIRST, FIRST+"/a/b", FIRST+"/../a", "https:opaque", "http://192.168.4.1/a",
                FIRST + "/x?auth=y", "https://outside.invalid/a", FIRST + "/a\n"}) {
            reject(() -> Events.stream(bad));
        }
        URL stream = Events.stream(endpoint);
        assert Events.message(stream,"message","router-home","Hello\nthere").equals("Hello there");
        assert Events.message(stream,"message","other","Ignored").isEmpty();
        assert Events.message(stream,"open","router-home","Ignored").isEmpty();
        assert Events.message(stream,"message","router-home",String.join("",Collections.nCopies(1001,"x"))).length() == 1000;
        reject(() -> Events.bearer("malformed\nvalue"));
        assert Events.bearer("tk_mock-token").equals("Bearer tk_mock-token");
        InputStream lines = new ByteArrayInputStream("1\r\n2\n".getBytes(StandardCharsets.UTF_8));
        assert Events.line(lines).equals("1") && Events.line(lines).equals("2") && Events.line(lines) == null;
        reject(() -> Events.line(new ByteArrayInputStream(new byte[32769])));
        System.out.println("Android login, settings, encrypted migration and push stream mocks passed");
    }
}
