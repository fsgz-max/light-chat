package io.github.fsgzmax.lightchat;

import android.app.ActivityManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PowerManager;
import android.os.Process;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;

/** Модель в памяти: загрузка, вопросы, выгрузка. Вся работа идёт в одном своём потоке, экран узнаёт о переменах через {@link Watcher} */
final class Engine {
    interface Watcher { void onEngine(); }

    static final int CLOSED = 0, LOADING = 1, READY = 2, RECALLING = 3, READING = 4, WRITING = 5;
    private static final int CTX = 16384;                    // сколько слов помещается в разговор
    private static final long KEEP_BYTES = 600L << 20;       // сколько места отводим под сохранённые состояния разговоров
    private static final long IDLE_MS = 8_000;               // через сколько после сворачивания освобождать память: через 10 с система замораживает приложение вместе с ней

    private static Engine one;

    static synchronized Engine get(Context c) {
        if (one == null) one = new Engine(c.getApplicationContext());
        return one;
    }

    private final Context app;
    private final Base base;
    private final SharedPreferences prefs;
    private final Handler main = new Handler(Looper.getMainLooper()), work;
    private final File states, cache;
    private final PowerManager power;

    // Видно экрану (меняется под замком this)
    private int state = CLOSED, percent;
    private long chat;                                       // в каком разговоре пишется ответ
    private Base.Message reply;
    private String error;
    private Watcher watcher;
    private boolean posted, visible;

    // Только для потока движка, кроме handle: по нему экран просит остановиться
    private volatile long handle;
    private volatile boolean stopped;
    private long inChat = NONE, inLast, inBefore = -1;       // какой разговор модель помнит (0 - новый), до какого сообщения и до какого может отступить
    private boolean dirty, inThink;                          // состояние новее того, что на диске; с каким режимом начат новый разговор
    private static final long NONE = -1;

    private Engine(Context c) {
        app = c;
        base = Base.get(c);
        prefs = prefs(c);
        power = c.getSystemService(PowerManager.class);
        states = new File(c.getNoBackupFilesDir(), "states");
        cache = new File(c.getNoBackupFilesDir(), "start");
        states.mkdirs();
        cache.mkdirs();
        HandlerThread t = new HandlerThread("model", Process.THREAD_PRIORITY_URGENT_DISPLAY);
        t.start();
        work = new Handler(t.getLooper());
    }

    static SharedPreferences prefs(Context c) { return c.getSharedPreferences("settings", Context.MODE_PRIVATE); }

    // ---- для экрана ----

    synchronized void watch(Watcher w) { watcher = w; }
    synchronized int state() { return state; }
    synchronized int percent() { return percent; }
    synchronized long chat() { return chat; }
    synchronized String error() { return error; }
    synchronized boolean busy() { return state >= RECALLING; }

    /** Копия ответа, который сейчас пишется в этом разговоре, или null */
    synchronized Base.Message reply(long inChat) {
        if (reply == null || chat != inChat) return null;
        Base.Message m = new Base.Message();
        m.id = reply.id; m.text = reply.text; m.thought = reply.thought; m.words = reply.words;
        return m;
    }

    /** Приложение на экране: загрузить модель заранее, чтобы первый вопрос не ждал */
    void warm() {
        synchronized (this) { visible = true; }
        work.removeCallbacks(sleep);
        work.post(() -> { try { open(); } catch (Exception e) { fail(e); } });
    }

    /** Вопрос набирают: модель тем временем читает его начало, и после отправки ответ пойдёт почти сразу */
    void typing(long id, long edited, String text, boolean think) { // edited - вопрос, который он заменит, или 0
        synchronized (this) {
            if (busy()) return;
            typedChat = id; typedOver = edited; typed = text; typedThink = think;
        }
        work.removeCallbacks(ahead);
        work.postDelayed(ahead, 150);
    }
    private long typedChat, typedOver;
    private String typed;
    private boolean typedThink;

    /** Приложение свернули: если ничего не пишется, вернуть память телефону */
    void rest() {
        synchronized (this) { visible = false; }
        work.removeCallbacks(sleep);
        work.postDelayed(sleep, IDLE_MS);
    }

    /** Ответить на последнее сообщение разговора */
    void ask(long id, boolean think) {
        synchronized (this) {
            if (busy()) return;
            state = handle == 0 ? LOADING : READING;
            chat = id;
            percent = 0;
            error = null;
            stopped = false;
            reply = new Base.Message();
        }
        tell();
        work.removeCallbacks(sleep);
        work.removeCallbacks(ahead);
        work.post(() -> answer(id, think));
    }

    void stop() {
        stopped = true;
        synchronized (this) { if (handle != 0) Core.stop(handle); }
    }

    /** Память или указания изменились: загрузить модель заново с новыми настройками */
    void reload() { work.post(() -> { close(); try { open(); } catch (Exception e) { fail(e); } }); }

    /** Указания изменились: начатый, но ещё не отправленный новый разговор начать заново */
    void restart() { work.post(() -> { if (inChat == 0) inChat = NONE; }); }

    /** Разговор удалён: его состояние больше не нужно */
    void forget(long id) {
        work.post(() -> {
            for (File f : files()) if (f.getName().startsWith(id + "-")) f.delete();
            if (inChat == id) { inChat = NONE; dirty = false; }
        });
    }

    // ---- поток движка ----

    private final Runnable sleep = () -> { if (!busy() && !shown()) close(); };

    private synchronized boolean shown() { return visible; }

    private final Runnable ahead = this::readAhead;

    private void readAhead() {
        long id, edited;
        String text;
        boolean think;
        synchronized (this) { id = typedChat; edited = typedOver; text = typed; think = typedThink; }
        if (busy() || !shown() || handle == 0) return;
        try {
            List<Base.Message> all = id == 0 ? new ArrayList<>() : base.messages(id);
            if (edited != 0) all.removeIf(m -> m.id >= edited);
            if (!all.isEmpty() && all.get(all.size() - 1).user) all.remove(all.size() - 1); // вопрос без ответа при отправке нового исчезнет
            if (edited != 0 && inChat == id && inLast >= edited) keep(); // передумают менять - прежний ответ не придётся перечитывать
            recall(id, all.isEmpty() ? 0 : all.get(all.size() - 1).id, all, think);
            if (Core.draft(handle, bytes(text.stripLeading()), think)) work.post(ahead); // понемногу: если нажмут «Отправить», ждать недолго
        } catch (Exception e) {
            fail(e);
        }
    }

    private void set(int s) {
        synchronized (this) { state = s; }
        tell();
    }

    private void tell() { // не чаще десяти раз в секунду: каждое слово отдельно рисовать незачем
        synchronized (this) {
            if (posted) return;
            posted = true;
        }
        main.postDelayed(() -> {
            Watcher w;
            synchronized (this) { posted = false; w = watcher; }
            if (w != null) w.onEngine();
        }, 90);
    }

    private void fail(Exception e) {
        close();
        synchronized (this) { error = e.getMessage(); state = CLOSED; reply = null; }
        tell();
    }

    /** Где лежит модель: в своей папке или там, куда её положили с компьютера */
    static File model(Context c) {
        File own = new File(c.getExternalFilesDir(null), "model.gguf");
        for (File f : new File[] { own, new File("/data/local/tmp/n2/model.gguf") }) if (f.canRead()) return f;
        return own;
    }

    private void open() throws Exception {
        if (handle != 0) return;
        set(LOADING);
        handle = Core.open(model(app).getPath(), cache.getPath(), CTX, megabytes(), cores(), prefs.getBoolean("gpu", true));
        inChat = NONE;
        set(READY);
    }

    private void close() {
        if (handle == 0) return;
        keep();
        long h;
        synchronized (this) { h = handle; handle = 0; }
        inChat = NONE;
        Core.close(h);
        set(CLOSED);
    }

    /** Сколько памяти дать экспертам. Автоматически - чтобы другим приложениям осталось не меньше двух гигабайт */
    private int megabytes() {
        int set = prefs.getInt("memory", 0);
        if (set != 0) return set;
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        app.getSystemService(ActivityManager.class).getMemoryInfo(m);
        long free = (m.availMem >> 20) - 2048 - 800; // 800 МБ - остальные матрицы и память разговора
        return (int) Math.max(1024, Math.min(3072, free / 256 * 256));
    }

    /** Шесть самых быстрых ядер, начиная с самого быстрого */
    private static int[] cores() {
        int n = Runtime.getRuntime().availableProcessors();
        long[] speed = new long[n];
        Integer[] order = new Integer[n];
        for (int i = 0; i < n; i++) {
            order[i] = i;
            try {
                speed[i] = Long.parseLong(new String(Files.readAllBytes(new File("/sys/devices/system/cpu/cpu" + i + "/cpufreq/cpuinfo_max_freq").toPath())).trim());
            } catch (Exception e) {
                speed[i] = i; // обычно быстрые ядра идут последними
            }
        }
        Arrays.sort(order, Comparator.comparingLong((Integer i) -> -speed[i]).thenComparingInt(i -> -i));
        int[] v = new int[Math.min(6, Math.max(1, n - 2))];
        for (int i = 0; i < v.length; i++) v[i] = order[i];
        return v;
    }

    private File file(long id, long last) { return new File(states, id + "-" + last + ".kv"); }

    private File[] files() {
        File[] f = states.listFiles();
        return f == null ? new File[0] : f;
    }

    /** Сохранить то, что модель помнит о разговоре: иначе потом его придётся читать заново. Старые записи удаляются */
    private void keep() {
        if (!dirty || inChat <= 0) return;
        dirty = false;
        for (File f : files()) if (f.getName().startsWith(inChat + "-")) f.delete();
        Core.save(handle, file(inChat, inLast).getPath());
        File[] all = files();
        Arrays.sort(all, Comparator.comparingLong(f -> -f.lastModified()));
        long total = 0;
        for (File f : all) if ((total += f.length()) > KEEP_BYTES) f.delete();
    }

    /** Телефон нагрелся - работаем бережно: слов за минуту столько же, а процессор занят на треть меньше. Остыл - снова быстро */
    private void care() { Core.calm(handle, power.getCurrentThermalStatus() != PowerManager.THERMAL_STATUS_NONE); }

    /** Модель должна помнить разговор ровно до сообщения last (0 - пустой разговор) */
    private void recall(long id, long last, List<Base.Message> old, boolean think) throws Exception {
        if (inChat == 0 && last == 0 && inThink == think) inChat = id; // новый разговор, вопрос которого читали при наборе, получил номер
        if (inChat == id && inLast == last && (id != 0 || inThink == think)) return;
        if (inChat == id && inBefore == last && Core.undo(handle)) { inLast = last; inBefore = -1; return; }
        if (inChat != id) keep();
        inChat = id;
        inLast = last;
        inBefore = -1;
        dirty = false;
        if (last != 0 && Core.load(handle, file(id, last).getPath())) return;
        inThink = think;
        Core.start(handle, bytes(prefs.getString("system", "").trim()), think);
        for (Base.Message m : old) Core.add(handle, m.user, bytes(m.text));
    }

    private void answer(long id, boolean think) {
        Base.Message out;
        synchronized (this) { out = reply; }
        try {
            open();
            List<Base.Message> all = base.messages(id);
            Base.Message question = all.remove(all.size() - 1);
            long last = all.isEmpty() ? 0 : all.get(all.size() - 1).id;
            boolean known = inChat == id && (inLast == last || inBefore == last) || last == 0 || file(id, last).exists();
            set(known ? READING : RECALLING);
            recall(id, last, all, think);

            StringBuilder text = new StringBuilder(), thought = new StringBuilder();
            long[] saved = { System.currentTimeMillis(), 0 };
            care();
            Core.Sink sink = (kind, b) -> {
                String s = new String(b, StandardCharsets.UTF_8);
                synchronized (this) {
                    if (kind == Core.PROGRESS) {
                        percent = Integer.parseInt(s);
                    } else {
                        state = WRITING;
                        reply.words++;
                        if (kind == Core.THOUGHT) reply.thought = thought.append(s).toString(); else reply.text = text.append(s).toString();
                    }
                }
                tell();
                if (System.currentTimeMillis() - saved[1] > 2000) {
                    saved[1] = System.currentTimeMillis();
                    care();
                }
                if (System.currentTimeMillis() - saved[0] > 3000 && text.length() > 0) { // если систему заставят закрыть приложение, написанное не пропадёт
                    saved[0] = System.currentTimeMillis();
                    out.end = Core.STOPPED;
                    base.put(id, out);
                }
            };
            int[] r = stopped ? new int[] { Core.STOPPED, 0, 0, 0, 0 } : Core.ask(handle, bytes(question.text), think, 0.6f, sink);
            out.end = r[0]; out.words = r[2]; out.first = r[3]; out.millis = r[4];
            if (out.words > 0) base.put(id, out); // остановили до первого слова - вопрос остаётся без ответа
            if (out.end == Core.FULL && out.words == 0) { inChat = NONE; } else { inBefore = last; inLast = out.id != 0 ? out.id : question.id; dirty = out.id != 0; }
            synchronized (this) {
                if (out.end == Core.FULL) error = "Разговор больше не помещается в память модели. Начните новый.";
                reply = null;
                state = READY;
            }
            tell();
        } catch (Exception e) {
            if (out.id != 0 || !out.text.isEmpty()) { out.end = Core.STOPPED; base.put(id, out); }
            fail(e);
        }
        main.post(() -> Keeper.stop(app));
        if (!shown()) rest();
    }

    private static byte[] bytes(String s) { return s.getBytes(StandardCharsets.UTF_8); }
}
