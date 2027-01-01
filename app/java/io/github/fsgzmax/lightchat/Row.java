package io.github.fsgzmax.lightchat;

import java.util.List;

/** Строка списка на экране разговора: вопрос, абзац ответа, код, таблица, итог… */
final class Row {
    static final int TEXT = 0, HEAD = 1, ITEM = 2, QUOTE = 3, FORMULA = 4, QUESTION = 5, CODE = 6, TABLE = 7, RULE = 8, THOUGHT = 9, FOOT = 10, WAIT = 11, STEP = 12, KINDS = 13;

    final int kind;
    final CharSequence text;
    final String raw;             // исходный текст: по нему видно, изменилась ли строка. У кода - язык, у размышлений и действий - заголовок, у итога - чего в нём не было
    int level;                    // уровень заголовка; у действия - что с ним стало
    long step;                    // номер действия на телефоне
    String note = "";             // и чем оно кончилось
    List<CharSequence[]> cells;   // таблица
    Base.Message message;         // чья это строка
    boolean last, open, live;     // последнее сообщение; размышления развёрнуты, а у итога - ответ читается вслух; ещё пишутся

    Row(int kind, CharSequence text, String raw) { this.kind = kind; this.text = text; this.raw = raw; }

    boolean same(Row o) {
        return o.kind == kind && o.level == level && o.last == last && o.open == open && o.live == live && o.message == message && o.step == step && o.raw.equals(raw) && o.text.toString().contentEquals(text);
    }
}
