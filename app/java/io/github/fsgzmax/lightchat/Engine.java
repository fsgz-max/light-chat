package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.Process;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.List;

/** Модель в памяти: загрузка, вопросы, выгрузка. Вся работа идёт в одном своём потоке, экран узнаёт о переменах через {@link Watcher} */
final class Engine {
    interface Watcher { void onEngine(); }

    static final int CLOSED = 0, LOADING = 1, READY = 2, RECALLING = 3, READING = 4, WRITING = 5, FINDING = 6;
    private static final long KEEP_BYTES = 600L << 20;       // сколько места самое меньшее отводим под сохранённые состояния разговоров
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
    private final Heat heat;
    final Agent agent;

    // Видно экрану (меняется под замком this)
    private int state = CLOSED, percent;
    private long chat;                                       // в каком разговоре пишется ответ
    private Base.Message reply;
    private String error;
    private Watcher watcher;
    private boolean posted;
    private int screens, budget;                             // сколько наших экранов на виду; сколько памяти получили эксперты, МБ
    private boolean alone;                                   // считает один процессор
    private long began, paused;                              // когда пошли слова ответа и когда он прервался ради действия

    // Только для потока движка, кроме handle: по нему экран просит остановиться
    private volatile long handle;                            // Neutrino-2 в нашем движке
    private volatile Gemma gemma;                            // или Gemma в движке Google; загружена самое большее одна
    private boolean see;                                     // в разговоре есть фото или звук
    private volatile boolean stopped;
    private long inChat = NONE, inLast, inBefore = -1;       // какой разговор модель помнит (0 - новый), до какого сообщения и до какого может отступить
    private boolean dirty;                                   // состояние новее того, что на диске
    private int inThink;                                     // с какой глубиной размышлений начат новый разговор
    private boolean inWiki;                                  // знает ли модель в этом разговоре о Википедии
    private String inOrders = "", with = "";                 // с какими указаниями; с какими настройками загружена модель
    private static final long NONE = -1;

    private Engine(Context c) {
        app = c;
        base = Base.get(c);
        prefs = prefs(c);
        if (prefs.contains("mood")) prefs.edit().putInt(Knob.TEMPERATURE.key, prefs.getInt("mood", 6) * 10).remove("mood").apply(); // так температуру хранила версия 1.1
        heat = new Heat(app);
        agent = new Agent(app, base);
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
    synchronized boolean busy() { return reply != null || state >= RECALLING; } // вопрос могли отправить, когда модель ещё загружается
    synchronized boolean alone() { return loaded() && alone; } // считает один процессор: видеоядро выключено или не подходит
    synchronized int memory() { return handle == 0 ? 0 : budget; }

    private boolean loaded() { return handle != 0 || gemma != null; }

    /** Температура корпуса сейчас, градусов, или NaN */
    float degrees() { return heat.now(); }

    /** Скорость и температура, пока пишется ответ */
    synchronized String numbers() {
        long ms = System.currentTimeMillis() - began;
        String t = Float.isNaN(heat.degrees()) ? "" : " · корпус " + Math.round(heat.degrees()) + "°" + (heat.held() ? ", сбавляю темп" : "");
        if (reply == null || reply.words < 5 || ms <= 0) return "";
        return gemma != null ? t.isEmpty() ? "" : t.substring(3) : Rows.speed(reply.words, ms) + t; // Gemma отдаёт по нескольку слов сразу, и сколько их, станет известно в конце
    }

    /** Копия ответа, который сейчас пишется в этом разговоре, или null */
    synchronized Base.Message reply(long inChat) {
        if (reply == null || chat != inChat) return null;
        Base.Message m = new Base.Message();
        m.id = reply.id; m.text = reply.text; m.thought = reply.thought; m.words = reply.words;
        m.steps = new ArrayList<>(reply.steps);
        return m;
    }

    /** Приложение на экране: загрузить модель заранее, чтобы первый вопрос не ждал */
    void warm() {
        synchronized (this) { screens++; }
        Keeper.say(app);
        work.removeCallbacks(sleep);
        work.post(() -> { try { if (ready()) open(); } catch (Exception e) { miss(e); } }); // а модели может ещё не быть: её предложит скачать начальный экран
    }

    /** Вопрос набирают: модель тем временем читает его начало, и после отправки ответ пойдёт почти сразу */
    void typing(long id, long edited, String text, int think, boolean wiki) { // edited - вопрос, который он заменит, или 0
        if (!prefs.getBoolean("ahead", true)) return;
        synchronized (this) {
            if (busy()) return;
            typedChat = id; typedOver = edited; typed = text; typedThink = think; typedWiki = wiki;
        }
        work.removeCallbacks(ahead);
        work.postDelayed(ahead, 150);
    }
    private long typedChat, typedOver;
    private String typed;
    private int typedThink;
    private boolean typedWiki;

    /** Приложение свернули: если ничего не пишется, вернуть память телефону */
    void rest() {
        synchronized (this) { if (--screens > 0) return; } // открыт другой наш экран
        Keeper.say(app);
        later();
    }

    private void later() {
        work.removeCallbacks(sleep);
        work.postDelayed(sleep, IDLE_MS);
    }

    static final int AGENT = -1; // вместо глубины размышлений: разговор, в котором модель действует на телефоне. Сколько думать, она решает сама

    /** Ответить на последнее сообщение разговора. wiki - модель может искать в Википедии */
    void ask(long id, int think, boolean wiki) {
        synchronized (this) {
            if (busy()) return;
            state = loaded() ? READING : LOADING;
            chat = id;
            percent = 0;
            error = null;
            stopped = false;
            agent.begin();
            reply = new Base.Message();
        }
        tell();
        work.removeCallbacks(sleep);
        work.removeCallbacks(ahead);
        work.post(() -> answer(id, think, wiki));
    }

    void stop() {
        stopped = true;
        synchronized (this) { if (handle != 0) Core.stop(handle); }
        Gemma g = gemma;
        if (g != null) g.stop();
        agent.stop();
    }

    /** Настройки могли измениться. Для некоторых модель нужно загрузить заново, а новый, ещё не отправленный разговор - начать с новыми указаниями */
    void settle() {
        work.post(() -> {
            if (loaded() && !with.equals(needs())) reload();
            if (inChat == 0 && !inOrders.equals(orders(inThink, inWiki, false))) inChat = NONE;
        });
    }

    /** Появился файл модели, или выбрали другую */
    void arrived() {
        synchronized (this) { error = null; }
        work.post(this::reload);
    }

    private void reload() {
        close();
        try { if (ready()) open(); else set(CLOSED); } catch (Exception e) { miss(e); }
    }

    private boolean ready() { return Brain.chosen(prefs).at(app).canRead(); }

    /** Настройки, которые действуют только с загрузки */
    private String needs() { return Brain.chosen(prefs).key + " " + prefs.getInt("memory", 0) + " " + context() + " " + prefs.getBoolean("gpu", true); }

    int context() { return Brain.chosen(prefs).context(app); }

    /** Сколько места занимают сохранённые состояния разговоров */
    long saved() {
        long n = 0;
        for (File f : files()) n += f.length();
        return n;
    }

    /** Удалить все разговоры */
    void clear() {
        base.clear();
        work.post(() -> {
            for (File f : files()) f.delete();
            inChat = NONE;
            dirty = false;
            if (gemma != null) gemma.forget();
        });
    }

    /** Разговор удалён: его состояние больше не нужно */
    void forget(long id) {
        work.post(() -> {
            for (File f : files()) if (f.getName().startsWith(id + "-")) f.delete();
            if (inChat == id) { inChat = NONE; dirty = false; }
        });
    }

    // ---- поток движка ----

    private final Runnable sleep = () -> { if (!busy() && !shown()) close(); };

    synchronized boolean shown() { return screens > 0; }

    private final Runnable ahead = this::readAhead;

    private void readAhead() {
        long id, edited;
        String text;
        int think;
        boolean wiki;
        synchronized (this) { id = typedChat; edited = typedOver; text = typed; think = typedThink; wiki = typedWiki; }
        if (busy() || !shown() || handle == 0) return;
        try {
            List<Base.Message> all = id == 0 ? new ArrayList<>() : base.messages(id);
            if (edited != 0) all.removeIf(m -> m.id >= edited);
            if (!all.isEmpty() && all.get(all.size() - 1).user) all.remove(all.size() - 1); // вопрос без ответа при отправке нового исчезнет
            if (edited != 0 && inChat == id && inLast >= edited) keep(); // передумают менять - прежний ответ не придётся перечитывать
            recall(id, all.isEmpty() ? 0 : all.get(all.size() - 1).id, all, think, wiki);
            Core.effort(handle, 4, true, 600); // спешить некуда: вопрос ещё не дописан
            tune(Preset.chosen(prefs)); // задача станет ясна, когда вопрос допишут, а на чтение она не влияет
            if (Core.draft(handle, bytes(text.stripLeading()), Math.max(think, 0), now(think, wiki))) work.post(ahead); // понемногу: если нажмут «Отправить», ждать недолго
        } catch (Exception e) {
            miss(e);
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

    /** Не удалось то, что делали заранее. Если вопрос уже отправлен, ответ попробует ещё раз и сам скажет, что случилось */
    private void miss(Exception e) {
        close();
        synchronized (this) {
            if (reply != null) return;
            error = e.getMessage();
            state = CLOSED;
        }
        tell();
    }

    private void open() throws Exception {
        if (handle != 0 || gemma != null && (gemma.sees || !see)) return;
        close(); // Gemma загружена без той части, которая видит и слышит: она занимает ещё гигабайт и нужна редко
        set(LOADING);
        Brain b = Brain.chosen(prefs);
        if (b.gemma()) {
            with = needs();
            Gemma g = Gemma.open(app, b.at(app), context(), prefs.getBoolean("gpu", true), see);
            synchronized (this) { gemma = g; alone = !g.gpu; }
            set(READY);
            return;
        }
        trim(cache.listFiles((d, n) -> n.startsWith("start-")), KEEP_BYTES / 6); // начало разговора своё у каждых указаний и глубины размышлений
        int mb = Core.megabytes(app, prefs.getInt("memory", 0), context());
        with = needs();
        handle = Core.open(b.at(app).getPath(), cache.getPath(), context(), mb, Heat.cores(), prefs.getBoolean("gpu", true));
        synchronized (this) { budget = mb; alone = Core.gpu(handle).isEmpty(); }
        inChat = NONE;
        set(READY);
    }

    private void close() {
        if (gemma != null) {
            Gemma g;
            synchronized (this) { g = gemma; gemma = null; }
            g.close();
            set(CLOSED);
        }
        if (handle == 0) return;
        keep();
        long h;
        synchronized (this) { h = handle; handle = 0; }
        inChat = NONE;
        Core.close(h);
        set(CLOSED);
    }

    private File file(long id, long last, boolean wiki) { return new File(states, id + "-" + last + (wiki ? "w.kv" : ".kv")); }

    private File[] files() {
        File[] f = states.listFiles();
        return f == null ? new File[0] : f;
    }

    /** Сохранить то, что модель помнит о разговоре: иначе потом его придётся читать заново. Старые записи удаляются */
    private void keep() {
        if (!dirty || inChat <= 0) return;
        dirty = false;
        for (File f : files()) if (f.getName().startsWith(inChat + "-")) f.delete();
        Core.save(handle, file(inChat, inLast, inWiki).getPath());
        trim(files(), Math.max(KEEP_BYTES, 2 * ((100L << 20) + (long) context() * Core.WORD_BYTES))); // хотя бы два самых длинных разговора
    }

    /** Передать движку настройки модели: выбор слов - под задачу, остальное общее */
    private void tune(Preset p) {
        Core.tune(handle, real(p, Knob.TEMPERATURE), p.value(Knob.TOP_K, prefs), real(p, Knob.TOP_P), real(p, Knob.MIN_P), real(p, Knob.REPEAT), real(p, Knob.FREQUENCY),
                real(p, Knob.PRESENCE), prefs.getInt("window", Tuning.WINDOW), prefs.getInt("seed", 0), prefs.getInt("most", 0), prefs.getBoolean("endless", true));
    }

    /** Сводка об ответе, который только что закончен: r - то, что вернул движок */
    private Base.Counts counts(int[] r) {
        Base.Counts n = new Base.Counts();
        n.model = Brain.chosen(prefs).name;
        n.read = r[1]; n.reading = r.length > 5 ? r[5] : r[3]; // наш движок начинает писать, как только дочитал
        n.context = gemma != null ? gemma.length() : Core.length(handle);
        n.most = context();
        n.memory = Core.used(gemma == null);
        return n;
    }

    private float real(Preset p, Knob k) { return k.real(p.value(k, prefs)); }

    /** Оставить самые новые из файлов, сколько поместится */
    private static void trim(File[] all, long bytes) {
        if (all == null) return;
        Arrays.sort(all, Comparator.comparingLong(f -> -f.lastModified()));
        for (File f : all) if ((bytes -= f.length()) < 0) f.delete();
    }

    /** Всё, что модель узнаёт в начале разговора: что ей доступно и чего хочет хозяин */
    private String orders(int think, boolean wiki, boolean count) {
        return ((think == AGENT ? Phone.ORDERS + "\n" : "") + (wiki ? Wiki.orders(app) + "\n" : "") + (count && think != AGENT ? Phone.SUMS + "\n" : "") + instructions(prefs)).trim();
    }

    /** count - дать и калькулятор. Neutrino-2 с инструментами в разговоре отвечает дольше, поэтому ей выражения из вопроса решает сам телефон: {@link Calc#solved} */
    private String tools(int think, boolean wiki, boolean count) { return Phone.tools(think == AGENT, wiki, count, gemma != null); }

    /** Указания хозяина, с которых начинается каждый разговор */
    static String instructions(SharedPreferences p) {
        return ((p.getBoolean("brief", false) ? "Отвечай кратко: самое важное, в нескольких предложениях.\n" : "") + p.getString("system", "")).trim();
    }

    /** Модель должна помнить разговор ровно до сообщения last (0 - пустой разговор) */
    private void recall(long id, long last, List<Base.Message> old, int think, boolean wiki) throws Exception {
        if (inChat == 0 && last == 0 && inThink == think && inWiki == wiki) inChat = id; // новый разговор, вопрос которого читали при наборе, получил номер
        boolean same = inChat == id && inWiki == wiki; // о Википедии модель узнаёт в самом начале: если её включили посреди разговора, он читается заново
        if (same && inLast == last && (id != 0 || inThink == think)) return;
        if (same && inBefore == last && Core.undo(handle)) { inLast = last; inBefore = -1; return; }
        if (inChat != id) keep();
        inChat = id;
        inLast = last;
        inBefore = -1;
        inWiki = wiki;
        dirty = false;
        if (last != 0 && Core.load(handle, file(id, last, wiki).getPath())) return;
        inThink = think;
        inOrders = orders(think, wiki, false);
        String tools = tools(think, wiki, false);
        Core.start(handle, bytes(inOrders), Math.max(think, 0), tools != null ? bytes(tools) : null);
        for (Base.Message m : old) {
            Core.add(handle, m.user, bytes(m.full(false)));
            if (tools != null) for (Base.Step s : m.steps) Core.step(handle, bytes(s.name), bytes(s.args), bytes(s.result));
        }
    }

    private static byte[] now(int think, boolean wiki) { return think == AGENT || wiki ? bytes(Phone.now()) : null; }

    /** Чем ограничить модель, которая уже искала столько раз: имя поиска - сразу искать или отвечать, пустое - только отвечать, null - пусть решает сама */
    private static byte[] tool(int think, boolean wiki, int found) { return think == AGENT || !wiki || think > 0 && found < 2 * Wiki.ROUNDS ? null : bytes(think == 0 && found < Wiki.ROUNDS ? Wiki.FIND : ""); }

    private void answer(long id, int think, boolean wiki) {
        Base.Message out;
        synchronized (this) { out = reply; }
        try {
            List<Base.Message> all = base.messages(id);
            see = Attach.media(all);
            open();
            Base.Message question = all.remove(all.size() - 1);
            long last = all.isEmpty() ? 0 : all.get(all.size() - 1).id;
            boolean known = gemma != null || inChat == id && inWiki == wiki && (inLast == last || inBefore == last) || last == 0 || file(id, last, wiki).exists();
            set(known ? READING : RECALLING);
            if (gemma == null) recall(id, last, all, think, wiki);

            StringBuilder text = new StringBuilder(), thought = new StringBuilder();
            long[] saved = { System.currentTimeMillis(), System.currentTimeMillis() }; // когда сохраняли написанное и когда смотрели на нагрев
            heat.care(handle, prefs, true);
            List<String> questions = new ArrayList<>();
            for (Base.Message m : all) if (m.user) questions.add(m.text);
            questions.add(question.text);
            boolean act = think == AGENT;
            boolean count = Phone.sums(question) || all.stream().anyMatch(Phone::sums); // однажды понадобившись, калькулятор остаётся до конца разговора
            int deep = act ? Brain.chosen(prefs).care : think; // для Gemma
            Preset preset = act ? Preset.AGENT : Preset.of(prefs, questions);
            if (gemma == null) tune(preset);
            Gemma.Taste taste = new Gemma.Taste(preset, prefs);
            StringBuilder calls = new StringBuilder();
            base.forgetSteps(question.id);
            Core.Sink sink = (kind, b) -> {
                String s = new String(b, StandardCharsets.UTF_8);
                boolean first = kind != Core.PROGRESS && out.words == 0;
                synchronized (this) {
                    if (kind == Core.PROGRESS) {
                        percent = Integer.parseInt(s);
                    } else {
                        if (first) began = System.currentTimeMillis();
                        if (paused != 0) began += System.currentTimeMillis() - paused; // пока хозяин думал, модель не писала
                        paused = 0;
                        reply.words++;
                        state = kind == Core.CALL && !act ? FINDING : WRITING;
                        if (kind == Core.THOUGHT) reply.thought = thought.append(s).toString(); else if (kind == Core.CALL) calls.append(s); else reply.text = text.append(s).toString();
                    }
                }
                tell();
                if (first || System.currentTimeMillis() - saved[1] > 2000) {
                    saved[1] = System.currentTimeMillis();
                    heat.care(handle, prefs, kind == Core.PROGRESS);
                }
                heat.rest();
                if (System.currentTimeMillis() - saved[0] > 3000 && text.length() > 0) { // если систему заставят закрыть приложение, написанное не пропадёт
                    saved[0] = System.currentTimeMillis();
                    out.end = Core.STOPPED;
                    base.put(id, out);
                }
            };
            int[] r = stopped ? new int[] { Core.STOPPED, 0, 0, 0, 0 } : gemma != null ? gemma.ask(id, all, question, (wiki ? Phone.day() + "\n" : "") + orders(think, wiki, count), tools(think, wiki, count), act ? Phone.week() + "\n\n" : "", deep, taste, sink, () -> stopped) : Core.ask(handle, bytes(question.full(false) + (act ? "" : Calc.solved(question.text))), Math.max(think, 0), now(think, wiki), tool(think, wiki, 0), sink);
            for (int n = 0; calls.length() > 0 && r[0] == Core.DONE; n++) {
                String now = calls.toString();
                paused = System.currentTimeMillis();
                calls.setLength(0);
                List<Base.Step> did = agent.act(question, now, act, act || gemma == null ? Agent.ROUNDS : gemma.finds(), x -> { synchronized (this) { if (!out.steps.contains(x)) out.steps.add(x); } tell(); });
                if (gemma == null) for (Base.Step s : did) Core.result(handle, bytes(s.name), bytes(s.result));
                if (stopped || n == Agent.ROUNDS) { r[0] = stopped ? Core.STOPPED : Core.LOOP; if (gemma != null) gemma.forget(); break; }
                synchronized (this) { state = READING; percent = 0; for (StringBuilder b : List.of(thought, text)) if (b.length() > 0) b.append("\n\n"); }
                int[] next = gemma != null ? gemma.more(did, deep, taste, sink, () -> stopped) : Core.ask(handle, null, Math.max(think, 0), now(think, wiki), tool(think, wiki, n + 1), sink);
                r[0] = next[0]; r[2] += next[2]; r[4] += next[4];
            }
            out.end = r[0]; out.words = r[2]; out.first = r[3]; out.millis = r[4];
            if (out.words > 0) base.put(id, out); // остановили до первого слова - вопрос остаётся без ответа
            if (out.id != 0) base.put(out.id, counts(r));
            if (gemma != null) gemma.answered(out.id);
            else if (out.end == Core.FULL && out.words == 0) { inChat = NONE; } else { inBefore = last; inLast = out.id != 0 ? out.id : question.id; dirty = out.id != 0; }
            synchronized (this) {
                if (out.end == Core.FULL) error = prefs.getBoolean("endless", true) ? "Ответ вместе с вопросом не помещается в память модели. Увеличьте контекст в её настройках."
                        : "Разговор больше не помещается в память модели. Начните новый или увеличьте контекст в её настройках.";
                reply = null;
                state = READY;
            }
            tell();
        } catch (Exception e) {
            if (out.id != 0 || !out.text.isEmpty()) { out.end = Core.STOPPED; base.put(id, out); }
            fail(e);
        }
        main.post(Keeper::stop);
        if (!shown()) later();
    }

    private static byte[] bytes(String s) { return s.getBytes(StandardCharsets.UTF_8); }
}
