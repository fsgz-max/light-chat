package io.github.fsgzmax.lightchat;

import android.app.ActivityManager;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.util.Locale;

/** Сводка под шапкой: с какой скоростью написан последний ответ, сколько памяти занимает модель и много ли места осталось разговору */
final class Card extends LinearLayout {
    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    private final Look look;
    private final LinearLayout tiles;
    private final TextView note;
    private final View bar;
    private final long total; // памяти в телефоне, байт
    private float part;

    Card(Context c, Look look) {
        super(c);
        this.look = look;
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        c.getSystemService(ActivityManager.class).getMemoryInfo(m);
        total = m.totalMem;
        setOrientation(VERTICAL);
        setBackground(look.round(look.surface, 18));
        setPadding(look.dp(14), look.dp(10), look.dp(14), look.dp(11));
        tiles = new LinearLayout(c);
        addView(tiles, new LayoutParams(FILL, WRAP));
        for (int i = 0; i < 4; i++) {
            TextView t = look.label(15, look.text);
            t.setLineSpacing(look.dp(1), 1);
            tiles.addView(t, new LayoutParams(0, WRAP, 1));
        }
        bar = new View(c) {
            private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas v) {
                float r = getHeight() / 2f;
                p.setColor(look.line);
                v.drawRoundRect(0, 0, getWidth(), getHeight(), r, r, p);
                p.setColor(look.gold);
                if (part > 0) v.drawRoundRect(0, 0, Math.max(getHeight(), getWidth() * part), getHeight(), r, r, p);
            }
        };
        LayoutParams b = new LayoutParams(FILL, look.dp(4));
        b.topMargin = look.dp(10);
        addView(bar, b);
        note = look.label(12.5f, look.dim);
        note.setPadding(0, look.dp(6), 0, 0);
        note.setGravity(Gravity.START);
        addView(note);
    }

    /** Ответ, о котором сводка, или null */
    void show(Base.Message m) {
        boolean some = m != null && m.words > 0 && m.millis > 0;
        Base.Counts n = some ? m.counts : null;
        tiles.setVisibility(some ? VISIBLE : GONE);
        bar.setVisibility(n != null && n.most > 0 ? VISIBLE : GONE);
        if (!some) { note.setText("Сводка появится после первого ответа"); return; }
        tile(0, Rows.speed(m.words, m.millis), "Ответ");
        tile(1, n == null || n.reading <= 0 ? null : Math.round(n.read * 1000f / n.reading) + "\u00a0ток/с", "Чтение");
        tile(2, Rows.seconds(m.first), "До ответа");
        tile(3, n == null || n.memory <= 0 ? null : String.format(Locale.ROOT, "%.1f", n.memory / 1024f).replace('.', ',') + "\u00a0ГБ", "Память" + (n == null ? "" : ", " + Math.round(n.memory * 100f / (total >> 20)) + "%"));
        part = n == null || n.most <= 0 ? 0 : Math.min(1, (float) n.context / n.most);
        bar.invalidate();
        note.setText(n == null ? "Ответ из прежней версии: остальное тогда не записывалось" : (n.model.equals(Brain.chosen(getContext()).name) ? "Прочитано " : n.model + ": прочитано ") + n.read + ", написано " + m.words + " · контекст " + n.context + " из " + n.most);
    }

    private void tile(int i, String value, String name) {
        TextView t = (TextView) tiles.getChildAt(i);
        t.setVisibility(value == null ? GONE : VISIBLE);
        if (value != null) t.setText(look.two(value, name));
    }
}
