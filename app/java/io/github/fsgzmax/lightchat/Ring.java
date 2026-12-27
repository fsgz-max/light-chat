package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

/** Кольцо вспышек, как след нейтрино в детекторе. Каждое слово ответа зажигает следующую точку, при чтении точки показывают, сколько пройдено.
 *  Собственной анимации нет: пока слов нет, экран не перерисовывается и батарею не тратит */
final class Ring extends View {
    private static final int DOTS = 12;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int color;
    private int words = -1;
    private float part = -1;

    Ring(Context c, Look look) {
        super(c);
        color = look.gold;
    }

    void words(int n) { if (n != words || part >= 0) { words = n; part = -1; invalidate(); } }
    void part(float p) { if (p != part) { part = p; invalidate(); } }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), r = w * 0.4f, dot = w * 0.075f;
        for (int i = 0; i < DOTS; i++) {
            float light = words < 0 && part < 0 ? 1 : part >= 0 ? (i < part * DOTS ? 1 : 0.2f) : 1 - 0.85f * Math.floorMod(words - i, DOTS) / DOTS;
            double a = 2 * Math.PI * i / DOTS - Math.PI / 2;
            paint.setColor(Look.fade(color, light));
            c.drawCircle(w / 2 + r * (float) Math.cos(a), w / 2 + r * (float) Math.sin(a), dot * (0.7f + 0.3f * light), paint);
        }
    }
}
