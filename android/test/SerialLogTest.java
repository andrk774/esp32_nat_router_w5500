package dev.routerbox.s3;
public final class SerialLogTest {
    public static void main(String[] args){
        SerialLog log=new SerialLog();
        assert "hello\n\tмир".equals(log.append("hello\r\n\t\u0000мир"));
        assert log.append(new String(new char[20000]).replace('\0','x')).length()==16000;
        log.clear();assert "".equals(log.append(""));
        String emoji="😀";
        String tail=new String(new char[15998]).replace('\0','x');
        assert (emoji+tail).equals(log.append(emoji+tail));
        assert (tail+"y").equals(log.append("y")); // Evict the entire pair, not just its first half.
        assert (tail+"yz").equals(log.append("z"));
        log.clear();
        assert (emoji+tail).equals(log.append("a"+emoji+tail));
        System.out.println("USB log bounds, controls and clear passed");
    }
}
