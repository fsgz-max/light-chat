package io.github.fsgzmax.lightchat;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.net.Uri;
import android.provider.MediaStore;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;
import android.widget.Toast;
import java.io.IOException;
import java.util.List;

/** Кнопка «+»: что приложить к вопросу. Фото и звук понимает только Gemma, текст - любая модель */
final class Plus {
    private static final int SHOT = 11, PICK = 12, AUDIO = 13, TEXT = 14;
    static final int MIC = 15;

    private interface Work { Attach get() throws IOException; }

    private final Activity a;
    private final Look look;
    private final Ask ask;
    private AlertDialog dialog; // пока идёт запись
    private Sound sound;

    Plus(Activity a, Look look, Ask ask) { this.a = a; this.look = look; this.ask = ask; }

    void menu(View at) {
        PopupMenu p = new PopupMenu(a, at, Gravity.START);
        p.setForceShowIcon(true);
        item(p, R.drawable.camera, "Сделать снимок", true, this::shoot);
        item(p, R.drawable.photo, "Фото из альбома", true, () -> go(new Intent(MediaStore.ACTION_PICK_IMAGES).setType("image/*"), PICK));
        item(p, R.drawable.mic, "Записать голос", true, this::record);
        item(p, R.drawable.sound, "Выбрать аудиофайл", true, () -> go(open("audio/*"), AUDIO));
        item(p, R.drawable.file, "Текстовый файл", false, () -> go(open("*/*"), TEXT));
        item(p, R.drawable.clock, "Прошлые вопросы", false, this::past);
        p.show();
    }

    private void item(PopupMenu p, int icon, String name, boolean gemma, Runnable click) {
        MenuItem i = p.getMenu().add(name);
        i.setIcon(icon).setIconTintList(ColorStateList.valueOf(look.dim));
        i.setOnMenuItemClickListener(x -> {
            if (gemma && !Brain.chosen(a).gemma()) say("Фото и звук понимает Gemma. Выберите её вверху экрана");
            else if (icon != R.drawable.clock && ask.files.size() >= Attach.MOST) say("К одному вопросу можно приложить не больше " + Attach.MOST + " файлов");
            else click.run();
            return true;
        });
    }

    private static Intent open(String type) { return new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType(type); }

    private void go(Intent i, int code) {
        try { a.startActivityForResult(i, code); } catch (ActivityNotFoundException e) { say("На телефоне нет подходящего приложения"); }
    }

    private void shoot() {
        Uri to = Shots.place(a);
        Shots.file(a).delete();
        Intent i = new Intent(MediaStore.ACTION_IMAGE_CAPTURE).putExtra(MediaStore.EXTRA_OUTPUT, to).addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_READ_URI_PERMISSION);
        i.setClipData(ClipData.newRawUri("", to));
        go(i, SHOT);
    }

    /** Ответ другого приложения: снимок или выбранный файл */
    void result(int code, int result, Intent data) {
        if (result != Activity.RESULT_OK) return;
        if (code == SHOT) { add(() -> { try { return Attach.photo(a, Shots.place(a)); } finally { Shots.file(a).delete(); } }); return; }
        Uri u = data == null ? null : data.getData();
        if (u == null) return;
        if (code == PICK) add(() -> Attach.photo(a, u));
        if (code == AUDIO) add(() -> { byte[] wav = Sound.read(a, u); return Attach.sound(a, wav, Sound.seconds(wav)); });
        if (code == TEXT) add(() -> Attach.text(a, u, Engine.get(a).context() * 3 / 2)); // около половины контекста: остальное - вопросу и ответу
    }

    private void add(Work w) {
        new Thread(() -> {
            Attach got = null;
            String bad = null;
            try { got = w.get(); } catch (IOException | RuntimeException e) { bad = e instanceof IOException && e.getMessage() != null && !e.getMessage().contains("Exception") ? e.getMessage() : "Не удалось открыть файл"; }
            Attach x = got;
            String y = bad;
            a.runOnUiThread(() -> {
                if (x == null) { say(y); return; }
                ask.add(x);
                if (!x.whole()) say("Файл длинный, поместилось только начало. Чтобы вошло больше, увеличьте контекст в настройках модели");
            });
        }, "attach").start();
    }

    private void past() {
        List<String> all = Base.get(a).asked(50);
        if (all.isEmpty()) { say("Прошлых вопросов пока нет"); return; }
        String[] names = new String[all.size()];
        for (int i = 0; i < names.length; i++) { String s = all.get(i).replaceAll("\\s+", " "); names[i] = s.length() > 90 ? s.substring(0, 90) + "…" : s; }
        new AlertDialog.Builder(a).setTitle("Прошлые вопросы").setItems(names, (d, i) -> ask.put(all.get(i))).setNegativeButton("Отмена", null).show();
    }

    // ---- запись голоса ----

    /** Есть ли разрешение на микрофон; если нет, система спросит хозяина, и нажать придётся ещё раз */
    static boolean mic(Activity a) {
        if (a.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) return true;
        a.requestPermissions(new String[] { Manifest.permission.RECORD_AUDIO }, MIC);
        return false;
    }

    private void record() {
        if (!mic(a)) return;
        sound = new Sound();
        try { sound.start(() -> a.runOnUiThread(() -> end(true))); } catch (IOException e) { say(e.getMessage()); return; }
        long from = System.currentTimeMillis();
        dialog = new AlertDialog.Builder(a).setTitle("Говорите").setMessage(time(0)).setCancelable(false)
                .setNegativeButton("Отмена", (d, i) -> end(false)).setPositiveButton("Готово", (d, i) -> end(true)).show();
        ask.postDelayed(new Runnable() {
            @Override public void run() {
                if (dialog == null) return;
                dialog.setMessage(time((int) (System.currentTimeMillis() - from) / 1000));
                ask.postDelayed(this, 250);
            }
        }, 250);
    }

    private static String time(int s) { return "Идёт запись: " + s + " из " + Sound.MOST + "\u00a0с"; }

    /** Запись закончена; приложение свернули - тоже: слушать незаметно нельзя */
    void end(boolean keep) {
        if (dialog == null) return;
        dialog.dismiss();
        dialog = null;
        byte[] wav = sound.stop();
        if (!keep) return;
        if (wav == null) say("Запись слишком короткая"); else add(() -> Attach.sound(a, wav, Sound.seconds(wav)));
    }

    private void say(String s) { Toast.makeText(a, s, Toast.LENGTH_LONG).show(); }
}
