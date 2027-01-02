package io.github.fsgzmax.lightchat;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Insets;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.view.inputmethod.InputMethodManager;
import android.widget.AbsListView;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.PopupMenu;
import android.widget.Toast;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** Единственный экран: разговор, поле вопроса и панель со списком разговоров */
public final class MainActivity extends Activity implements Engine.Watcher, Rows.Actions, Side.Actions, Ask.Actions {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    private Look look;
    private Base base;
    private Engine engine;
    private Rows rows;
    private Side side;
    private ListView list;
    private LinearLayout page;
    private Hello hello;
    private Head title;
    private Ask ask;
    private Card card;
    private ImageView chart;
    private Plus plus;
    private Voice voice;
    private final OnBackInvokedCallback back = () -> side.close(this);

    private long chat;                                             // 0 - новый разговор, которого ещё нет на диске
    private boolean agent;                                         // в этом разговоре модель может действовать на телефоне
    private boolean wiki;                                          // и искать в Википедии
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
        plus = new Plus(this, look, ask);
        voice = new Voice(this, () -> { ready.clear(); refresh(); });
        openChat(state == null ? 0 : state.getLong("chat"));
        if (state != null) ask.restore(state);
        sweep();
        if (state != null && state.getLong("edited") != 0) edit(state.getLong("edited"));
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putLong("chat", chat);
        out.putLong("edited", edited);
        ask.save(out);
    }

    @Override protected void onStart() {
        super.onStart();
        engine.watch(this);
        engine.warm();
        if (look.old()) { recreate(); return; } // в настройках поменяли размер текста
        boolean gone = chat != 0;
        for (Base.Chat h : base.chats()) gone &= h.id != chat;
        if (gone) { side.close(this); openChat(0); } // а разговоры удалили
        ask.enter();
        wiki = finds(); // файлы могли подключить или убрать
        mode();
        onEngine();
    }

    @Override protected void onStop() {
        super.onStop();
        engine.watch(null);
        engine.rest();
        plus.end(true);
        if (voice.listening()) { voice.quiet(); ask.listens(false); }
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        voice.close();
        if (isFinishing()) engine.quit();
    }

    @Override protected void onActivityResult(int code, int result, Intent data) { plus.result(code, result, data); }

    /** Удалить файлы, вопросов с которыми больше нет */
    private void sweep() { Attach.sweep(this, base, ask.files); }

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
        title = new Head(this, look, this::brain);
        chart = look.icon(R.drawable.chart, "Сводка об ответе", look.dim, 48);
        chart.setOnClickListener(v -> { Engine.prefs(this).edit().putBoolean("card", card.getVisibility() != View.VISIBLE).apply(); card(); });
        for (View v : new View[] { menu, title, chart, fresh }) bar.addView(v, new LinearLayout.LayoutParams(v == title ? 0 : WRAP, WRAP, v == title ? 1 : 0));
        page.addView(bar, new LinearLayout.LayoutParams(FILL, WRAP));
        bar.setMinimumHeight(look.dp(54));
        card = new Card(this, look, this::size);
        LinearLayout.LayoutParams under = new LinearLayout.LayoutParams(FILL, WRAP);
        under.setMargins(look.dp(12), look.dp(2), look.dp(12), look.dp(4));
        page.addView(card, under);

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

        ask = new Ask(this, look, this);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(FILL, WRAP);
        p.setMargins(look.dp(10), look.dp(4), look.dp(10), look.dp(10));
        page.addView(ask, p);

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

    private void brain() {
        if (engine.busy()) { say("Сначала дождитесь ответа"); return; }
        Brain.choose(this, look, () -> {
            engine.arrived();
            openChat(Brain.chosen(this).at(this).canRead() ? chat : 0); // без файла модели продолжать нечем: на пустом экране есть кнопка, которая его скачает
        });
    }

    /** Сколько разговора помнить. Модель загрузится заново, разговор останется */
    private void size() {
        if (engine.busy()) { say("Сначала дождитесь ответа"); return; }
        Brain.chosen(this).chooseContext(this, look, () -> { engine.arrived(); card(); });
    }

    /** Сводка о последнем ответе разговора */
    private void card() {
        boolean on = Engine.prefs(this).getBoolean("card", false);
        card.setVisibility(on ? View.VISIBLE : View.GONE);
        chart.setImageTintList(android.content.res.ColorStateList.valueOf(on ? look.link : look.dim));
        Base.Message last = null;
        for (Base.Message m : messages) if (!m.user) last = m;
        if (on) card.show(last);
    }

    private void openChat(long id) {
        if (voice.reads() != 0 || voice.listening()) { voice.quiet(); ask.listens(false); }
        chat = id;
        agent = id == 0 ? Engine.prefs(this).getBoolean("agent", false) : base.agent(id);
        wiki = finds();
        edited = 0;
        messages = id == 0 ? new ArrayList<>() : base.messages(id);
        ready.clear();
        opened.clear();
        openedLive = null;
        live = Collections.emptyList();
        String name = "Новый разговор";
        if (id != 0) for (Base.Chat h : base.chats()) if (h.id == id) name = h.title;
        title.show(name);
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
    @Override public void typed() {
        mode();
        buttons();
        String s = ask.text();
        if (!s.trim().isEmpty() && ask.files.isEmpty()) engine.typing(chat, edited, s, ask.depth(), wiki);
    }

    private void mode() {
        List<String> all = new ArrayList<>();
        for (Base.Message m : messages) if (m.user) all.add(m.text);
        if (!ask.text().isEmpty()) all.add(ask.text());
        ask.mode(agent, Wiki.all(this).isEmpty() ? null : wiki, all);
    }

    /** Ищет ли модель в Википедии в этом разговоре */
    private boolean finds() { return !Wiki.all(this).isEmpty() && (chat == 0 ? Engine.prefs(this).getBoolean("wiki", true) : base.wiki(chat)); }

    @Override public void wiki() {
        wiki = !wiki;
        Engine.prefs(this).edit().putBoolean("wiki", wiki).apply(); // и для новых разговоров
        if (chat != 0) base.wiki(chat, wiki);
        typed();
    }

    /** Действия включаются на весь разговор: модель узнаёт о них в самом его начале. Поэтому в начатом разговоре кнопка открывает новый */
    @Override public void agent() {
        boolean on = !agent;
        Engine.prefs(this).edit().putBoolean("agent", on).apply();
        if (on && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) // иначе свёрнутое приложение не сможет позвать хозяина
            requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 0);
        if (chat != 0) say(on ? "Новый разговор с действиями" : "Новый разговор без действий");
        openChat(0);
    }

    @Override public void plus(View at) { plus.menu(at); }

    @Override public void dictate() {
        if (voice.listening()) { voice.heard(); return; }
        if (!Plus.mic(this)) return;
        String before = ask.text().isBlank() ? "" : ask.text().trim() + " ";
        voice.listen(new Voice.Ear() {
            @Override public void heard(String s) { ask.put(before + s); }
            @Override public void ended(String trouble) { ask.listens(false); if (trouble != null) say(trouble); }
        });
        ask.listens(true);
    }

    @Override public void speak(Row r) { if (voice.reads() == r.message.id) voice.quiet(); else voice.read(r.message.id, r.message.text); }

    @Override public void send() {
        if (engine.busy()) {
            if (engine.chat() == chat) engine.stop(); else say("Дождитесь ответа в другом разговоре");
            return;
        }
        if (voice.listening() || voice.reads() != 0) { voice.quiet(); ask.listens(false); }
        String s = ask.text().trim();
        if (s.isEmpty() && ask.files.isEmpty()) return;
        if (s.isEmpty() && ask.files.get(0).kind != Attach.SOUND) s = ask.files.get(0).kind == Attach.PHOTO ? "Что на фото?" : "Перескажи коротко"; // а запись голоса - сама вопрос
        if (!Brain.chosen(this).at(this).canRead()) { say("Сначала скачайте модель"); return; }
        if (chat == 0) {
            String name = (s.isEmpty() ? ask.files.get(0).name : s).replaceAll("\\s+", " ");
            chat = base.newChat(name.length() > 60 ? name.substring(0, 60).trim() + "…" : name, agent, wiki);
            title.show(name);
        }
        if (edited != 0) base.cut(chat, edited);
        edited = 0;
        if (!messages.isEmpty() && messages.get(messages.size() - 1).user) base.cut(chat, messages.get(messages.size() - 1).id); // прошлый вопрос остался без ответа
        Base.Message m = new Base.Message();
        m.user = true;
        m.text = s;
        m.files.addAll(ask.files);
        base.put(chat, m);
        ask.clear();
        sweep();
        hideKeys(); // ответ удобнее читать на весь экран
        answer();
    }

    /** Ответить на последний вопрос */
    private void answer() {
        messages = base.messages(chat);
        for (Base.Message m : messages.subList(messages.size() - 1, messages.size())) m.steps.clear(); // отвечаем заново: прежние действия остались в журнале
        mode();
        openedLive = null;
        live = Collections.emptyList();
        engine.ask(chat, ask.depth(), wiki);
        Keeper.start(this);
        refresh();
        list.setSelection(rows.getCount() - 1);
    }

    @Override public void again() {
        if (engine.busy() || messages.isEmpty()) return;
        Base.Message m = messages.get(messages.size() - 1);
        if (!m.user) base.cut(chat, m.id);
        answer();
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
        p.getMenu().add("Выделить часть").setOnMenuItemClickListener(i -> { Rows.select(this, look, r.message.text); return true; });
        p.getMenu().add("Поделиться").setOnMenuItemClickListener(i -> {
            startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, r.message.text), null));
            return true;
        });
        if (r.kind == Row.QUESTION && r.last && !engine.busy()) p.getMenu().add("Изменить вопрос").setOnMenuItemClickListener(i -> {
            edit(r.message.id);
            ask.clear();
            for (Attach a : r.message.files) ask.add(a);
            ask.put(r.message.text);
            return true;
        });
        p.show();
        return true;
    }

    private void hideKeys() {
        getSystemService(InputMethodManager.class).hideSoftInputFromWindow(ask.getWindowToken(), 0);
        page.requestFocus(); // иначе клавиатура выедет сама при возвращении в приложение
    }

    private void say(String s) { Toast.makeText(this, s, Toast.LENGTH_SHORT).show(); }

    // ---- показ ----

    @Override public void onEngine() {
        boolean busy = engine.busy();
        boolean ended = wasBusy && !busy && chat != 0;
        if (ended) { messages = base.messages(chat); live = Collections.emptyList(); }
        wasBusy = busy;
        title.state();
        refresh();
        Base.Message last = messages.isEmpty() ? null : messages.get(messages.size() - 1);
        if (ended && last != null && !last.user && last.end != Core.STOPPED && !last.text.isEmpty() && Engine.prefs(this).getBoolean("aloud", false)) voice.read(last.id, last.text);
    }

    private void buttons() { ask.buttons(engine.busy() && engine.chat() == chat); }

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
            for (Base.Step x : now.steps) all.add(step(x, liveMessage(now)));
            all.addAll(live = next);
            int s = engine.state();
            if (s != Engine.WRITING && s != Engine.FINDING) part = engine.percent() / 100f;
            wait = engine.agent.asks() ? "Жду вашего разрешения" : s == Engine.LOADING ? "Загружаю модель" : s == Engine.RECALLING ? "Перечитываю разговор" : s == Engine.READING ? now.steps.isEmpty() || agent ? "Читаю вопрос" : "Читаю найденное" : s == Engine.FINDING ? "Ищу в Википедии" : Engine.prefs(this).getBoolean("numbers", true) ? engine.numbers() : "";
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
        if (none) hello.show(error, agent);
        if (error != null && !none && !engine.busy() && !error.equals(told)) { told = error; Toast.makeText(this, error, Toast.LENGTH_LONG).show(); }
        if (error == null) told = null;
        buttons();
        card();
    }
    private String told; // о какой ошибке уже сказали

    /** Сообщение -> строки списка */
    private List<Row> build(Base.Message m, boolean last, boolean isLive) {
        List<Row> r = new ArrayList<>();
        if (m.user) {
            r.add(new Row(Row.QUESTION, m.text, m.text));
            for (Base.Step x : m.steps) if (!x.idle()) r.add(step(x, m));
        } else {
            if (!m.thought.isEmpty()) {
                boolean open = isLive ? openedLive != null ? openedLive : m.text.isEmpty() && !agent : opened.contains(m.id);
                String t = m.thought.trim();
                if (isLive && t.length() > 1200) t = "…" + t.substring(t.length() - 1200); // пока думает, видно только последнее
                Row h = new Row(Row.THOUGHT, open ? t : "", isLive && m.text.isEmpty() ? "Думает" : "Размышления");
                h.open = open;
                h.live = isLive;
                r.add(h);
            }
            r.addAll(Markdown.rows(m.text, look, isLive));
            if (!isLive) r.add(new Row(Row.FOOT, "", idle(m) ? "Действий не было" : ""));
        }
        for (Row x : r) { x.message = isLive ? null : m; x.last = last; if (x.kind == Row.FOOT) x.open = voice.reads() == m.id; }
        if (isLive) for (Row x : r) x.message = liveMessage(m);
        return r;
    }

    /** Модель ответила, ничего не сделав. Об этом говорит само приложение: она может и пообещать, и забыть */
    private boolean idle(Base.Message m) {
        int i = messages.indexOf(m);
        if (!agent || i <= 0) return false;
        List<Base.Step> all = messages.get(i - 1).steps;
        return all.stream().allMatch(Base.Step::aside) || all.stream().anyMatch(Base.Step::acts) && all.stream().noneMatch(s -> s.acts() && s.state == Base.Step.DONE);
    }

    private Row step(Base.Step s, Base.Message m) {
        Row r = new Row(Row.STEP, s.detail, s.title);
        r.message = m;
        r.step = s.id;
        r.level = s.state;
        r.note = s.end();
        return r;
    }

    @Override public void allow(Row r, boolean yes) { engine.agent.allow(r.step, yes); }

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
        Side.change(this, look, h, s -> {
            base.rename(h.id, s);
            if (h.id == chat) title.show(s);
            side.show(base.chats(), chat);
        }, () -> {
            if (engine.busy() && engine.chat() == h.id) { say("Сначала остановите ответ"); return; }
            base.delete(h.id);
            engine.forget(h.id);
            sweep();
            if (h.id == chat) openChat(0);
            side.show(base.chats(), chat);
        });
    }

    @Override public void options() { side.close(this); startActivity(new Intent(this, Options.class)); }
}
