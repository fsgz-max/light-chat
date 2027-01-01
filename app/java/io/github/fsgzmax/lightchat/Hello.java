package io.github.fsgzmax.lightchat;

import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.os.storage.StorageManager;
import android.provider.Settings;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.method.LinkMovementMethod;
import android.text.style.URLSpan;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Пустой экран: кольцо и приветствие. А пока модели на телефоне нет, здесь кнопка, которая её скачает, и ход скачивания */
final class Hello extends ScrollView {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT;
    private static final String HOW = Options.SITE + "#как-поставить";

    private final Look look;
    private Fetch fetch;
    private final Ring ring;
    private final TextView title, text, main, second, small;
    private String error;
    private boolean agent;
    private final Runnable tick = this::update;

    Hello(Context c, Look look) {
        super(c);
        this.look = look;
        setFillViewport(true); // посередине, а если не помещается - с прокруткой
        LinearLayout box = new LinearLayout(c);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setPadding(look.dp(36), look.dp(16), look.dp(36), look.dp(24));
        ring = new Ring(c, look);
        box.addView(ring, new LinearLayout.LayoutParams(look.dp(84), look.dp(84)));
        title = Look.strong(line(box, 20, look.text, 22));
        text = line(box, 15, look.dim, 8);
        main = button(box, 20);
        second = button(box, 8);
        small = line(box, 12.5f, look.dim, 20);
        small.setMovementMethod(LinkMovementMethod.getInstance());
        addView(box);
    }

    private TextView line(LinearLayout box, float size, int color, int above) {
        TextView t = look.label(size, color);
        t.setGravity(Gravity.CENTER);
        t.setLineSpacing(0, 1.25f);
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(WRAP, WRAP);
        p.topMargin = look.dp(above);
        box.addView(t, p);
        return t;
    }

    private TextView button(LinearLayout box, int above) {
        TextView t = look.button("", null);
        t.setGravity(Gravity.CENTER);
        t.setPadding(look.dp(26), look.dp(8), look.dp(26), look.dp(8));
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(WRAP, WRAP);
        p.topMargin = look.dp(above);
        box.addView(t, p);
        return t;
    }

    /** Чья модель и на каких условиях */
    private void terms(Brain b) {
        SpannableStringBuilder s = new SpannableStringBuilder("Модель создала " + b.maker + ". Скачивая её, вы принимаете ");
        link(s, "её лицензию", b.gemma() ? "https://www.apache.org/licenses/LICENSE-2.0" : b.page + "/blob/main/LICENSE.md");
        s.append(b.gemma() ? " Apache 2.0: модель бесплатна." : ": для личного некоммерческого использования модель бесплатна.").append("\n\nФайл уже есть на компьютере? ");
        link(s, "Как его переложить", HOW);
        small.setText(s);
    }

    private static void link(SpannableStringBuilder s, String text, String to) {
        int from = s.length();
        s.append(text).setSpan(new URLSpan(to), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }

    /** error - что случилось с моделью, или null; agent - в этом разговоре модель может действовать на телефоне */
    void show(String error, boolean agent) {
        this.error = error;
        this.agent = agent;
        update();
    }

    @Override protected void onSizeChanged(int w, int h, int wasW, int wasH) {
        super.onSizeChanged(w, h, wasW, wasH);
        post(() -> ring.setVisibility(h < look.dp(300) ? GONE : VISIBLE)); // лежачий телефон или открытая клавиатура: важнее, чтобы была видна кнопка
    }

    @Override protected void onWindowVisibilityChanged(int v) {
        super.onWindowVisibilityChanged(v);
        if (v == VISIBLE) update(); else removeCallbacks(tick);
    }

    private void update() {
        removeCallbacks(tick);
        if (fetch != Fetch.get(getContext())) { // модель выбрали другую
            fetch = Fetch.get(getContext());
            terms(fetch.brain);
        }
        fetch.look();
        if (fetch.brain.at(getContext()).canRead()) {
            ring.words(-1);
            say(null, error != null ? error : agent ? "Поставлю будильник или таймер, открою приложение, запишу заметку, подготовлю событие в календаре.\nКаждое действие сначала покажу вам." : fetch.brain.name + " работает прямо в телефоне.\nИнтернет ей не нужен." + (fetch.brain.gemma() ? "\nПокажите ей фото или запишите голос: кнопка «+»." : ""));
            press(main, null, null, false);
            press(second, null, null, false);
            small.setVisibility(GONE);
            return;
        }
        int state = fetch.state();
        long done = fetch.done();
        String got = Fetch.giga(done) + " из " + Fetch.giga(fetch.brain.size) + "\u00a0ГБ";
        boolean metered = state == Fetch.WAITING && fetch.metered();
        if (state == Fetch.NONE) ring.words(-1); else ring.part((float) done / fetch.brain.size);
        small.setVisibility(state == Fetch.NONE ? VISIBLE : GONE);
        if (state == Fetch.NONE && fetch.trouble() != null) {
            boolean fits = fetch.fits();
            say("Модель не скачалась", fetch.trouble());
            press(main, "Попробовать ещё раз", v -> start(), true);
            press(second, fits ? null : "Освободить место", v -> room(), false);
        } else if (state == Fetch.NONE) {
            say("Осталось скачать " + fetch.brain.name, Fetch.giga(fetch.brain.size) + "\u00a0ГБ, один раз. Потом интернет не нужен: модель работает прямо в телефоне.");
            press(main, "Скачать модель", v -> start(), true);
            press(second, null, null, false);
        } else if (state == Fetch.CHECKING) {
            say("Проверяю файл", "Это несколько секунд");
            press(main, null, null, false);
            press(second, null, null, false);
        } else {
            long speed = fetch.speed(), left = speed == 0 ? 0 : (fetch.brain.size - done) / speed;
            if (state == Fetch.LOADING) say(done * 100 / fetch.brain.size + "%", got + (speed == 0 ? "" : " · " + Math.max(1, speed / 1_000_000) + "\u00a0МБ/с · ещё " + time(left))
                    + "\nПриложение можно закрыть: скачивание продолжится.");
            else say(metered ? "Жду Wi-Fi" : !fetch.online() ? "Жду сеть" : done > 0 ? "Связь прервалась" : "Подключаюсь", got + "\nСкачивание продолжится само, приложение можно закрыть.");
            press(main, metered ? "Скачать через эту сеть" : null, v -> start(), true);
            press(second, "Отменить", v -> stop(), false);
        }
        if (getWindowVisibility() == VISIBLE) postDelayed(tick, state == Fetch.CHECKING ? 300 : 1000);
    }

    private void say(String head, String body) {
        title.setVisibility(head == null ? GONE : VISIBLE);
        if (head != null && !head.contentEquals(title.getText())) title.setText(head);
        if (!body.contentEquals(text.getText())) text.setText(body);
    }

    private void press(TextView t, String name, View.OnClickListener click, boolean gold) {
        t.setVisibility(name == null ? GONE : VISIBLE);
        if (name == null || name.contentEquals(t.getText())) return;
        t.setText(name);
        t.setTextColor(gold ? look.onGold : look.text);
        t.setBackground(look.press(look.round(gold ? look.gold : look.surface, 24), 24));
        t.setOnClickListener(click);
    }

    private void start() {
        if (!fetch.metered()) { fetch.start(false); update(); return; }
        new AlertDialog.Builder(getContext()).setTitle("Скачать через эту сеть?")
                .setMessage("Телефон считает, что трафик в ней ограничен. Так бывает с мобильным интернетом, раздачей с другого телефона и VPN. Модель занимает "
                        + Fetch.giga(fetch.brain.size) + "\u00a0ГБ." + (fetch.done() > 0 ? " Скачанные " + Fetch.giga(fetch.done()) + "\u00a0ГБ придётся загрузить заново." : ""))
                .setNegativeButton("Подождать Wi-Fi", (d, i) -> { if (fetch.state() == Fetch.NONE) fetch.start(false); update(); })
                .setPositiveButton("Скачать", (d, i) -> { fetch.start(true); update(); }).show();
    }

    private void room() {
        try {
            getContext().startActivity(new Intent(StorageManager.ACTION_MANAGE_STORAGE));
        } catch (ActivityNotFoundException e) { // такая очистка есть не на каждом телефоне
            getContext().startActivity(new Intent(Settings.ACTION_INTERNAL_STORAGE_SETTINGS));
        }
    }

    private void stop() {
        new AlertDialog.Builder(getContext()).setTitle("Отменить скачивание?").setMessage("Скачанная часть файла удалится.")
                .setNegativeButton("Продолжить", null).setPositiveButton("Отменить", (d, i) -> { fetch.cancel(); update(); }).show();
    }

    private static String time(long s) { return s < 60 ? "меньше минуты" : s < 3600 ? (s + 30) / 60 + "\u00a0мин" : s / 3600 + "\u00a0ч " + s % 3600 / 60 + "\u00a0мин"; }
}
