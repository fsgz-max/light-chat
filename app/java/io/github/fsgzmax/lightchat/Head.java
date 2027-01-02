package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

/** Середина шапки: кнопка с названием модели и точкой - в памяти ли она, рядом кнопка, которая её выгружает, под ними название разговора */
final class Head extends LinearLayout {
    private final Look look;
    private final TextView model, title;
    private final ImageView eject;
    private final GradientDrawable dot = new GradientDrawable();

    Head(Context c, Look look, Runnable choose) {
        super(c);
        this.look = look;
        int wrap = ViewGroup.LayoutParams.WRAP_CONTENT;
        setOrientation(VERTICAL);
        setGravity(Gravity.CENTER_HORIZONTAL);
        setPadding(look.dp(4), look.dp(5), look.dp(4), look.dp(5));
        LinearLayout top = new LinearLayout(c);
        top.setGravity(Gravity.CENTER_VERTICAL);
        model = Look.strong(look.label(15, look.text));
        model.setSingleLine();
        model.setEllipsize(TextUtils.TruncateAt.END);
        model.setGravity(Gravity.CENTER);
        model.setMinHeight(look.dp(36));
        model.setPadding(look.dp(14), 0, look.dp(14), 0);
        model.setBackground(look.press(look.round(look.surface, 18), 18));
        model.setOnClickListener(v -> choose.run());
        dot.setShape(GradientDrawable.OVAL);
        dot.setSize(look.dp(8), look.dp(8));
        model.setCompoundDrawablesRelativeWithIntrinsicBounds(dot, null, null, null);
        model.setCompoundDrawablePadding(look.dp(8));
        top.addView(model, new LayoutParams(wrap, wrap, 1)); // не 0: с ним кнопка не растёт вслед за названием
        eject = look.icon(R.drawable.eject, "", look.dim, 36);
        eject.setOnClickListener(v -> unload());
        top.addView(eject);
        addView(top, new LayoutParams(wrap, wrap));
        title = look.label(12.5f, look.dim);
        title.setSingleLine();
        title.setEllipsize(TextUtils.TruncateAt.END);
        title.setPadding(0, look.dp(3), 0, 0);
        addView(title, new LayoutParams(wrap, wrap));
    }

    void show(String name) {
        title.setText(name);
        state();
    }

    /** Точка: зелёная - модель в памяти, жёлтая - загружается, пустая - не загружена */
    void state() {
        Engine e = Engine.get(getContext());
        String m = Brain.chosen(getContext()).name;
        boolean in = e.inside() != null, soon = !in && e.state() == Engine.LOADING;
        dot.setColor(in ? look.good : soon ? look.gold : 0);
        dot.setStroke(look.dp(1.5f), in ? look.good : soon ? look.gold : look.dim);
        model.setText(m + " ▾");
        model.setContentDescription("Модель " + m + (in ? ", в памяти" : soon ? ", загружается" : ", не загружена") + ", выбрать другую");
        eject.setVisibility(in ? VISIBLE : GONE);
        eject.setContentDescription("Выгрузить " + m + " из памяти");
    }

    private void unload() {
        Engine e = Engine.get(getContext());
        Brain b = e.inside();
        if (b == null) return;
        boolean busy = e.busy();
        if (!busy) e.unload();
        Toast.makeText(getContext(), busy ? "Сначала дождитесь ответа" : b.name + " выгружена. Загрузится сама, когда зададите вопрос", Toast.LENGTH_SHORT).show();
    }
}
