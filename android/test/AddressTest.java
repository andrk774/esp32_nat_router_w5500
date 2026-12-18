package dev.routerbox.s3;

public class AddressTest {
    public static void main(String[] args) {
        assert Address.origin("192.168.4.1").equals("http://192.168.4.1");
        assert Address.origin("https://172.16.0.1:444/").equals("https://172.16.0.1:444");
        assert Address.origin("10.0.0.1").equals("http://10.0.0.1");
        for (String invalid : new String[]{"127.0.0.1","8.8.8.8","172.32.0.1","192.168.1.1:0",
                "http://user@192.168.4.1","192.168.1.1/a","10.0.0.1?q","10.0.0.1:99999",
                "10.010.1.1","10.0.0.1.example.org","file:///10.0.0.1","10.0.0.256"}) {
            try { Address.origin(invalid); throw new AssertionError(invalid); }
            catch (IllegalArgumentException expected) { }
        }
        System.out.println("Android local router address tests passed");
    }
}
