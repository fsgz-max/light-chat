package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Поле вопроса и кнопки под ним */
final class Ask extends LinearLayout {
    interface Actions {
        void send();
        void typed();      // изменился вопрос или то, как на него отвечать
        void agent();      // выбрали другой режим: чат или агент
        void wiki();       // включили или выключили Википедию
        void plus(View at); // приложить что-нибудь к вопросу
        void dictate();    // начать или закончить диктовку
    }

    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    final EditText input;
    final List<Attach> files = new ArrayList<>(); // приложено к вопросу, который ещё не отправлен
    private final LinearLayout held;
    private final HorizontalScrollView shelf;
    private final Actions actions;
    private final boolean hears;                  // телефон умеет распознавать речь сам
    private boolean listens;
    private final Look look;
    private final SharedPreferences prefs;
    private final TextView plain, acts, think, wiki, task;
    private final LinearLayout modes;
    private final HorizontalScrollView more;
    private final ImageView send;
    private boolean agent;

    Ask(Activity a, Look look, Actions actions) {
        super(a);
        this.look = look;
        this.actions = actions;
        hears = Voice.hears(a);
        prefs = Engine.prefs(a);
        setOrientation(VERTICAL);
        setBackground(look.round(look.surface, 26));
        setPadding(look.dp(6), look.dp(4), look.dp(6), look.dp(6));
        held = new LinearLayout(a);
        held.setPadding(look.dp(8), look.dp(8), look.dp(8), 0);
        shelf = new HorizontalScrollView(a);
        shelf.setHorizontalScrollBarEnabled(false);
        shelf.addView(held);
        shelf.setVisibility(GONE);
        addView(shelf, new LayoutParams(FILL, WRAP));
        input = new EditText(a);
        input.setId(R.id.input);
        input.setBackground(null);
        look.size(input, 16);
        input.setTextColor(look.text);
        input.setHintTextColor(look.dim);
        input.setOnEditorActionListener((v, id, e) -> {
            if (!prefs.getBoolean("enter", false) || e != null && e.isShiftPressed()) return false; // новая строка
            if (!Engine.get(a).busy()) actions.send();
            return true;
        });
        input.setPadding(look.dp(14), look.dp(11), look.dp(14), look.dp(7));
        input.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) { actions.typed(); }
        });
        addView(input, new LayoutParams(FILL, WRAP));

        LinearLayout low = new LinearLayout(a);
        low.setGravity(Gravity.CENTER_VERTICAL);
        ImageView plus = look.icon(R.drawable.plus, "Приложить к вопросу", look.dim, 42);
        plus.setOnClickListener(actions::plus);
        low.addView(plus);
        modes = new LinearLayout(a);
        modes.setBackground(look.round(look.back, 20));
        modes.setPadding(look.dp(3), look.dp(3), look.dp(3), look.dp(3));
        plain = mode(modes, "Чат", false, actions);
        acts = mode(modes, "Агент", true, actions);
        low.addView(modes);
        LinearLayout chips = new LinearLayout(a);
        think = chip(chips);
        think.setText("Думать");
        think.setOnClickListener(v -> { prefs.edit().putBoolean("think", !thinks()).apply(); actions.typed(); });
        wiki = chip(chips);
        wiki.setText("Вики");
        wiki.setOnClickListener(v -> actions.wiki());
        task = chip(chips);
        task.setOnClickListener(v -> Preset.choose(a, look, actions::typed));
        more = new HorizontalScrollView(a); // крупный текст или длинное название: лишнее уезжает вбок, а не пропадает
        more.setHorizontalScrollBarEnabled(false);
        more.addView(chips);
        low.addView(more, new LayoutParams(0, WRAP, 1));
        send = look.icon(R.drawable.send, "Отправить", look.onGold, 42);
        send.setOnClickListener(v -> { if (talks()) actions.dictate(); else actions.send(); });
        LayoutParams p = new LayoutParams(WRAP, WRAP);
        p.setMarginStart(look.dp(4));
        low.addView(send, p);
        addView(low, new LayoutParams(FILL, WRAP));
    }

    private TextView mode(LinearLayout bar, String name, boolean on, Actions actions) {
        TextView t = look.label(14, look.dim);
        t.setText(name);
        t.setGravity(Gravity.CENTER);
        t.setMinHeight(look.dp(34));
        t.setPadding(look.dp(12), 0, look.dp(12), 0);
        t.setOnClickListener(v -> { if (agent != on) actions.agent(); });
        bar.addView(t);
        return t;
    }

    private TextView chip(LinearLayout row) {
        TextView t = look.label(14, look.dim);
        t.setGravity(Gravity.CENTER);
        t.setSingleLine();
        t.setMinHeight(look.dp(40)); // после «одной строки»: она отменяет прежнюю высоту
        t.setPadding(look.dp(11), 0, look.dp(11), 0);
        LayoutParams p = new LayoutParams(WRAP, WRAP);
        p.setMarginStart(look.dp(6));
        row.addView(t, p);
        return t;
    }

    private void light(TextView t, boolean on, int below, float radius) {
        t.setSelected(on);
        t.setTextColor(on ? look.link : look.dim);
        t.setBackground(look.press(look.round(on ? Look.fade(look.gold, 0.22f) : below, radius), radius));
    }

    String text() { return input.getText().toString(); }

    void put(String s) {
        input.setText(s);
        input.setSelection(input.length());
        input.requestFocus();
    }

    /** Приложить файл к вопросу. Касание убирает его */
    void add(Attach a) {
        files.add(a);
        LinearLayout box = new LinearLayout(getContext());
        box.setGravity(Gravity.TOP);
        box.addView(look.attached(a));
        ImageView off = look.icon(R.drawable.close, "Убрать: " + a.name, look.dim, 40);
        off.setOnClickListener(v -> { files.remove(a); held.removeView(box); changed(); });
        box.addView(off);
        held.addView(box);
        changed();
    }

    void clear() {
        files.clear();
        held.removeAllViews();
        input.setText("");
        changed();
    }

    private void changed() {
        shelf.setVisibility(files.isEmpty() ? GONE : VISIBLE);
        actions.typed();
    }

    /** Приложенное переживает смену темы и закрытие приложения системой. Набранный текст система хранит сама */
    void save(Bundle out) {
        ArrayList<String> all = new ArrayList<>();
        for (Attach a : files) all.add(a.kind + "/" + a.file.getName() + "/" + a.name);
        out.putStringArrayList("files", all);
    }

    void restore(Bundle in) {
        List<String> all = in.getStringArrayList("files");
        if (all != null) for (String s : all) {
            String[] x = s.split("/", 3);
            File f = new File(Attach.folder(getContext()), x[1]);
            if (f.canRead()) add(new Attach(Integer.parseInt(x[0]), x[2], f));
        }
    }

    /** Поле пустое: на месте отправки - микрофон */
    private boolean talks() { return listens || hears && !writes && empty(); }

    private boolean empty() { return text().isBlank() && files.isEmpty(); }

    void listens(boolean on) { listens = on; input.setHint(hint()); buttons(writes); }

    private String hint() { return listens ? "Слушаю…" : agent ? "Что сделать на телефоне?" : "Спросите что-нибудь"; }
    private boolean writes;

    private boolean thinks() { return prefs.getBoolean("think", false); }

    /** Сколько размышлять: 0 - отвечать сразу */
    int depth() { return agent ? Engine.AGENT : thinks() ? prefs.getInt("depth", 45) : 0; }

    /** Клавиша Enter: начинает новую строку или отправляет вопрос */
    void enter() {
        int text = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES;
        boolean sends = prefs.getBoolean("enter", false);
        input.setInputType(text | InputType.TYPE_TEXT_FLAG_MULTI_LINE); // длинный вопрос переносится по строкам в любом случае
        if (sends) input.setRawInputType(text);                         // а клавиатура вместо переноса покажет отправку
        input.setImeOptions(sends ? EditorInfo.IME_ACTION_SEND : EditorInfo.IME_ACTION_UNSPECIFIED);
        input.setMaxLines(7);
    }

    /** writes - в этом разговоре пишется ответ: кнопка отправки его остановит */
    void buttons(boolean writes) {
        this.writes = writes;
        boolean talk = talks(), can = writes || listens || !empty();
        send.setImageResource(writes || listens ? R.drawable.stop : talk ? R.drawable.mic : R.drawable.send);
        send.setContentDescription(writes ? "Остановить" : listens ? "Закончить диктовку" : talk ? "Продиктовать" : "Отправить");
        send.setImageTintList(ColorStateList.valueOf(can ? look.onGold : talk ? look.text : look.dim));
        send.setBackground(look.press(look.round(can ? look.gold : look.line, 21), 21));
    }

    /** Что будет с этим вопросом: действия на телефоне или обычный ответ, ищет ли модель в Википедии (null - файлов нет) и под какую задачу она настроена.
     * questions - вопросы разговора вместе с набранным */
    void mode(boolean agent, Boolean finds, List<String> questions) {
        this.agent = agent;
        input.setHint(hint());
        modes.setVisibility(Brain.chosen(prefs).gemma() ? GONE : VISIBLE); // действовать умеет только Neutrino-2
        light(plain, !agent, 0, 17);
        light(acts, agent, 0, 17);
        plain.setContentDescription("Чат: модель только отвечает");
        acts.setContentDescription("Агент: модель может действовать на телефоне");
        for (View v : new View[] { think, task }) v.setVisibility(agent ? GONE : VISIBLE); // действиям настройки ответа не нужны
        wiki.setVisibility(finds == null ? GONE : VISIBLE);
        light(wiki, finds != null && finds, look.back, 20);
        wiki.setContentDescription(finds != null && finds ? "Искать в Википедии: включено" : "Искать в Википедии: выключено");
        light(think, thinks(), look.back, 20);
        think.setContentDescription(thinks() ? "Думать перед ответом: включено" : "Думать перед ответом: выключено");
        Preset set = Preset.chosen(prefs), now = Preset.of(prefs, questions);
        boolean auto = set == Preset.AUTO;
        String name = now.name.toLowerCase(Locale.ROOT);
        task.setText((!auto ? now.name : now == Preset.USUAL ? "Авто" : "Авто: " + name) + " ▾");
        task.setContentDescription("Настройки под задачу" + (auto ? ", по вопросу: " : ": ") + name);
        light(task, !auto, look.back, 20);
    }
}
