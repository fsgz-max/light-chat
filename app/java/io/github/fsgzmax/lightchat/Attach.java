package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.ImageDecoder;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.CharacterCodingException;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.List;
import java.util.Set;
import java.util.UUID;

/** То, что приложили к вопросу: фото, звук или текстовый файл. Копия лежит в папке приложения, пока жив сам вопрос */
final class Attach {
    static final int PHOTO = 0, SOUND = 1, TEXT = 2;
    static final int MOST = 4;                // столько приложений помещается в один вопрос
    private static final int SIDE = 1280;     // до скольких точек уменьшать фото: мельче модель всё равно не видит
    private static final int BYTES = 4 << 20; // длиннее текст незачем и читать

    final int kind;
    final String name;
    final File file;

    Attach(int kind, String name, File file) { this.kind = kind; this.name = name; this.file = file; }

    static File folder(Context c) {
        File f = new File(c.getFilesDir(), "attached");
        f.mkdirs();
        return f;
    }

    private static File fresh(Context c, String end) { return new File(folder(c), UUID.randomUUID() + end); }

    static Attach photo(Context c, Uri from) throws IOException {
        Bitmap b = ImageDecoder.decodeBitmap(ImageDecoder.createSource(c.getContentResolver(), from), (d, info, s) -> { // поворот из снимка учитывается сам
            int w = info.getSize().getWidth(), h = info.getSize().getHeight(), most = Math.max(w, h);
            if (most > SIDE) d.setTargetSize(Math.max(1, w * SIDE / most), Math.max(1, h * SIDE / most));
            d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
        });
        File f = fresh(c, ".jpg");
        try (OutputStream out = new FileOutputStream(f)) { b.compress(Bitmap.CompressFormat.JPEG, 90, out); }
        return new Attach(PHOTO, "Фото", f);
    }

    static Attach sound(Context c, byte[] wav, int seconds) throws IOException {
        File f = fresh(c, ".wav");
        Files.write(f.toPath(), wav);
        return new Attach(SOUND, "Запись, " + seconds + "\u00a0с", f);
    }

    /** letters - сколько знаков поместится в память модели: лишнее отрезается */
    static Attach text(Context c, Uri from, int letters) throws IOException {
        byte[] b;
        try (InputStream in = c.getContentResolver().openInputStream(from)) {
            if (in == null) throw new IOException("Файл не открывается");
            ByteArrayOutputStream all = new ByteArrayOutputStream();
            byte[] part = new byte[1 << 16];
            for (int n; all.size() < BYTES && (n = in.read(part)) > 0; ) all.write(part, 0, n);
            b = all.toByteArray();
        }
        String s = decode(b).replace("\r\n", "\n").trim();
        if (s.isEmpty()) throw new IOException("В файле нет текста");
        File f = fresh(c, ".txt");
        Files.write(f.toPath(), cut(s, letters).getBytes(StandardCharsets.UTF_8));
        return new Attach(TEXT, name(c, from) + (s.length() > letters ? " (начало)" : ""), f);
    }

    boolean whole() { return !name.endsWith(" (начало)"); }

    private static String cut(String s, int letters) {
        if (s.length() <= letters) return s;
        return s.substring(0, Character.isHighSurrogate(s.charAt(letters - 1)) ? letters - 1 : letters);
    }

    /** Кодировка нигде не записана: её выдают первые байты и то, складываются ли остальные в UTF-8. Старые русские файлы - в windows-1251 */
    static String decode(byte[] b) throws IOException {
        if (starts(b, 0xEF, 0xBB, 0xBF)) return new String(b, 3, b.length - 3, StandardCharsets.UTF_8);
        if (starts(b, 0xFF, 0xFE) || starts(b, 0xFE, 0xFF)) return new String(b, StandardCharsets.UTF_16);
        if (starts(b, '%', 'P', 'D', 'F') || starts(b, 'P', 'K', 3, 4) || starts(b, '{', '\\', 'r', 't', 'f')) throw new IOException("Подойдёт только обычный текст: txt, md, csv, код. PDF и документы Word модель не прочтёт");
        for (byte x : b) if (x == 0) throw new IOException("Это не текстовый файл");
        int end = b.length;
        if (end == BYTES || end > BYTES) for (int i = 0; i < 3 && end > 0 && (b[end - 1] & 0x80) != 0; i++) end--; // буква на месте обрыва могла прочитаться не целиком
        try {
            return StandardCharsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(b, 0, end)).toString();
        } catch (CharacterCodingException e) {
            return new String(b, Charset.forName("windows-1251"));
        }
    }

    private static boolean starts(byte[] b, int... with) {
        if (b.length < with.length) return false;
        for (int i = 0; i < with.length; i++) if ((b[i] & 0xFF) != with[i]) return false;
        return true;
    }

    private static String name(Context c, Uri u) {
        try (Cursor q = c.getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (q != null && q.moveToFirst() && q.getString(0) != null) return q.getString(0).replaceAll("[\\n«»\\[\\]]", " ").trim();
        } catch (RuntimeException ignored) { // без имени обойдёмся
        }
        return "Текст";
    }

    String text() {
        try {
            return new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "(файл не сохранился)";
        }
    }

    /** Есть ли среди сообщений фото или звук: без них незачем загружать ту часть модели, которая видит и слышит */
    static boolean media(List<Base.Message> all) {
        for (Base.Message m : all) for (Attach a : m.files) if (a.kind != TEXT) return true;
        return false;
    }

    /** Удалить файлы, вопросов с которыми больше нет. keep - приложенные к вопросу, который ещё не отправлен; самые новые могут ещё готовиться */
    static void sweep(Context c, Base base, List<Attach> keep) {
        Set<String> used = base.attached();
        for (Attach a : keep) used.add(a.file.getName());
        File[] all = folder(c).listFiles();
        if (all != null) for (File f : all) if (!used.contains(f.getName()) && System.currentTimeMillis() - f.lastModified() > 60_000) f.delete();
    }
}
