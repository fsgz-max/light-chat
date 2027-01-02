package io.github.fsgzmax.lightchat;

/**
 * Насколько замедлить модель при такой температуре корпуса. Пока он прохладный, не замедлять совсем: короткий ответ кончится раньше,
 * чем телефон успеет согреться. Теплеет - темп плавно опускается до выбранной ступени нагрева, а у самого предела и ниже её
 */
final class Pace {
    static final double MOST = 1.6;        // около четырёх слов в секунду: ещё медленнее выигрывает доли градуса, а ждать приходится вдвое дольше
    private static final double FREE = 36.5, WARM = 37.5; // до первой - на полную, со второй - в темпе своей ступени. Ниже самого строгого предела, 38, и одни для всех
    private static final double AHEAD = 20; // на сколько секунд вперёд смотреть

    private double extra, trend;           // замедление, накопленное за время выше предела; на сколько градусов в секунду теплеет
    private float last = Float.NaN;        // температура в прошлый раз

    /** Телефон успел остыть, прошлое не считается */
    void forget() {
        extra = trend = 0;
        last = Float.NaN;
    }

    /** Узнали температуру: t градусов, passed секунд после прошлого раза. least - замедление ступени, limit - предел, 0 - без него */
    void warm(float t, double passed, double least, int limit) {
        if (!Float.isNaN(last) && passed > 0) {
            trend += (1 - Math.exp(-passed / AHEAD)) * ((t - last) / passed - trend);
            extra = limit == 0 ? 0 : clamp(extra + 0.012 * Math.min(passed, 5) * (t - limit), 0, MOST - least);
        }
        last = t;
    }

    /** Замедление сейчас: 0 - на полную, MOST - самое большое */
    double slow(double least, int limit) {
        if (Float.isNaN(last)) return least; // температуры не знаем: осторожно, как на тёплом
        double soon = last + AHEAD * trend, slow = least * clamp((soon - FREE) / (WARM - FREE), 0, 1);
        return limit == 0 ? slow : clamp(slow + extra + 0.3 * (soon - limit + 0.5), slow, MOST); // сбавлять начинаем чуть заранее
    }

    private static double clamp(double x, double from, double to) { return Math.max(from, Math.min(to, x)); }
}
