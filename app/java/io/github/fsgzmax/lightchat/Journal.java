package io.github.fsgzmax.lightchat;

import android.app.AlertDialog;
import java.text.DateFormat;
import java.util.List;

/** Журнал: всё, что модель делала или хотела сделать на телефоне */
public final class Journal extends Page {
    private static final int MOST = 300; // дальше страница открывалась бы слишком долго

    @Override void fill() {
        List<Base.Step> all = Base.get(this).journal(MOST);
        if (all.isEmpty()) {
            card("Пока пусто");
            action("Здесь появятся действия модели", "Выберите «Агент» под полем вопроса и попросите, например, поставить будильник", null);
            return;
        }
        String day = "";
        for (Base.Step s : all) {
            String d = DateFormat.getDateInstance(DateFormat.LONG).format(s.time);
            if (!d.equals(day)) card(day = d);
            action(s.title, (s.detail.isEmpty() ? "" : s.detail + "\n") + DateFormat.getTimeInstance(DateFormat.SHORT).format(s.time) + " · " + s.end(), null);
        }
        card("Журнал");
        action("Очистить журнал", "Сами будильники, события и заметки останутся", () -> new AlertDialog.Builder(this).setTitle("Очистить журнал?").setNegativeButton("Отмена", null)
                .setPositiveButton("Очистить", (d, i) -> { Base.get(this).clearJournal(); again(); }).show());
    }
}
