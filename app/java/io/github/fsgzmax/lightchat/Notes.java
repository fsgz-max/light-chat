package io.github.fsgzmax.lightchat;

import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.MediaStore;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Заметки - обычные текстовые файлы в папке «Документы/Лёгкий чат». Доступа к чужим файлам для этого не нужно: приложение видит только свои */
final class Notes {
    private static final Uri FILES = MediaStore.Files.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
    private static final String FOLDER = "Documents/Лёгкий чат/", END = ".txt";
    private static final int MOST = 4000; // длиннее модели не показываем: читать ей пришлось бы минуты

    /** Название, которое годится в имя файла */
    static String name(String s) throws Phone.Refusal {
        if (s.toLowerCase(java.util.Locale.ROOT).endsWith(END)) s = s.substring(0, s.length() - END.length());
        s = s.substring(s.lastIndexOf('/') + 1).replaceAll("[\\\\:*?\"<>|\\p{Cntrl}]", " ").replaceAll("\\s+", " ").replaceAll("^[. ]+|[. ]+$", "");
        if (s.length() > 60) s = s.substring(0, 60).trim();
        if (s.isEmpty()) throw new Phone.Refusal("Такое название не подходит");
        return s;
    }

    static List<String> all(Context c) {
        List<String> list = new ArrayList<>();
        try (Cursor q = query(c)) {
            while (q != null && q.moveToNext()) {
                String s = q.getString(1);
                list.add(s.endsWith(END) ? s.substring(0, s.length() - END.length()) : s);
            }
        }
        return list;
    }

    /** Файл заметки или null. Большие и маленькие буквы не различаются */
    static Uri find(Context c, String title) {
        try (Cursor q = query(c)) {
            while (q != null && q.moveToNext()) if (q.getString(1).equalsIgnoreCase(title + END)) return ContentUris.withAppendedId(FILES, q.getLong(0));
        }
        return null;
    }

    private static Cursor query(Context c) {
        return c.getContentResolver().query(FILES, new String[] { MediaStore.MediaColumns._ID, MediaStore.MediaColumns.DISPLAY_NAME },
                MediaStore.MediaColumns.RELATIVE_PATH + "=? AND " + MediaStore.MediaColumns.OWNER_PACKAGE_NAME + "=?", new String[] { FOLDER, c.getPackageName() }, MediaStore.MediaColumns.DATE_MODIFIED + " DESC");
    }

    /** Новая заметка, а если такая уже есть - ещё строка в ней */
    static void write(Context c, String title, String text) throws IOException {
        ContentResolver r = c.getContentResolver();
        Uri file = find(c, title);
        if (file == null) {
            ContentValues v = new ContentValues();
            v.put(MediaStore.MediaColumns.DISPLAY_NAME, title + END);
            v.put(MediaStore.MediaColumns.MIME_TYPE, "text/plain");
            v.put(MediaStore.MediaColumns.RELATIVE_PATH, FOLDER);
            file = r.insert(FILES, v);
            if (file == null) throw new IOException("не удалось создать файл");
        }
        try (OutputStream o = r.openOutputStream(file, "wa")) {
            if (o == null) throw new IOException("не удалось открыть файл");
            o.write((text.trim() + "\n").getBytes(StandardCharsets.UTF_8));
        }
    }

    static String read(Context c, String title) throws IOException, Phone.Refusal {
        Uri file = find(c, title);
        if (file == null) {
            List<String> all = all(c);
            throw new Phone.Refusal("Заметки «" + title + "» нет. " + (all.isEmpty() ? "Других тоже нет" : "Есть: " + String.join(", ", all)));
        }
        try (InputStream in = c.getContentResolver().openInputStream(file)) {
            if (in == null) throw new IOException("не удалось открыть файл");
            String s = new String(in.readAllBytes(), StandardCharsets.UTF_8).trim();
            return s.isEmpty() ? "Заметка пуста" : s.length() > MOST ? s.substring(0, MOST) + "… (дальше не показано)" : s;
        }
    }

    private Notes() {}
}
