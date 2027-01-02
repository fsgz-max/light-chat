package io.github.fsgzmax.lightchat;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.database.sqlite.SQLiteOpenHelper;
import java.io.IOException;
import java.io.Writer;
import java.text.DateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Разговоры и сообщения на диске */
final class Base extends SQLiteOpenHelper {
    static final class Chat {
        long id, time;
        String title;
    }

    static final class Message {
        long id;
        boolean user;
        String text = "", thought = "";
        /** Вопрос вместе с текстом приложенных файлов: таким его читает модель. sees - фото и звук она получит отдельно */
        String full(boolean sees) {
            if (files.isEmpty()) return text;
            StringBuilder s = new StringBuilder();
            for (Attach a : files) {
                if (a.kind == Attach.TEXT) s.append("[Файл «").append(a.name).append("»]\n").append(a.text()).append("\n[Конец файла]\n\n");
                else if (!sees) s.append(a.kind == Attach.PHOTO ? "[К вопросу приложено фото, но видеть его ты не можешь]\n\n" : "[К вопросу приложена запись голоса, но слышать её ты не можешь]\n\n");
            }
            return s.append(text).toString();
        }

        int words, millis, first, end; // сколько слов модели, за сколько мс, мс до первого слова, чем кончилось
        List<Attach> files = new ArrayList<>(); // что приложено к вопросу
        Counts counts;                          // сводка об ответе; у старых ответов её нет
        List<Step> steps = new ArrayList<>(); // у вопроса - что модель делала на телефоне, чтобы на него ответить
    }

    /** Сводка: кто отвечал и чего это стоило телефону */
    static final class Counts {
        String model = "";
        int read, reading, context, most, memory; // прочитано токенов и за сколько мс; занято в контексте и сколько в нём всего; память приложения, МБ
    }

    /** Действие на телефоне. Они же составляют журнал: он остаётся, и когда разговор удалён */
    static final class Step {
        static final int WAITS = 0, DONE = 1, REFUSED = 2, FAILED = 3, AGREED = 4;
        static final String NO = "Хозяин отказался. Действие не выполнено";
        long id, time;
        int state;
        String name = "", args = "", title = "", detail = "", result = ""; // вызов, как его написала модель; что показали хозяину; что ответили модели

        /** Это поиск в Википедии или счёт: на телефоне он ничего не меняет и в журнал не попадает */
        boolean aside() { return aside(name); }
        static boolean aside(String name) { return name.equals(Wiki.FIND) || name.equals(Phone.COUNT); }

        /** Это действие что-то меняет: прочесть заметку или поискать - не в счёт */
        boolean acts() { return !aside() && !name.equals("read_note") && !name.equals("list_notes"); }

        /** Неудачная попытка, о которой хозяину знать незачем: выражение записано неверно или искать уже хватит. Модель ответит и без неё */
        boolean idle() { return state == FAILED && (name.equals(Phone.COUNT) || result.endsWith(Agent.ENOUGH)); }

        /** Чем кончилось, для хозяина */
        String end() {
            if (state == WAITS) return "";
            if (state == AGREED) return "Разрешено";
            if (state == REFUSED) return aside() ? "Остановлено" : "Не разрешено"; // на поиск разрешения не спрашивают, его только останавливают
            if (state == DONE && name.equals(Wiki.FIND)) return Wiki.sources(result);
            return result.length() <= 160 && result.indexOf('\n') < 0 ? result : state == DONE ? "Сделано" : "Не получилось";
        }
    }

    private static Base one;

    static synchronized Base get(Context c) {
        if (one == null) one = new Base(c.getApplicationContext());
        return one;
    }

    private final java.io.File folder; // где лежат приложенные файлы

    private Base(Context c) { super(c, "chats.db", null, 1); folder = Attach.folder(c); }

    @Override public void onConfigure(SQLiteDatabase db) { db.setForeignKeyConstraintsEnabled(true); }

    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE chats(id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, time INTEGER NOT NULL)");
        db.execSQL("CREATE TABLE messages(id INTEGER PRIMARY KEY AUTOINCREMENT, chat INTEGER NOT NULL REFERENCES chats(id) ON DELETE CASCADE, user INTEGER NOT NULL, "
                + "text TEXT NOT NULL, thought TEXT NOT NULL, words INTEGER NOT NULL, millis INTEGER NOT NULL, first INTEGER NOT NULL, ending INTEGER NOT NULL)");
        db.execSQL("CREATE INDEX by_chat ON messages(chat, id)");
    }

    /** Эти таблицы появились позже. Номер версии прежний, чтобы и старое приложение открывало те же разговоры */
    @Override public void onOpen(SQLiteDatabase db) {
        if (db.isReadOnly()) return;
        db.execSQL("CREATE TABLE IF NOT EXISTS agents(chat INTEGER PRIMARY KEY REFERENCES chats(id) ON DELETE CASCADE)"); // разговоры, в которых модель может действовать
        db.execSQL("CREATE TABLE IF NOT EXISTS wikis(chat INTEGER PRIMARY KEY REFERENCES chats(id) ON DELETE CASCADE)"); // и те, где она ищет в Википедии
        db.execSQL("CREATE TABLE IF NOT EXISTS steps(id INTEGER PRIMARY KEY AUTOINCREMENT, question INTEGER NOT NULL, time INTEGER NOT NULL, state INTEGER NOT NULL, "
                + "name TEXT NOT NULL, args TEXT NOT NULL, title TEXT NOT NULL, detail TEXT NOT NULL, result TEXT NOT NULL)");
        db.execSQL("CREATE TABLE IF NOT EXISTS attached(id INTEGER PRIMARY KEY AUTOINCREMENT, message INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE, kind INTEGER NOT NULL, name TEXT NOT NULL, file TEXT NOT NULL)");
        db.execSQL("CREATE TABLE IF NOT EXISTS counts(message INTEGER PRIMARY KEY REFERENCES messages(id) ON DELETE CASCADE, model TEXT NOT NULL, read INTEGER NOT NULL, reading INTEGER NOT NULL, "
                + "context INTEGER NOT NULL, most INTEGER NOT NULL, memory INTEGER NOT NULL)");
        db.execSQL("CREATE INDEX IF NOT EXISTS by_message ON attached(message)");
        db.execSQL("CREATE INDEX IF NOT EXISTS by_question ON steps(question)");
    }

    @Override public void onUpgrade(SQLiteDatabase db, int from, int to) {}

    List<Chat> chats() {
        List<Chat> list = new ArrayList<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT id, title, time FROM chats ORDER BY time DESC", null)) {
            while (c.moveToNext()) {
                Chat h = new Chat();
                h.id = c.getLong(0); h.title = c.getString(1); h.time = c.getLong(2);
                list.add(h);
            }
        }
        return list;
    }

    long newChat(String title, boolean agent, boolean wiki) {
        ContentValues v = new ContentValues();
        v.put("title", title);
        v.put("time", System.currentTimeMillis());
        long id = getWritableDatabase().insertOrThrow("chats", null, v);
        if (agent) getWritableDatabase().execSQL("INSERT INTO agents VALUES(" + id + ")");
        if (wiki) wiki(id, true);
        return id;
    }

    boolean agent(long chat) { return has("agents", chat); }

    boolean wiki(long chat) { return has("wikis", chat); }

    void wiki(long chat, boolean on) { getWritableDatabase().execSQL(on ? "INSERT OR IGNORE INTO wikis VALUES(" + chat + ")" : "DELETE FROM wikis WHERE chat=" + chat); }

    private boolean has(String table, long chat) {
        try (Cursor c = getReadableDatabase().rawQuery("SELECT 1 FROM " + table + " WHERE chat=" + chat, null)) { return c.moveToFirst(); }
    }

    void rename(long chat, String title) {
        ContentValues v = new ContentValues();
        v.put("title", title);
        getWritableDatabase().update("chats", v, "id=" + chat, null);
    }

    void delete(long chat) {
        unfind("chat=" + chat);
        getWritableDatabase().delete("chats", "id=" + chat, null);
    }

    /** Поиски и счёт исчезают вместе со своими вопросами: в журнале их нет */
    private void unfind(String messages) { getWritableDatabase().delete("steps", ASIDE + " AND question IN (SELECT id FROM messages WHERE " + messages + ")", null); }

    private static final String ASIDE = "name IN ('" + Wiki.FIND + "','" + Phone.COUNT + "')";

    List<Message> messages(long chat) {
        List<Message> list = new ArrayList<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT id, user, text, thought, words, millis, first, ending FROM messages WHERE chat=" + chat + " ORDER BY id", null)) {
            while (c.moveToNext()) {
                Message m = new Message();
                m.id = c.getLong(0); m.user = c.getInt(1) != 0; m.text = c.getString(2); m.thought = c.getString(3);
                m.words = c.getInt(4); m.millis = c.getInt(5); m.first = c.getInt(6); m.end = c.getInt(7);
                list.add(m);
            }
        }
        for (Message m : list) if (m.user) { m.steps = steps("WHERE question=" + m.id + " ORDER BY id"); m.files = files(m.id); } else m.counts = counts(m.id);
        return list;
    }

    private List<Attach> files(long message) {
        List<Attach> list = new ArrayList<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT kind, name, file FROM attached WHERE message=" + message + " ORDER BY id", null)) {
            while (c.moveToNext()) list.add(new Attach(c.getInt(0), c.getString(1), new java.io.File(folder, c.getString(2))));
        }
        return list;
    }

    /** Имена всех приложенных файлов, которые ещё нужны */
    Set<String> attached() {
        Set<String> all = new HashSet<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT file FROM attached", null)) { while (c.moveToNext()) all.add(c.getString(0)); }
        return all;
    }

    private Counts counts(long message) {
        try (Cursor c = getReadableDatabase().rawQuery("SELECT model, read, reading, context, most, memory FROM counts WHERE message=" + message, null)) {
            if (!c.moveToFirst()) return null;
            Counts n = new Counts();
            n.model = c.getString(0); n.read = c.getInt(1); n.reading = c.getInt(2); n.context = c.getInt(3); n.most = c.getInt(4); n.memory = c.getInt(5);
            return n;
        }
    }

    void put(long message, Counts n) {
        ContentValues v = new ContentValues();
        v.put("message", message); v.put("model", n.model); v.put("read", n.read); v.put("reading", n.reading); v.put("context", n.context); v.put("most", n.most); v.put("memory", n.memory);
        getWritableDatabase().insertWithOnConflict("counts", null, v, SQLiteDatabase.CONFLICT_REPLACE);
    }

    /** Последние вопросы из всех разговоров, без повторов */
    List<String> asked(int most) {
        List<String> list = new ArrayList<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT text FROM messages WHERE user<>0 AND text<>'' GROUP BY text ORDER BY MAX(id) DESC LIMIT " + most, null)) { while (c.moveToNext()) list.add(c.getString(0)); }
        return list;
    }

    private List<Step> steps(String which) {
        List<Step> list = new ArrayList<>();
        try (Cursor c = getReadableDatabase().rawQuery("SELECT id, time, state, name, args, title, detail, result FROM steps " + which, null)) {
            while (c.moveToNext()) {
                Step s = new Step();
                s.id = c.getLong(0); s.time = c.getLong(1); s.state = c.getInt(2);
                s.name = c.getString(3); s.args = c.getString(4); s.title = c.getString(5); s.detail = c.getString(6); s.result = c.getString(7);
                if (s.state == Step.WAITS) { s.state = Step.REFUSED; s.result = Step.NO; } // приложение закрыли раньше, чем хозяин ответил
                if (s.state == Step.AGREED) { s.state = Step.FAILED; s.result = "Приложение закрылось раньше, чем стало известно, что получилось"; }
                list.add(s);
            }
        }
        return list;
    }

    /** Последние действия, от новых к старым */
    List<Step> journal(int most) { return steps("WHERE NOT " + ASIDE + " ORDER BY id DESC LIMIT " + most); }

    void clearJournal() { getWritableDatabase().delete("steps", "NOT " + ASIDE, null); }

    /** Записать действие: у нового id = 0 */
    void put(long question, Step s) {
        ContentValues v = new ContentValues();
        v.put("question", question); v.put("time", s.time); v.put("state", s.state); v.put("name", s.name); v.put("args", s.args);
        v.put("title", s.title); v.put("detail", s.detail); v.put("result", s.result);
        if (s.id != 0) getWritableDatabase().update("steps", v, "id=" + s.id, null); else s.id = getWritableDatabase().insertOrThrow("steps", null, v);
    }

    /** На вопрос отвечают заново: прежние действия остаются только в журнале */
    void forgetSteps(long question) {
        unfind("id=" + question);
        getWritableDatabase().execSQL("UPDATE steps SET question=0 WHERE question=" + question);
    }

    /** Записать новое сообщение или дописать прежнее: у нового id = 0 */
    void put(long chat, Message m) {
        SQLiteDatabase db = getWritableDatabase();
        ContentValues v = new ContentValues();
        v.put("chat", chat); v.put("user", m.user); v.put("text", m.text); v.put("thought", m.thought);
        v.put("words", m.words); v.put("millis", m.millis); v.put("first", m.first); v.put("ending", m.end);
        if (m.id != 0) { db.update("messages", v, "id=" + m.id, null); return; }
        m.id = db.insertOrThrow("messages", null, v);
        for (Attach a : m.files) {
            ContentValues f = new ContentValues();
            f.put("message", m.id); f.put("kind", a.kind); f.put("name", a.name); f.put("file", a.file.getName());
            db.insertOrThrow("attached", null, f);
        }
        ContentValues t = new ContentValues();
        t.put("time", System.currentTimeMillis());
        db.update("chats", t, "id=" + chat, null);
    }

    /** Все разговоры обычным текстом, от старых к новым */
    void export(Writer to) throws IOException {
        List<Chat> all = chats();
        Collections.reverse(all);
        for (Chat h : all) {
            to.write("==== " + h.title + " ====\n" + DateFormat.getDateTimeInstance(DateFormat.LONG, DateFormat.SHORT).format(h.time) + "\n\n");
            for (Message m : messages(h.id)) {
                to.write(m.user ? "Вы:\n" : "Модель:\n");
                for (Attach a : m.files) to.write("[" + a.name + "]\n");
                to.write(m.text.trim() + "\n\n");
            }
            to.write("\n");
        }
    }

    void clear() {
        unfind("1");
        getWritableDatabase().delete("chats", null, null);
    }

    /** Удалить сообщения, начиная с этого */
    void cut(long chat, long from) {
        unfind("chat=" + chat + " AND id>=" + from);
        getWritableDatabase().delete("messages", "chat=" + chat + " AND id>=" + from, null);
    }
}
