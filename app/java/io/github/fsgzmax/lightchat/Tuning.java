package io.github.fsgzmax.lightchat;

import android.content.SharedPreferences;
import java.util.stream.IntStream;

/** Настройки самой модели: как она выбирает слова, сколько помнит и сколько пишет. Действуют со следующего ответа */
public final class Tuning extends Page {
    static final int CONTEXT = 16384, WINDOW = 256; // обычные: сколько токенов разговора помнить и среди скольких последних считать повторы

    @Override void fill() {
        Brain brain = Brain.chosen(prefs);
        card("Выбор слов");
        task(". Сдвинете ползунок — настройки станут своими");
        slider(Knob.TEMPERATURE);
        slider(Knob.TOP_P);
        if (!brain.gemma()) slider(Knob.MIN_P);
        slider(Knob.TOP_K);

        card("Повторы");
        slider(Knob.REPEAT);
        slider(Knob.FREQUENCY);
        slider(Knob.PRESENCE);
        String near = "Штрафы замечают повторы среди стольких последних токенов ответа";
        choice("Где искать повторы", "window", WINDOW, new int[] { 64, 256, 1024, 0 }, new String[] { "64", "256", "1024", "Везде" },
                new String[] { near, near, near, "Штрафы замечают повторы во всём ответе" }, null);

        card("Память и длина");
        int[] sizes = brain.contexts(this);
        choice("Контекст, токенов", brain.contextKey(), brain.usualContext(), sizes, IntStream.of(sizes).mapToObj(Brain::brief).toArray(String[]::new),
                IntStream.of(sizes).mapToObj(x -> brain.about(this, x)).toArray(String[]::new), null);
        flag("Забывать начало длинного разговора", "endless", true, "Когда контекст заполнится, из памяти уйдёт самое давнее, а указания останутся. Иначе придётся начинать новый разговор");
        String cut = " русских слов: дальше ответ оборвётся";
        choice("Предел ответа, токенов", "most", 0, new int[] { 0, 256, 512, 1024, 2048 }, new String[] { "Нет", "256", "512", "1024", "2048" }, new String[] {
                "Модель сама решает, когда закончить", "Около 130" + cut, "Около 250" + cut, "Около 500" + cut, "Около тысячи" + cut }, null);

        card("Прочее");
        number("Зерно", "seed", "Каждый раз новый ответ", "Впишите любое число, и на тот же вопрос модель ответит слово в слово так же, если не менять остальные настройки. Пусто — ответы случайны");
        action("Вернуть обычные настройки", "Если ответы стали странными", () -> { reset(prefs); again(); });
    }

    private static void reset(SharedPreferences prefs) {
        SharedPreferences.Editor e = prefs.edit();
        for (Knob k : Knob.ALL) e.remove(k.key);
        for (Brain b : Brain.ALL) e.remove(b.contextKey());
        e.remove("preset").remove("window").remove("endless").remove("most").remove("seed").apply();
    }

    /** Указания хозяина, с которых начинается каждый разговор */
    static String instructions(SharedPreferences p) {
        return ((p.getBoolean("brief", false) ? "Отвечай кратко: самое важное, в нескольких предложениях.\n" : "") + p.getString("system", "")).trim();
    }
}
