package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.content.SharedPreferences;
import java.io.File;
import java.util.Locale;
import java.util.stream.IntStream;

/** Модель, с которой умеет работать приложение. Выбрана всегда одна, сразу для всех разговоров */
final class Brain {
    private static final String SITE = "https://huggingface.co/";
    // Размер, сумма SHA-256 и версия файла - именно те, с которыми проверены движки.
    // E2B нарочно старее: её файл от 14.12.2026 после калькулятора вместо ответа повторяет вопрос
    static final Brain
            NEUTRINO = new Brain("neutrino", "Neutrino-2", "Fermion Research", "Самая большая: 26,4 млрд параметров. Пишет медленнее, понимает только текст", 0, 0, 0,
                    "model.gguf", 5_230_688_960L, "5fcc2171c2c6ac803b92b3c230434cf41f069fe214894e3435fcc9ada38f795f", "paulccg/Neutrino-2-Trellis", "1a95f514574a8f35dc73376b117d619317fc1b5a/Neutrino-2-Trellis.gguf"),
            E4B = new Brain("e4b", "Gemma 4 E4B", "Google", "Пишет быстрее, понимает фото и звук", 12, 4450, 880,
                    "gemma-4-E4B-it.litertlm", 3_486_040_064L, "5fe10535721076d52470ace26f54952b1648fbbaf5e56f707e5432a74dc5bd1d", "litert-community/gemma-4-E4B-it-litert-lm", "b36a48015f01c40eb6f973fc4dd3b7e67d1f734e/gemma-4-E4B-it.litertlm"),
            E2B = new Brain("e2b", "Gemma 4 E2B", "Google", "Самая лёгкая и быстрая, понимает фото и звук", 8, 2100, 630,
                    "gemma-4-E2B-it.litertlm", 2_588_147_712L, "181938105e0eefd105961417e8da75903eacda102c4fce9ce90f50b97139a63c", "litert-community/gemma-4-E2B-it-litert-lm", "6e5c4f1e395deb959c494953478fa5cec4b8008f/gemma-4-E2B-it.litertlm");
    static final Brain[] ALL = { NEUTRINO, E4B, E2B };

    final String key, name, maker, note, file, sum, page, from;
    final long size;
    private final int least, step; // память с контекстом 4К и прибавка за каждые следующие 4К, МБ: замерено на Galaxy S24 Ultra
    final int care;           // насколько обдумывать действия на телефоне: E4B справляется сразу, E2B без этого путается
    private final int memory; // для телефонов со скольки гигабайтами памяти она рассчитана; 0 - для любых

    private Brain(String key, String name, String maker, String note, int memory, int least, int step, String file, long size, String sum, String page, String from) {
        this.key = key; this.name = name; this.maker = maker; this.note = note; this.memory = memory; this.least = least; this.step = step; this.care = key.equals("e2b") ? 20 : 0;
        this.file = file; this.size = size; this.sum = sum; this.page = SITE + page; this.from = SITE + page + "/resolve/" + from;
    }

    boolean gemma() { return this != NEUTRINO; }

    static Brain chosen(SharedPreferences p) {
        String key = p.getString("model", "");
        for (Brain b : ALL) if (b.key.equals(key)) return b;
        return NEUTRINO;
    }

    static Brain chosen(Context c) { return chosen(Engine.prefs(c)); }

    /** Где лежит файл модели: в папке приложения или там, куда его положили с компьютера */
    File at(Context c) {
        File own = new File(c.getExternalFilesDir(null), file), pushed = new File("/data/local/tmp/n2/" + file);
        return !own.canRead() && pushed.canRead() ? pushed : own;
    }

    /** Список моделей. after вызывается, если выбрали другую */
    static void choose(Activity a, Look look, Runnable after) {
        SharedPreferences p = Engine.prefs(a);
        long total = total(a);
        CharSequence[] names = new CharSequence[ALL.length];
        int now = 0;
        for (int i = 0; i < ALL.length; i++) {
            Brain b = ALL[i];
            boolean small = total < b.memory * 900_000_000L; // телефон с 12 ГБ сообщает об 11 с небольшим
            names[i] = look.two(b.name, b.note + ".\n" + (b == Engine.get(a).inside() ? "Сейчас в памяти" : b.at(a).canRead() ? "Уже на телефоне" : "Скачать: " + Fetch.giga(b.size) + "\u00a0ГБ") + (small ? ". Для телефонов с " + b.memory + "\u00a0ГБ памяти: здесь может не поместиться" : ""));
            if (b == chosen(p)) now = i;
        }
        look.choose(a, "Модель", names, now, i -> {
            p.edit().putString("model", ALL[i].key).apply();
            after.run();
        });
    }

    /** Думает ли модель перед ответом. Тоже у каждой своё: Gemma отвечает хорошо и сразу, а размышления удлиняют ответ в разы и греют телефон */
    String thinkKey() { return gemma() ? "think-" + key : "think"; }

    // ---- контекст: сколько токенов разговора модель помнит ----

    String contextKey() { return gemma() ? "context-" + key : "context"; } // у каждой модели свой: памяти им нужно по-разному

    int usualContext() { return gemma() ? Gemma.CONTEXT : Tuning.CONTEXT; }

    int context(Context c) {
        int want = Engine.prefs(c).getInt(contextKey(), usualContext()), best = 0;
        for (int x : contexts(c)) if (best == 0 || x <= want) best = x;
        return best;
    }

    /** Из чего выбирать. Того, что в память этого телефона не поместится, здесь нет: Android закрыл бы приложение при загрузке модели */
    int[] contexts(Context c) {
        if (!gemma()) return new int[] { 4096, 8192, 16384, 32768, 65536 };
        long most = total(c) * 6 / 10 >> 20;
        return IntStream.of(4096, 8192, 16384, 32768).filter(x -> x == 4096 || need(x) + SEEING <= most).toArray();
    }

    private static final int SEEING = 1000; // ещё столько МБ занимает та часть Gemma, которая видит и слышит

    private int need(int context) { return least + step * (context / 4096 - 1); }

    static String brief(int context) { return context / 1024 + "К"; }

    String about(Context c, int context) {
        int words = context / 2048;
        String s = "Модель помнит последние " + words + (words < 5 ? " тысячи" : " тысяч") + " русских слов";
        if (!gemma()) return s + ". Такой разговор займёт до " + (context < 8192 ? "90\u00a0МБ" : context < 16384 ? "160\u00a0МБ" : context < 32768 ? "300\u00a0МБ" : (context < 65536 ? "600\u00a0МБ" : "1,1\u00a0ГБ")
                + ". Самой модели памяти достанется меньше, и отвечать она будет медленнее");
        return s + ". Займёт около " + String.format(Locale.ROOT, "%.1f", need(context) / 1000f).replace('.', ',') + "\u00a0ГБ памяти, с фото и звуком — ещё на гигабайт больше"
                + (need(context) > total(c) / 2 >> 20 ? ". Другие приложения телефон может закрыть" : "");
    }

    /** Выбрать контекст. after вызывается, если выбрали другой */
    void chooseContext(Activity a, Look look, Runnable after) {
        int[] all = contexts(a);
        CharSequence[] names = new CharSequence[all.length];
        int now = 0;
        for (int i = 0; i < all.length; i++) {
            names[i] = look.two(brief(all[i]) + (all[i] == usualContext() ? ", обычный" : ""), about(a, all[i]));
            if (all[i] == context(a)) now = i;
        }
        look.choose(a, "Контекст " + name, names, now, i -> {
            Engine.prefs(a).edit().putInt(contextKey(), all[i]).apply();
            after.run();
        });
    }

    private static long total(Context c) {
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        c.getSystemService(ActivityManager.class).getMemoryInfo(m);
        return m.totalMem;
    }
}
