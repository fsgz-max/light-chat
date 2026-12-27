package io.github.fsgzmax.lightchat;

import android.app.DownloadManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.net.ConnectivityManager;
import android.net.Uri;
import android.os.SystemClock;
import android.os.storage.StorageManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayDeque;
import java.util.Locale;

/**
 * Скачивание модели: единственное, для чего приложению нужен интернет. Качает системный загрузчик. Он кладёт файл прямо в папку приложения,
 * после обрыва связи продолжает с того же места и работает, даже если приложение закрыть. Скачанный файл сверяется с контрольной суммой
 */
final class Fetch {
    static final int NONE = 0, LOADING = 1, WAITING = 2, CHECKING = 3; // не качаем; качаем; ждём сеть; проверяем скачанное
    // Именно та версия файла, с которой проверен движок
    private static final String FROM = "https://huggingface.co/paulccg/Neutrino-2-Trellis/resolve/1a95f514574a8f35dc73376b117d619317fc1b5a/Neutrino-2-Trellis.gguf";
    private static final String SUM = "5fcc2171c2c6ac803b92b3c230434cf41f069fe214894e3435fcc9ada38f795f"; // SHA-256
    static final long SIZE = 5_230_688_960L;
    private static final long SPARE = 200_000_000;     // столько места должно остаться телефону
    private static final String KEY = "fetch";         // под каким номером нас помнит загрузчик

    private static Fetch one;

    static synchronized Fetch get(Context c) {
        if (one == null) one = new Fetch(c.getApplicationContext());
        return one;
    }

    private final Context app;
    private final SharedPreferences prefs;
    private final DownloadManager loader;
    private final File part, whole;
    private final ArrayDeque<long[]> past = new ArrayDeque<>(); // { когда, сколько было байт }: по последним секундам видна скорость

    // Меняют экран и поток проверки
    private volatile int state = NONE;
    private volatile long done;
    private volatile String trouble;

    private Fetch(Context c) {
        app = c;
        prefs = Engine.prefs(c);
        loader = c.getSystemService(DownloadManager.class);
        part = new File(c.getExternalFilesDir(null), "model.part");
        whole = new File(c.getExternalFilesDir(null), "model.gguf");
    }

    int state() { return state; }
    /** Сколько байт скачано или уже проверено */
    long done() { return done; }
    /** Почему не вышло, или null */
    String trouble() { return trouble; }

    /** Байт в секунду, 0 - пока не ясно */
    long speed() {
        long[] a = past.peekFirst(), b = past.peekLast();
        return a == null || b[0] - a[0] < 4000 ? 0 : (b[1] - a[1]) * 1000 / (b[0] - a[0]);
    }

    /** Сеть есть, но трафик в ней платный или ограничен: мобильный интернет, раздача с телефона, часто и VPN */
    boolean metered() {
        ConnectivityManager m = app.getSystemService(ConnectivityManager.class);
        return m.getActiveNetwork() != null && m.isActiveNetworkMetered();
    }

    boolean online() { return app.getSystemService(ConnectivityManager.class).getActiveNetwork() != null; }

    long free() {
        try {
            StorageManager s = app.getSystemService(StorageManager.class);
            return s.getAllocatableBytes(s.getUuidForPath(part.getParentFile())); // вместе с тем, что система освободит сама
        } catch (IOException | RuntimeException e) {
            return part.getParentFile() == null ? 0 : part.getParentFile().getUsableSpace();
        }
    }

    boolean fits() { return free() + part.length() > SIZE + SPARE; }

    /** any - качать через любую сеть, а не только через Wi-Fi */
    void start(boolean any) {
        cancel();
        if (!fits()) { trouble = "Не хватает места: модель занимает " + giga(SIZE) + "\u00a0ГБ, а свободно " + giga(free()) + "\u00a0ГБ."; return; }
        try {
            long id = loader.enqueue(new DownloadManager.Request(Uri.parse(FROM)).setTitle("Модель для «Лёгкого чата»")
                    .setDestinationInExternalFilesDir(app, null, part.getName()).setAllowedOverMetered(any).setAllowedOverRoaming(any));
            prefs.edit().putLong(KEY, id).apply();
            state = LOADING;
        } catch (RuntimeException e) { // так бывает, если системное приложение «Загрузки» отключено
            trouble = "Не удалось начать скачивание. Проверьте, что в настройках телефона включено приложение «Загрузки».";
        }
    }

    /** Остановить и удалить недокачанное */
    void cancel() {
        drop();
        part.delete();
        trouble = null;
        state = NONE;
        done = 0;
        past.clear();
    }

    /** Забыть о загрузке. Файл, если он ещё лежит под временным именем, загрузчик удалит */
    private void drop() {
        long id = prefs.getLong(KEY, 0);
        if (id == 0) return;
        try { loader.remove(id); } catch (RuntimeException ignored) { }
        prefs.edit().remove(KEY).apply();
    }

    /** Узнать у загрузчика, как дела. Вызывается примерно раз в секунду, пока экран на виду */
    void look() {
        long id = prefs.getLong(KEY, 0);
        if (id == 0 || state == CHECKING) return;
        if (whole.canRead()) { drop(); return; } // модель уже на месте: приложение закрыли сразу после проверки
        try (Cursor c = loader.query(new DownloadManager.Query().setFilterById(id))) {
            if (c == null || !c.moveToFirst()) { cancel(); return; } // отменили из шторки
            int status = c.getInt(c.getColumnIndexOrThrow(DownloadManager.COLUMN_STATUS)), reason = c.getInt(c.getColumnIndexOrThrow(DownloadManager.COLUMN_REASON));
            done = Math.max(0, c.getLong(c.getColumnIndexOrThrow(DownloadManager.COLUMN_BYTES_DOWNLOADED_SO_FAR)));
            if (status == DownloadManager.STATUS_SUCCESSFUL) { check(); return; }
            if (status == DownloadManager.STATUS_FAILED) { String why = why(reason); cancel(); trouble = why; return; }
            state = status == DownloadManager.STATUS_RUNNING ? LOADING : WAITING;
        }
        long now = SystemClock.elapsedRealtime();
        if (state != LOADING || !past.isEmpty() && now - past.peekLast()[0] > 5000) past.clear(); // стояли или долго не смотрели
        if (state == LOADING) past.add(new long[] { now, done });
        while (past.size() > 20) past.removeFirst();
    }

    private static String why(int reason) {
        switch (reason) {
            case DownloadManager.ERROR_INSUFFICIENT_SPACE: return "На телефоне кончилось место.";
            case DownloadManager.ERROR_HTTP_DATA_ERROR: case DownloadManager.ERROR_UNHANDLED_HTTP_CODE: case DownloadManager.ERROR_CANNOT_RESUME:
                return "Связь с сайтом оборвалась. Попробуйте ещё раз.";
            default: return (reason >= 400 && reason < 600 ? "Сайт с моделью ответил ошибкой " : "Скачивание не удалось, ошибка ") + reason + ". Попробуйте позже.";
        }
    }

    private void check() {
        state = CHECKING;
        done = 0;
        new Thread(() -> {
            String bad = null;
            try (FileInputStream in = new FileInputStream(part)) {
                MessageDigest sum = MessageDigest.getInstance("SHA-256");
                byte[] b = new byte[1 << 20];
                long n = 0;
                for (int k; (k = in.read(b)) > 0; done = n += k) sum.update(b, 0, k);
                StringBuilder s = new StringBuilder();
                for (byte x : sum.digest()) s.append(String.format("%02x", x));
                if (!s.toString().equals(SUM)) bad = "Файл скачался с ошибкой. Попробуйте ещё раз.";
                else if (!part.renameTo(whole)) bad = "Не удалось сохранить файл модели.";
            } catch (IOException | NoSuchAlgorithmException e) {
                bad = "Не удалось проверить скачанный файл: " + e.getMessage();
            }
            drop();
            trouble = bad;
            done = 0;
            state = NONE;
            if (bad == null) Engine.get(app).arrived();
        }, "check").start();
    }

    /** Гигабайты с одним знаком после запятой */
    static String giga(long bytes) { return String.format(Locale.ROOT, "%.1f", bytes / 1e9).replace('.', ','); }
}
