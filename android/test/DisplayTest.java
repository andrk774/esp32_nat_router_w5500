package dev.routerbox.s3;

public class DisplayTest {
    public static void main(String[] args) {
        assert Display.state(false,null) == Display.UNREACHABLE;
        assert Display.state(true,null) == Display.CHECKING;
        assert Display.state(true,false) == Display.OFFLINE;
        assert Display.state(true,true) == Display.ONLINE;
        assert Display.state(true,"true") == Display.CHECKING;
        assert Display.CHECKING.title(true).equals("Проверка сети");
        assert Display.ONLINE.title(false).equals("Online");
        assert Display.uptime(59,false).equals("<1 min");
        assert Display.uptime(3599,true).equals("59 мин");
        assert Display.uptime(3600,true).equals("1 ч 0 мин");
        assert Display.uptime(90000,false).equals("1 d 1 h");
        assert Display.mode("wifi",true).equals("Wi-Fi");
        assert Display.mode("off",false).equals("Off");
        assert Display.mode("eth",true).equals("Ethernet");
        System.out.println("Android dashboard and widget display states passed");
    }
}
