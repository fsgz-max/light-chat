package io.github.fsgzmax.lightchat;

import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.graphics.Typeface;
import android.text.Spanned;
import android.text.method.LinkMovementMethod;
import android.text.style.URLSpan;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TableLayout;
import android.widget.TableRow;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Рисует строки разговора. Вид строки собирается один раз и потом только переписывается */
final class Rows extends BaseAdapter {
    interface Actions {
        void again();
        void thought(Row r);
        boolean menu(View at, Row r);
        void allow(Row r, boolean yes);
        void speak(Row r);
    }

    private final Context c;
    private final Look look;
    private final Actions actions;
    private List<Row> rows = new ArrayList<>();
    private String wait = "";
    private float part = -1;
    private int words = -1;

    Rows(Context c, Look look, Actions actions) { this.c = c; this.look = look; this.actions = actions; }

    void show(List<Row> next, String wait, float part, int words) {
        this.wait = wait; this.part = part; this.words = words;
        rows = next;
        notifyDataSetChanged();
    }

    @Override public int getCount() { return rows.size(); }
    @Override public Row getItem(int i) { return rows.get(i); }
    @Override public long getItemId(int i) { return i; }
    @Override public int getViewTypeCount() { return Row.KINDS; }
    @Override public int getItemViewType(int i) { return rows.get(i).kind; }
    @Override public boolean areAllItemsEnabled() { return false; }
    @Override public boolean isEnabled(int i) { return false; }

    @Override public View getView(int i, View v, ViewGroup parent) {
        Row r = rows.get(i);
        if (v == null) v = make(r.kind);
        if (v.getTag() != r || r.kind == Row.WAIT) { v.setTag(r); fill(v, r); }
        return v;
    }

    private static final int WRAP = ViewGroup.LayoutParams.WRAP_CONTENT, FILL = ViewGroup.LayoutParams.MATCH_PARENT;

    private View make(int kind) {
        int side = look.dp(18);
        View.OnLongClickListener hold = v -> actions.menu(v, rowOf(v));
        switch (kind) {
            case Row.QUESTION: {
                LinearLayout box = new LinearLayout(c), files = new LinearLayout(c);
                box.setOrientation(LinearLayout.VERTICAL);
                box.setGravity(Gravity.END);
                HorizontalScrollView shelf = new HorizontalScrollView(c);
                shelf.setHorizontalScrollBarEnabled(false);
                shelf.addView(files);
                box.addView(shelf, new LinearLayout.LayoutParams(WRAP, WRAP));
                TextView t = look.label(16, look.text);
                t.setBackground(look.round(look.surface, 20));
                t.setPadding(look.dp(16), look.dp(10), look.dp(16), look.dp(11));
                t.setLineSpacing(0, 1.12f);
                box.setPadding(look.dp(56), look.dp(18), look.dp(14), look.dp(10));
                box.addView(t, new LinearLayout.LayoutParams(WRAP, WRAP));
                t.setOnLongClickListener(hold);
                return box;
            }
            case Row.CODE: {
                LinearLayout box = new LinearLayout(c);
                box.setOrientation(LinearLayout.VERTICAL);
                box.setBackground(look.round(look.code, 14));
                LinearLayout top = new LinearLayout(c);
                top.setGravity(Gravity.CENTER_VERTICAL);
                top.addView(look.label(13, look.dim), new LinearLayout.LayoutParams(0, WRAP, 1));
                ImageView copy = look.icon(R.drawable.copy, "Скопировать код", look.dim, 44);
                copy.setOnClickListener(v -> copy(c, rowOf(v).text));
                top.addView(copy);
                top.setPadding(look.dp(14), 0, 0, 0);
                box.addView(top);
                HorizontalScrollView scroll = new HorizontalScrollView(c);
                TextView code = look.label(13.5f, look.text);
                code.setTypeface(Typeface.MONOSPACE);
                code.setLineSpacing(0, 1.15f);
                code.setPadding(look.dp(14), 0, look.dp(14), look.dp(14));
                scroll.addView(code);
                box.addView(scroll);
                return inset(box, 6, 8);
            }
            case Row.TABLE: {
                HorizontalScrollView scroll = new HorizontalScrollView(c);
                scroll.setPadding(side, look.dp(6), side, look.dp(8));
                scroll.setClipToPadding(false);
                scroll.addView(new TableLayout(c));
                return scroll;
            }
            case Row.RULE: {
                View v = new View(c);
                v.setBackgroundColor(look.line);
                v.setMinimumHeight(1);
                FrameLayout box = inset(v, 10, 10);
                v.getLayoutParams().height = Math.max(1, look.dp(1));
                return box;
            }
            case Row.THOUGHT: {
                LinearLayout box = new LinearLayout(c);
                box.setOrientation(LinearLayout.VERTICAL);
                box.setPadding(look.dp(10), look.dp(2), side, look.dp(2));
                TextView head = look.button("", v -> actions.thought(rowOf(v)));
                look.size(head, 14);
                head.setTextColor(look.dim);
                head.setPadding(look.dp(8), 0, look.dp(12), 0);
                box.addView(head, new LinearLayout.LayoutParams(WRAP, WRAP));
                TextView t = look.label(14, look.dim);
                t.setLineSpacing(0, 1.2f);
                t.setPadding(look.dp(8), 0, 0, look.dp(8));
                box.addView(t);
                return box;
            }
            case Row.STEP: {
                LinearLayout box = new LinearLayout(c), low = new LinearLayout(c);
                box.setOrientation(LinearLayout.VERTICAL);
                box.setBackground(look.round(look.surface, 16));
                box.setPadding(look.dp(16), look.dp(12), look.dp(16), look.dp(12));
                box.addView(look.label(13, look.dim));
                TextView what = look.label(16, look.text), note = look.label(13, look.dim);
                what.setLineSpacing(0, 1.12f);
                what.setPadding(0, look.dp(3), 0, 0);
                box.addView(what);
                note.setPadding(0, look.dp(6), 0, 0);
                box.addView(note);
                low.setPadding(0, look.dp(12), 0, 0);
                low.addView(choice("Разрешить", look.onGold, look.gold, true));
                LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(WRAP, WRAP);
                p.setMarginStart(look.dp(8));
                low.addView(choice("Не надо", look.text, look.line, false), p);
                box.addView(low);
                return inset(box, 4, 6);
            }
            case Row.FOOT: {
                LinearLayout box = new LinearLayout(c);
                box.setGravity(Gravity.CENTER_VERTICAL);
                box.setPadding(look.dp(6), 0, side, look.dp(8));
                ImageView copy = look.icon(R.drawable.copy, "Скопировать ответ", look.dim, 44), again = look.icon(R.drawable.again, "Ответить заново", look.dim, 44), speak = look.icon(R.drawable.sound, "Прочитать вслух", look.dim, 44);
                speak.setOnClickListener(v -> actions.speak(rowOf(v)));
                copy.setOnClickListener(v -> copy(c, rowOf(v).message.text));
                again.setOnClickListener(v -> actions.again());
                box.addView(copy);
                box.addView(speak);
                box.addView(again);
                TextView t = look.label(12.5f, look.dim);
                t.setPadding(look.dp(6), 0, 0, 0);
                box.addView(t);
                return box;
            }
            case Row.WAIT: {
                LinearLayout box = new LinearLayout(c);
                box.setGravity(Gravity.CENTER_VERTICAL);
                box.setPadding(side, look.dp(10), side, look.dp(18));
                box.addView(new Ring(c, look), new LinearLayout.LayoutParams(look.dp(22), look.dp(22)));
                TextView t = look.label(14, look.dim);
                t.setPadding(look.dp(12), 0, 0, 0);
                box.addView(t);
                return box;
            }
            default: {
                TextView t = look.label(kind == Row.HEAD ? 19 : 16, look.text);
                t.setLineSpacing(0, kind == Row.HEAD ? 1.1f : 1.24f);
                t.setPadding(side, look.dp(kind == Row.HEAD ? 14 : kind == Row.ITEM ? 3 : 6), side, look.dp(kind == Row.ITEM ? 3 : 6));
                if (kind == Row.HEAD) Look.strong(t);
                if (kind == Row.FORMULA) { t.setGravity(Gravity.CENTER_HORIZONTAL); look.size(t, 17); }
                if (kind == Row.QUOTE) { t.setTextColor(look.dim); t.setPadding(side + look.dp(14), look.dp(6), side, look.dp(6)); }
                t.setOnLongClickListener(hold);
                return t;
            }
        }
    }

    private TextView choice(String name, int color, int back, boolean yes) {
        TextView t = look.button(name, v -> actions.allow(rowOf(v), yes));
        look.size(t, 15);
        t.setTextColor(color);
        t.setMinHeight(look.dp(44));
        t.setPadding(look.dp(18), 0, look.dp(18), 0);
        t.setBackground(look.press(look.round(back, 22), 22));
        return t;
    }

    private FrameLayout inset(View v, int top, int bottom) {
        FrameLayout box = new FrameLayout(c);
        box.setPadding(look.dp(18), look.dp(top), look.dp(18), look.dp(bottom));
        box.addView(v, new FrameLayout.LayoutParams(FILL, WRAP));
        return box;
    }

    /** Чья это строка: метка стоит на внешнем виде */
    private static Row rowOf(View v) {
        while (!(v.getTag() instanceof Row)) v = (View) v.getParent();
        return (Row) v.getTag();
    }

    private void fill(View v, Row r) {
        switch (r.kind) {
            case Row.QUESTION: {
                View shelf = ((ViewGroup) v).getChildAt(0), text = ((ViewGroup) v).getChildAt(1);
                LinearLayout files = (LinearLayout) ((ViewGroup) shelf).getChildAt(0);
                files.removeAllViews();
                shelf.setVisibility(r.message.files.isEmpty() ? View.GONE : View.VISIBLE);
                for (Attach a : r.message.files) {
                    View x = look.attached(a);
                    LinearLayout.LayoutParams p = x.getLayoutParams() == null ? new LinearLayout.LayoutParams(WRAP, WRAP) : new LinearLayout.LayoutParams(x.getLayoutParams());
                    p.setMargins(look.dp(6), 0, 0, look.dp(6));
                    files.addView(x, p);
                }
                ((TextView) text).setText(r.text);
                text.setVisibility(r.text.length() == 0 ? View.GONE : View.VISIBLE);
                break;
            }
            case Row.CODE: {
                ViewGroup box = (ViewGroup) ((ViewGroup) v).getChildAt(0);
                ((TextView) ((ViewGroup) box.getChildAt(0)).getChildAt(0)).setText(r.raw.isEmpty() ? "код" : r.raw);
                ((TextView) ((ViewGroup) box.getChildAt(1)).getChildAt(0)).setText(r.text);
                break;
            }
            case Row.TABLE: table((TableLayout) ((ViewGroup) v).getChildAt(0), r.cells); break;
            case Row.RULE: break;
            case Row.THOUGHT: {
                ViewGroup box = (ViewGroup) v;
                ((TextView) box.getChildAt(0)).setText(r.raw + (r.open ? "  ▾" : "  ▸"));
                TextView t = (TextView) box.getChildAt(1);
                t.setVisibility(r.open ? View.VISIBLE : View.GONE);
                t.setText(r.open ? r.text : "");
                break;
            }
            case Row.STEP: {
                ViewGroup box = (ViewGroup) ((ViewGroup) v).getChildAt(0);
                TextView what = (TextView) box.getChildAt(1), note = (TextView) box.getChildAt(2);
                ((TextView) box.getChildAt(0)).setText(r.raw);
                what.setText(r.text);
                what.setVisibility(r.text.length() == 0 ? View.GONE : View.VISIBLE);
                note.setText(r.note);
                note.setVisibility(r.note.isEmpty() ? View.GONE : View.VISIBLE);
                box.getChildAt(3).setVisibility(r.level == Base.Step.WAITS ? View.VISIBLE : View.GONE);
                break;
            }
            case Row.FOOT: {
                ViewGroup box = (ViewGroup) v;
                ImageView speak = (ImageView) box.getChildAt(1);
                speak.setImageResource(r.open ? R.drawable.stop : R.drawable.sound);
                speak.setContentDescription(r.open ? "Замолчать" : "Прочитать вслух");
                for (int i = 0; i < 2; i++) box.getChildAt(i).setVisibility(r.message.text.isEmpty() ? View.GONE : View.VISIBLE);
                box.getChildAt(2).setVisibility(r.last ? View.VISIBLE : View.GONE);
                ((TextView) box.getChildAt(3)).setText(join(r.raw, total(r.message)));
                break;
            }
            case Row.WAIT: {
                ViewGroup box = (ViewGroup) v;
                Ring ring = (Ring) box.getChildAt(0);
                if (part >= 0) ring.part(part); else ring.words(words);
                ((TextView) box.getChildAt(1)).setText(wait);
                break;
            }
            default: {
                TextView t = (TextView) v;
                t.setText(r.text);
                if (r.kind == Row.HEAD) look.size(t, r.level <= 1 ? 22 : r.level == 2 ? 20 : 17.5f);
                boolean links = r.text instanceof Spanned && ((Spanned) r.text).getSpans(0, r.text.length(), URLSpan.class).length > 0;
                t.setMovementMethod(links ? LinkMovementMethod.getInstance() : null);
                t.setLongClickable(true);
            }
        }
    }

    /** Итог под ответом: чем кончился и с какой скоростью писался */
    private String total(Base.Message m) {
        String how = m.end == Core.STOPPED ? "Остановлен" : m.end == Core.FULL ? "Память разговора кончилась" : m.end == Core.LOOP ? "Модель начала повторяться, остановлено" : m.end == Core.LONG ? "Достигнут предел ответа" : "";
        if (m.millis <= 0 || m.words < 5 || !Engine.prefs(c).getBoolean("numbers", true)) return how;
        String model = m.counts == null || m.counts.model.equals(Brain.chosen(c).name) ? "" : m.counts.model; // отвечала не та модель, что выбрана сейчас
        return join(join(how, model), join(speed(m.words, m.millis), seconds(m.first + m.millis)));
    }

    private static String join(String a, String b) { return a.isEmpty() || b.isEmpty() ? a + b : a + " · " + b; }

    /** Время: короткое - с десятыми долями, долгое - в минутах */
    static String seconds(long millis) {
        long s = Math.round(millis / 1000.0);
        return millis < 9950 ? String.format(Locale.ROOT, "%.1f", millis / 1000f).replace('.', ',') + "\u00a0с" : s < 60 ? s + "\u00a0с" : s / 60 + "\u00a0мин " + s % 60 + "\u00a0с";
    }

    static String speed(int words, long millis) { return String.format(Locale.ROOT, "%.1f", words * 1000f / millis).replace('.', ',') + "\u00a0ток/с"; }

    private void table(TableLayout t, List<CharSequence[]> cells) {
        t.removeAllViews();
        for (int y = 0; y < cells.size(); y++) {
            TableRow row = new TableRow(c);
            for (CharSequence s : cells.get(y)) {
                TextView v = look.label(14.5f, look.text);
                v.setText(s);
                v.setMaxWidth(look.dp(240));
                v.setPadding(0, look.dp(8), look.dp(20), look.dp(8));
                if (y == 0) { Look.strong(v); v.setTextColor(look.dim); }
                row.addView(v);
            }
            t.addView(row);
            if (y + 1 < cells.size()) {
                View line = new View(c);
                line.setBackgroundColor(look.line);
                t.addView(line, new TableLayout.LayoutParams(FILL, Math.max(1, look.dp(1))));
            }
        }
    }

    /** Показать текст так, чтобы из него можно было выделить часть */
    static void select(Context c, Look look, String s) {
        TextView t = look.label(16, look.text);
        t.setText(s);
        t.setTextIsSelectable(true);
        t.setPadding(look.dp(24), look.dp(20), look.dp(24), 0);
        ScrollView scroll = new ScrollView(c);
        scroll.addView(t);
        new AlertDialog.Builder(c).setView(scroll).setPositiveButton("Готово", null).show();
    }

    static void copy(Context c, CharSequence s) { c.getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("", s)); }
}
