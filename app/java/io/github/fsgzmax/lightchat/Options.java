package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.text.InputType;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.TextView;

/** Настройки: память под модель и постоянные указания */
final class Options {
    private static final int[] SIZES = { 0, 1024, 1536, 2048, 3072 };
    private static final String[] NAMES = { "Сколько свободно, до 3 ГБ", "1 ГБ", "1,5 ГБ", "2 ГБ", "3 ГБ" };

    static void show(Activity a, Look look, Engine engine) {
        SharedPreferences prefs = Engine.prefs(a);
        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(look.dp(24), look.dp(18), look.dp(24), look.dp(4));

        box.addView(head(look, "Память под модель"));
        box.addView(note(look, "Модель хранится на накопителе целиком, в памяти лежат нужные части. Чем больше памяти, тем реже чтение и быстрее ответы."));
        RadioGroup sizes = new RadioGroup(a);
        ColorStateList mark = new ColorStateList(new int[][] { { android.R.attr.state_checked }, {} }, new int[] { look.gold, look.dim }); // тема Samsung красит выбранное почти в чёрный
        int now = prefs.getInt("memory", 0);
        for (int i = 0; i < SIZES.length; i++) {
            RadioButton b = new RadioButton(a);
            b.setText(NAMES[i]);
            b.setTextSize(16);
            b.setMinHeight(look.dp(44));
            b.setButtonTintList(mark);
            b.setId(1000 + i);
            sizes.addView(b);
            if (SIZES[i] == now) sizes.check(1000 + i);
        }
        box.addView(sizes);

        TextView second = head(look, "Указания модели");
        second.setPadding(0, look.dp(16), 0, 0);
        box.addView(second);
        box.addView(note(look, "Действуют во всех новых разговорах"));
        EditText system = new EditText(a);
        system.setText(prefs.getString("system", ""));
        system.setHint("Например: отвечай коротко и по-русски");
        system.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        system.setTextSize(16);
        system.setMaxLines(6);
        box.addView(system);

        ScrollView scroll = new ScrollView(a);
        scroll.addView(box);
        new AlertDialog.Builder(a).setView(scroll).setNegativeButton("Отмена", null).setPositiveButton("Сохранить", (d, w) -> {
            int size = SIZES[Math.max(0, sizes.getCheckedRadioButtonId() - 1000)];
            prefs.edit().putInt("memory", size).putString("system", system.getText().toString().trim()).apply();
            if (size != now) engine.reload(); else engine.restart();
        }).show();
    }

    private static TextView head(Look look, String s) {
        TextView t = Look.strong(look.label(17, look.text));
        t.setText(s);
        return t;
    }

    private static TextView note(Look look, String s) {
        TextView t = look.label(14, look.dim);
        t.setText(s);
        t.setPadding(0, look.dp(4), 0, look.dp(6));
        return t;
    }

    private Options() {}
}
