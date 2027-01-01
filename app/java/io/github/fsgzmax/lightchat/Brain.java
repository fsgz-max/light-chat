package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.TextView;
import java.io.File;

/** Модель, с которой умеет работать приложение. Выбрана всегда одна, сразу для всех разговоров */
final class Brain {
    private static final String SITE = "https://huggingface.co/";
    // Размер, сумма SHA-256 и версия файла - именно те, с которыми проверены движки
    static final Brain
            NEUTRINO = new Brain("neutrino", "Neutrino-2", "Fermion Research", "Самая большая: 26,4 млрд параметров. Есть «Агент» и поиск по Википедии", 0,
                    "model.gguf", 5_230_688_960L, "5fcc2171c2c6ac803b92b3c230434cf41f069fe214894e3435fcc9ada38f795f", "paulccg/Neutrino-2-Trellis", "1a95f514574a8f35dc73376b117d619317fc1b5a/Neutrino-2-Trellis.gguf"),
            E4B = new Brain("e4b", "Gemma 4 E4B", "Google", "Пишет быстрее, понимает фото и звук", 12,
                    "gemma-4-E4B-it.litertlm", 3_659_530_240L, "0b2a8980ce155fd97673d8e820b4d29d9c7d99b8fa6806f425d969b145bd52e0", "litert-community/gemma-4-E4B-it-litert-lm", "28299f30ee4d43294517a4ac93abd6163412f07f/gemma-4-E4B-it.litertlm"),
            E2B = new Brain("e2b", "Gemma 4 E2B", "Google", "Самая лёгкая и быстрая, понимает фото и звук", 8,
                    "gemma-4-E2B-it.litertlm", 2_588_147_712L, "181938105e0eefd105961417e8da75903eacda102c4fce9ce90f50b97139a63c", "litert-community/gemma-4-E2B-it-litert-lm", "6e5c4f1e395deb959c494953478fa5cec4b8008f/gemma-4-E2B-it.litertlm");
    static final Brain[] ALL = { NEUTRINO, E4B, E2B };

    final String key, name, maker, note, file, sum, page, from;
    final long size;
    private final int memory; // для телефонов со скольки гигабайтами памяти она рассчитана; 0 - для любых

    private Brain(String key, String name, String maker, String note, int memory, String file, long size, String sum, String page, String from) {
        this.key = key; this.name = name; this.maker = maker; this.note = note; this.memory = memory;
        this.file = file; this.size = size; this.sum = sum; this.page = SITE + page; this.from = SITE + page + "/resolve/" + from;
    }

    boolean gemma() { return this != NEUTRINO; }

    static Brain chosen(SharedPreferences p) {
        String key = p.getString("model", "");
        for (Brain b : ALL) if (b.key.equals(key)) return b;
        return NEUTRINO;
    }

    static Brain chosen(Context c) { return chosen(Engine.prefs(c)); }

    /** Где лежит файл модели: в папке приложения или там, куда его положили с компьютера */
    File at(Context c) {
        File own = new File(c.getExternalFilesDir(null), file), pushed = new File("/data/local/tmp/n2/" + file);
        return !own.canRead() && pushed.canRead() ? pushed : own;
    }

    /** Список моделей. after вызывается, если выбрали другую */
    static void choose(Activity a, Look look, Runnable after) {
        SharedPreferences p = Engine.prefs(a);
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        a.getSystemService(ActivityManager.class).getMemoryInfo(m);
        CharSequence[] names = new CharSequence[ALL.length];
        int now = 0;
        for (int i = 0; i < ALL.length; i++) {
            Brain b = ALL[i];
            boolean small = m.totalMem < b.memory * 900_000_000L; // телефон с 12 ГБ сообщает об 11 с небольшим
            names[i] = look.two(b.name, b.note + ".\n" + (b.at(a).canRead() ? "Уже на телефоне" : "Скачать: " + Fetch.giga(b.size) + "\u00a0ГБ") + (small ? ". Для телефонов с " + b.memory + "\u00a0ГБ памяти: здесь может не поместиться" : ""));
            if (b == chosen(p)) now = i;
        }
        int was = now;
        new AlertDialog.Builder(a).setTitle("Модель").setSingleChoiceItems(new ArrayAdapter<CharSequence>(a, android.R.layout.simple_list_item_single_choice, names) {
            @Override public View getView(int i, View v, ViewGroup parent) {
                TextView t = (TextView) super.getView(i, v, parent);
                t.setPadding(look.dp(24), look.dp(12), look.dp(20), look.dp(12));
                t.setLineSpacing(look.dp(2), 1);
                return t;
            }
        }, now, (d, i) -> {
            d.dismiss();
            if (i == was) return;
            p.edit().putString("model", ALL[i].key).apply();
            after.run();
        }).setNegativeButton("Отмена", null).show();
    }
}
