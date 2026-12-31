package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Insets;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.AbsListView;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/** Единственный экран: разговор, поле вопроса и панель со списком разговоров */
public final class MainActivity extends Activity implements Engine.Watcher, Rows.Actions, Side.Actions {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    private Look look;
    private Base base;
    private Engine engine;
    private Rows rows;
    private Side side;
    private ListView list;
    private LinearLayout page;
    private Hello hello;
    private TextView title, think, task;
    private EditText input;
    private ImageView send;
    private final OnBackInvokedCallback back = () -> side.close(this);

    private long chat;                                             // 0 - новый разговор, которого ещё нет на диске
    private long edited;                                           // вопрос, который меняют: пока новый не отправлен, прежний с ответом остаётся на диске
    private List<Base.Message> messages = new ArrayList<>();
    private final Map<Long, List<Row>> ready = new HashMap<>();    // готовые строки дописанных сообщений
    private List<Row> live = Collections.emptyList();              // строки ответа, который пишется сейчас
    private final Set<Long> opened = new HashSet<>();              // чьи размышления развёрнуты
    private Boolean openedLive;                                    // развернул ли их пользователь у нынешнего ответа
    private boolean wasBusy;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        look = new Look(this);
        base = Base.get(this);
        engine = Engine.get(this);
        look.window(this);
        setContentView(build());
        openChat(state == null ? 0 : state.getLong("chat"));
        if (state != null && state.getLong("edited") != 0) edit(state.getLong("edited"));
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putLong("chat", chat);
        out.putLong("edited", edited);
    }

    @Override protected void onStart() {
        super.onStart();
        engine.watch(this);
        engine.warm();
        if (look.old()) { recreate(); return; } // в настройках поменяли размер текста
        boolean gone = chat != 0;
        for (Base.Chat h : base.chats()) gone &= h.id != chat;
        if (gone) { side.close(this); openChat(0); } // а разговоры удалили
        enter();
        showTask();
        onEngine();
    }

    @Override protected void onStop() {
        super.onStop();
        engine.watch(null);
        engine.rest();
    }

    // ---- сборка экрана ----

    private View build() {
        FrameLayout root = new FrameLayout(this);
        page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setFocusableInTouchMode(true);
        page.setDefaultFocusHighlightEnabled(false); // с настоящей клавиатурой система осветлила бы весь экран
        root.addView(page);

        LinearLayout bar = new LinearLayout(this);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(look.dp(6), 0, look.dp(6), 0);
        ImageView menu = look.icon(R.drawable.menu, "Разговоры", look.text, 48), fresh = look.icon(R.drawable.fresh, "Новый разговор", look.text, 48);
        menu.setOnClickListener(v -> openSide());
        fresh.setOnClickListener(v -> openChat(0));
        title = Look.strong(look.label(17, look.text));
        title.setSingleLine();
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setPadding(look.dp(8), 0, look.dp(8), 0);
        bar.addView(menu);
        bar.addView(title, new LinearLayout.LayoutParams(0, WRAP, 1));
        bar.addView(fresh);
        page.addView(bar, new LinearLayout.LayoutParams(FILL, look.dp(54)));

        FrameLayout middle = new FrameLayout(this);
        rows = new Rows(this, look, this);
        list = new ListView(this);
        list.setAdapter(rows);
        list.setDivider(null);
        list.setSelector(new android.graphics.drawable.ColorDrawable(0));
        list.setTranscriptMode(AbsListView.TRANSCRIPT_MODE_NORMAL); // за ответом следим, только если конец уже на экране
        list.setClipToPadding(false);
        list.setPadding(0, 0, 0, look.dp(8));
        middle.addView(list, new FrameLayout.LayoutParams(FILL, FILL));
        hello = new Hello(this, look);
        middle.addView(hello, new FrameLayout.LayoutParams(FILL, FILL));
        page.addView(middle, new LinearLayout.LayoutParams(FILL, 0, 1));

        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setBackground(look.round(look.surface, 26));
        box.setPadding(look.dp(6), look.dp(4), look.dp(6), look.dp(6));
        input = new EditText(this);
        input.setId(R.id.input);
        input.setBackground(null);
        input.setHint("Спросите что-нибудь");
        look.size(input, 16);
        input.setTextColor(look.text);
        input.setHintTextColor(look.dim);
        input.setOnEditorActionListener((v, id, e) -> {
            if (!Engine.prefs(this).getBoolean("enter", false) || e != null && e.isShiftPressed()) return false; // новая строка
            if (!engine.busy()) send();
            return true;
        });
        input.setPadding(look.dp(14), look.dp(11), look.dp(14), look.dp(7));
        input.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) {}
            @Override public void afterTextChanged(Editable s) {
                buttons();
                typed();
            }
        });
        box.addView(input, new LinearLayout.LayoutParams(FILL, WRAP));
        LinearLayout low = new LinearLayout(this);
        low.setGravity(Gravity.CENTER_VERTICAL);
        think = look.label(14, look.dim);
        think.setText("Думать");
        think.setGravity(Gravity.CENTER);
        think.setMinHeight(look.dp(40));
        think.setPadding(look.dp(16), 0, look.dp(16), 0);
        think.setOnClickListener(v -> { Engine.prefs(this).edit().putBoolean("think", !thinks()).apply(); buttons(); typed(); });
        low.addView(think);
        task = look.label(14, look.dim);
        task.setGravity(Gravity.CENTER);
        task.setSingleLine();
        task.setEllipsize(TextUtils.TruncateAt.END);
        task.setMinHeight(look.dp(40));
        task.setPadding(look.dp(16), 0, look.dp(16), 0);
        task.setOnClickListener(v -> Preset.choose(this, look, this::showTask));
        FrameLayout rest = new FrameLayout(this);
        rest.addView(task, new FrameLayout.LayoutParams(WRAP, WRAP));
        low.addView(rest, new LinearLayout.LayoutParams(0, WRAP, 1));
        send = look.icon(R.drawable.send, "Отправить", look.onGold, 42);
        send.setOnClickListener(v -> send());
        low.addView(send);
        box.addView(low, new LinearLayout.LayoutParams(FILL, WRAP));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, WRAP);
        p.setMargins(look.dp(10), look.dp(4), look.dp(10), look.dp(10));
        page.addView(box, p);

        side = new Side(this, look, this);
        root.addView(side, new FrameLayout.LayoutParams(FILL, FILL));
        root.setOnApplyWindowInsetsListener((v, in) -> {
            Insets bars = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()), keys = in.getInsets(WindowInsets.Type.ime());
            page.setPadding(bars.left, bars.top, bars.right, Math.max(bars.bottom, keys.bottom));
            side.insets(bars.top, bars.bottom);
            return WindowInsets.CONSUMED;
        });
        return root;
    }

    // ---- разговор ----

    private void openChat(long id) {
        chat = id;
        edited = 0;
        messages = id == 0 ? new ArrayList<>() : base.messages(id);
        ready.clear();
        opened.clear();
        openedLive = null;
        live = Collections.emptyList();
        String name = "Новый разговор";
        if (id != 0) for (Base.Chat h : base.chats()) if (h.id == id) name = h.title;
        title.setText(name);
        refresh();
        list.post(() -> list.setSelection(rows.getCount() - 1));
        typed();
    }

    /** Спрятать вопрос и ответ на него: их заменит то, что сейчас в поле. Чтобы передумать, достаточно открыть разговор заново */
    private void edit(long question) {
        edited = question;
        messages.removeIf(m -> m.id >= question);
        refresh();
        typed();
    }

    /** Модель начинает читать вопрос, пока его набирают */
    private void typed() {
        showTask();
        String s = input.getText().toString();
        if (!s.trim().isEmpty()) engine.typing(chat, edited, s, depth());
    }

    /** Под какую задачу настроена модель. Когда её узнают по вопросу, видно, что вышло */
    private void showTask() {
        List<String> all = new ArrayList<>();
        for (Base.Message m : messages) if (m.user) all.add(m.text);
        if (input.length() > 0) all.add(input.getText().toString());
        Preset set = Preset.chosen(Engine.prefs(this)), now = Preset.of(Engine.prefs(this), all);
        boolean auto = set == Preset.AUTO;
        String name = now.name.toLowerCase(Locale.ROOT);
        task.setText(!auto ? now.name : now == Preset.USUAL ? "Авто" : "Авто: " + name);
        task.setContentDescription("Настройки под задачу" + (auto ? ", по вопросу: " : ": ") + name);
        task.setTextColor(auto ? look.dim : look.link);
        task.setBackground(look.press(look.round(auto ? 0 : Look.fade(look.gold, 0.2f), 20), 20));
    }

    private boolean thinks() { return Engine.prefs(this).getBoolean("think", false); }

    /** Глубина размышлений: 0 - отвечать сразу */
    private int depth() { return thinks() ? Engine.prefs(this).getInt("depth", 45) : 0; }

    /** Клавиша Enter: начинает новую строку или отправляет вопрос */
    private void enter() {
        int text = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES;
        boolean sends = Engine.prefs(this).getBoolean("enter", false);
        input.setInputType(text | InputType.TYPE_TEXT_FLAG_MULTI_LINE); // длинный вопрос переносится по строкам в любом случае
        if (sends) input.setRawInputType(text);                         // а клавиатура вместо переноса покажет отправку
        input.setImeOptions(sends ? EditorInfo.IME_ACTION_SEND : EditorInfo.IME_ACTION_UNSPECIFIED);
        input.setMaxLines(7);
    }

    private void send() {
        if (engine.busy()) {
            if (engine.chat() == chat) engine.stop(); else say("Дождитесь ответа в другом разговоре");
            return;
        }
        String s = input.getText().toString().trim();
        if (s.isEmpty()) return;
        if (!Engine.model(this).canRead()) { say("Сначала скачайте модель"); return; }
        if (chat == 0) {
            String name = s.replaceAll("\\s+", " ");
            chat = base.newChat(name.length() > 60 ? name.substring(0, 60).trim() + "…" : name);
            title.setText(name);
        }
        if (edited != 0) base.cut(chat, edited);
        edited = 0;
        if (!messages.isEmpty() && messages.get(messages.size() - 1).user) base.cut(chat, messages.get(messages.size() - 1).id); // прошлый вопрос остался без ответа
        Base.Message m = new Base.Message();
        m.user = true;
        m.text = s;
        base.put(chat, m);
        input.setText("");
        hideKeys(); // ответ удобнее читать на весь экран
        ask();
    }

    /** Ответить на последний вопрос */
    private void ask() {
        messages = base.messages(chat);
        showTask();
        openedLive = null;
        live = Collections.emptyList();
        engine.ask(chat, depth());
        Keeper.start(this);
        refresh();
        list.setSelection(rows.getCount() - 1);
    }

    @Override public void again() {
        if (engine.busy() || messages.isEmpty()) return;
        Base.Message m = messages.get(messages.size() - 1);
        if (!m.user) base.cut(chat, m.id);
        ask();
    }

    @Override public void thought(Row r) {
        if (r.live) openedLive = !r.open;
        else if (!opened.remove(r.message.id)) opened.add(r.message.id);
        ready.remove(r.message.id);
        refresh();
    }

    @Override public boolean menu(View at, Row r) {
        PopupMenu p = new PopupMenu(this, at, r.kind == Row.QUESTION ? Gravity.END : Gravity.START);
        p.getMenu().add("Скопировать").setOnMenuItemClickListener(i -> { Rows.copy(this, r.message.text); return true; });
        p.getMenu().add("Выделить часть").setOnMenuItemClickListener(i -> { select(r.message.text); return true; });
        p.getMenu().add("Поделиться").setOnMenuItemClickListener(i -> {
            startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, r.message.text), null));
            return true;
        });
        if (r.kind == Row.QUESTION && r.last && !engine.busy()) p.getMenu().add("Изменить вопрос").setOnMenuItemClickListener(i -> {
            edit(r.message.id);
            input.setText(r.message.text);
            input.setSelection(input.length());
            input.requestFocus();
            return true;
        });
        p.show();
        return true;
    }

    private void select(String s) {
        TextView t = look.label(16, look.text);
        t.setText(s);
        t.setTextIsSelectable(true);
        t.setPadding(look.dp(24), look.dp(20), look.dp(24), 0);
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(t);
        new AlertDialog.Builder(this).setView(scroll).setPositiveButton("Готово", null).show();
    }

    private void hideKeys() {
        getSystemService(InputMethodManager.class).hideSoftInputFromWindow(input.getWindowToken(), 0);
        page.requestFocus(); // иначе клавиатура выедет сама при возвращении в приложение
    }

    private void say(String s) { Toast.makeText(this, s, Toast.LENGTH_SHORT).show(); }

    // ---- показ ----

    @Override public void onEngine() {
        boolean busy = engine.busy();
        if (wasBusy && !busy && chat != 0) { messages = base.messages(chat); live = Collections.emptyList(); }
        wasBusy = busy;
        refresh();
    }

    private void buttons() {
        boolean here = engine.busy() && engine.chat() == chat, can = here || input.getText().toString().trim().length() > 0;
        send.setImageResource(here ? R.drawable.stop : R.drawable.send);
        send.setContentDescription(here ? "Остановить" : "Отправить");
        send.setImageTintList(android.content.res.ColorStateList.valueOf(can ? look.onGold : look.dim));
        send.setBackground(look.press(look.round(can ? look.gold : look.line, 21), 21));
        boolean on = thinks();
        think.setTextColor(on ? look.link : look.dim);
        think.setBackground(look.press(look.round(on ? Look.fade(look.gold, 0.2f) : 0, 20), 20));
        think.setContentDescription(on ? "Думать перед ответом: включено" : "Думать перед ответом: выключено");
    }

    private void refresh() {
        List<Row> all = new ArrayList<>();
        Base.Message now = engine.reply(chat);
        for (int i = 0; i < messages.size(); i++) {
            Base.Message m = messages.get(i);
            if (now != null && m.id == now.id) continue; // черновик ответа с диска: показываем живой
            boolean last = now == null && (i == messages.size() - 1 || i == messages.size() - 2 && m.user);
            List<Row> r = ready.get(m.id);
            if (r == null || r.get(0).last != last) ready.put(m.id, r = build(m, last, false));
            all.addAll(r);
        }
        String wait = "";
        float part = -1;
        if (now != null) {
            List<Row> next = now.words > 0 ? build(now, false, true) : new ArrayList<>();
            for (int i = 0; i < next.size() && i < live.size(); i++) if (live.get(i).same(next.get(i))) next.set(i, live.get(i)); // нетронутые строки не перерисовываются
            all.addAll(live = next);
            int s = engine.state();
            if (s != Engine.WRITING) part = engine.percent() / 100f;
            wait = s == Engine.LOADING ? "Загружаю модель" : s == Engine.RECALLING ? "Перечитываю разговор" : s == Engine.READING ? "Читаю вопрос" : Engine.prefs(this).getBoolean("numbers", true) ? engine.numbers() : "";
            all.add(new Row(Row.WAIT, "", ""));
        } else if (!messages.isEmpty() && messages.get(messages.size() - 1).user) { // вопрос без ответа: остановили или что-то случилось
            Row r = new Row(Row.FOOT, "", "");
            r.message = new Base.Message();
            r.message.end = Core.STOPPED;
            r.last = true;
            all.add(r);
        }
        rows.show(all, wait, part, now == null ? -1 : now.words);
        list.setKeepScreenOn(now != null && Engine.prefs(this).getBoolean("awake", false));
        String error = engine.error();
        boolean none = all.isEmpty();
        hello.setVisibility(none ? View.VISIBLE : View.GONE);
        if (none) hello.show(error);
        if (error != null && !none && !engine.busy() && !error.equals(told)) { told = error; Toast.makeText(this, error, Toast.LENGTH_LONG).show(); }
        if (error == null) told = null;
        buttons();
    }
    private String told; // о какой ошибке уже сказали

    /** Сообщение -> строки списка */
    private List<Row> build(Base.Message m, boolean last, boolean isLive) {
        List<Row> r = new ArrayList<>();
        if (m.user) {
            r.add(new Row(Row.QUESTION, m.text, m.text));
        } else {
            if (!m.thought.isEmpty()) {
                boolean open = isLive ? openedLive != null ? openedLive : m.text.isEmpty() : opened.contains(m.id);
                String t = m.thought.trim();
                if (isLive && t.length() > 1200) t = "…" + t.substring(t.length() - 1200); // пока думает, видно только последнее
                Row h = new Row(Row.THOUGHT, open ? t : "", isLive && m.text.isEmpty() ? "Думает" : "Размышления");
                h.open = open;
                h.live = isLive;
                r.add(h);
            }
            r.addAll(Markdown.rows(m.text, look, isLive));
            if (!isLive) r.add(new Row(Row.FOOT, "", ""));
        }
        for (Row x : r) { x.message = isLive ? null : m; x.last = last; }
        if (isLive) for (Row x : r) x.message = liveMessage(m);
        return r;
    }

    /** У строк живого ответа общее сообщение: иначе каждая казалась бы изменившейся */
    private Base.Message liveMessage(Base.Message m) {
        current.text = m.text; current.thought = m.thought; current.words = m.words;
        return current;
    }
    private final Base.Message current = new Base.Message();

    // ---- список разговоров ----

    private void openSide() {
        hideKeys();
        side.show(base.chats(), chat);
        side.open();
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_OVERLAY, back);
    }

    @Override public void closed() { getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(back); }

    @Override public void pick(Base.Chat h) { openChat(h.id); side.close(this); }

    @Override public void hold(Base.Chat h) {
        new AlertDialog.Builder(this).setTitle(h.title).setItems(new String[] { "Переименовать", "Удалить" }, (d, i) -> { if (i == 0) rename(h); else delete(h); }).show();
    }

    private void rename(Base.Chat h) {
        EditText e = new EditText(this);
        e.setText(h.title);
        e.setSingleLine();
        e.setSelectAllOnFocus(true);
        FrameLayout box = new FrameLayout(this);
        box.setPadding(look.dp(20), look.dp(8), look.dp(20), 0);
        box.addView(e);
        new AlertDialog.Builder(this).setTitle("Название разговора").setView(box).setNegativeButton("Отмена", null).setPositiveButton("Сохранить", (d, i) -> {
            String s = e.getText().toString().trim();
            if (s.isEmpty()) return;
            base.rename(h.id, s);
            if (h.id == chat) title.setText(s);
            side.show(base.chats(), chat);
        }).show();
        e.requestFocus();
    }

    private void delete(Base.Chat h) {
        if (engine.busy() && engine.chat() == h.id) { say("Сначала остановите ответ"); return; }
        new AlertDialog.Builder(this).setTitle("Удалить разговор?").setMessage(h.title).setNegativeButton("Отмена", null).setPositiveButton("Удалить", (d, i) -> {
            base.delete(h.id);
            engine.forget(h.id);
            if (h.id == chat) openChat(0);
            side.show(base.chats(), chat);
        }).show();
    }

    @Override public void options() { side.close(this); startActivity(new Intent(this, Options.class)); }
}
