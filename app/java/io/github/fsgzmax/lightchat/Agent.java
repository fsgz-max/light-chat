package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;
import org.json.JSONException;
import org.json.JSONObject;

/** Действия, о которых просит модель: спросить хозяина, выполнить, записать в журнал. Ждёт в потоке движка, отвечает хозяин с экрана */
final class Agent {
    static final int ROUNDS = 8;                         // сколько раз подряд модель может действовать, не отвечая
    static final String ENOUGH = "Искать больше нельзя. Ответь по тому, что нашлось, а если ответа нет, так и скажи";
    private static final long PATIENCE_MS = 5 * 60_000;  // сколько ждать хозяина: всё это время модель занимает память

    private final Context app;
    private final Base base;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final List<Base.Step> waits = new ArrayList<>(); // на что ждём разрешения
    private boolean stopped;
    private int looked;                                      // сколько раз она уже искала в Википедии
    private String read;                                     // какую заметку модель прочла, отвечая на этот вопрос

    Agent(Context app, Base base) { this.app = app; this.base = base; }

    // ---- для экрана ----

    /** Хозяин ответил, можно ли выполнить это действие */
    synchronized void allow(long step, boolean yes) {
        for (Base.Step s : waits) if (s.id == step) {
            s.state = yes ? Base.Step.AGREED : Base.Step.REFUSED;
            waits.remove(s);
            notifyAll();
            return;
        }
    }

    /** Ждёт ли модель разрешения */
    synchronized boolean asks() { return !waits.isEmpty(); }

    synchronized void begin() { stopped = false; read = null; looked = 0; }

    synchronized void stop() { stopped = true; notifyAll(); }

    // ---- поток движка ----

    /** calls - вызовы инструментов, каждый на своей строке; mayAct - модели разрешено просить о действиях, иначе она может только искать и считать; finds - сколько раз можно искать. show узнаёт о каждой перемене */
    List<Base.Step> act(Base.Message question, String calls, boolean mayAct, int finds, Consumer<Base.Step> show) {
        List<Base.Step> all = new ArrayList<>();
        List<Phone.Act> acts = new ArrayList<>();
        Consumer<Base.Step> note = s -> { base.put(question.id, s); show.accept(s); };
        for (String call : calls.split("\n")) {
            if (call.isBlank()) continue;
            Base.Step s = new Base.Step();
            Phone.Act act = null;
            s.time = System.currentTimeMillis();
            s.args = call;
            s.title = "Непонятное действие";
            try {
                JSONObject j = new JSONObject(call), a = j.optJSONObject("args");
                s.name = j.getString("name");
                if (!mayAct && !s.aside()) throw new Phone.Refusal("Инструмента «" + s.name + "» нет");
                s.title = Phone.title(s.name);
                if (s.name.equals(Wiki.FIND) && looked >= finds) throw new Phone.Refusal(ENOUGH);
                act = Phone.check(app, s.name, a == null ? new JSONObject() : a);
                s.title = act.title;
                if (read != null && !act.quiet && !Phone.asked(s.name, question.text)) // в заметке мог прятаться чужой приказ, а уговорам «не выполняй» модели поддаются не всегда
                    throw new Phone.Refusal("Об этом просит заметка, а не хозяин. Не выполнено");
                s.detail = act.detail + (read == null || act.quiet ? "" : "\nМодель предложила это, прочитав заметку «" + read + "». Проверьте, что просили именно об этом.");
                s.state = act.quiet ? Base.Step.AGREED : Base.Step.WAITS;
            } catch (Exception e) {
                fail(s, e);
            }
            all.add(s);
            acts.add(act);
            note.accept(s);
        }
        if (all.stream().anyMatch(s -> s.name.equals(Wiki.FIND))) looked++;
        permit(all, note); // сначала обо всём спросить: после первого же действия на экране может оказаться другое приложение
        for (int last = 0; last < 2; last++) for (int i = 0; i < all.size(); i++) { // и по той же причине то, что уводит с экрана, делается в конце
            Base.Step s = all.get(i);
            if (s.state != Base.Step.AGREED || acts.get(i).leaves != (last == 1)) continue;
            try {
                s.result = acts.get(i).work.run(app);
                s.state = Base.Step.DONE;
                if (s.name.equals("read_note")) read = s.detail;
            } catch (Exception e) {
                fail(s, e);
            }
            note.accept(s);
        }
        return all;
    }

    private static void fail(Base.Step s, Exception e) {
        s.state = Base.Step.FAILED;
        s.result = "Ошибка: " + (e instanceof Phone.Refusal ? e.getMessage() : e instanceof JSONException ? "вызов записан неверно" : "не получилось выполнить");
        if (!(e instanceof Phone.Refusal)) Log.w("Agent", s.name, e);
    }

    /** Дождаться, пока хозяин ответит обо всех действиях. «Стоп» отменяет и те, что он уже разрешил */
    private void permit(List<Base.Step> all, Consumer<Base.Step> note) {
        long until = System.currentTimeMillis() + PATIENCE_MS;
        synchronized (this) { for (Base.Step s : all) if (s.state == Base.Step.WAITS) waits.add(s); }
        call();
        for (int left = -1; left != 0; ) {
            synchronized (this) {
                long ms;
                try {
                    for (int was = waits.size(); waits.size() == was && was > 0 && !stopped && (ms = until - System.currentTimeMillis()) > 0; ) wait(ms);
                } catch (InterruptedException e) {
                    stopped = true;
                }
                if (stopped || System.currentTimeMillis() >= until) {
                    for (Base.Step s : all) if (s.state == Base.Step.WAITS || stopped && s.state == Base.Step.AGREED) s.state = Base.Step.REFUSED;
                    waits.clear();
                }
                left = waits.size();
            }
            for (Base.Step s : all) {
                if (s.state == Base.Step.REFUSED) s.result = s.aside() ? "Остановлено" : Base.Step.NO;
                note.accept(s);
            }
        }
        call();
    }

    private void call() { main.post(() -> Keeper.say(app)); }
}
