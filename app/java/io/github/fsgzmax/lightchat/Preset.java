package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import java.util.List;

/** Настройки выбора слов под задачу. Из них одна выбрана: определённая задача, «по вопросу» или свои значения с ползунков */
final class Preset {
    // значения идут в том же порядке, что Knob.ALL: температура, top-p, min-p, top-k, повторы, частота, присутствие.
    // Штрафа за частоту нет нигде: он копится и на запятых, и к концу длинного ответа модель перестаёт их ставить
    static final Preset
            AUTO = new Preset("auto", "По вопросу", "Приложение узнаёт задачу само", 60, 95, 0, 0, 100, 0, 0),
            USUAL = new Preset(Guess.USUAL, "Обычные", "Так советуют создатели модели", 60, 95, 0, 0, 100, 0, 0),
            OWN = new Preset("own", "Свои", "Значения с ползунков");
    /** Для действий на телефоне: здесь выдумка ни к чему. В списке её нет */
    static final Preset AGENT = new Preset("agent", "Действия", "", 30, 90, 0, 0, 100, 0, 0);
    private static final Preset FACTS = new Preset("facts", "Факты", "Кто, когда, что такое", 30, 90, 5, 0, 100, 0, 0);
    static final Preset[] ALL = {
            AUTO, USUAL,
            new Preset("code", "Код", "Программы, скрипты, ошибки", 30, 90, 0, 0, 100, 0, 0),
            new Preset("math", "Математика", "Расчёты, уравнения, задачи", 30, 95, 0, 0, 100, 0, 0),
            FACTS,
            new Preset("analysis", "Анализ", "Сравнить, взвесить, составить план", 50, 95, 0, 0, 100, 0, 0),
            new Preset("study", "Учёба", "Объяснения, рефераты, экзамены", 50, 95, 3, 0, 100, 0, 0),
            new Preset("translate", "Перевод", "Ближе к исходному тексту", 20, 90, 0, 0, 100, 0, 0),
            new Preset("edit", "Правка", "Ошибки, запятые, стиль текста", 20, 95, 0, 0, 100, 0, 0),
            new Preset("summary", "Пересказ", "Коротко и без отсебятины", 30, 95, 5, 0, 100, 0, 0),
            new Preset("letters", "Письма", "Письма, заявления, резюме", 50, 95, 5, 0, 100, 0, 0),
            new Preset("posts", "Посты", "Посты, реклама, поздравления", 80, 95, 5, 0, 100, 0, 20),
            new Preset("ideas", "Идеи", "Названия, подарки, варианты", 100, 95, 5, 0, 100, 0, 40),
            new Preset("script", "Сценарий", "Сцены, диалоги, ролики", 90, 100, 6, 0, 102, 0, 20),
            new Preset("story", "Рассказ", "Рассказы, сказки, истории", 90, 100, 5, 0, 103, 0, 20),
            new Preset("poems", "Стихи", "Стихи и песни: повторы не мешают", 90, 95, 5, 0, 100, 0, 0),
            new Preset("role", "Роль", "Модель говорит от лица героя", 90, 100, 6, 0, 103, 0, 10),
            new Preset("talk", "Беседа", "Поговорить обо всём", 70, 95, 3, 0, 100, 0, 10),
            OWN };

    final String key, name, note;
    private final int[] values;

    private Preset(String key, String name, String note, int... values) { this.key = key; this.name = name; this.note = note; this.values = values; }

    /** Сколько выставлено у этой настройки */
    int value(Knob k, SharedPreferences p) {
        if ((this == AUTO || this == USUAL) && Brain.chosen(p).gemma()) { // так советует Google
            if (k == Knob.TEMPERATURE) return 100;
            if (k == Knob.TOP_K) return 64;
        }
        for (int i = 0; i < values.length; i++) if (Knob.ALL[i] == k) return values[i];
        return k.stored(p);
    }

    /** Что выбрано. Кто двигал ползунки до появления задач, остаётся при своих значениях */
    static Preset chosen(SharedPreferences p) {
        Preset s = find(p.getString("preset", ""));
        if (s != null) return s;
        for (Knob k : Knob.ALL) if (k.stored(p) != k.usual) return OWN;
        return AUTO;
    }

    /** С какими настройками отвечать на последний из вопросов разговора. finds - модель может искать в Википедии */
    static Preset of(SharedPreferences p, List<String> questions, boolean finds) {
        Preset s = chosen(p);
        if (s != AUTO) return s;
        // Gemma узнаёт, как выбирать слова, один раз в начале разговора, поэтому для неё задачу задаёт первый вопрос
        boolean gemma = Brain.chosen(p).gemma();
        Preset t = find(Guess.task(gemma && questions.size() > 1 ? questions.subList(0, 1) : questions));
        return t == USUAL && finds && gemma ? FACTS : t; // с обычными она то не ищет и выдумывает, то коверкает найденные имена
    }

    private static Preset find(String key) {
        for (Preset s : ALL) if (s.key.equals(key)) return s;
        return null;
    }

    /** Ползунок сдвинули: остальные остаются там, где стояли у выбранной задачи */
    static void move(SharedPreferences p, Knob k, int to) {
        Preset was = chosen(p);
        SharedPreferences.Editor e = p.edit();
        for (Knob x : Knob.ALL) e.putInt(x.key, was.value(x, p));
        e.putInt(k.key, to).putString("preset", OWN.key).apply();
    }

    /** Список задач */
    static void choose(Activity a, Look look, Runnable after) {
        SharedPreferences p = Engine.prefs(a);
        CharSequence[] names = new CharSequence[ALL.length];
        int now = 0;
        for (int i = 0; i < ALL.length; i++) {
            names[i] = look.two(ALL[i].name, ALL[i].note);
            if (ALL[i] == chosen(p)) now = i;
        }
        new AlertDialog.Builder(a).setTitle("Настройки под задачу").setSingleChoiceItems(names, now, (d, i) -> {
            p.edit().putString("preset", ALL[i].key).apply();
            d.dismiss();
            after.run();
        }).setNegativeButton("Отмена", null).show();
    }
}
