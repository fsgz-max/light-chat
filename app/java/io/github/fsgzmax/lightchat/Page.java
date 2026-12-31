package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Insets;
import android.graphics.drawable.ClipDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.LayerDrawable;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputFilter;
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
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import java.util.function.Consumer;

/** Страница настроек: заголовок, прокрутка и заготовки строк. Всё действует сразу, отдельной кнопки «Сохранить» нет */
abstract class Page extends Activity {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    Look look;
    SharedPreferences prefs;
    Engine engine;
    private LinearLayout page, card;

    /** Собрать содержимое страницы из заготовок ниже */
    abstract void fill();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        look = new Look(this);
        prefs = Engine.prefs(this);
        engine = Engine.get(this);
        look.window(this);
        setContentView(build());
    }

    @Override protected void onStart() {
        super.onStart();
        engine.warm();
        again(); // часть настроек могли поменять на соседней странице
    }

    @Override protected void onStop() {
        super.onStop();
        engine.settle();
        engine.rest();
    }

    /** Показать всё заново: значения изменились не на этой странице или сразу все */
    final void again() {
        page.removeAllViews();
        fill();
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
        title.setText(getTitle()); // название из манифеста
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
        return root;
    }

    // ---- заготовки строк ----

    /** Новая группа настроек */
    final void card(String name) {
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

    /** Тире не должно оказаться в начале строки */
    private static String solid(String s) { return s.replace(" —", "\u00a0—"); }

    /** Название и под ним пояснение мельче */
    private CharSequence two(String name, String note) {
        SpannableStringBuilder s = new SpannableStringBuilder(name);
        if (note == null) return s;
        int from = s.append('\n').length();
        s.append(solid(note));
        s.setSpan(new RelativeSizeSpan(0.84f), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        s.setSpan(new ForegroundColorSpan(look.dim), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return s;
    }

    /** Одно из нескольких: ряд кнопок, под ним пояснение к выбранной. Лишнее, последнее пояснение - на случай, если значение не из этого ряда */
    final void choice(String name, String key, int usual, int[] values, String[] names, String[] notes, Runnable after) {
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
            if (notes != null && notes.length > all.length) note.setText(solid(notes[all.length]));
            for (int i = 0; i < all.length; i++) {
                boolean on = values[i] == now;
                all[i].setSelected(on);
                all[i].setTextColor(on ? look.link : look.dim);
                all[i].setBackground(look.press(on ? look.round(Look.fade(look.gold, 0.22f), 11) : null, 11));
                if (on && notes != null) note.setText(solid(notes[i]));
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
        float room = (getResources().getDisplayMetrics().widthPixels - look.dp(66)) / (float) all.length - look.dp(10); // с запасом: ширина букв считается неточно
        if (widest > room) for (TextView t : all) t.setTextSize(TypedValue.COMPLEX_UNIT_PX, t.getTextSize() * room / widest);
        paint.run();
        if (notes != null) box.addView(note);
        put(box);
    }

    /** Число, которое двигают ползунком */
    final void slider(Knob k) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(look.dp(16), look.dp(14), look.dp(16), look.dp(14));
        LinearLayout top = new LinearLayout(this);
        TextView head = look.label(16, look.text), value = Look.strong(look.label(16, look.link));
        head.setText(k.name);
        top.addView(head, new LinearLayout.LayoutParams(0, WRAP, 1));
        top.addView(value);
        box.addView(top);
        SeekBar bar = new SeekBar(this);
        bar.setProgressDrawable(track());
        bar.setMax((k.to - k.from) / k.step);
        bar.setProgress((k.stored(prefs) - k.from) / k.step);
        bar.setContentDescription(k.name);
        bar.setThumbTintList(ColorStateList.valueOf(look.gold));
        bar.setPadding(look.dp(10), look.dp(12), look.dp(10), look.dp(10));
        Runnable paint = () -> {
            String s = k.show(k.from + bar.getProgress() * k.step);
            value.setText(s);
            bar.setStateDescription(s);
        };
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int now, boolean user) {
                if (user) prefs.edit().putInt(k.key, k.from + now * k.step).apply();
                paint.run();
            }
            @Override public void onStartTrackingTouch(SeekBar b) {}
            @Override public void onStopTrackingTouch(SeekBar b) {}
        });
        box.addView(bar, new LinearLayout.LayoutParams(FILL, WRAP));
        TextView note = look.label(13.5f, look.dim);
        note.setText(solid(k.note + " Обычно " + (k.idle(k.usual) ? "выключено" : k.show(k.usual)) + "."));
        box.addView(note);
        paint.run();
        put(box);
    }

    /** Полоска ползунка. Рисуем сами: у каждого производителя телефонов она своей толщины и яркости */
    private Drawable track() {
        Drawable rest = look.round(look.dim & 0xFFFFFF | 0x48000000, 2), done = new ClipDrawable(look.round(look.gold, 2), Gravity.START, ClipDrawable.HORIZONTAL);
        LayerDrawable d = new LayerDrawable(new Drawable[] { rest, done });
        d.setId(0, android.R.id.background);
        d.setId(1, android.R.id.progress); // по этому имени ползунок находит часть, которую сдвигает
        for (int i = 0; i < 2; i++) {
            d.setLayerHeight(i, look.dp(3));
            d.setLayerGravity(i, Gravity.CENTER_VERTICAL | Gravity.FILL_HORIZONTAL);
        }
        return d;
    }

    /** Включено или выключено */
    final void flag(String name, String key, boolean usual, String note) {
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
    final void action(String name, String note, Runnable click) {
        TextView t = look.button("", click == null ? null : v -> click.run());
        t.setText(two(name, note));
        t.setLineSpacing(look.dp(2), 1);
        t.setPadding(look.dp(16), look.dp(12), look.dp(16), look.dp(12));
        t.setMinHeight(look.dp(56));
        t.setClickable(click != null);
        put(t);
    }

    /** Свободный текст */
    final void text(String name, String key, String hint, String note) {
        EditText e = field(name, hint, note, prefs.getString(key, ""));
        e.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        e.setMinLines(2);
        e.setMaxLines(8);
        watch(e, s -> prefs.edit().putString(key, s).apply());
    }

    /** Целое число, которое вписывают; пусто - 0 */
    final void number(String name, String key, String hint, String note) {
        int now = prefs.getInt(key, 0);
        EditText e = field(name, hint, note, now == 0 ? "" : "" + now);
        e.setInputType(InputType.TYPE_CLASS_NUMBER);
        e.setFilters(new InputFilter[] { new InputFilter.LengthFilter(9) }); // больше не поместится в int
        watch(e, s -> prefs.edit().putInt(key, s.isEmpty() ? 0 : Integer.parseInt(s)).apply());
    }

    private static void watch(EditText e, Consumer<String> save) {
        e.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) { save.accept(s.toString().trim()); }
        });
    }

    private EditText field(String name, String hint, String note, String now) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(look.dp(16), look.dp(14), look.dp(16), look.dp(16));
        TextView head = look.label(16, look.text);
        head.setText(two(name, note));
        head.setLineSpacing(look.dp(2), 1);
        box.addView(head);
        EditText e = new EditText(this);
        e.setSaveEnabled(false); // текст берётся из настроек; иначе после поворота в поле вернулся бы прежний
        e.setText(now);
        e.setHint(hint);
        e.setContentDescription(name);
        look.size(e, 15);
        e.setTextColor(look.text);
        e.setHintTextColor(look.dim);
        e.setGravity(Gravity.TOP);
        e.setBackground(look.round(look.back, 14));
        e.setPadding(look.dp(14), look.dp(11), look.dp(14), look.dp(11));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, WRAP);
        p.setMargins(0, look.dp(10), 0, 0);
        box.addView(e, p);
        put(box);
        return e;
    }
}
