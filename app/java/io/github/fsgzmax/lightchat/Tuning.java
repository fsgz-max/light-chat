package io.github.fsgzmax.lightchat;

import android.content.SharedPreferences;

/** Настройки самой модели: как она выбирает слова, сколько помнит и сколько пишет. Действуют со следующего ответа */
public final class Tuning extends Page {
    static final int CONTEXT = 16384, WINDOW = 256; // обычные: сколько токенов разговора помнить и среди скольких последних считать повторы

    @Override void fill() {
        boolean gemma = Brain.chosen(prefs).gemma();
        card("Выбор слов");
        task(". Сдвинете ползунок — настройки станут своими");
        slider(Knob.TEMPERATURE);
        slider(Knob.TOP_P);
        if (!gemma) slider(Knob.MIN_P);
        slider(Knob.TOP_K);

        card("Повторы");
        slider(Knob.REPEAT);
        slider(Knob.FREQUENCY);
        slider(Knob.PRESENCE);
        String near = "Штрафы замечают повторы среди стольких последних токенов ответа";
        choice("Где искать повторы", "window", WINDOW, new int[] { 64, 256, 1024, 0 }, new String[] { "64", "256", "1024", "Везде" },
                new String[] { near, near, near, "Штрафы замечают повторы во всём ответе" }, null);

        card("Память и длина");
        String more = ". Каждые 4К занимают около 0,6\u00a0ГБ памяти";
        if (gemma) choice("Контекст, токенов", "gemma_context", Gemma.CONTEXT, new int[] { 4096, 8192, 16384, 32768 }, new String[] { "4К", "8К", "16К", "32К" }, new String[] {
                "Модель помнит последние 2 тысячи русских слов", "Модель помнит последние 4 тысячи русских слов" + more, "Модель помнит последние 8 тысяч русских слов" + more, "Модель помнит последние 16 тысяч русских слов. Памяти хватит не на всяком телефоне" }, null);
        else choice("Контекст, токенов", "context", CONTEXT, new int[] { 4096, 8192, 16384, 32768, 65536 }, new String[] { "4К", "8К", "16К", "32К", "64К" }, new String[] {
                context(2, "90\u00a0МБ"), context(4, "160\u00a0МБ"), context(8, "300\u00a0МБ"),
                context(16, "600\u00a0МБ") + ". Самой модели памяти достанется меньше, и отвечать она будет медленнее",
                context(32, "1,1\u00a0ГБ") + ". Самой модели памяти достанется меньше, и отвечать она будет медленнее" }, null);
        flag("Забывать начало длинного разговора", "endless", true, "Когда контекст заполнится, из памяти уйдёт самое давнее, а указания останутся. Иначе придётся начинать новый разговор");
        String cut = " русских слов: дальше ответ оборвётся";
        choice("Предел ответа, токенов", "most", 0, new int[] { 0, 256, 512, 1024, 2048 }, new String[] { "Нет", "256", "512", "1024", "2048" }, new String[] {
                "Модель сама решает, когда закончить", "Около 130" + cut, "Около 250" + cut, "Около 500" + cut, "Около тысячи" + cut }, null);

        card("Прочее");
        number("Зерно", "seed", "Каждый раз новый ответ", "Впишите любое число, и на тот же вопрос модель ответит слово в слово так же, если не менять остальные настройки. Пусто — ответы случайны");
        action("Вернуть обычные настройки", "Если ответы стали странными", () -> { reset(prefs); again(); });
    }

    private static String context(int thousands, String memory) {
        return "Модель помнит последние " + thousands + (thousands < 5 ? " тысячи" : " тысяч") + " русских слов. Такой разговор займёт до " + memory;
    }

    private static void reset(SharedPreferences prefs) {
        SharedPreferences.Editor e = prefs.edit();
        for (Knob k : Knob.ALL) e.remove(k.key);
        e.remove("preset").remove("window").remove("context").remove("gemma_context").remove("endless").remove("most").remove("seed").apply();
    }
}
