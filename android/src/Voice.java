package dev.routerbox.s3;

import java.util.Locale;

/** Commands have no free-form parameters. Never interpret arbitrary speech as an action. */
enum Voice {
    STATUS("Обнови статус","Refresh status"),
    MAP("Открой карту","Open map"),
    NEXT("Следующий роутер","Next router"),
    SETTINGS("Открой настройки","Open settings"),
    DIAGNOSE("Запусти диагностику","Run diagnostics");

    private final String ru, en;
    Voice(String ru, String en) { this.ru = ru; this.en = en; }
    String title(boolean russian) { return russian ? ru : en; }

    static Voice parse(String text) {
        if (text == null || text.length() > 80 || text.matches("(?s).*\\p{Cntrl}.*")) return null;
        String phrase = text.trim().toLowerCase(Locale.ROOT).replaceAll(" +"," ").replaceFirst("[.!?]$","");
        for (Voice command : values())
            if (phrase.equalsIgnoreCase(command.en) || phrase.equalsIgnoreCase(command.ru)) return command;
        return null;
    }
}
