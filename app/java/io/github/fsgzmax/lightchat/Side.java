package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.text.TextUtils;
import android.text.format.DateFormat;
import android.text.format.DateUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

/** Боковая панель со списком разговоров */
final class Side extends FrameLayout {
    interface Actions {
        void pick(Base.Chat chat);
        void hold(Base.Chat chat);
        void options();
        void closed();
    }

    private final Look look;
    private final LinearLayout panel;
    private final View shade;
    private final TextView empty;
    private List<Base.Chat> chats = new ArrayList<>();
    private long current;

    private final BaseAdapter list = new BaseAdapter() {
        @Override public int getCount() { return chats.size(); }
        @Override public Object getItem(int i) { return chats.get(i); }
        @Override public long getItemId(int i) { return chats.get(i).id; }

        @Override public View getView(int i, View v, ViewGroup parent) {
            LinearLayout box = (LinearLayout) v;
            if (box == null) {
                box = new LinearLayout(getContext());
                box.setGravity(Gravity.CENTER_VERTICAL);
                box.setMinimumHeight(look.dp(50));
                box.setPadding(look.dp(14), look.dp(6), look.dp(14), look.dp(6));
                TextView t = look.label(16, look.text);
                t.setSingleLine();
                t.setEllipsize(TextUtils.TruncateAt.END);
                box.addView(t, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
                TextView d = look.label(12.5f, look.dim);
                d.setPadding(look.dp(10), 0, 0, 0);
                box.addView(d);
            }
            Base.Chat h = chats.get(i);
            ((TextView) box.getChildAt(0)).setText(h.title);
            ((TextView) box.getChildAt(1)).setText(DateUtils.isToday(h.time) ? DateFormat.getTimeFormat(getContext()).format(h.time) : DateFormat.format("d MMM", h.time));
            box.setBackground(h.id == current ? look.round(look.surface, 14) : null);
            return box;
        }
    };

    Side(Context c, Look look, Actions actions) {
        super(c);
        this.look = look;
        setVisibility(GONE);
        shade = new View(c);
        shade.setBackgroundColor(0x99000000);
        shade.setContentDescription("Закрыть список");
        shade.setOnClickListener(v -> close(actions));
        addView(shade);

        panel = new LinearLayout(c);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(look.back);
        panel.setClickable(true);
        TextView head = Look.strong(look.label(20, look.text));
        head.setText("Разговоры");
        head.setPadding(look.dp(24), look.dp(16), look.dp(24), look.dp(12));
        panel.addView(head);
        empty = look.label(15, look.dim);
        empty.setText("Здесь появятся ваши разговоры");
        empty.setPadding(look.dp(24), look.dp(4), look.dp(24), 0);
        panel.addView(empty);
        ListView view = new ListView(c);
        view.setAdapter(list);
        view.setDivider(null);
        view.setSelector(look.press(null, 14));
        view.setPadding(look.dp(10), 0, look.dp(10), look.dp(8));
        view.setClipToPadding(false);
        view.setOnItemClickListener((p, v, i, id) -> actions.pick(chats.get(i)));
        view.setOnItemLongClickListener((p, v, i, id) -> { actions.hold(chats.get(i)); return true; });
        panel.addView(view, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));

        TextView options = look.button("Настройки", v -> actions.options());
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.setMargins(look.dp(8), 0, look.dp(8), 0);
        panel.addView(options, p);
        TextView by = look.label(12, look.dim); // этого требует лицензия модели
        by.setText("Powered by Neutrino, Fermion Research");
        by.setPadding(look.dp(24), look.dp(2), look.dp(24), look.dp(14));
        panel.addView(by);
        addView(panel, new LayoutParams(look.dp(316), ViewGroup.LayoutParams.MATCH_PARENT));
    }

    /** Переименовать или удалить разговор */
    static void change(Activity a, Look look, Base.Chat h, Consumer<String> rename, Runnable delete) {
        new AlertDialog.Builder(a).setTitle(h.title).setItems(new String[] { "Переименовать", "Удалить" }, (x, i) -> {
            if (i == 1) {
                new AlertDialog.Builder(a).setTitle("Удалить разговор?").setMessage(h.title).setNegativeButton("Отмена", null).setPositiveButton("Удалить", (d, j) -> delete.run()).show();
                return;
            }
            EditText e = new EditText(a);
            e.setText(h.title);
            e.setSingleLine();
            e.setSelectAllOnFocus(true);
            FrameLayout box = new FrameLayout(a);
            box.setPadding(look.dp(20), look.dp(8), look.dp(20), 0);
            box.addView(e);
            new AlertDialog.Builder(a).setTitle("Название разговора").setView(box).setNegativeButton("Отмена", null).setPositiveButton("Сохранить", (d, j) -> {
                String s = e.getText().toString().trim();
                if (!s.isEmpty()) rename.accept(s);
            }).show();
            e.requestFocus();
        }).show();
    }

    void insets(int top, int bottom) { panel.setPadding(0, top, 0, bottom); }

    void show(List<Base.Chat> chats, long current) {
        this.chats = chats;
        this.current = current;
        empty.setVisibility(chats.isEmpty() ? VISIBLE : GONE);
        list.notifyDataSetChanged();
    }

    boolean opened() { return getVisibility() == VISIBLE; }

    void open() {
        setVisibility(VISIBLE);
        shade.setAlpha(0);
        shade.animate().alpha(1).setDuration(180);
        panel.setTranslationX(-look.dp(316));
        panel.animate().translationX(0).setDuration(220).setInterpolator(new android.view.animation.DecelerateInterpolator(1.6f)).withEndAction(null);
    }

    void close(Actions actions) {
        shade.animate().alpha(0).setDuration(160);
        panel.animate().translationX(-look.dp(316)).setDuration(160).withEndAction(() -> setVisibility(GONE));
        actions.closed();
    }
}
