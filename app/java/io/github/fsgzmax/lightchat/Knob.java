package io.github.fsgzmax.lightchat;

import android.content.SharedPreferences;
import java.util.Locale;

/** Числовая настройка модели. На диске лежит целое число, а движку уходит поделённое на unit */
final class Knob {
    static final Knob
            TEMPERATURE = new Knob("temperature", 60, 0, 200, 5, 100, -1, "Температура",
                    "Насколько смело модель выбирает слова. 0 — всегда самое вероятное; чем больше, тем разнообразнее ответы и тем чаще ошибки."),
            TOP_P = new Knob("top_p", 95, 5, 100, 5, 100, 100, "Top-P",
                    "Выбирать только из самых вероятных слов, которые вместе набирают такую долю. Меньше — строже."),
            MIN_P = new Knob("min_p", 0, 0, 50, 1, 100, 0, "Min-P",
                    "Не брать слова, которые намного хуже лучшего: при 0,1 — в десять раз менее вероятные."),
            TOP_K = new Knob("top_k", 0, 0, 100, 5, 1, 0, "Top-K",
                    "Выбирать только из стольких самых вероятных слов."),
            REPEAT = new Knob("repeat", 100, 100, 150, 1, 100, 100, "Штраф за повторы",
                    "Реже брать слова, которые уже были в ответе. Если модель повторяется, попробуйте 1,1."),
            FREQUENCY = new Knob("frequency", 0, 0, 200, 10, 100, 0, "Штраф за частоту",
                    "Чем чаще слово уже звучало, тем реже его брать."),
            PRESENCE = new Knob("presence", 0, 0, 200, 10, 100, 0, "Штраф за присутствие",
                    "Реже брать всё, что звучало хотя бы раз: модель охотнее переходит к новому.");
    static final Knob[] ALL = { TEMPERATURE, TOP_P, MIN_P, TOP_K, REPEAT, FREQUENCY, PRESENCE };

    final String key, name, note;
    final int usual, from, to, step;
    private final int unit, off; // off - значение, при котором настройка ничего не меняет, или -1

    private Knob(String key, int usual, int from, int to, int step, int unit, int off, String name, String note) {
        this.key = key; this.usual = usual; this.from = from; this.to = to; this.step = step; this.unit = unit; this.off = off;
        this.name = name; this.note = note;
    }

    int stored(SharedPreferences p) { return Math.max(from, Math.min(to, p.getInt(key, usual))); }
    float real(int stored) { return stored / (float) unit; }

    /** При таком значении настройка ничего не меняет */
    boolean idle(int stored) { return stored == off; }

    String show(int stored) {
        if (idle(stored)) return "выкл";
        String s = String.format(Locale.ROOT, "%.2f", stored / (double) unit);
        return s.replaceFirst("\\.?0+$", "").replace('.', ',');
    }
}
