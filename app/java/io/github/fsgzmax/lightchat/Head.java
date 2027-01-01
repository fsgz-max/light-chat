package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Середина шапки: кнопка с названием модели, под ней название разговора */
final class Head extends LinearLayout {
    private final TextView model, title;

    Head(Context c, Look look, Runnable choose) {
        super(c);
        int wrap = ViewGroup.LayoutParams.WRAP_CONTENT;
        setOrientation(VERTICAL);
        setGravity(Gravity.CENTER_HORIZONTAL);
        setPadding(look.dp(4), look.dp(5), look.dp(4), look.dp(5));
        model = Look.strong(look.label(15, look.text));
        model.setSingleLine();
        model.setGravity(Gravity.CENTER);
        model.setMinHeight(look.dp(36));
        model.setPadding(look.dp(16), 0, look.dp(14), 0);
        model.setBackground(look.press(look.round(look.surface, 18), 18));
        model.setOnClickListener(v -> choose.run());
        addView(model, new LayoutParams(wrap, wrap));
        title = look.label(12.5f, look.dim);
        title.setSingleLine();
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setPadding(0, look.dp(3), 0, 0);
        addView(title, new LayoutParams(wrap, wrap));
    }

    void show(String name) {
        String m = Brain.chosen(getContext()).name;
        model.setText(m + " ▾");
        model.setContentDescription("Модель " + m + ", выбрать другую");
        title.setText(name);
    }
}
