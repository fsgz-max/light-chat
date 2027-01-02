package io.github.fsgzmax.lightchat;

import android.app.AlertDialog;
import android.app.UiModeManager;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.widget.Toast;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.time.LocalDate;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Экран настроек: нагрев, ответы, вид, разговоры */
public final class Options extends Page {
    private static final int SAVE = 1, WIKI = 2;
    static final String SITE = "https://github.com/fsgz-max/light-chat";

    @Override void fill() {
        Brain brain = Brain.chosen(prefs);
        boolean gemma = brain.gemma();
        card("Модель");
        action(brain.name + ", " + brain.maker, "Отвечает сейчас. " + brain.note, () -> Brain.choose(this, look, () -> { engine.arrived(); again(); }));
        for (Brain b : Brain.ALL) if (b.at(this).canRead()) action("Файл " + b.name, Fetch.giga(b.at(this).length()) + "\u00a0ГБ. Нажмите, чтобы удалить его с телефона", () -> remove(b));

        card("Скорость и нагрев");
        choice("Нагрев", "heat", Heat.FAIR, new int[] { Heat.COOL, Heat.FAIR, Heat.FAST }, new String[] { "Прохладно", "В меру", "Быстро" }, gemma ? new String[] {
                "Пока телефон прохладный, отвечает на полной скорости. Потеплеет - отдыхает между словами: ответы в полтора раза дольше, зато греется меньше",
                "На полной скорости, пока корпус не подойдёт к пределу температуры",
                "Почти до самого предела температуры без передышек" } : engine.alone() ? new String[] {
                "Пока телефон прохладный, отвечает на полной скорости. Потеплеет - процессор отдыхает между словами: греется меньше всего, ответы самые долгие",
                "Работают все нужные ядра, но без дела сразу засыпают",
                "Ядра не засыпают ни на миг: чуть быстрее, но телефон быстро нагревается" } : new String[] {
                "Пока телефон прохладный, отвечает на полной скорости. Потеплеет - около 6 токенов в секунду: греется вдвое медленнее, чем в режиме «Быстро»",
                "Пока телефон прохладный, отвечает на полной скорости. Потеплеет - около 7 токенов в секунду: греется в полтора раза медленнее, чем в режиме «Быстро»",
                "До 10 токенов в секунду, но телефон быстро нагревается" }, null);
        choice("Предел температуры", "limit", Heat.LIMIT, new int[] { 38, 40, 42, 0 }, new String[] { "38°", "40°", "42°", "Нет" }, new String[] {
                "Когда корпус прогреется примерно до 38 градусов, модель сбавит темп",
                "Когда корпус прогреется примерно до 40 градусов, модель сбавит темп",
                "Когда корпус прогреется примерно до 42 градусов, модель сбавит темп",
                "Скорость снизит только сам телефон, когда станет горячим" }, null);
        String size = "Чем больше памяти, тем быстрее ответы и меньше нагрев, но тем чаще телефон закрывает другие приложения";
        if (!gemma) choice("Память под модель", "memory", 0, new int[] { 0, 1024, 1536, 2048, 3072, Core.MOST }, new String[] { "Авто", "1\u00a0ГБ", "1,5\u00a0ГБ", "2\u00a0ГБ", "3\u00a0ГБ", "Макс." }, new String[] {
                "Столько, чтобы другим приложениям осталось не меньше 2 ГБ" + now(0), size, size, size, size,
                "Сколько телефон сможет отдать, до 4 ГБ: тогда вся модель лежит в памяти. Свёрнутые приложения он будет закрывать чаще" + now(Core.MOST) }, null);
        if (!gemma) flag("Читать вопрос, пока его набирают", "ahead", true, "Ответ начнётся почти сразу после отправки");
        flag("Считать на видеоядре", "gpu", true, engine.alone() && prefs.getBoolean("gpu", true) ? "Видеоядро этого телефона не подходит, поэтому всё считает процессор"
                : "Без него ответы намного медленнее. Выключайте, только если модель не загружается или пишет бессмыслицу");

        card("Ответы");
        task("");
        choice("Размышления", "depth", 45, new int[] { 20, 45, 80 }, new String[] { "Короткие", "Обычные", "Долгие" }, gemma ? new String[] {
                "С кнопкой «Думать» модель рассуждает до 500 токенов: около полуминуты",
                "С кнопкой «Думать» модель рассуждает до 1500 токенов: около минуты-двух",
                "До 4000 токенов, но не больше половины контекста" } : new String[] {
                "С кнопкой «Думать» модель рассуждает не дольше одной-двух минут. Трудные задачи так решает хуже",
                "С кнопкой «Думать» модель рассуждает, сколько ей нужно, но не дольше десяти минут",
                "Для трудных задач: размышления могут занять и двадцать минут" }, null);
        flag("Отвечать короче", "brief", false, "Ответ готов раньше, и телефон греется меньше");
        flag("Читать ответы вслух", "aloud", false, "Каждый ответ, как только он готов. Читает голос телефона, без интернета");
        text("Указания модели", "system", "Например: называй меня по имени и отвечай простыми словами", "Модель помнит их в каждом новом разговоре");
        action("Настройки модели", "Температура, top-p, min-p, штрафы за повторы, контекст, длина ответа", () -> startActivity(new Intent(this, Tuning.class)));

        card("Википедия");
        List<Wiki> wikis = Wiki.all(this);
        for (Wiki w : wikis) action(w.name(), w.about(), () -> forget(w));
        action(wikis.isEmpty() ? "Подключить файл" : "Подключить ещё файл", "Модель будет искать в нём то, чего не знает, — без интернета. Подойдут файлы .zim с Википедией, например из приложения Kiwix", this::pick);

        card("Действия на телефоне");
        action("Журнал действий", "Что модель делала и что вы не разрешили", () -> startActivity(new Intent(this, Journal.class)));
        action("Заметки", "Обычные текстовые файлы в папке «Документы/Лёгкий чат»", null);

        card("Экран");
        choice("Размер текста", "size", 100, new int[] { 88, 100, 115, 132 }, new String[] { "Мелкий", "Обычный", "Крупный", "Большой" }, null, this::recreate);
        choice("Тема", "theme", UiModeManager.MODE_NIGHT_AUTO, new int[] { UiModeManager.MODE_NIGHT_AUTO, UiModeManager.MODE_NIGHT_NO, UiModeManager.MODE_NIGHT_YES },
                new String[] { "Как в системе", "Светлая", "Тёмная" }, null, () -> getSystemService(UiModeManager.class).setApplicationNightMode(prefs.getInt("theme", 0)));
        flag("Показывать скорость и температуру", "numbers", true, "Пока пишется ответ и под ним");
        flag("Не гасить экран, пока пишется ответ", "awake", false, null);
        flag("Отправлять клавишей Enter", "enter", false, "Иначе она начинает новую строку");

        card("Разговоры");
        action("Сохранить все в файл", "Обычный текст, который откроется где угодно", () -> startActivityForResult(new Intent(Intent.ACTION_CREATE_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("text/plain").putExtra(Intent.EXTRA_TITLE, "Лёгкий чат " + LocalDate.now() + ".txt"), SAVE));
        action("Удалить все", null, this::clear);

        card("О приложении");
        action("Лёгкий чат " + version(), "Исходный код и описание на GitHub", () -> startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(SITE))));
        action("Сохранённые разговоры", "Занимают " + (engine.saved() >> 20) + "\u00a0МБ", null);
        action("Чужая работа", "Gemma считает LiteRT-LM, движок Google, лицензия Apache 2.0. Остальное перечислено на GitHub", () -> startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(SITE + "/blob/main/THIRD-PARTY.md"))));
    }

    private void remove(Brain b) {
        if (engine.busy()) { say("Сначала дождитесь ответа"); return; }
        new AlertDialog.Builder(this).setTitle("Удалить файл " + b.name + "?").setMessage("Освободится " + Fetch.giga(b.at(this).length()) + "\u00a0ГБ. Чтобы снова пользоваться этой моделью, её придётся скачать заново. Разговоры останутся.")
                .setNegativeButton("Отмена", null).setPositiveButton("Удалить", (d, i) -> {
                    if (!b.at(this).delete()) say("Не получилось удалить файл");
                    if (b == Brain.chosen(prefs)) engine.arrived();
                    again();
                }).show();
    }

    // ---- Википедия ----

    private void pick() {
        Uri kiwix = DocumentsContract.buildDocumentUri("com.android.externalstorage.documents", "primary:Android/media/org.kiwix.kiwixmobile"); // если такой папки нет, откроется обычная
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true)
                .putExtra(DocumentsContract.EXTRA_INITIAL_URI, kiwix), WIKI);
    }

    private void forget(Wiki w) {
        new AlertDialog.Builder(this).setTitle("Не искать в этом файле?").setMessage("Сам файл останется на телефоне.").setNegativeButton("Отмена", null)
                .setPositiveButton("Убрать", (d, i) -> { Wiki.remove(this, w); again(); }).show();
    }

    private void connect(Intent data) {
        List<Uri> all = new ArrayList<>();
        ClipData many = data.getClipData();
        if (many != null) for (int i = 0; i < many.getItemCount(); i++) all.add(many.getItemAt(i).getUri()); else if (data.getData() != null) all.add(data.getData());
        new Thread(() -> {
            StringBuilder said = new StringBuilder();
            for (Uri u : all) {
                try {
                    Wiki.add(this, u);
                    prefs.edit().putBoolean("wiki", true).apply();
                } catch (IOException | RuntimeException e) {
                    said.append(said.length() > 0 ? "\n" : "").append(e.getMessage());
                }
            }
            runOnUiThread(() -> { say(said.length() > 0 ? said.toString() : "Готово: модель будет искать в Википедии в новых разговорах"); again(); });
        }).start();
    }

    // ---- действия ----

    private void clear() {
        if (engine.busy()) { say("Сначала дождитесь ответа"); return; }
        new AlertDialog.Builder(this).setTitle("Удалить все разговоры?").setMessage("Вернуть их будет нельзя. Журнал действий останется.").setNegativeButton("Отмена", null)
                .setPositiveButton("Удалить", (d, i) -> { engine.clear(); Attach.sweep(this, Base.get(this), List.of()); say("Разговоры удалены"); }).show();
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        if (code == WIKI && result == RESULT_OK && data != null) { connect(data); return; }
        if (code != SAVE || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri to = data.getData();
        new Thread(() -> {
            String done = "Разговоры сохранены";
            try (Writer w = new OutputStreamWriter(getContentResolver().openOutputStream(to, "wt"), StandardCharsets.UTF_8)) {
                Base.get(this).export(w);
            } catch (IOException | RuntimeException e) {
                done = "Не удалось сохранить: " + e.getMessage();
            }
            String say = done;
            runOnUiThread(() -> say(say));
        }).start();
    }

    private void say(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    /** Сколько памяти занято сейчас, если модель загружена с этой настройкой */
    private String now(int mode) { return engine.memory() == 0 || prefs.getInt("memory", 0) != mode ? "" : ". Сейчас " + gigabytes(engine.memory()); }

    private static String gigabytes(long mb) { return String.format(Locale.ROOT, mb % 1024 == 0 ? "%.0f" : "%.1f", mb / 1024.0).replace('.', ',') + "\u00a0ГБ"; }
}
