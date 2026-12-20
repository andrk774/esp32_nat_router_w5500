package dev.routerbox.s3;

public class MobileTest {
    private static void reject(Runnable action) {
        try { action.run(); throw new AssertionError("accepted invalid data"); }
        catch (IllegalArgumentException expected) { }
    }

    public static void main(String[] args) {
        String first = "https://192.168.4.1:8443", second = "http://10.0.0.1";
        assert Address.qr(first).equals(first);
        assert Address.qr(second + "/").equals(second);
        assert Address.qr("http://192.168.4.1").equals("http://192.168.4.1");
        for (String bad : new String[]{null,"","192.168.4.1","WIFI:S:test;;","https://8.8.8.8",
            "https://u@10.0.0.1",first + "?key=x",first + "#fragment",first + "/router",
            first + "/%2f",second + ":0",second + ":65536",second + "\n",first + "\0",
            "http://010.0.0.1","http:////10.0.0.1","https://10.1.0.1:0000080"}) {
            reject(() -> Address.qr(bad));
        }

        for (Voice command : Voice.values()) {
            assert Voice.parse(command.title(true)) == command;
            assert Voice.parse(command.title(false)) == command;
        }
        assert Voice.parse(" ОБНОВИ   СТАТУС! ") == Voice.STATUS;
        assert Voice.parse("Run diagnostics.") == Voice.DIAGNOSE;
        for (String bad : new String[]{null,"","не обнови статус","do not run diagnostics",
            "open settings and run diagnostics","disable wifi","run diagnostics\nadmin","reboot"}) {
            assert Voice.parse(bad) == null;
        }

        Snapshot live = Snapshot.capture(123456L,"wifi",3,777L,true,null,false);
        Snapshot restored = Snapshot.restore(live.encode());
        assert restored != null && restored.at == 123456L && restored.mode.equals("wifi");
        assert restored.clients == 3 && restored.uptime == 777L;
        assert restored.internet && restored.gateway == null && !restored.dns;
        assert Snapshot.restore(Snapshot.capture(42,"off",0L,0,null,true,null).encode()).internet == null;
        reject(() -> Snapshot.capture(1,"bad",0,0,true,null,null));
        reject(() -> Snapshot.capture(1,"eth",-1,0,true,null,null));
        reject(() -> Snapshot.capture(1,"eth",3.5,0,true,null,null));
        reject(() -> Snapshot.capture(1,"eth",Long.MAX_VALUE,0,true,null,null));
        reject(() -> Snapshot.capture(1,"eth",1,-1,true,null,null));
        reject(() -> Snapshot.capture(1,"eth",1,0,"true",null,null));
        for (String corrupt : new String[]{null,"",live.encode()+"|extra","1|eth|0|0|x|1|1",
            "0|wifi|1|1|1|1|0","1|bad|1|1|0|0|0","1|eth|0|0|-|-|999"}) {
            assert Snapshot.restore(corrupt) == null;
        }

        SitePlan plan = new SitePlan();
        int last = SitePlan.SIDE * SitePlan.SIDE - 1;
        assert plan.put(first,0) && plan.put(second,last);
        assert !plan.put(first,last) && !plan.put(second,-1) && !plan.put(first,last+1);
        assert first.equals(plan.at(0)) && second.equals(plan.at(last));
        assert plan.put(first,1) && plan.at(0) == null && plan.cell(first) == 1;
        plan.remove(first);
        assert plan.cell(first) == -1 && plan.put(second,1) && plan.at(last) == null;
        System.out.println("Android QR, voice, offline summary and router map tests passed");
    }
}
