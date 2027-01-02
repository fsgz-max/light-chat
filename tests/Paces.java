package io.github.fsgzmax.lightchat;

/**
 * Верно ли выбирается темп: на прохладном телефоне - полный, у предела - сниженный. Из корня проекта:
 *   javac -d tests/out app/java/io/github/fsgzmax/lightchat/Pace.java tests/Paces.java && java -cp tests/out io.github.fsgzmax.lightchat.Paces
 */
final class Paces {
    private static final double[] LEAST = { 0.93, 0.42, 0 }; // ступени, как в Heat
    private static int bad;

    private static void is(boolean right, String what) {
        if (right) return;
        bad++;
        System.out.println("НЕ ТО: " + what);
    }

    /** Замедление, если корпус уже полминуты держится на t */
    private static double steady(double t, double least, int limit) {
        Pace p = new Pace();
        for (int i = 0; i < 15; i++) p.warm((float) t, 2, least, limit);
        return p.slow(least, limit);
    }

    /** Сколько тепла в секунду даёт Neutrino-2 при таком замедлении: таблица из docs/engine.md, 1 - на полной скорости */
    private static double heat(double slow) {
        double[] at = { 0, 0.1, 0.42, 0.93, 1.2, 1.6 }, h = { 1, 0.77, 0.56, 0.39, 0.34, 0.24 };
        int i = 1;
        while (i < at.length - 1 && slow > at[i]) i++;
        return h[i - 1] + (h[i] - h[i - 1]) * (slow - at[i - 1]) / (at[i] - at[i - 1]);
    }

    /** Письмо без остановки: самая высокая температура. careful - с первого слова в темпе своей ступени, как было раньше. Корпус теплеет быстро, за 20 секунд, и медленно, за 300: подобрано по замерам из docs/engine.md */
    private static double longest(double from, double least, int limit, int seconds, boolean careful) {
        Pace p = new Pace();
        double quick = 0, late = 0, most = from;
        for (int s = 0; s < seconds; s += 2) {
            double t = from + quick + late;
            most = Math.max(most, t);
            p.warm((float) t, 2, least, limit);
            double h = heat(Math.max(p.slow(least, limit), careful ? least : 0));
            quick += (6 * h - quick) * (1 - Math.exp(-2 / 20.0));
            late += (16 * h - late) * (1 - Math.exp(-2 / 300.0));
        }
        return most;
    }

    public static void main(String[] a) {
        for (double least : LEAST) for (int limit : new int[] { 38, 40, 42, 0 }) {
            String where = "ступень " + least + ", предел " + limit;
            is(new Pace().slow(least, limit) == least, "температура неизвестна: " + where);
            is(steady(25, least, limit) == 0 && steady(36, least, limit) == 0, "прохладно, а темп не полный: " + where);
            is(Math.abs(steady(37.5, least, limit) - least) < 1e-6 || limit == 38, "тепло, а темп не свой: " + where);
            double was = 0;
            for (double t = 30; t < 46; t += 0.1) {
                double now = steady(t, least, limit);
                is(now >= was - 1e-9 && now >= 0 && now <= Pace.MOST, "темп скачет на " + t + ": " + where);
                was = now;
            }
            if (limit != 0) is(steady(limit + 1, least, limit) > least + 0.3, "за пределом не сбавляет: " + where);
            else is(steady(45, least, limit) == least, "предела нет, а темп ниже своего: " + where);

            Pace p = new Pace(); // быстро теплеет: сбавлять пора раньше, чем стало тепло
            for (int i = 0; i < 8; i++) p.warm(33 + 0.4f * i, 2, least, limit);
            if (least > 0) is(p.slow(least, limit) > 0, "не смотрит вперёд: " + where);
            p.forget();
            p.warm(35.5f, 100, least, limit);
            is(p.slow(least, limit) == 0, "помнит прошлое: " + where);
            for (int from = 30; from < 38; from++) { // 36 и выше - телефон греет не только модель: предел тогда не удержать и самым медленным темпом, но хуже прежнего быть не должно. До 37,5 теплеть быстрее прежнего можно: на то и полная скорость
                double most = longest(from, least, limit, 300, false), before = longest(from, least, limit, 300, true);
                is(most < Math.max(before, 37.5) + 0.5 && (limit == 0 || from > 34 || most < limit + 1), String.format("пять минут письма с %d° дошли до %.1f°, а в ровном темпе до %.1f°: %s", from, most, before, where));
            }
        }
        if (bad == 0) System.out.println("Темп выбирается верно");
        System.exit(bad == 0 ? 0 : 1);
    }
}
