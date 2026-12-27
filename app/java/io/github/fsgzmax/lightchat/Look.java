package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.ImageView;
import android.widget.TextView;

/** Цвета, размеры и заготовки частей экрана */
final class Look {
    final int back, surface, line, text, dim, gold, onGold, link, code;
    private final Context c;
    private final float density;

    Look(Context c) {
        this.c = c;
        density = c.getResources().getDisplayMetrics().density;
        back = c.getColor(R.color.back); surface = c.getColor(R.color.surface); line = c.getColor(R.color.line);
        text = c.getColor(R.color.text); dim = c.getColor(R.color.dim); code = c.getColor(R.color.code);
        gold = c.getColor(R.color.gold); onGold = c.getColor(R.color.on_gold); link = c.getColor(R.color.link);
    }

    int dp(float v) { return Math.round(v * density); }

    static int fade(int color, float alpha) { return color & 0xFFFFFF | Math.round(alpha * 255) << 24; }

    TextView label(float sp, int color) {
        TextView t = new TextView(c);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setLinkTextColor(link);
        return t;
    }

    static TextView strong(TextView t) {
        t.setTypeface(Typeface.create(null, 600, false));
        return t;
    }

    GradientDrawable round(int color, float radius) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radius));
        return d;
    }

    /** Отклик на касание поверх фона */
    Drawable press(Drawable below, float radius) {
        return new RippleDrawable(ColorStateList.valueOf(fade(dim, 0.25f)), below, round(0xFFFFFFFF, radius));
    }

    /** Кнопка со значком */
    ImageView icon(int res, String name, int color, int size) {
        ImageView v = new ImageView(c);
        v.setImageResource(res);
        v.setImageTintList(ColorStateList.valueOf(color));
        v.setScaleType(ImageView.ScaleType.CENTER);
        v.setContentDescription(name);
        v.setTooltipText(name);
        v.setBackground(press(null, size / 2f));
        v.setFocusable(true);
        v.setMinimumWidth(dp(size));
        v.setMinimumHeight(dp(size));
        return v;
    }

    /** Строка-кнопка с текстом */
    TextView button(String s, View.OnClickListener click) {
        TextView t = label(16, text);
        t.setText(s);
        t.setGravity(Gravity.CENTER_VERTICAL);
        t.setMinHeight(dp(48));
        t.setPadding(dp(16), 0, dp(16), 0);
        t.setBackground(press(null, 14));
        t.setOnClickListener(click);
        return t;
    }
}
