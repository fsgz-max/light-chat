package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.ImageDecoder;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsetsController;
import android.widget.ArrayAdapter;
import android.widget.ImageView;
import android.widget.TextView;
import java.io.IOException;
import java.util.function.IntConsumer;

/** Цвета, размеры и заготовки частей экрана */
final class Look {
    final int back, surface, line, text, dim, gold, onGold, link, code, good;
    private final Context c;
    private final float density, scale; // scale - размер текста из настроек

    Look(Context c) {
        this.c = c;
        density = c.getResources().getDisplayMetrics().density;
        scale = Engine.prefs(c).getInt("size", 100) / 100f;
        back = c.getColor(R.color.back); surface = c.getColor(R.color.surface); line = c.getColor(R.color.line);
        text = c.getColor(R.color.text); dim = c.getColor(R.color.dim); code = c.getColor(R.color.code);
        gold = c.getColor(R.color.gold); onGold = c.getColor(R.color.on_gold); link = c.getColor(R.color.link); good = c.getColor(R.color.good);
    }

    int dp(float v) { return Math.round(v * density); }

    void size(TextView t, float sp) { t.setTextSize(sp * scale); }

    /** Размер текста в настройках поменяли */
    boolean old() { return scale != Engine.prefs(c).getInt("size", 100) / 100f; }

    /** Рисуем под полосками системы; их значки должны быть видны на нашем фоне */
    void window(Activity a) {
        a.getWindow().setDecorFitsSystemWindows(false);
        boolean light = (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) != Configuration.UI_MODE_NIGHT_YES;
        int dark = WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS | WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS; // тёмные значки на светлом фоне
        a.getWindow().getDecorView().getWindowInsetsController().setSystemBarsAppearance(light ? dark : 0, dark);
    }

    static int fade(int color, float alpha) { return color & 0xFFFFFF | Math.round(alpha * 255) << 24; }

    TextView label(float sp, int color) {
        TextView t = new TextView(c);
        size(t, sp);
        t.setTextColor(color);
        t.setLinkTextColor(link);
        return t;
    }

    /** Предложить выбор: у каждого варианта название и пояснение. then получает номер, если выбрали другой */
    void choose(Activity a, String title, CharSequence[] names, int now, IntConsumer then) {
        new AlertDialog.Builder(a).setTitle(title).setSingleChoiceItems(new ArrayAdapter<CharSequence>(a, android.R.layout.simple_list_item_single_choice, names) {
            @Override public View getView(int i, View v, ViewGroup parent) {
                TextView t = (TextView) super.getView(i, v, parent);
                t.setPadding(dp(24), dp(12), dp(20), dp(12));
                t.setLineSpacing(dp(2), 1);
                return t;
            }
        }, now, (d, i) -> {
            d.dismiss();
            if (i != now) then.accept(i);
        }).setNegativeButton("Отмена", null).show();
    }

    /** Тире не должно оказаться в начале строки */
    static String solid(String s) { return s.replace(" —", "\u00a0—"); }

    /** Название и под ним пояснение мельче */
    CharSequence two(String name, String note) {
        SpannableStringBuilder s = new SpannableStringBuilder(name);
        if (note == null) return s;
        int from = s.append('\n').length();
        s.append(solid(note));
        s.setSpan(new RelativeSizeSpan(0.84f), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        s.setSpan(new ForegroundColorSpan(dim), from, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        return s;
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

    /** Приложенный файл: фото - картинкой, остальное - значком и названием */
    View attached(Attach a) {
        if (a.kind == Attach.PHOTO) {
            ImageView v = new ImageView(c);
            int side = dp(84);
            v.setLayoutParams(new ViewGroup.LayoutParams(side, side));
            v.setScaleType(ImageView.ScaleType.CENTER_CROP);
            v.setBackground(round(line, 14));
            v.setClipToOutline(true);
            v.setContentDescription(a.name);
            try {
                v.setImageBitmap(ImageDecoder.decodeBitmap(ImageDecoder.createSource(a.file), (d, info, s) -> {
                    int small = Math.min(info.getSize().getWidth(), info.getSize().getHeight());
                    if (small > side) d.setTargetSize(info.getSize().getWidth() * side / small, info.getSize().getHeight() * side / small);
                }));
            } catch (IOException e) {
                v.setImageResource(R.drawable.photo);
            }
            return v;
        }
        TextView t = label(14, text);
        t.setText(a.name);
        t.setSingleLine();
        t.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        t.setMaxWidth(dp(230));
        t.setGravity(Gravity.CENTER_VERTICAL);
        t.setMinHeight(dp(40));
        t.setPadding(dp(12), 0, dp(14), 0);
        t.setBackground(round(line, 14));
        t.setCompoundDrawablesRelativeWithIntrinsicBounds(a.kind == Attach.SOUND ? R.drawable.sound : R.drawable.file, 0, 0, 0);
        t.setCompoundDrawableTintList(ColorStateList.valueOf(dim));
        t.setCompoundDrawablePadding(dp(8));
        return t;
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
