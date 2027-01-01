package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.os.BatteryManager;
import android.os.PowerManager;
import android.os.SystemClock;
import java.io.File;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Comparator;

/**
 * Сколько сил тратить на ответ. Самый быстрый темп каждой ступени задаёт настройка, а когда корпус подходит к пределу температуры,
 * темп плавно снижается дальше: ровная работа чуть медленнее лучше, чем быстрая до перегрева, после которого телефон сам режет частоты
 */
final class Heat {
    static final int COOL = 0, FAIR = 1, FAST = 2; // ступени: прохладно, в меру, быстро
    static final int LIMIT = 40;                   // обычный предел, градусов

    // Замедление одним числом. 0 - на полную; до CALM видеоядро ещё на полной частоте, но ядра процессора без работы засыпают;
    // дальше снижается частота видеоядра, а после REST появляются паузы между словами. MOST - около четырёх слов в секунду: ещё медленнее
    // выигрывает доли градуса, а ждать приходится вдвое дольше
    private static final double CALM = 0.2, REST = 1.2, MOST = 1.6;
    private static final double[] LEAST = { 0.93, 0.42, 0 };

    private final Context app;
    private final PowerManager power;
    private double extra, trend;                   // замедление, накопленное за время выше предела; на сколько градусов в секунду теплеет
    private long looked;                           // когда смотрели в прошлый раз, мс
    private boolean told;                          // система умеет сообщать температуру корпуса
    private volatile float degrees = Float.NaN, seen = Float.NaN; // по какой судит темп; последняя известная
    private volatile long saw;                     // когда её узнали, мс
    private volatile boolean held;
    private volatile int pause;
    private double share;                          // без видеоядра: какую долю времени, потраченного на слово, после него отдыхать
    private long ended;                            // когда кончился прошлый отдых, мс

    Heat(Context c) {
        app = c;
        power = c.getSystemService(PowerManager.class);
    }

    /** Температура корпуса, градусов; NaN - неизвестна */
    float degrees() { return degrees; }

    /** Температура корпуса сейчас. Пока модель работает, её и так узнают раз в пару секунд, а без дела система отвечает не чаще раза в несколько секунд */
    float now() {
        long now = SystemClock.elapsedRealtime();
        if (saw == 0 || now - saw > 8000) {
            saw = now;
            float t = skin();
            if (!Float.isNaN(t)) seen = t;
        }
        return seen;
    }

    /** Темп снижен, потому что корпус подошёл к пределу */
    boolean held() { return held; }

    /** Передышка между словами, если одной частоты уже мало */
    void rest() {
        if (share > 0 && ended != 0) pause = (int) Math.min(600, share * (SystemClock.elapsedRealtime() - ended));
        if (pause > 0) SystemClock.sleep(pause);
        ended = SystemClock.elapsedRealtime();
    }

    /**
     * Назначить движку темп. Вызывается раз в пару секунд, пока он работает.
     * handle - наш движок, 0 - отвечает Gemma; reading - читает вопрос: это недолго, а ждать первого слова обиднее всего, поэтому пока не горячо, читают все ядра
     */
    void care(long handle, SharedPreferences prefs, boolean reading) {
        int mode = prefs.getInt("heat", FAIR), limit = prefs.getInt("limit", LIMIT);
        double least = LEAST[mode];
        long now = SystemClock.elapsedRealtime();
        float t = skin();
        if (!Float.isNaN(t)) {
            double passed = (now - looked) / 1000.0;
            if (looked == 0 || passed > 60) extra = trend = 0; // долго не работали: успел остыть
            else trend += (1 - Math.exp(-passed / 20)) * ((t - degrees) / passed - trend);
            extra = clamp(extra + 0.012 * Math.min(passed, 5) * (t - limit), 0, MOST - least);
            degrees = seen = t;
            looked = saw = now;
        }
        double slow = least;
        if (limit == 0) {
            // предела нет, но система уже сбавляет частоты сама: бережём хотя бы процессор, слов выйдет столько же
            if (power.getCurrentThermalStatus() != PowerManager.THERMAL_STATUS_NONE) slow = Math.max(least, CALM / 2);
        } else if (looked != 0) {
            slow = clamp(least + extra + 0.3 * (degrees + 20 * trend - limit + 0.5), least, MOST); // смотрим на 20 секунд вперёд и начинаем чуть заранее
        }
        held = slow > least + 0.05 && limit != 0;
        if (handle == 0 || Core.gpu(handle).isEmpty()) { // Gemma частоту видеоядра менять не даёт. Или всё считает процессор: темпа видеоядра нет, а без самого быстрого ядра ответа не дождаться. Поэтому работают все, но с передышками
            share = reading ? 0 : Math.max(0, slow - LEAST[FAIR]);
            pause = 0;
            if (reading) ended = 0;
            if (handle != 0) Core.effort(handle, 0, slow > 0, 0);
            return;
        }
        pause = (int) (180 * Math.max(0, slow - REST));
        int pace = slow <= CALM ? 0 : (int) (480 * Math.exp(Math.min(slow, REST) - CALM));
        if (reading) Core.effort(handle, mode == COOL || held ? 4 : 0, slow > 0, 0);
        else Core.effort(handle, slow == 0 ? 0 : pace < 850 ? 4 : 3, slow > 0, pace);
    }

    /** Температура корпуса. Система сообщает её долей от порога сильного нагрева: он наступает при 45 градусах, а доля 0 - на 30 градусов раньше */
    private float skin() {
        float part = power.getThermalHeadroom(0);
        if (part > 0) { told = true; return 45 - 30 * (1 - part); }
        if (told) return Float.NaN; // спросили слишком рано
        Intent battery = app.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED)); // не умеет - судим по батарее
        int t = battery == null ? 0 : battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0);
        return t == 0 ? Float.NaN : t / 10f + 3;
    }

    /** Ядра для вычислений, начиная с самого быстрого */
    static int[] cores() {
        long[] speed = new long[Runtime.getRuntime().availableProcessors()];
        for (int i = 0; i < speed.length; i++) {
            try {
                speed[i] = Long.parseLong(new String(Files.readAllBytes(new File("/sys/devices/system/cpu/cpu" + i + "/cpufreq/cpuinfo_max_freq").toPath())).trim());
            } catch (Exception e) {
                speed[i] = i; // обычно быстрые ядра идут последними
            }
        }
        return pick(speed);
    }

    /** Не больше шести самых быстрых. Экономичные - только если остальных меньше четырёх: иначе быстрые больше ждут их, чем выигрывают */
    private static int[] pick(long[] speed) {
        int n = speed.length;
        Integer[] order = new Integer[n];
        for (int i = 0; i < n; i++) order[i] = i;
        Arrays.sort(order, Comparator.comparingLong((Integer i) -> -speed[i]).thenComparingInt(i -> -i));
        int big = 0;
        for (long s : speed) if (s > speed[order[n - 1]]) big++;
        int[] v = new int[Math.min(big >= 4 ? big : 6, Math.min(6, Math.max(1, n - 2)))];
        for (int i = 0; i < v.length; i++) v[i] = order[i];
        return v;
    }

    private static double clamp(double x, double from, double to) { return Math.max(from, Math.min(to, x)); }
}
