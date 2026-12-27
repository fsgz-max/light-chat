package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.UiModeManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextWatcher;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.time.LocalDate;
import java.util.Locale;

/** Экран настроек. Всё действует сразу, отдельной кнопки «Сохранить» нет */
public final class Options extends Activity {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT, SAVE = 1;
    private static final String SITE = "https://github.com/fsgz-max/light-chat";

    private Look look;
    private SharedPreferences prefs;
    private Engine engine;
    private LinearLayout page, card;
    private int memory;       // с какой памятью загружена модель: изменится - загрузим заново
    private String before;    // с какими указаниями начат новый разговор: изменятся - начнём его заново

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        look = new Look(this);
        prefs = Engine.prefs(this);
        engine = Engine.get(this);
        memory = prefs.getInt("memory", 0);
        before = Engine.instructions(prefs);
        look.window(this);
        setContentView(build());
    }

    @Override protected void onStart() {
        super.onStart();
        engine.warm();
    }

    @Override protected void onStop() {
        super.onStop();
        if (prefs.getInt("memory", 0) != memory) engine.reload(); else if (!Engine.instructions(prefs).equals(before)) engine.restart();
        memory = prefs.getInt("memory", 0);
        before = Engine.instructions(prefs);
        engine.rest();
    }

    private View build() {
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setFocusableInTouchMode(true); // иначе поле указаний само откроет клавиатуру
        root.setDefaultFocusHighlightEnabled(false);
        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(look.dp(6), 0, look.dp(6), 0);
        ImageView back = look.icon(R.drawable.back, "Назад", look.text, 48);
        back.setOnClickListener(v -> finish());
        bar.addView(back);
        TextView title = Look.strong(look.label(20, look.text));
        title.setText("Настройки");
        title.setPadding(look.dp(8), 0, 0, 0);
        bar.addView(title);
        root.addView(bar, new LinearLayout.LayoutParams(FILL, look.dp(54)));

        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(look.dp(14), 0, look.dp(14), look.dp(24));
        ScrollView scroll = new ScrollView(this);
        scroll.setId(R.id.scroll); // чтобы после смены темы или размера текста остаться на том же месте
        scroll.addView(page);
        root.addView(scroll, new LinearLayout.LayoutParams(FILL, 0, 1));
        root.setOnApplyWindowInsetsListener((v, in) -> {
            Insets bars = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout() | WindowInsets.Type.ime());
            root.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return WindowInsets.CONSUMED;
        });
        fill();
        return root;
    }

    private void fill() {
        card("Скорость и нагрев");
        choice("Нагрев", "heat", Heat.FAIR, new int[] { Heat.COOL, Heat.FAIR, Heat.FAST }, new String[] { "Прохладно", "В меру", "Быстро" }, new String[] {
                "Около 6 токенов в секунду. Телефон теплеет вдвое медленнее, чем в режиме «Быстро»",
                "Около 7 токенов в секунду. Телефон теплеет в полтора раза медленнее, чем в режиме «Быстро»",
                "До 10 токенов в секунду, но телефон быстро нагревается" }, null);
        choice("Предел температуры", "limit", Heat.LIMIT, new int[] { 38, 40, 42, 0 }, new String[] { "38°", "40°", "42°", "Нет" }, new String[] {
                "Когда корпус прогреется примерно до 38 градусов, модель сбавит темп",
                "Когда корпус прогреется примерно до 40 градусов, модель сбавит темп",
                "Когда корпус прогреется примерно до 42 градусов, модель сбавит темп",
                "Скорость снизит только сам телефон, когда станет горячим" }, null);
        String size = "Чем больше памяти, тем быстрее ответы и меньше нагрев, но тем чаще телефон закрывает другие приложения";
        choice("Память под модель", "memory", 0, new int[] { 0, 1024, 1536, 2048, 3072 }, new String[] { "Авто", "1\u00a0ГБ", "1,5\u00a0ГБ", "2\u00a0ГБ", "3\u00a0ГБ" }, new String[] {
                "Столько, чтобы другим приложениям осталось не меньше 2 ГБ" + (engine.memory() == 0 ? "" : ". Сейчас " + gigabytes(engine.memory())), size, size, size, size }, null);
        flag("Читать вопрос, пока его набирают", "ahead", true, "Ответ начнётся почти сразу после отправки");

        card("Ответы");
        choice("Характер", "mood", 6, new int[] { 3, 6, 9 }, new String[] { "Точный", "Обычный", "Живой" }, new String[] {
                "Меньше случайного: для расчётов, кода и фактов",
                "Так советуют создатели модели",
                "Больше разнообразия: для историй и идей. Ошибок тоже больше" }, null);
        choice("Размышления", "depth", 45, new int[] { 20, 45, 80 }, new String[] { "Короткие", "Обычные", "Долгие" }, new String[] {
                "С кнопкой «Думать» модель рассуждает не дольше одной-двух минут. Трудные задачи так решает хуже",
                "С кнопкой «Думать» модель рассуждает, сколько ей нужно, но не дольше десяти минут",
                "Для трудных задач: размышления могут занять и двадцать минут" }, null);
        flag("Отвечать короче", "brief", false, "Ответ готов раньше, и телефон греется меньше");
        text("Указания модели", "system", "Например: называй меня по имени и отвечай простыми словами", "Модель помнит их в каждом новом разговоре");

        card("Экран");
        choice("Размер текста", "size", 100, new int[] { 88, 100, 115, 132 }, new String[] { "Мелкий", "Обычный", "Крупный", "Большой" }, null, this::recreate);
        choice("Тема", "theme", UiModeManager.MODE_NIGHT_AUTO, new int[] { UiModeManager.MODE_NIGHT_AUTO, UiModeManager.MODE_NIGHT_NO, UiModeManager.MODE_NIGHT_YES },
                new String[] { "Как в системе", "Светлая", "Тёмная" }, null, () -> getSystemService(UiModeManager.class).setApplicationNightMode(prefs.getInt("theme", 0)));
        flag("Показывать скорость и температуру", "numbers", true, "Пока пишется ответ и под ним");
        flag("Не гасить экран, пока пишется ответ", "awake", false, null);
        flag("Отправлять клавишей Enter", "enter", false, "Иначе она начинает новую строку");

        card("Разговоры");
        action("Сохранить все в файл", "Обычный текст, который откроется где угодно", () -> startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain").putExtra(Intent.EXTRA_TITLE, "Лёгкий чат " + LocalDate.now() + ".txt"), SAVE));
        action("Удалить все", null, this::clear);

        card("О приложении");
        action("Лёгкий чат " + version(), "Исходный код и описание на GitHub", () -> startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(SITE))));
        action("Модель Neutrino-2, Fermion Research", "26,4 млрд параметров. Файл модели занимает " + gigabytes(Engine.model(this).length() * 1024 / 1_000_000_000)
                + ", сохранённые разговоры " + (engine.saved() >> 20) + "\u00a0МБ", null);
    }

    // ---- части экрана ----

    /** Новая группа настроек */
    private void card(String name) {
        TextView t = Look.strong(look.label(14, look.dim));
        t.setText(name);
        t.setAccessibilityHeading(true);
        t.setPadding(look.dp(16), look.dp(20), look.dp(16), look.dp(8));
        page.addView(t);
        card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(look.round(look.surface, 20));
        card.setClipToOutline(true);
        page.addView(card, new LinearLayout.LayoutParams(FILL, WRAP));
    }

    /** Место для следующей настройки: от прошлой её отделяет черта */
    private void put(View v) {
        if (card.getChildCount() > 0) {
            View line = new View(this);
            line.setBackgroundColor(look.line);
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, Math.max(1, look.dp(0.7f)));
            p.setMargins(look.dp(16), 0, look.dp(16), 0);
            card.addView(line, p);
        }
        card.addView(v, new LinearLayout.LayoutParams(FILL, WRAP));
    }

    /** Название и под ним пояснение мельче */
    private CharSequence two(String name, String note) {
        SpannableStringBuilder s = new SpannableStringBuilder(name);
        if (note == null) return s;
        int from = s.append('\n').length();
        s.append(note);
        s.setSpan(new RelativeSizeSpan(0.84f), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        s.setSpan(new ForegroundColorSpan(look.dim), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return s;
    }

    /** Одно из нескольких: ряд кнопок, под ним пояснение к выбранной */
    private void choice(String name, String key, int usual, int[] values, String[] names, String[] notes, Runnable after) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(look.dp(16), look.dp(14), look.dp(16), look.dp(14));
        TextView head = look.label(16, look.text);
        head.setText(name);
        box.addView(head);
        LinearLayout bar = new LinearLayout(this);
        bar.setBackground(look.round(look.back, 14));
        bar.setPadding(look.dp(3), look.dp(3), look.dp(3), look.dp(3));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, WRAP);
        p.setMargins(0, look.dp(10), 0, 0);
        box.addView(bar, p);
        TextView note = look.label(13.5f, look.dim);
        note.setPadding(0, look.dp(8), 0, 0);
        TextView[] all = new TextView[values.length];
        Runnable paint = () -> {
            int now = prefs.getInt(key, usual);
            for (int i = 0; i < all.length; i++) {
                boolean on = values[i] == now;
                all[i].setSelected(on);
                all[i].setTextColor(on ? look.link : look.dim);
                all[i].setBackground(look.press(on ? look.round(Look.fade(look.gold, 0.22f), 11) : null, 11));
                if (on && notes != null) note.setText(notes[i]);
            }
        };
        float widest = 0;
        for (int i = 0; i < all.length; i++) {
            int v = values[i];
            TextView t = all[i] = look.label(14, look.dim);
            t.setText(names[i]);
            t.setContentDescription(name + ": " + names[i]);
            t.setGravity(Gravity.CENTER);
            t.setMaxLines(2);
            t.setMinHeight(look.dp(44));
            t.setPadding(look.dp(4), look.dp(4), look.dp(4), look.dp(4));
            t.setOnClickListener(x -> {
                if (prefs.getInt(key, usual) == v) return;
                prefs.edit().putInt(key, v).apply();
                paint.run();
                if (after != null) after.run();
            });
            bar.addView(t, new LinearLayout.LayoutParams(0, FILL, 1));
            for (String word : names[i].split(" ")) widest = Math.max(widest, t.getPaint().measureText(word));
        }
        // крупный текст: чтобы слова не рвались по буквам, весь ряд ужимается до ширины кнопки
        float room = (getResources().getDisplayMetrics().widthPixels - look.dp(66)) / (float) all.length - look.dp(8);
        if (widest > room) for (TextView t : all) t.setTextSize(TypedValue.COMPLEX_UNIT_PX, t.getTextSize() * room / widest);
        paint.run();
        if (notes != null) box.addView(note);
        put(box);
    }

    /** Включено или выключено */
    private void flag(String name, String key, boolean usual, String note) {
        Switch s = new Switch(this);
        s.setText(two(name, note));
        look.size(s, 16);
        s.setTextColor(look.text);
        s.setLineSpacing(look.dp(2), 1);
        s.setChecked(prefs.getBoolean(key, usual));
        int[][] states = { { android.R.attr.state_checked }, {} };
        s.setThumbTintList(new ColorStateList(states, new int[] { look.gold, look.dim })); // тема Samsung красит включённое почти в чёрный
        s.setTrackTintList(new ColorStateList(states, new int[] { Look.fade(look.gold, 0.4f), look.line }));
        s.setSwitchPadding(look.dp(16));
        s.setMinHeight(look.dp(56));
        s.setPadding(look.dp(16), look.dp(12), look.dp(16), look.dp(12));
        s.setBackground(look.press(null, 0));
        s.setOnCheckedChangeListener((v, on) -> prefs.edit().putBoolean(key, on).apply());
        put(s);
    }

    /** Строка, которую нажимают; без действия - просто сведения */
    private void action(String name, String note, Runnable click) {
        TextView t = look.button("", click == null ? null : v -> click.run());
        t.setText(two(name, note));
        t.setLineSpacing(look.dp(2), 1);
        t.setPadding(look.dp(16), look.dp(12), look.dp(16), look.dp(12));
        t.setMinHeight(look.dp(56));
        t.setClickable(click != null);
        put(t);
    }

    /** Свободный текст */
    private void text(String name, String key, String hint, String note) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(look.dp(16), look.dp(14), look.dp(16), look.dp(16));
        TextView head = look.label(16, look.text);
        head.setText(two(name, note));
        head.setLineSpacing(look.dp(2), 1);
        box.addView(head);
        EditText e = new EditText(this);
        e.setText(prefs.getString(key, ""));
        e.setHint(hint);
        e.setContentDescription(name);
        look.size(e, 15);
        e.setTextColor(look.text);
        e.setHintTextColor(look.dim);
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        e.setMinLines(2);
        e.setMaxLines(8);
        e.setGravity(Gravity.TOP);
        e.setBackground(look.round(look.back, 14));
        e.setPadding(look.dp(14), look.dp(11), look.dp(14), look.dp(11));
        e.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) { prefs.edit().putString(key, s.toString().trim()).apply(); }
        });
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, WRAP);
        p.setMargins(0, look.dp(10), 0, 0);
        box.addView(e, p);
        put(box);
    }

    // ---- действия ----

    private void clear() {
        if (engine.busy()) { say("Сначала дождитесь ответа"); return; }
        new AlertDialog.Builder(this).setTitle("Удалить все разговоры?").setMessage("Вернуть их будет нельзя.").setNegativeButton("Отмена", null)
                .setPositiveButton("Удалить", (d, i) -> { engine.clear(); say("Разговоры удалены"); }).show();
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        if (code != SAVE || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri to = data.getData();
        new Thread(() -> {
            String done = "Разговоры сохранены";
            try (Writer w = new OutputStreamWriter(getContentResolver().openOutputStream(to, "wt"), StandardCharsets.UTF_8)) {
                Base.get(this).export(w);
            } catch (IOException | RuntimeException e) {
                done = "Не удалось сохранить: " + e.getMessage();
            }
            String say = done;
            runOnUiThread(() -> say(say));
        }).start();
    }

    private void say(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    private static String gigabytes(long mb) { return String.format(Locale.ROOT, mb % 1024 == 0 ? "%.0f" : "%.1f", mb / 1024.0).replace('.', ',') + "\u00a0ГБ"; }
}
