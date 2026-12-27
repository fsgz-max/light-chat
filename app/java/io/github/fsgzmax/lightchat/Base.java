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
import java.util.List;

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
        int words, millis, first, end; // сколько слов модели, за сколько мс, мс до первого слова, чем кончилось
    }

    private static Base one;

    static synchronized Base get(Context c) {
        if (one == null) one = new Base(c.getApplicationContext());
        return one;
    }

    private Base(Context c) { super(c, "chats.db", null, 1); }

    @Override public void onConfigure(SQLiteDatabase db) { db.setForeignKeyConstraintsEnabled(true); }

    @Override public void onCreate(SQLiteDatabase db) {
        db.execSQL("CREATE TABLE chats(id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, time INTEGER NOT NULL)");
        db.execSQL("CREATE TABLE messages(id INTEGER PRIMARY KEY AUTOINCREMENT, chat INTEGER NOT NULL REFERENCES chats(id) ON DELETE CASCADE, user INTEGER NOT NULL, "
                + "text TEXT NOT NULL, thought TEXT NOT NULL, words INTEGER NOT NULL, millis INTEGER NOT NULL, first INTEGER NOT NULL, ending INTEGER NOT NULL)");
        db.execSQL("CREATE INDEX by_chat ON messages(chat, id)");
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

    long newChat(String title) {
        ContentValues v = new ContentValues();
        v.put("title", title);
        v.put("time", System.currentTimeMillis());
        return getWritableDatabase().insertOrThrow("chats", null, v);
    }

    void rename(long chat, String title) {
        ContentValues v = new ContentValues();
        v.put("title", title);
        getWritableDatabase().update("chats", v, "id=" + chat, null);
    }

    void delete(long chat) { getWritableDatabase().delete("chats", "id=" + chat, null); }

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
        return list;
    }

    /** Записать новое сообщение или дописать прежнее: у нового id = 0 */
    void put(long chat, Message m) {
        SQLiteDatabase db = getWritableDatabase();
        ContentValues v = new ContentValues();
        v.put("chat", chat); v.put("user", m.user); v.put("text", m.text); v.put("thought", m.thought);
        v.put("words", m.words); v.put("millis", m.millis); v.put("first", m.first); v.put("ending", m.end);
        if (m.id != 0) { db.update("messages", v, "id=" + m.id, null); return; }
        m.id = db.insertOrThrow("messages", null, v);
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
            for (Message m : messages(h.id)) to.write((m.user ? "Вы:\n" : "Модель:\n") + m.text.trim() + "\n\n");
            to.write("\n");
        }
    }

    void clear() { getWritableDatabase().delete("chats", null, null); }

    /** Удалить сообщения, начиная с этого */
    void cut(long chat, long from) { getWritableDatabase().delete("messages", "chat=" + chat + " AND id>=" + from, null); }
}
