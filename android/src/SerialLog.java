package dev.routerbox.s3;

/** Bounded ephemeral display; device control characters cannot alter the screen. */
final class SerialLog {
    private static final int LIMIT=16000;
    private final StringBuilder text=new StringBuilder();
    synchronized String append(String chunk) {
        for(int i=0;i<chunk.length();i++) {
            char c=chunk.charAt(i);
            if(c=='\n'||c=='\t'||c>=32&&c!=127)text.append(c);
        }
        if(text.length()>LIMIT)text.delete(0,text.length()-LIMIT);
        return text.toString();
    }
    synchronized void clear(){text.setLength(0);}
}
