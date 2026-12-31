package io.github.fsgzmax.lightchat;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;

/**
 * Узнаёт ли приложение задачу по вопросу. Из корня проекта:
 *   javac -d tests/out app/java/io/github/fsgzmax/lightchat/Guess.java tests/Tasks.java && java -cp tests/out io.github.fsgzmax.lightchat.Tasks tests/tasks.txt
 */
final class Tasks {
    public static void main(String[] a) throws IOException {
        List<String> known = new ArrayList<>(), fresh = new ArrayList<>(), now = known;
        for (String s : Files.readAllLines(Path.of(a[0]))) {
            if (s.startsWith("# новые")) now = fresh;
            if (!s.isEmpty() && !s.startsWith("#")) now.add(s);
        }
        boolean ok = run("знакомые", known, 95);
        ok &= run("новые", fresh, 65);
        speed();
        System.exit(ok ? 0 : 1);
    }

    private static boolean run(String name, List<String> all, int need) {
        int good = 0, usual = 0;
        for (String s : all) {
            int c = s.indexOf(": ");
            String want = s.substring(0, c), got = Guess.task(List.of(s.substring(c + 2).split(" // ")));
            if (("|" + want + "|").contains("|" + got + "|")) { good++; continue; }
            if (got.equals(Guess.USUAL)) usual++;
            System.out.println("  " + got + " вместо " + want + ": " + s.substring(c + 2));
        }
        System.out.println(name + ": узнано " + good + " из " + all.size() + ", ещё " + usual + " получат обычные настройки");
        return good * 100 >= need * all.size();
    }

    /** Экран узнаёт задачу после каждой буквы: на это не должно уходить заметного времени, даже если вставили книгу */
    private static void speed() {
        List<String> chat = new ArrayList<>();
        for (int i = 0; i < 200; i++) chat.add("слово ".repeat(20_000));
        long t = 0;
        for (int i = 0; i < 400; i++) {
            if (i == 200) t = System.nanoTime();
            Guess.task(chat);
        }
        System.out.printf("на самый длинный разговор уходит %.2f мс%n", (System.nanoTime() - t) / 200 / 1e6);
    }

    private Tasks() {}
}
